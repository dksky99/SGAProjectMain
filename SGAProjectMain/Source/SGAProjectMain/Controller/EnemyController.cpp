// Fill out your copyright notice in the Description page of Project Settings.

#include "EnemyController.h"

#include "BehaviorTree/BlackboardComponent.h"
#include "BrainComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Navigation/CrowdFollowingComponent.h"
#include "Navigation/CrowdManager.h"
#include "Perception/AIPerceptionComponent.h"
#include "Perception/AIPerceptionSystem.h"
#include "Perception/AISenseConfig_Damage.h"
#include "Perception/AISenseConfig_Hearing.h"
#include "Perception/AISenseConfig_Sight.h"
#include "Perception/AISense_Damage.h"
#include "Perception/AISense_Hearing.h"
#include "Perception/AISense_Sight.h"
#include "../Character/Enemy/BehaviorControlComponent.h"
#include "../Character/Enemy/PatrolComponent.h"
#include "../Interface/Targetable.h"

namespace
{
    constexpr float AlertStackLimit = 6.f;
    constexpr float SearchArrivalRadius = 200.f;
}

AEnemyController::AEnemyController(const FObjectInitializer& ObjectInitializer)
    : Super(ObjectInitializer.SetDefaultSubobjectClass<UCrowdFollowingComponent>(TEXT("PathFollowingComponent")))
{
    PerceptionComponent = CreateDefaultSubobject<UAIPerceptionComponent>(TEXT("AIPerception"));

    _sightConfig = CreateDefaultSubobject<UAISenseConfig_Sight>(TEXT("Sight Config"));
    _sightConfig->SightRadius = 1000.f;
    _sightConfig->LoseSightRadius = 1500.f;
    _sightConfig->PeripheralVisionAngleDegrees = 160.f;
    _sightConfig->DetectionByAffiliation.bDetectEnemies = true;
    _sightConfig->DetectionByAffiliation.bDetectFriendlies = false;
    _sightConfig->DetectionByAffiliation.bDetectNeutrals = false;
    PerceptionComponent->ConfigureSense(*_sightConfig);
    PerceptionComponent->SetDominantSense(_sightConfig->GetSenseImplementation());

    _hearingConfig = CreateDefaultSubobject<UAISenseConfig_Hearing>(TEXT("Hearing Config"));
    _hearingConfig->HearingRange = 500.f;
    _hearingConfig->SetMaxAge(3.f);
    _hearingConfig->DetectionByAffiliation.bDetectEnemies = true;
    _hearingConfig->DetectionByAffiliation.bDetectFriendlies = false;
    _hearingConfig->DetectionByAffiliation.bDetectNeutrals = false;
    PerceptionComponent->ConfigureSense(*_hearingConfig);

    _damageSenseConfig = CreateDefaultSubobject<UAISenseConfig_Damage>(TEXT("Damage Config"));
    PerceptionComponent->ConfigureSense(*_damageSenseConfig);

    TeamId = FGenericTeamId(static_cast<uint8>(ETeamID::Enemy));
    SetGenericTeamId(TeamId);
}

