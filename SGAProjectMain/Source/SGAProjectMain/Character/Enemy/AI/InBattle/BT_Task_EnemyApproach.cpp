#include "BT_Task_EnemyApproach.h"

#include "BehaviorTree/BehaviorTreeComponent.h"
#include "Navigation/PathFollowingComponent.h"
#include "../../Enemy.h"
#include "../../../CharacterStateComponent.h"
#include "../../../StatComponent.h"
#include "../../../../Controller/EnemyController.h"

namespace
{
    constexpr float MoveUpdateDistance = 25.f;
    constexpr float AttackRetryDelay = .35f;
    constexpr float TacticRetryDelay = .45f;
    constexpr float ChaseRetryDelay = .45f;
    constexpr float ChaseArrivalRadius = 50.f;
    constexpr float WaitingDistanceBeyondMelee = 100.f;
    constexpr float MinAttackFacingDot = .707f;
}

UBT_Task_EnemyApproach::UBT_Task_EnemyApproach()
{
    NodeName = TEXT("Enemy: Approach and Combat");
    bCreateNodeInstance = true;
    bNotifyTick = true;
    bNotifyTaskFinished = true;
    bTickIntervals = true;
}

EBTNodeResult::Type UBT_Task_EnemyApproach::ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory)
{
    auto* AI = Cast<AEnemyController>(OwnerComp.GetAIOwner());
    auto* Enemy = AI ? Cast<AEnemy>(AI->GetPawn()) : nullptr;
    auto* Target = Enemy ? Cast<ACharacterBase>(AI->GetCurTargetActor()) : nullptr;
    if (!Target || Enemy->GetStateComponent()->IsUnable())
    {
        return EBTNodeResult::Failed;
    }

    Requester = Enemy;
    CombatTarget = Target;

    UpdateCombat(*AI, *Enemy, *Target, Enemy->GetWorld()->GetTimeSeconds());
    SetNextTickTime(NodeMemory, FMath::FRandRange(.16f, .24f));
    return EBTNodeResult::InProgress;
}

void UBT_Task_EnemyApproach::TickTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, float DeltaSeconds)
{
    auto* AI = Cast<AEnemyController>(OwnerComp.GetAIOwner());
    AEnemy* Enemy = Requester.Get();
    auto* Target = AI && Enemy && AI->GetPawn() == Enemy
        ? Cast<ACharacterBase>(AI->GetCurTargetActor()) : nullptr;
    if (!Target || Enemy->GetUnitState() != EUnitState::InBattle
        || Enemy->GetStateComponent()->IsUnable() || Enemy->GetStatComponent()->IsDead())
    {
        // 트리의 다음 평가에서 Unable·경계·순찰 등 현재 상태의 분기를 고르게 한다.
        FinishLatentTask(OwnerComp, EBTNodeResult::Succeeded);
        return;
    }

    // 같은 전투 중 타깃이 바뀌면 이전 자리와 이동을 정리한 뒤 새 타깃에 다시 배정한다.
    if (CombatTarget.Get() != Target)
    {
        ResetCombat(AI);
        CombatTarget = Target;
    }

    // NavMesh 경로를 프레임마다 다시 찾지 않는다. 여러 유닛의 검사 시점도 조금씩 벌린다.
    UpdateCombat(*AI, *Enemy, *Target, Enemy->GetWorld()->GetTimeSeconds());
    SetNextTickTime(NodeMemory, FMath::FRandRange(.16f, .24f));
}

