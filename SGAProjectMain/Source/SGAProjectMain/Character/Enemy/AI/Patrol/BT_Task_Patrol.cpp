#include "BT_Task_Patrol.h"
#include "../../Enemy.h"
#include "../../PatrolComponent.h"
#include "../../BehaviorControlComponent.h"
#include "../../../../Controller/EnemyController.h"
#include "BehaviorTree/BlackboardComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "NavigationInvokerComponent.h"
#include "NavigationSystem.h"
#include "NavigationData.h"
#include "NavFilters/NavigationQueryFilter.h"

UBT_Task_Patrol::UBT_Task_Patrol()
{
    NodeName = TEXT("Patrol");
    bNotifyTick = true;
    bCreateNodeInstance = true; // A retry must never share mutable state with another AI.
}
void UBT_Task_Patrol::ClearTarget(UBehaviorTreeComponent& OwnerComp) const
{
    auto* Controller = Cast<AEnemyController>(OwnerComp.GetAIOwner());
    auto* Behavior = Controller ? Controller->GetBehaviorControl() : nullptr;
    if (Behavior && OwnerComp.GetBlackboardComponent())
        OwnerComp.GetBlackboardComponent()->ClearValue(Behavior->targetLocKey);
}
EBTNodeResult::Type UBT_Task_Patrol::ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory)
{
    WaitElapsed = RetryElapsed = 0.f;
    WaitReason.Empty();
    LastNavData.Empty();
    auto* Controller = Cast<AEnemyController>(OwnerComp.GetAIOwner());
    auto* Enemy = Controller ? Cast<AEnemy>(Controller->GetPawn()) : nullptr;
    if (!Enemy || !Enemy->GetPatrol()) return EBTNodeResult::Failed;
    Enemy->GetPatrol()->UpdateReachedNavigationGoal(Enemy->GetNavAgentLocation());
    ClearTarget(OwnerComp);
    return TryResolveGoal(OwnerComp);
}
// 동적 내비 타일이 준비되기 전에는 원본 스플라인 좌표를 MoveTo에 넘기지 않고 같은 구간을 다시 조회한다.
EBTNodeResult::Type UBT_Task_Patrol::TryResolveGoal(UBehaviorTreeComponent& OwnerComp)
{
    auto* Controller = Cast<AEnemyController>(OwnerComp.GetAIOwner());
    auto* Enemy = Controller ? Cast<AEnemy>(Controller->GetPawn()) : nullptr;
    auto* Patrol = Enemy ? Enemy->GetPatrol() : nullptr;
    auto* Behavior = Controller ? Controller->GetBehaviorControl() : nullptr;
    if (!Patrol || !Behavior || !OwnerComp.GetBlackboardComponent()) return EBTNodeResult::Failed;
    const FVector Start = Enemy->GetNavAgentLocation();
    float Horizon = FMath::Max(50.f,LocalGoalDistance);
    if (const auto* Invoker = Enemy->FindComponentByClass<UNavigationInvokerComponent>())
        Horizon = FMath::Min(Horizon,FMath::Max(50.f,Invoker->GetGenerationRadius()*.5f));
    bool FinalWaypoint = false;
    FVector PreferredGoal;
    if (!Patrol->GetNavigationGoal(Start, Horizon, LastCandidate, FinalWaypoint, &PreferredGoal))
        return EBTNodeResult::Failed;
    auto* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(OwnerComp.GetWorld());
    if (!Nav) { WaitReason = TEXT("NavigationSystemUnavailable"); return EBTNodeResult::InProgress; }
    const ANavigationData* Data = Nav->GetNavDataForProps(Enemy->GetNavAgentPropertiesRef(),Start);
    LastNavData = GetPathNameSafe(Data);
    if (!Data) { WaitReason = TEXT("AgentNavDataUnavailable"); return EBTNodeResult::InProgress; }
    const FSharedConstNavQueryFilter Filter = UNavigationQueryFilter::GetQueryFilter(*Data,Controller,Controller->GetDefaultNavigationFilterClass());
    FNavLocation Projected;
    const auto ResolveGoal = [&](const FVector& Goal, const FVector& Extent)
    {
        if (!Nav->ProjectPointToNavigation(Goal, Projected, Extent, Data, Filter))
        {
            WaitReason = TEXT("LocalGoalNotProjected_TileOrGeometryUnavailable");
            return false;
        }

        FPathFindingQuery Query(Controller, *Data, Start, Projected.Location, Filter);
        Query.SetAllowPartialPaths(false);
        const FPathFindingResult Path = Nav->FindPathSync(Enemy->GetNavAgentPropertiesRef(), Query);
        if (!Path.IsSuccessful() || !Path.Path.IsValid() || Path.Path->IsPartial())
        {
            WaitReason = TEXT("CompleteLocalPathUnavailable");
            return false;
        }
        return true;
    };

    // 좁은 길이나 미생성 타일에서는 옆 목표를 중앙으로 크게 끌어오지 않고 기존 중앙 경로를 사용한다.
    const FVector LaneExtent(FMath::Min(ProjectionExtent.X, 95.0), FMath::Min(ProjectionExtent.Y, 95.0),
        FMath::Min(ProjectionExtent.Z, 300.0));
    const bool bHasLanePath = !PreferredGoal.Equals(LastCandidate) && ResolveGoal(PreferredGoal, LaneExtent);
    if (!bHasLanePath && !ResolveGoal(LastCandidate, ProjectionExtent))
    {
        return EBTNodeResult::InProgress;
    }
    Patrol->RememberNavigationGoal(Projected.Location,FinalWaypoint);
    Behavior->SetTargetLoc(Projected.Location);
    if (auto* Move = Enemy->GetCharacterMovement())
    {
        Move->bUseControllerDesiredRotation = false;
        Move->bOrientRotationToMovement = true;
    }
    // No raw fallback. Downstream MoveTo receives only a projected, reachable goal.
    return EBTNodeResult::Succeeded;
}
void UBT_Task_Patrol::TickTask(UBehaviorTreeComponent& OwnerComp,uint8* NodeMemory,float DeltaSeconds)
{
    WaitElapsed += FMath::Max(0.f,DeltaSeconds);
    RetryElapsed += FMath::Max(0.f,DeltaSeconds);
    if (RetryElapsed < FMath::Max(.1f,RetryInterval)) return;
    RetryElapsed = 0.f;
    const auto Result = TryResolveGoal(OwnerComp);
    if (Result != EBTNodeResult::InProgress) { FinishLatentTask(OwnerComp,Result); return; }
    if (WaitElapsed >= FMath::Max(.5f,NavigationWaitTimeout))
    {
        UE_LOG(LogTemp,Warning,TEXT("Patrol navigation wait timed out: AI=%s reason=%s candidate=%s wait=%.1fs nav=%s buildOrLocked=%d. Waypoint retained; no raw goal published."),
            *GetNameSafe(OwnerComp.GetAIOwner()),*WaitReason,*LastCandidate.ToCompactString(),WaitElapsed,*LastNavData,UNavigationSystemV1::IsNavigationBeingBuiltOrLocked(OwnerComp.GetWorld()));
        ClearTarget(OwnerComp);
        FinishLatentTask(OwnerComp,EBTNodeResult::Failed);
    }
}
EBTNodeResult::Type UBT_Task_Patrol::AbortTask(UBehaviorTreeComponent& OwnerComp,uint8* NodeMemory)
{
    ClearTarget(OwnerComp);
    WaitElapsed = RetryElapsed = 0.f;
    return EBTNodeResult::Aborted;
}