void AEnemyController::OnPossess(APawn* InPawn)
{
    Super::OnPossess(InPawn);
    _pawn = Cast<AEnemy>(GetPawn());
    if (!_pawn)
    {
        return;
    }

    _behaviorControlComponent = _pawn->GetBehaviorControl();
    _behaviorControlComponent->Init();
    _pawn->SetGenericTeamId(TeamId);

    if (auto* CrowdPath = Cast<UCrowdFollowingComponent>(GetPathFollowingComponent()))
    {
        // Detour의 이웃 검색에는 같은 팀만 넣는다. 플레이어와의 캡슐 충돌 설정은 건드리지 않는다.
        const uint8 CrowdTeam = GetGenericTeamId().GetId();
        if (CrowdTeam < 32)
        {
            const int32 TeamMask = static_cast<int32>(1u << CrowdTeam);
            UCharacterMovementComponent* Movement = _pawn->GetCharacterMovement();
            Movement->SetAvoidanceEnabled(false);
            Movement->SetAvoidanceGroupMask(TeamMask);
            Movement->SetGroupsToAvoidMask(TeamMask);
            Movement->SetGroupsToIgnoreMask(~TeamMask);
            CrowdPath->SetCrowdSimulationState(ECrowdSimulationState::Enabled);
            CrowdPath->SetCrowdSeparation(true, false);
            CrowdPath->UpdateCrowdAgentParams();
        }
        else
        {
            CrowdPath->SetCrowdSimulationState(ECrowdSimulationState::Disabled);
        }
    }

    // Bind on the live component after Blueprint defaults have been applied.
    PerceptionComponent->OnPerceptionUpdated.RemoveDynamic(this, &AEnemyController::PerceptionUpdated);
    PerceptionComponent->OnTargetPerceptionUpdated.AddUniqueDynamic(this, &AEnemyController::OnTargetDetected);
    PerceptionComponent->RequestStimuliListenerUpdate();

    // A reused pawn may still have its previous movement state before the new tree starts.
    const EUnitState InitialState = _pawn->GetPatrol()->HasPath() ? EUnitState::Patrol : EUnitState::Stay;
    _pawn->SetUnitState(InitialState);
    SetAlertStep(InitialState);
    PerceptionComponent->Activate(true);

    UBehaviorTree* Tree = _pawn->GetBehaviorTree();
    UBlackboardComponent* UnitBlackboard = Blackboard;
    if (_pawn->GetBlackboardData() && Tree && UseBlackboard(_pawn->GetBlackboardData(), UnitBlackboard))
    {
        _behaviorControlComponent->ChangeUnitType(InitialState);
        if (!RunBehaviorTree(Tree))
        {
            UE_LOG(LogTemp, Error, TEXT("%s: behavior tree failed to start"), *GetNameSafe(InPawn));
        }
    }
}

FPathFollowingRequestResult AEnemyController::MoveTo(const FAIMoveRequest& MoveRequest, FNavPathSharedPtr* OutPath)
{
    auto* CrowdPath = Cast<UCrowdFollowingComponent>(GetPathFollowingComponent());
    if (_pawn && GetGenericTeamId().GetId() < 32 && CrowdPath && CrowdPath->GetStatus() == EPathFollowingStatus::Idle)
    {
        UCrowdManager* Manager = UCrowdManager::GetCurrent(GetWorld());
        if (Manager && !CrowdPath->IsCrowdSimulationEnabled())
        {
            CrowdPath->SetCrowdSimulationState(ECrowdSimulationState::Enabled);
        }
        // 순찰과 전투 모두 Detour를 사용한다. 타일 초기화나 에이전트 한도로 등록에 실패한
        // 경우에는 이번 이동을 일반 경로 추종으로 처리해 정지하지 않게 한다.
        if (CrowdPath->IsCrowdSimulationEnabled() && (!Manager || !Manager->IsAgentValid(CrowdPath)))
        {
            CrowdPath->SetCrowdSimulationState(ECrowdSimulationState::Disabled);
        }
    }
    return Super::MoveTo(MoveRequest, OutPath);
}

void AEnemyController::OnUnPossess()
{
    _pawn = nullptr; // Ignore perception while releasing the old pawn and stopping the tree.
    Super::OnUnPossess();
    if (UBrainComponent* Brain = GetBrainComponent())
    {
        Brain->StopLogic(TEXT("Unpossessed"));
    }
    ResetAwareness();
    _behaviorControlComponent = nullptr;
}

void AEnemyController::BeginPlay()
{
    Super::BeginPlay();
    if (!_pawn)
    {
        SetNone();
        PerceptionComponent->Deactivate();
    }
}

void AEnemyController::ResetAwareness()
{
    GetWorldTimerManager().ClearTimer(AlertDecayTimer);
    VisibleTarget.Reset();
    LastSeenLocation = FAISystem::InvalidLocation;
    LastInvestigationLocation = FAISystem::InvalidLocation;
    ClearSearchOrder();
    LastHearingStackTime = -1.;
    LoudnessStack = 0.f;

    PerceptionComponent->Deactivate();
    SetNone();
    PerceptionComponent->ForgetAll();
    if (UAIPerceptionSystem* PerceptionSystem = UAIPerceptionSystem::GetCurrent(GetWorld()))
    {
        // Delayed stimuli address the old listener ID. Give the next possession a fresh listener.
        PerceptionSystem->UnregisterListener(*PerceptionComponent);
    }

    if (_behaviorControlComponent && Blackboard)
    {
        Blackboard->ClearValue(_behaviorControlComponent->targetKey);
        Blackboard->ClearValue(_behaviorControlComponent->targetLocKey);
        Blackboard->ClearValue(_behaviorControlComponent->alertThresholdKey);
        Blackboard->ClearValue(_behaviorControlComponent->_battleStateKey);
        Blackboard->ClearValue(_behaviorControlComponent->distanceKey);
        Blackboard->ClearValue(_behaviorControlComponent->IsAbleToActKey);
        Blackboard->ClearValue(_behaviorControlComponent->IsTargetLookAtMeKey);
        Blackboard->ClearValue(_behaviorControlComponent->IsTargetAimingMeKey);
    }
}

