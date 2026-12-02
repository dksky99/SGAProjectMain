// Fill out your copyright notice in the Description page of Project Settings.


#include "PatrolComponent.h"

#include "AI/Patrol/CPatrolPath.h"
#include "Components/SplineComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/WorldPartitionStreamingSourceComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "NavigationInvokerComponent.h"
#include "WorldPartition/WorldPartition.h"
// Sets default values for this component's properties
UPatrolComponent::UPatrolComponent()
{
	// Set this component to be initialized when the game starts, and to be ticked every frame.  You can turn these features
	// off to improve performance if you don't need them.
	PrimaryComponentTick.bCanEverTick = false;	//순찰 "행동"은 틱이 필요없다
												//틱은 행동하는 주체에게 필요

	// ...
}

USplineComponent* UPatrolComponent::GetValidSpline() const
{
    if (!IsValid(_path))
    {
        return nullptr;
    }
    USplineComponent* Spline = _path->GetSpline();
    return IsValid(Spline) && Spline->GetNumberOfSplinePoints() > 0 ? Spline : nullptr;
}

bool UPatrolComponent::HasPath() const
{
    return GetValidSpline() != nullptr;
}

void UPatrolComponent::ResetNavigationProgress()
{
    _index = 0;
    _isReverse = false;
    _segmentStartIndex = 0;
    _knownPointCount = 0;
    _segmentProgressDistance = 0.f;
    _pendingGoalSegmentOffset = 0.f;
    _hasReachedPathStart = false;
    _navigationGoal.Reset();
}

USplineComponent* UPatrolComponent::ValidateRoute()
{
    USplineComponent* Spline = GetValidSpline();
    if (!Spline)
    {
        ResetNavigationProgress();
        return nullptr;
    }
    const int32 PointCount = Spline->GetNumberOfSplinePoints();
    if (_knownPointCount != PointCount)
    {
        ResetNavigationProgress();
        _knownPointCount = PointCount;
    }
    _index = FMath::Clamp(_index, 0, PointCount - 1);
    _segmentStartIndex = FMath::Clamp(_segmentStartIndex, 0, PointCount - 1);
    return Spline;
}

bool UPatrolComponent::GetMoveTo(FVector& OutLocation, float& OutAcceptanceRadius)
{
    OutLocation = FVector::ZeroVector;
    OutAcceptanceRadius = FMath::Max(0.f, _acceptanceRadius);
    USplineComponent* Spline = ValidateRoute();
    if (!Spline)
    {
        return false;
    }
    OutLocation = Spline->GetLocationAtSplinePoint(_index, ESplineCoordinateSpace::World);
    return !OutLocation.ContainsNaN();
}

float UPatrolComponent::GetArrivalAcceptanceRadius() const
{
    const ACharacter* Character = Cast<ACharacter>(GetOwner());
    const UCapsuleComponent* Capsule = Character ? Character->GetCapsuleComponent() : nullptr;
    // Match the following builtin MoveTo's bReachTestIncludesAgentRadius=true.
    // UE 5.4 PathFollowingComponent uses 1.1 times the collision radius for overlap reach tests.
    return FMath::Max(0.f, _acceptanceRadius) + (Capsule ? Capsule->GetScaledCapsuleRadius() * 1.1f : 0.f);
}

float UPatrolComponent::GetArrivalVerticalTolerance() const
{
    const ACharacter* Character = Cast<ACharacter>(GetOwner());
    const UCapsuleComponent* Capsule = Character ? Character->GetCapsuleComponent() : nullptr;
    // Preserve the previous vertical allowance while also covering builtin MoveTo for very tall agents.
    return Capsule ? FMath::Max3(100.f, Capsule->GetScaledCapsuleHalfHeight() + 50.f,
        Capsule->GetScaledCapsuleHalfHeight() * 1.05f) : 150.f;
}

float UPatrolComponent::GetCurrentSegmentLength(const USplineComponent& Spline) const
{
    return PatrolRouteMath::SegmentLength(Spline.GetDistanceAlongSplineAtSplinePoint(_segmentStartIndex),
        Spline.GetDistanceAlongSplineAtSplinePoint(_index), Spline.GetSplineLength(),
        Spline.IsClosedLoop(), _isReverse);
}

float UPatrolComponent::GetSplineDistanceAtSegmentOffset(const USplineComponent& Spline, float Offset) const
{
    const float StartDistance = Spline.GetDistanceAlongSplineAtSplinePoint(_segmentStartIndex);
    const float Length = Spline.GetSplineLength();
    return Spline.IsClosedLoop()
        ? PatrolRouteMath::SplineDistance(StartDistance, Offset, Length, _isReverse)
        : FMath::Clamp(StartDistance + (_isReverse ? -Offset : Offset), 0.f, Length);
}

FVector UPatrolComponent::SampleCurrentSegment(const USplineComponent& Spline, float Offset) const
{
    return Spline.GetLocationAtDistanceAlongSpline(GetSplineDistanceAtSegmentOffset(Spline, Offset), ESplineCoordinateSpace::World);
}

