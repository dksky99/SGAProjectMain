// Fill out your copyright notice in the Description page of Project Settings.


#include "PakourComponent.h"
#include "Engine/DamageEvents.h"
#include "../../Helper/H_Vector.h"
#include "Materials/MaterialInterface.h"
#include "GameFramework/Character.h"
#include "GameFramework/Controller.h"
#include "HellDiver.h"
#include "HellDiverAnimInstance.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "MotionWarpingComponent.h"
#include "Animation/AnimInstance.h"             // UAnimInstance, Montage_Play(), GetActiveInstanceForMontage()
#include "Animation/Skeleton.h"
#include "Animation/AnimMontage.h"              // UAnimMontage
#include "Kismet/KismetSystemLibrary.h"
namespace
{
    const FName ParkourSlot(TEXT("FullBodyAdditivePreAim"));
    const FName VaultStartTarget(TEXT("VaultStart"));
    const FName VaultEndTarget(TEXT("VaultEnd"));
    constexpr double VaultDepth = 40.;
    constexpr double FloorClearance = 3.;
    constexpr double TopProbeTolerance = 14.;
}

UPakourComponent::UPakourComponent()
{
    PrimaryComponentTick.bCanEverTick = true;
    PrimaryComponentTick.bStartWithTickEnabled = false;
}

void UPakourComponent::BeginPlay()
{
    Super::BeginPlay();
    Initialize();
}

void UPakourComponent::Initialize()
{
    _ownerCharacter = Cast<AHellDiver>(GetOwner());
    if (!_ownerCharacter)
        return;
    _capsule = _ownerCharacter->GetCapsuleComponent();
    _mesh = _ownerCharacter->GetMesh();
    _motionWarp = _ownerCharacter->GetMotionWarp();
    _movement = _ownerCharacter->GetCharacterMovement();
}

void UPakourComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    if (ActiveMontage)
        FinishTraversal(true);
    Super::EndPlay(EndPlayReason);
}

void UPakourComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
    Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
    UAnimInstance* Host = AnimationHost.Get();
    if (ActiveMontage && (!_ownerCharacter->GetStateComponent()->IsActionable()
        || !_ownerCharacter->GetStateComponent()->IsActing() || !Host
        || Host != _mesh->GetAnimInstance() || !Host->GetMontageInstanceForID(MontageInstanceId)))
        FinishTraversal(true);
}

void UPakourComponent::TriggerPakour()
{
    FTraversal Traversal;
    if (FindTraversal(Traversal))
        StartTraversal(Traversal);
}

void UPakourComponent::TryVault(EVaultType_C Type)
{
    FTraversal Traversal;
    if (FindTraversal(Traversal) && Traversal.Type == Type)
        StartTraversal(Traversal);
}

bool UPakourComponent::FindWalkableFloor(const FVector& XY, double TopZ, double BottomZ, FHitResult& Floor,
    UPrimitiveComponent* Surface) const
{
    const FVector Start(XY.X, XY.Y, TopZ);
    const FVector End(XY.X, XY.Y, BottomZ);
    const FCollisionQueryParams Params(SCENE_QUERY_STAT(ParkourFloor), false, GetOwner());
    Floor = FHitResult();
    const FCollisionResponseParams Response(_capsule->GetCollisionResponseToChannels());
    const bool bHit = Surface
        ? Surface->LineTraceComponent(Floor, Start, End, Params)
        : GetWorld()->LineTraceSingleByChannel(Floor, Start, End, _capsule->GetCollisionObjectType(), Params, Response);
    // Chaos component traces report geometry hits as touches. The world front trace already verified blocking.
    if (Surface && bHit)
        Floor.bBlockingHit = true;
    if (bHit && !Floor.bStartPenetrating && !Cast<APawn>(Floor.GetActor()) && _movement->IsWalkable(Floor))
        return true;
    Floor = FHitResult();
    return false;
}