void AEnemyController::PerceptionUpdated(const TArray<AActor*>&)
{
    // Retained for saved delegate compatibility. Awareness consumes each individual stimulus below.
}

void AEnemyController::OnTargetDetected(AActor* Actor, FAIStimulus Stimulus)
{
    if (!_pawn || !PerceptionComponent->IsActive() || !IsValid(Actor) || Actor == _pawn)
    {
        return;
    }

    const bool bSensed = Stimulus.WasSuccessfullySensed() && !Stimulus.IsExpired();
    if (Stimulus.Type == UAISense::GetSenseID<UAISense_Sight>())
    {
        if (bSensed && CheckTargetable(Actor))
        {
            // Retain the current visible target when a second hostile enters view.
            if (!CheckTargetable(VisibleTarget.Get()) || VisibleTarget.Get() == Actor)
            {
                VisibleTarget = Actor;
                LastSeenLocation = Stimulus.StimulusLocation;
            }
        }
        else if (VisibleTarget.Get() == Actor)
        {
            LoseSightOfTarget(Actor, Stimulus.StimulusLocation);
        }
        return;
    }

    // Hearing and damage are new evidence only on successful events of their own sense.
    if (!bSensed || !FAISystem::IsValidLocation(Stimulus.StimulusLocation))
    {
        return;
    }
    if (Stimulus.Type == UAISense::GetSenseID<UAISense_Hearing>())
    {
        if (Stimulus.Tag == TEXT("Gunshot") && CheckTargetable(Actor))
        {
            // A shot is enough to investigate its source. Sight still confirms a live target.
            RecieveTargetLoc(Stimulus.StimulusLocation);
        }
        else
        {
            HandleSensedHearing(Stimulus.StimulusLocation);
        }
    }
    else if (Stimulus.Type == UAISense::GetSenseID<UAISense_Damage>() && CheckTargetable(Actor))
    {
        RecieveTargetLoc(Stimulus.StimulusLocation);
    }
}

void AEnemyController::HandleSensedHearing(const FVector& Location)
{
    if (LoudnessStack < StrongAlertThreshold)
    {
        LastInvestigationLocation = Location;
    }

    // Rapid footsteps extend the quiet deadline, but contribute at most once per interval.
    const double Now = GetWorld()->GetTimeSeconds();
    if (LastHearingStackTime < 0. || Now - LastHearingStackTime >= HearingStackInterval)
    {
        LastHearingStackTime = Now;
        LoudnessStack = FMath::Min(LoudnessStack + 1.f, AlertStackLimit);
    }
    ScheduleAlertDecay(AlertHoldTime);
}

void AEnemyController::ScheduleAlertDecay(float Delay)
{
    GetWorldTimerManager().SetTimer(AlertDecayTimer, this, &AEnemyController::DecayAlert, Delay, false);
}

void AEnemyController::DecayAlert()
{
    if (LoudnessStack >= StrongAlertThreshold)
    {
        // Keep the same clue during the final weak-alert interval.
        LoudnessStack = 1.f;
        ScheduleAlertDecay(WeakAlertHoldTime);
        return;
    }

    LoudnessStack = 0.f;
    LastInvestigationLocation = FAISystem::InvalidLocation;
}