// 스플라인 전체를 한 번에 요구하지 않고 현재 생성된 내비에서 연결할 수 있는 지역 목표를 선택한다.
bool UPatrolComponent::GetNavigationGoal(const FVector& AgentLocation, float LookAheadDistance,
    FVector& OutGoal, bool& bOutFinalWaypoint, FVector* OutPreferredGoal)
{
    OutGoal = FVector::ZeroVector;
    bOutFinalWaypoint = false;
    USplineComponent* Spline = ValidateRoute();
    if (!Spline || AgentLocation.ContainsNaN() || !FMath::IsFinite(LookAheadDistance))
    {
        return false;
    }
    const float SafeLookAhead = FMath::Max(1.f, LookAheadDistance);
    const float RememberedGoalRange = SafeLookAhead + GetArrivalAcceptanceRadius();
    if (_navigationGoal.bHasGoal
        && FVector::DistSquared2D(AgentLocation, _navigationGoal.Location) > FMath::Square(RememberedGoalRange))
    {
        // Combat or displacement can move the pawn beyond the old goal's generated tiles.
        // Rejoin this same route segment using a fresh local goal; retain waypoint and route progress.
        _navigationGoal.Reset();
    }
    if (_navigationGoal.bHasGoal)
    {
        OutGoal = _navigationGoal.Location;
        bOutFinalWaypoint = _navigationGoal.bFinalWaypoint;
        if (OutPreferredGoal)
        {
            *OutPreferredGoal = OutGoal;
        }
        _pendingGoalSegmentOffset = _navigationGoal.SegmentOffset;
        return true;
    }

    PatrolRouteMath::FLocalGoal Goal;
    const bool bFollowingSegment = _hasReachedPathStart && Spline->GetNumberOfSplinePoints() > 1;
    if (!bFollowingSegment)
    {
        // Join the path at its first point before following its curve.
        Goal = PatrolRouteMath::ApproachPoint(AgentLocation,
            Spline->GetLocationAtSplinePoint(_index, ESplineCoordinateSpace::World), SafeLookAhead);
    }
    else
    {
        const auto Sample = [this, Spline](float Offset) { return SampleCurrentSegment(*Spline, Offset); };
        const float SegmentLength = GetCurrentSegmentLength(*Spline);
        Goal = PatrolRouteMath::SplineLookAhead(AgentLocation, _segmentProgressDistance,
            SegmentLength, SafeLookAhead, Sample);
    }
    OutGoal = Goal.Location;
    if (OutPreferredGoal)
    {
        *OutPreferredGoal = OutGoal;
        if (!FMath::IsNearlyZero(PatrolLateralOffset) && FMath::Abs(PatrolLateralOffset) <= SafeLookAhead * 0.5f)
        {
            // 이동 방향이 바뀌어도 스플라인의 같은 쪽을 유지해 왕복점에서 서로 가로지르지 않게 한다.
            const float FacingDistance = bFollowingSegment ? GetSplineDistanceAtSegmentOffset(*Spline, Goal.SegmentOffset)
                : Spline->GetDistanceAlongSplineAtSplinePoint(_index);
            const FVector Direction = Spline->GetDirectionAtDistanceAlongSpline(FacingDistance, ESplineCoordinateSpace::World).GetSafeNormal2D();
            const FVector Right = FVector::CrossProduct(FVector::UpVector, Direction);
            *OutPreferredGoal += Right * PatrolLateralOffset;
        }
    }
    bOutFinalWaypoint = Goal.bFinalWaypoint;
    _pendingGoalSegmentOffset = Goal.SegmentOffset;
    return !OutGoal.ContainsNaN();
}

void UPatrolComponent::RememberNavigationGoal(const FVector& ProjectedGoal, bool bFinalWaypoint)
{
    if (ValidateRoute() && !ProjectedGoal.ContainsNaN())
    {
        _navigationGoal.Remember(ProjectedGoal, bFinalWaypoint, _pendingGoalSegmentOffset);
    }
}

// 프로젝션만 성공한 단계에서는 순찰 인덱스를 넘기지 않고 유닛이 검증된 위치에 도착했는지 확인한다.
void UPatrolComponent::UpdateReachedNavigationGoal(const FVector& AgentLocation)
{
    USplineComponent* Spline = ValidateRoute();
    if (!Spline)
    {
        return;
    }
    const float Radius = GetArrivalAcceptanceRadius();
    const float VerticalTolerance = GetArrivalVerticalTolerance();
    const auto Arrival = _navigationGoal.ConsumeArrival(AgentLocation, Radius, VerticalTolerance);
    if (Arrival == PatrolRouteMath::EGoalArrival::FinalWaypoint)
    {
        UpdateNextIndex();
    }
    else if (Arrival == PatrolRouteMath::EGoalArrival::Intermediate && _hasReachedPathStart)
    {
        // Commit physical progress, not the requested goal, so arrival tolerance cannot skip curve sections.
        const auto Sample = [this, Spline](float Offset) { return SampleCurrentSegment(*Spline, Offset); };
        const float MaxOffset = FMath::Clamp(_navigationGoal.SegmentOffset,
            _segmentProgressDistance, GetCurrentSegmentLength(*Spline));
        _segmentProgressDistance = PatrolRouteMath::ClosestSegmentOffset(AgentLocation,
            _segmentProgressDistance, MaxOffset, Sample);
    }
    else if (!_navigationGoal.bHasGoal && !_hasReachedPathStart
        && PatrolRouteMath::HasArrived(AgentLocation,
            Spline->GetLocationAtSplinePoint(_index, ESplineCoordinateSpace::World), Radius, VerticalTolerance))
    {
        // A squad spawned at point zero has already physically reached the first waypoint.
        UpdateNextIndex();
    }
}