bool UPakourComponent::IsCapsuleClear(const FVector& Center) const
{
    const FCollisionQueryParams Params(SCENE_QUERY_STAT(ParkourClearance), false, GetOwner());
    const FCollisionShape Shape = FCollisionShape::MakeCapsule(_capsule->GetScaledCapsuleRadius(), _capsule->GetScaledCapsuleHalfHeight());
    const FCollisionResponseParams Response(_capsule->GetCollisionResponseToChannels());
    return !GetWorld()->OverlapBlockingTestByChannel(Center, FQuat::Identity, _capsule->GetCollisionObjectType(), Shape, Params, Response);
}

bool UPakourComponent::IsPathClear(const FVector& Start, const FVector& End) const
{
    if (Start.Equals(End, KINDA_SMALL_NUMBER))
        return true;
    const FCollisionQueryParams Params(SCENE_QUERY_STAT(ParkourTravel), false, GetOwner());
    const FCollisionShape Shape = FCollisionShape::MakeCapsule(_capsule->GetScaledCapsuleRadius(), _capsule->GetScaledCapsuleHalfHeight());
    const FCollisionResponseParams Response(_capsule->GetCollisionResponseToChannels());
    return !GetWorld()->SweepTestByChannel(Start, End, FQuat::Identity, _capsule->GetCollisionObjectType(), Shape, Params, Response);
}

// 장애물 상단과 도착 지면 및 캡슐 여유를 한 요청에서 검증해 넘기와 두 높이의 오르기를 구분한다.
bool UPakourComponent::FindTraversal(FTraversal& Out) const
{
    if (ActiveMontage || !_ownerCharacter || !_movement || !_capsule || !_mesh || !_motionWarp
        || !_movement->IsMovingOnGround() || !_ownerCharacter->GetStateComponent()->CanStartExclusiveAction())
        return false;

    const FVector Center = _capsule->GetComponentLocation();
    const double HalfHeight = _capsule->GetScaledCapsuleHalfHeight();
    const double Radius = _capsule->GetScaledCapsuleRadius();
    const FVector Feet = Center - FVector(0, 0, HalfHeight);
    FHitResult Ground;
    // CharacterMovement leaves a small gap under the capsule even on flat ground.
    const double GroundZ = FindWalkableFloor(Feet, Feet.Z + 8., Feet.Z - 12., Ground)
        ? Ground.ImpactPoint.Z : Feet.Z;
    // Space is aimed with the view. The capsule can still be turning toward that heading.
    const AController* Controller = _ownerCharacter->GetController();
    const double SearchYaw = Controller && Controller->IsPlayerController()
        ? Controller->GetControlRotation().Yaw : _ownerCharacter->GetActorRotation().Yaw;
    const FVector Forward = FRotator(0., SearchYaw, 0.).Vector();
    const FCollisionQueryParams Params(SCENE_QUERY_STAT(ParkourFront), false, GetOwner());
    const FCollisionResponseParams Response(_capsule->GetCollisionResponseToChannels());

    for (const double Height : {25., 55., 85., 115.})
    {
        const FVector Origin(Feet.X, Feet.Y, GroundZ + Height);
        FHitResult Wall;
        if (!GetWorld()->LineTraceSingleByChannel(Wall, Origin, Origin + Forward * (Radius + 100.),
                _capsule->GetCollisionObjectType(), Params, Response)
            || Wall.bStartPenetrating || !Wall.GetComponent() || Cast<APawn>(Wall.GetActor()))
            continue;

        const FVector IntoWall = -Wall.ImpactNormal.GetSafeNormal2D();
        if (FMath::Abs(Wall.ImpactNormal.Z) > .35 || FVector::DotProduct(IntoWall, Forward) < .65)
            continue;

        if (FindTraversalLanding(Wall, IntoWall, GroundZ, Out))
            return true;
    }
    return false;
}