void UBT_Task_EnemyApproach::UpdateCombat(AEnemyController& AI, AEnemy& Enemy,
    ACharacterBase& Target, float Now)
{
    UApproachSlotComponent* Slots = Target.GetApproachSlots();
    const float Distance = Enemy.GetDistanceTo(&Target);
    const bool bInNearRange = Distance <= Enemy.GetNearRange();
    AActor* Focus = AI.GetFocusActorForPriority(EAIFocusPriority::Gameplay);
    if (bInNearRange && Focus != &Target)
    {
        AI.SetFocus(&Target, EAIFocusPriority::Gameplay);
    }
    else if (!bInNearRange && Focus == &Target)
    {
        AI.ClearFocus(EAIFocusPriority::Gameplay);
    }
    if (!bInNearRange)
    {
        Slots->ReleaseApproachSlot(Enemy);
    }

    if (ActionId)
    {
        if (Enemy.GetMontageActionResult(ActionId) == EEnemyMontageActionResult::Running)
        {
            Slots->RefreshApproachSlots();
            return;
        }
        Slots->ReleaseMeleeAttack(Enemy);
        ActionId = 0;
        NextAttackTime = Now + AttackRetryDelay;
    }
    if (Enemy.GetActiveMontageActionId())
    {
        return; // 소환처럼 다른 실행 경로가 시작한 몽타주를 기다린다.
    }
    if (!bInNearRange)
    {
        if (!TryStartDistanceAction(AI, Enemy, Target, Distance, Now))
        {
            ChaseTarget(AI, Target, ChaseArrivalRadius, Now);
        }
        return;
    }

    bUsedFarAction = false;
    const bool bHasLineOfSight = AI.LineOfSightTo(&Target);
    if (Enemy.IsNearAttackRanged())
    {
        // 스피터의 니어 행동은 산성 투사체다. 근접 공격 허가나 발 위치를 기다릴 필요가 없다.
        if (!bHasLineOfSight)
        {
            ChaseTarget(AI, Target, ChaseArrivalRadius, Now);
            return;
        }
        StopApproachMove(AI);
        if (Now >= NextAttackTime)
        {
            NextAttackTime = Now + AttackRetryDelay;
            if (Enemy.TryNear(&Target))
            {
                ActionId = Enemy.GetActiveMontageActionId();
            }
        }
        return;
    }

    // 플레이어가 먼저 공격 범위에 들어오면 슬롯을 향해 돌아가지 않고 제자리에서 공격한다.
    if (Distance <= Enemy.GetMeleeRange() && bHasLineOfSight && Enemy.CheckAbleTryNear(&Target))
    {
        const FVector ToTarget = (Target.GetActorLocation() - Enemy.GetActorLocation()).GetSafeNormal2D();
        if (FVector::DotProduct(Enemy.GetActorForwardVector().GetSafeNormal2D(), ToTarget) < MinAttackFacingDot)
        {
            StopApproachMove(AI);
            return; // 유효한 사거리 안에서는 타깃을 바라볼 때까지 잠시 회전한다.
        }
        if (Now >= NextAttackTime && Slots->TryAcquireMeleeAttack(Enemy))
        {
            NextAttackTime = Now + AttackRetryDelay;
            if (Enemy.TryNear(&Target))
            {
                ActionId = Enemy.GetActiveMontageActionId();
                if (ActionId)
                {
                    StopApproachMove(AI);
                    return;
                }
            }
            // 몽타주 시작 실패는 다른 근접 유닛의 공격 기회를 막지 않는다.
            Slots->ReleaseMeleeAttack(Enemy);
        }
    }

    FApproachSlotGoal Goal;
    if (Slots->UpdateApproachSlot(Enemy, Goal) == EApproachSlotResult::Success)
    {
        if (Slots->HasArrived(Enemy, Goal.Location))
        {
            StopApproachMove(AI);
        }
        else
        {
            MoveToSlot(AI, Goal.Location, Slots->GetArrivalRadius());
        }
        return;
    }

    // 대기 슬롯도 없으면 스폰 위치에서 멈추지 않고 근접 거리 바깥까지 접근한다.
    const float WaitRadius = FMath::Min(Enemy.GetMeleeRange() + WaitingDistanceBeyondMelee, Enemy.GetNearRange());
    if (Distance > WaitRadius)
    {
        ChaseTarget(AI, Target, WaitRadius, Now);
    }
    else
    {
        StopApproachMove(AI);
    }
}

bool UBT_Task_EnemyApproach::TryStartDistanceAction(AEnemyController& AI, AEnemy& Enemy,
    ACharacterBase& Target, float Distance, float Now)
{
    const bool bInMiddle = Distance <= Enemy.GetMiddleRange();
    const bool bInFar = !bInMiddle && Distance <= Enemy.GetFarRange();
    if (!bInFar)
    {
        bUsedFarAction = false;
    }

    if ((!bInMiddle && (!bInFar || bUsedFarAction)) || Now < NextTacticTime)
    {
        return false;
    }
    NextTacticTime = Now + TacticRetryDelay;

    // 유닛의 기존 행동이 시작될 때만 추격을 멈춘다. 재생 실패나 조건 불충족이면 계속 다가간다.
    const bool bStarted = bInMiddle
        ? Enemy.CheckAbleTryMiddle(&Target) && AI.LineOfSightTo(&Target) && Enemy.TryMiddle(&Target)
        : Enemy.CheckAbleTryFar(&Target) && Enemy.TryFar(&Target);
    if (!bStarted)
    {
        return false;
    }

    bUsedFarAction = bInFar;
    ActionId = Enemy.GetActiveMontageActionId();
    StopApproachMove(AI, true); // 점프나 회피가 이미 요청한 속도는 유지한다.
    return true;
}