void AEnemyController::SetAlertStep(EUnitState UnitState)
{
    if (auto* CrowdPath = Cast<UCrowdFollowingComponent>(GetPathFollowingComponent()))
    {
        const auto* Defaults = Cast<UCrowdFollowingComponent>(CrowdPath->GetArchetype());
        if (!Defaults)
        {
            Defaults = GetDefault<UCrowdFollowingComponent>();
        }
        const bool bPatrolling = UnitState == EUnitState::Patrol;
        const float DefaultWeight = Defaults->GetCrowdSeparationWeight();
        const float DefaultRange = Defaults->GetCrowdCollisionQueryRange();
        const float Weight = bPatrolling ? FMath::Max(DefaultWeight, 3.5f) : DefaultWeight;
        const float Range = bPatrolling ? FMath::Max(DefaultRange, 650.f) : DefaultRange;
        if (Weight != CrowdPath->GetCrowdSeparationWeight() || Range != CrowdPath->GetCrowdCollisionQueryRange())
        {
            CrowdPath->SetCrowdSeparationWeight(Weight, false);
            CrowdPath->SetCrowdCollisionQueryRange(Range, false);
            CrowdPath->UpdateCrowdAgentParams();
        }
    }

    switch (UnitState)
    {
    case EUnitState::Stay:
    case EUnitState::Patrol:
        ApplyAlertStep(EAIAlertStep::LowAlert, 1000.f, 500.f);
        break;
    case EUnitState::Weak_Alert:
        ApplyAlertStep(EAIAlertStep::MediumAlert, 1500.f, 700.f);
        break;
    case EUnitState::Strong_Alert:
    case EUnitState::InBattle:
        ApplyAlertStep(EAIAlertStep::HighAlert, 2000.f, 1000.f);
        break;
    default:
        break;
    }
}

void AEnemyController::SetNone()
{
    _alertStep = EAIAlertStep::None;
    SetConfiguredSensesEnabled(false);
}

// 상위 경계 단계가 바뀌면 현재 등록된 감각 설정을 다시 등록해 실제 감지 범위가 갱신되게 한다.
void AEnemyController::ApplyAlertStep(EAIAlertStep Step, float SightRange, float HearingRange)
{
    if (_alertStep == Step)
    {
        return;
    }
    _alertStep = Step;

    // Blueprint controllers can have their own instanced configs or omit a sense entirely.
    if (auto* Sight = Cast<UAISenseConfig_Sight>(PerceptionComponent->GetSenseConfig(UAISense::GetSenseID<UAISense_Sight>())))
    {
        Sight->SightRadius = SightRange;
        Sight->LoseSightRadius = SightRange + 500.f;
        PerceptionComponent->ConfigureSense(*Sight);
    }
    if (auto* Hearing = Cast<UAISenseConfig_Hearing>(PerceptionComponent->GetSenseConfig(UAISense::GetSenseID<UAISense_Hearing>())))
    {
        Hearing->HearingRange = HearingRange;
        PerceptionComponent->ConfigureSense(*Hearing);
    }
    SetConfiguredSensesEnabled(true);
}

void AEnemyController::SetConfiguredSensesEnabled(bool bEnabled)
{
    for (auto It = PerceptionComponent->GetSensesConfigIterator(); It; ++It)
    {
        if (const UAISenseConfig* Config = *It)
        {
            // The engine skips listener updates when the channel is already in the requested state.
            PerceptionComponent->SetSenseEnabled(Config->GetSenseImplementation(), bEnabled && Config->GetStartsEnabled());
        }
    }
}

FVector AEnemyController::ReadSightLocation(const AActor& Actor) const
{
    const FActorPerceptionInfo* Info = PerceptionComponent->GetActorInfo(Actor);
    const FAISenseID SightId = UAISense::GetSenseID<UAISense_Sight>();
    return Info && Info->LastSensedStimuli.IsValidIndex(SightId)
        ? Info->LastSensedStimuli[SightId].StimulusLocation : FAISystem::InvalidLocation;
}

// 시야를 잃으면 살아 있는 전투 대상 참조와 마지막으로 확인한 조사 위치를 구분한다.
void AEnemyController::LoseSightOfTarget(AActor* PreviousTarget, const FVector& StimulusLocation)
{
    // A failed sight stimulus keeps its last successful position in UE's perception store.
    // Never sample the actor's transform once it has left sight.
    RecieveTargetLoc(FAISystem::IsValidLocation(StimulusLocation) ? StimulusLocation : LastSeenLocation);
    VisibleTarget.Reset();
    LastSeenLocation = FAISystem::InvalidLocation;

    TArray<AActor*> SightedActors;
    PerceptionComponent->GetCurrentlyPerceivedActors(UAISense_Sight::StaticClass(), SightedActors);
    double ClosestDistance = TNumericLimits<double>::Max();
    for (AActor* Candidate : SightedActors)
    {
        if (Candidate != PreviousTarget && CheckTargetable(Candidate))
        {
            const double Distance = FVector::DistSquared(_pawn->GetActorLocation(), Candidate->GetActorLocation());
            if (Distance < ClosestDistance)
            {
                ClosestDistance = Distance;
                VisibleTarget = Candidate;
                LastSeenLocation = ReadSightLocation(*Candidate);
            }
        }
    }
}