bool UPakourComponent::FindTraversalLanding(const FHitResult& Wall, const FVector& IntoWall,
    double GroundZ, FTraversal& Out) const
{
    const FVector Center = _capsule->GetComponentLocation();
    const double HalfHeight = _capsule->GetScaledCapsuleHalfHeight();
    const double Radius = _capsule->GetScaledCapsuleRadius();
    const double HeightLimit = MaxHighMantleHeight;
    const double LowLimit = FMath::Min<double>(MaxLowMantleHeight, HeightLimit);
    const double VaultLimit = FMath::Min<double>(MaxVaultHeight, LowLimit);
    const FVector Front = Wall.ImpactPoint;
    UPrimitiveComponent* Obstacle = Wall.GetComponent();

    // Test farther inside beveled obstacles, and do not treat an unrelated ceiling as their top.
    FHitResult Top;
    for (const double Inset : {3., 12., 24., 36.})
    {
        if (FindWalkableFloor(Front + IntoWall * Inset, GroundZ + HeightLimit + 20., Front.Z, Top, Obstacle))
            break;
    }
    const double TopZ = Top.ImpactPoint.Z;
    const double Height = TopZ - GroundZ;
    if (!Top.bBlockingHit || Height <= _movement->MaxStepHeight + KINDA_SMALL_NUMBER
        || Height > HeightLimit + KINDA_SMALL_NUMBER)
        return false;

    FHitResult Floor;
    const FVector Entry = Front - IntoWall * 8.;

    const auto TryLanding = [&](EVaultType_C Type, const FHitResult& Landing)
    {
        const FVector Destination = Landing.ImpactPoint + FVector(0, 0, HalfHeight + FloorClearance);
        const double ApexZ = FMath::Max(TopZ + HalfHeight + FloorClearance, Destination.Z);
        const FVector RaisedStart(Center.X, Center.Y, ApexZ);
        const FVector RaisedEnd(Destination.X, Destination.Y, ApexZ);
        if (!IsCapsuleClear(Destination) || !IsPathClear(Center, RaisedStart)
            || !IsPathClear(RaisedStart, RaisedEnd) || !IsPathClear(RaisedEnd, Destination))
            return false;

        Out = {Type, FVector(Entry.X, Entry.Y, Type == EVaultType_C::Vault ? GroundZ : TopZ), Landing.ImpactPoint, IntoWall};
        return true;
    };

    const bool bTopContinues = FindWalkableFloor(Front + IntoWall * (VaultDepth + 2.),
        TopZ + TopProbeTolerance, TopZ - TopProbeTolerance, Floor, Obstacle);
    if (Height <= VaultLimit + KINDA_SMALL_NUMBER && !bTopContinues)
    {
        // A narrow top can have a wider base. Test the nearest possible landing first.
        for (const double ExtraDepth : {0., 20., 40., 60.})
        {
            if (FindWalkableFloor(Front + IntoWall * (VaultDepth + Radius + 12. + ExtraDepth),
                    GroundZ + _movement->MaxStepHeight, GroundZ - 60., Floor)
                && TryLanding(EVaultType_C::Vault, Floor))
                return true;
        }
    }

    // A bevel or a bump can hide the first stand point. Look farther onto the same obstacle.
    const double StandInset = FMath::Max(VaultDepth + 5., Radius + 8.);
    for (const double ExtraInset : {0., 15., 30.})
    {
        if (!FindWalkableFloor(Front + IntoWall * (StandInset + ExtraInset),
                TopZ + TopProbeTolerance, TopZ - TopProbeTolerance, Floor, Obstacle))
            continue;
        const double LandingHeight = Floor.ImpactPoint.Z - GroundZ;
        if (LandingHeight > HeightLimit + KINDA_SMALL_NUMBER
            || LandingHeight <= _movement->MaxStepHeight + KINDA_SMALL_NUMBER)
            continue;
        const bool bHighMantle = FMath::Max(Height, LandingHeight) > LowLimit + KINDA_SMALL_NUMBER;
        if (TryLanding(bHighMantle ? EVaultType_C::HighMantle : EVaultType_C::LowMantle, Floor))
            return true;
    }
    return false;
}

UAnimMontage* UPakourComponent::ResolveTraversalMontage(UAnimMontage* Source)
{
    if (!Source || Source->SlotAnimTracks.Num() != 1)
        return nullptr;
    if ((!Source->IsValidSlot(ParkourSlot) && !Source->IsValidSlot(TEXT("DefaultSlot"))) || !Source->GetSkeleton()
        || !Source->GetSkeleton()->ContainsSlotName(ParkourSlot))
        return nullptr;

    // The existing player AnimGraph uses this full-body slot. Preserve the
    // asset's notifies and root-motion track on a reusable instance. Start
    // blend-out at the end so the final VaultEnd window can move the capsule.
    if (const auto* Existing = ParkourMontages.Find(Source))
        return Existing->Get();
    auto* Copy = DuplicateObject<UAnimMontage>(Source, this);
    Copy->SetFlags(RF_Transient);
    Copy->SlotAnimTracks[0].SlotName = ParkourSlot;
    Copy->BlendOutTriggerTime = 0.f;
    ParkourMontages.Add(Source, Copy);
    return Copy;
}