bool UBT_Task_EnemyApproach::HasActiveMove(const AEnemyController& AI) const
{
    const UPathFollowingComponent* Path = AI.GetPathFollowingComponent();
    return Path && MoveRequestId.IsValid() && Path->GetCurrentRequestId() == MoveRequestId
        && Path->GetStatus() != EPathFollowingStatus::Idle;
}

void UBT_Task_EnemyApproach::MoveToSlot(AEnemyController& AI, const FVector& Goal, float AcceptanceRadius)
{
    if (!bChasingTarget && HasActiveMove(AI) && FVector::DistSquared(Goal, MoveGoal) <= FMath::Square(MoveUpdateDistance))
    {
        return;
    }

    FAIMoveRequest Move(Goal);
    Move.SetAcceptanceRadius(AcceptanceRadius);
    Move.SetReachTestIncludesAgentRadius(false);
    Move.SetReachTestIncludesGoalRadius(false);
    Move.SetProjectGoalLocation(false); // 슬롯 컴포넌트가 NavMesh 투영을 마친 좌표다.
    Move.SetAllowPartialPath(false);
    Move.SetCanStrafe(true);
    RequestMove(AI, Move);
    bChasingTarget = false;
    MoveGoal = Goal;
}

void UBT_Task_EnemyApproach::ChaseTarget(AEnemyController& AI, ACharacterBase& Target, float AcceptanceRadius, float Now)
{
    if (bChasingTarget && ChaseAcceptanceRadius == AcceptanceRadius
        && (HasActiveMove(AI) || Now < NextChaseRequestTime))
    {
        return;
    }

    FAIMoveRequest Move(&Target);
    Move.SetAcceptanceRadius(AcceptanceRadius);
    Move.SetReachTestIncludesAgentRadius(false);
    Move.SetReachTestIncludesGoalRadius(false);
    // 월드 파티션에서 먼 쪽 타일이 비어 있으면 현재 연결된 NavMesh까지만 이동한다.
    Move.SetAllowPartialPath(true);
    Move.SetRequireNavigableEndLocation(false);
    Move.SetCanStrafe(false);
    RequestMove(AI, Move);
    bChasingTarget = true;
    ChaseAcceptanceRadius = AcceptanceRadius;
    NextChaseRequestTime = Now + ChaseRetryDelay;
}

void UBT_Task_EnemyApproach::RequestMove(AEnemyController& AI, const FAIMoveRequest& Move)
{
    const FPathFollowingRequestResult Result = AI.MoveTo(Move);
    MoveRequestId = Result.Code == EPathFollowingRequestResult::RequestSuccessful
        ? Result.MoveId : FAIRequestID::InvalidRequest;
}

void UBT_Task_EnemyApproach::StopApproachMove(AEnemyController& AI, bool bKeepVelocity)
{
    UPathFollowingComponent* Path = AI.GetPathFollowingComponent();
    if (Path && MoveRequestId.IsValid() && Path->GetCurrentRequestId() == MoveRequestId)
    {
        // 태스크가 시작한 이동만 취소한다. 다른 행동의 이동은 유지한다.
        Path->AbortMove(*this, FPathFollowingResultFlags::OwnerFinished, MoveRequestId,
            bKeepVelocity ? EPathFollowingVelocityMode::Keep : EPathFollowingVelocityMode::Reset);
    }
    MoveRequestId = FAIRequestID::InvalidRequest;
    bChasingTarget = false;
}

void UBT_Task_EnemyApproach::ResetCombat(AEnemyController* AI)
{
    if (AI && !CombatTarget.IsExplicitlyNull())
    {
        StopApproachMove(*AI);
        if (AI->GetFocusActorForPriority(EAIFocusPriority::Gameplay) == CombatTarget.Get())
        {
            AI->ClearFocus(EAIFocusPriority::Gameplay);
        }
    }
    AEnemy* Enemy = Requester.Get();
    if (ACharacterBase* Target = CombatTarget.Get(); Target && Enemy)
    {
        UApproachSlotComponent* Slots = Target->GetApproachSlots();
        Slots->ReleaseApproachSlot(*Enemy);
        Slots->ReleaseMeleeAttack(*Enemy);
    }
    if (Enemy && ActionId)
    {
        Enemy->CancelMontageAction(ActionId);
    }
    ActionId = 0;
    NextAttackTime = 0.f;
    NextTacticTime = 0.f;
    bUsedFarAction = false;
    NextChaseRequestTime = 0.f;
    bChasingTarget = false;
    CombatTarget.Reset();
}

void UBT_Task_EnemyApproach::OnTaskFinished(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory,
    EBTNodeResult::Type TaskResult)
{
    ResetCombat(Cast<AEnemyController>(OwnerComp.GetAIOwner()));
    Requester.Reset();
    Super::OnTaskFinished(OwnerComp, NodeMemory, TaskResult);
}