void UPatrolComponent::UpdateNextIndex()
{
    USplineComponent* Spline = ValidateRoute();
    if (!Spline)
    {
        return;
    }
    UE_LOG(LogTemp, Verbose, TEXT("Patrol waypoint %d reached by %s on %s"),
        _index, *GetNameSafe(GetOwner()), *GetNameSafe(_path));
    _segmentStartIndex = _index;
    PatrolRouteMath::AdvanceWaypoint(Spline->GetNumberOfSplinePoints(), Spline->IsClosedLoop(), _index, _isReverse);
    _hasReachedPathStart = true;
    _segmentProgressDistance = 0.f;
    _pendingGoalSegmentOffset = 0.f;
    _navigationGoal.Reset();
}

void UPatrolComponent::SetPatrolPath(ACPatrolPath* path, float LateralOffset)
{
    _path = IsValid(path) ? path : nullptr;
    PatrolLateralOffset = _path ? LateralOffset : 0.f;
    ResetNavigationProgress();
    UpdateStreamingSource();
}

void UPatrolComponent::UpdateStreamingSource()
{
    auto* Pawn = Cast<APawn>(GetOwner());
    const UWorld* World = GetWorld();
    const UWorldPartition* Partition = World ? World->GetWorldPartition() : nullptr;
    if (!Pawn || !Pawn->HasAuthority() || !Pawn->GetController() || !HasPath()
        || !Partition || !World->IsGameWorld() || !Partition->IsStreamingEnabled())
    {
        if (StreamingSource)
        {
            StreamingSource->DisableStreamingSource();
        }
        return;
    }

    if (!StreamingSource)
    {
        // The navigation invoker builds tiles only from loaded terrain. This source follows the pawn between cells.
        StreamingSource = NewObject<UWorldPartitionStreamingSourceComponent>(Pawn, NAME_None, RF_Transient);
        StreamingSource->Priority = EStreamingSourcePriority::Low;
        FStreamingSourceShape& Shape = StreamingSource->Shapes.AddDefaulted_GetRef();
        Shape.bUseGridLoadingRange = false;
        const auto* Invoker = Pawn->FindComponentByClass<UNavigationInvokerComponent>();
        Shape.Radius = Invoker ? FMath::Max(6000.f, Invoker->GetGenerationRadius() + 1000.f) : 6000.f;
        StreamingSource->RegisterComponent();
    }
    StreamingSource->EnableStreamingSource();
}


// Called when the game starts
void UPatrolComponent::BeginPlay()
{
	Super::BeginPlay();
    UpdateStreamingSource();

	//if (patrolCurve)
	//{
	//	FOnTimelineEvent TimelineFinishedDelegate;
	//	FOnTimelineFloat TimelineUpdateDelegate;
	//
	//	TimelineUpdateDelegate.BindUFunction(this, FName("OnTimelineUpdate"));
	//	TimelineFinishedDelegate.BindUFunction(this, FName("OnTimelineFinished"));
	//
	//
	//	patrolTimeline.AddInterpFloat(
	//		patrolCurve,
	//		TimelineUpdateDelegate
	//	);
	//	patrolTimeline.SetTimelineFinishedFunc(
	//		TimelineFinishedDelegate
	//	);
	//
	//
	//	float minT, maxT;
	//
	//	patrolCurve->GetTimeRange(minT,maxT);
	//
	//	patrolTimeline.SetTimelineLength(maxT);
	//}

	// ...
	
}


// Called every frame
void UPatrolComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	//patrolTimeline.TickTimeline(DeltaTime);
	// ...
}

void UPatrolComponent::OnTimeLineUpdate(float value)
{
	//스플라인 경로를 받아와서 해당 경로의 그래픽상의 진행 정도를 추적해서 따라가기

	USplineComponent* spline = GetValidSpline();
	if (!spline) return;


	float splineLength = spline->GetSplineLength();

	float pathDistance = splineLength * value;


	FVector location = spline->GetLocationAtDistanceAlongSpline(
		pathDistance,
		ESplineCoordinateSpace::World
	);
	FRotator rotation = spline->GetRotationAtDistanceAlongSpline(
		pathDistance,
		ESplineCoordinateSpace::World
	);
	FVector scale(1, 1, 1);
	FTransform transform;
	transform.SetLocation(location);
	transform.SetRotation(rotation.Quaternion());
	transform.SetScale3D(scale);
}

void UPatrolComponent::OnTimelineFinished()
{
	//타임라인 종료시 필요한 동작 작성
}

void UPatrolComponent::StartTimeline()
{

	patrolTimeline.PlayFromStart();
}