void UPakourComponent::StartTraversal(const FTraversal& Traversal)
{
    UAnimMontage* Montage = ResolveTraversalMontage(Traversal.Type == EVaultType_C::Vault ? _vault
        : Traversal.Type == EVaultType_C::LowMantle ? _lowMantle : _highMantle);
    UAnimInstance* Anim = _mesh->GetAnimInstance();
    if (!Montage || !Anim || !Montage->HasRootMotion()
        || !_ownerCharacter->GetStateComponent()->StartPakour())
        return;

    ActiveTraversal = Traversal;
    ActiveMontage = Montage;
    AnimationHost = Anim;
    const uint32 Request = ++TraversalRequest;
    StartCenter = _ownerCharacter->GetActorLocation();
    SavedCollision = _capsule->GetCollisionEnabled();
    SavedRootMotionScale = _ownerCharacter->GetAnimRootMotionTranslationScale();
    _wallRotation = Traversal.Approach.Rotation();
    // Skew Warp measures from the capsule's feet, so all three montages use a floor target.
    _motionWarp->AddOrUpdateWarpTargetFromLocationAndRotation(VaultStartTarget, Traversal.EntryFeet, _wallRotation);
    _motionWarp->AddOrUpdateWarpTargetFromLocationAndRotation(VaultEndTarget, Traversal.LandingFeet, _wallRotation);
    _movement->StopMovementImmediately();
    _movement->SetMovementMode(MOVE_Flying);
    _capsule->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    _ownerCharacter->SetAnimRootMotionTranslationScale(1.f);

    if (_ownerCharacter->PlayAnimMontage(Montage) <= 0.f)
    {
        FinishTraversal(true);
        return;
    }
    if (FAnimMontageInstance* Instance = Anim->GetActiveInstanceForMontage(Montage))
    {
        MontageInstanceId = Instance->GetInstanceID();
        Instance->OnMontageEnded.BindUObject(this, &UPakourComponent::OnTraversalEnded, Request);
        SetComponentTickEnabled(true);
    }
    else
    {
        FinishTraversal(true);
    }
}

void UPakourComponent::OnTraversalEnded(UAnimMontage* Montage, bool bInterrupted, uint32 Request)
{
    if (ActiveMontage == Montage && TraversalRequest == Request)
        FinishTraversal(bInterrupted);
}

// 재생 완료와 중단이 같은 정리를 거쳐 워프 타깃과 이동 및 충돌 상태를 남기지 않도록 한다.
void UPakourComponent::FinishTraversal(bool bInterrupted)
{
    UAnimInstance* Host = AnimationHost.Get();
    const int32 InstanceId = MontageInstanceId;
    ActiveMontage = nullptr;
    AnimationHost.Reset();
    MontageInstanceId = INDEX_NONE;
    ++TraversalRequest;
    SetComponentTickEnabled(false);

    if (bInterrupted && Host && InstanceId != INDEX_NONE)
        if (FAnimMontageInstance* Instance = Host->GetMontageInstanceForID(InstanceId))
            Instance->Stop(FAlphaBlend(.05f), true);

    _motionWarp->RemoveWarpTarget(VaultStartTarget);
    _motionWarp->RemoveWarpTarget(VaultEndTarget);
    _ownerCharacter->SetAnimRootMotionTranslationScale(SavedRootMotionScale);
    if (_ownerCharacter->GetRootComponent() != _capsule || _movement->MovementMode == MOVE_None)
    {
        // A ragdoll or another system now owns the character's movement and capsule.
        _ownerCharacter->GetStateComponent()->FinishPakour();
        return;
    }

    const FVector End = _ownerCharacter->GetActorLocation();
    const double HalfHeight = _capsule->GetScaledCapsuleHalfHeight();
    const FVector Expected = ActiveTraversal.LandingFeet + FVector(0, 0, HalfHeight + FloorClearance);
    FHitResult Floor;
    // Only correct small root-motion residuals, and recheck the landing if the world changed.
    if (!bInterrupted && FVector::Dist(End, Expected) <= 35.
        && FindWalkableFloor(Expected, ActiveTraversal.LandingFeet.Z + 10., ActiveTraversal.LandingFeet.Z - 10., Floor)
        && IsCapsuleClear(Expected))
        _ownerCharacter->SetActorLocation(Expected, false, nullptr, ETeleportType::TeleportPhysics);
    else if (!IsCapsuleClear(End) && IsCapsuleClear(StartCenter))
        _ownerCharacter->SetActorLocation(StartCenter, false, nullptr, ETeleportType::TeleportPhysics);

    _capsule->SetCollisionEnabled(SavedCollision);
    const FVector Current = _ownerCharacter->GetActorLocation();
    const bool bGrounded = FindWalkableFloor(Current, Current.Z, Current.Z - HalfHeight - 9., Floor);
    _movement->SetMovementMode(bGrounded ? MOVE_Walking : MOVE_Falling);
    _ownerCharacter->GetStateComponent()->FinishPakour();
}