AActor* AEnemyController::GetCurTargetActor()
{
    if (!_pawn)
    {
        return nullptr;
    }

    AActor* Target = VisibleTarget.Get();
    if (CheckTargetable(Target) && PerceptionComponent->HasActiveStimulus(*Target, UAISense::GetSenseID<UAISense_Sight>()))
    {
        const FVector CachedLocation = ReadSightLocation(*Target);
        if (FAISystem::IsValidLocation(CachedLocation))
        {
            LastSeenLocation = CachedLocation;
        }
        return Target;
    }
    if (!VisibleTarget.IsExplicitlyNull())
    {
        LoseSightOfTarget(Target, Target ? ReadSightLocation(*Target) : LastSeenLocation);
        if (IsValid(Target))
        {
            // A hidden or disabled actor may become targetable again without a new sight edge.
            PerceptionComponent->ForgetActor(Target);
        }
    }
    return VisibleTarget.Get();
}

void AEnemyController::RecieveTargetLoc(FVector TargetLocation)
{
    if (!_pawn || !FAISystem::IsValidLocation(TargetLocation))
    {
        return;
    }

    LastInvestigationLocation = TargetLocation;
    LoudnessStack = AlertStackLimit;
    ScheduleAlertDecay(AlertHoldTime);
}

void AEnemyController::RecieveTarget(AActor* Target)
{
    if (CheckTargetable(Target))
    {
        // A squad order supplies an approach point. Only sight opens the combat target.
        SetSearchOrder(Target->GetActorLocation());
    }
}

void AEnemyController::SetSearchOrder(const FVector& Location)
{
    if (_pawn && FAISystem::IsValidLocation(Location))
    {
        SearchOrderLocation = Location;
        SearchOrderDeadline = GetWorld()->GetTimeSeconds() + SearchOrderTimeout;
    }
}

void AEnemyController::ClearSearchOrder()
{
    SearchOrderLocation = FAISystem::InvalidLocation;
    SearchOrderDeadline = 0.;
}

void AEnemyController::RefreshSearchOrder()
{
    if (_pawn && FAISystem::IsValidLocation(SearchOrderLocation)
        && (GetWorld()->GetTimeSeconds() >= SearchOrderDeadline
            || FVector::DistSquared(_pawn->GetNavAgentLocation(), SearchOrderLocation) <= FMath::Square(SearchArrivalRadius)))
    {
        // Use actual arrival, since a partial MoveTo can finish short of the requested point.
        ClearSearchOrder();
    }
}

float AEnemyController::GetAlertStack()
{
    RefreshSearchOrder();
    return FAISystem::IsValidLocation(SearchOrderLocation) ? FMath::Max(StrongAlertThreshold, LoudnessStack) : LoudnessStack;
}

FVector AEnemyController::GetTargetLoc() const
{
    if (LoudnessStack < StrongAlertThreshold && FAISystem::IsValidLocation(SearchOrderLocation))
    {
        return SearchOrderLocation;
    }
    return LastInvestigationLocation;
}

ETeamAttitude::Type AEnemyController::GetTeamAttitudeTowards(const AActor& Other) const
{
    if (!Cast<APawn>(&Other))
    {
        return ETeamAttitude::Neutral;
    }
    const auto* OtherTeam = Cast<IGenericTeamAgentInterface>(&Other);
    if (OtherTeam && OtherTeam->GetGenericTeamId() == TeamId)
    {
        return ETeamAttitude::Friendly;
    }
    const auto* Targetable = Cast<ITargetable>(&Other);
    return Targetable && Targetable->IsTargetable() ? ETeamAttitude::Hostile : ETeamAttitude::Neutral;
}

bool AEnemyController::CheckTargetable(AActor* Target) const
{
    if (!IsValid(Target) || Target == GetPawn() || Target->IsHidden() || Target->IsA<AEnemy>()
        || !Cast<IGenericTeamAgentInterface>(Target) || GetTeamAttitudeTowards(*Target) != ETeamAttitude::Hostile)
    {
        return false;
    }
    auto* Targetable = Cast<ITargetable>(Target);
    return !Targetable || Targetable->IsTargetable();
}