void UPakourComponent::UpdateHandIKLocation()
{


	FHitResult wallHitResultBytHandLocal;
	FRotator wallRotationLocal;
	bool findWallHit = false;

	FHitResult handHitResultLocal;
	bool findHandHit = false;
	FVector handLocation;


	for (int i = 0; i < 5; i++)
	{
		
		auto temp=H_Vector::MoveVectorRight(_mesh->GetSocketLocation(TEXT("ik_hand_l")), _capsule->GetComponentRotation(), i * 3 + 10);
		FVector start=H_Vector::MoveVectorBackward(temp,_capsule->GetComponentRotation(),0.f);
		FVector end=H_Vector::MoveVectorForward(temp, _capsule->GetComponentRotation(), 0.f);
		float radius = 10.f;

		// Trace 채널 설정 (ECC_Visibility, ECC_Camera, ECC_Pawn 등)
		ETraceTypeQuery traceChannel = UEngineTypes::ConvertToTraceType(ECC_Visibility);

		FHitResult outHit;

		bool bHit = UKismetSystemLibrary::SphereTraceSingle(
			GetWorld(),
			start,
			end,
			radius,
			traceChannel,
			false,          // bTraceComplex
			TArray<AActor*>(), // ActorsToIgnore
			EDrawDebugTrace::None, // 디버그 라인 형태
			outHit,
			true          // bIgnoreSelf
		);

		
		if (outHit.bBlockingHit && outHit.bStartPenetrating)
		{
			wallHitResultBytHandLocal = outHit;
			wallRotationLocal= H_Vector::ReverseNormal(wallHitResultBytHandLocal.ImpactNormal);

			findWallHit = true;
			break;
			


		}
		
	}
	if (findWallHit == false)
		return;
	for (int j = 0; j < 6; j++)
	{
		FVector start = H_Vector::MoveVectorUpward(H_Vector::MoveVectorForward(wallHitResultBytHandLocal.ImpactPoint, _wallRotation, 2.f), j * 10);
		FVector end = H_Vector::MoveVectorDownward(start, 75);

		ETraceTypeQuery traceChannel = UEngineTypes::ConvertToTraceType(ECC_Visibility);
		FHitResult outHit;

		float radius = 5.f;

		bool bHit = UKismetSystemLibrary::SphereTraceSingle(
			GetWorld(),
			start,
			end,
			radius,
			traceChannel,
			false,          // bTraceComplex
			TArray<AActor*>(), // ActorsToIgnore
			EDrawDebugTrace::None, // 디버그 라인 형태
			outHit,
			true          // bIgnoreSelf
		);

		if (outHit.bStartPenetrating == false && outHit.bBlockingHit)
		{
			handHitResultLocal = outHit;
			findHandHit = true;
			break;
		}
	}
	if (findHandHit == false)
		return;

	 handLocation= H_Vector::MoveVectorBackward( H_Vector::MoveVectorDownward(handHitResultLocal.ImpactPoint, 7),wallRotationLocal,5.f );
	

}



