#include "BT_Task_EnemyAction.h"

#include "BehaviorTree/BehaviorTreeComponent.h"
#include "../../Enemy.h"
#include "../../../../Controller/EnemyController.h"

namespace
{
    struct FEnemyActionTaskMemory
    {
        TWeakObjectPtr<AEnemy> Pawn;
        uint32 ActionId = 0;
    };
}

UBT_Task_EnemyAction::UBT_Task_EnemyAction()
{
    bNotifyTick = true;
}

uint16 UBT_Task_EnemyAction::GetInstanceMemorySize() const
{
    return sizeof(FEnemyActionTaskMemory);
}

void UBT_Task_EnemyAction::InitializeMemory(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, EBTMemoryInit::Type InitType) const
{
    InitializeNodeMemory<FEnemyActionTaskMemory>(NodeMemory, InitType);
}

void UBT_Task_EnemyAction::CleanupMemory(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, EBTMemoryClear::Type CleanupType) const
{
    if (CleanupType == EBTMemoryClear::Destroy)
    {
        CancelOwnedAction(NodeMemory);
    }
    CleanupNodeMemory<FEnemyActionTaskMemory>(NodeMemory, CleanupType);
}

// 이 실행이 시작한 Pawn과 행동 ID만 추적해 중단 시 다른 공격을 취소하지 않도록 한다.
EBTNodeResult::Type UBT_Task_EnemyAction::ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory)
{
    if (!NodeMemory)
    {
        return EBTNodeResult::Failed;
    }

    auto& State = *reinterpret_cast<FEnemyActionTaskMemory*>(NodeMemory);
    State = FEnemyActionTaskMemory();

    auto* Controller = Cast<AEnemyController>(OwnerComp.GetAIOwner());
    auto* Pawn = Controller ? Cast<AEnemy>(Controller->GetPawn()) : nullptr;
    if (!IsValid(Pawn) || Pawn->GetActiveMontageActionId() != 0)
    {
        return EBTNodeResult::Failed;
    }

    AActor* Target = Controller->GetCurTargetActor();
    if (!IsValid(Target) || !TryAction(*Pawn, Target))
    {
        return EBTNodeResult::Failed;
    }

    const uint32 ActionId = Pawn->GetActiveMontageActionId();
    if (ActionId == 0)
    {
        return EBTNodeResult::Succeeded;
    }

    State.Pawn = Pawn;
    State.ActionId = ActionId;
    return EBTNodeResult::InProgress;
}

void UBT_Task_EnemyAction::TickTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, float DeltaSeconds)
{
    auto* State = reinterpret_cast<FEnemyActionTaskMemory*>(NodeMemory);
    AEnemy* Pawn = State ? State->Pawn.Get() : nullptr;
    AAIController* Controller = OwnerComp.GetAIOwner();
    if (!Pawn || !Controller || Controller->GetPawn() != Pawn)
    {
        CancelOwnedAction(NodeMemory);
        FinishLatentTask(OwnerComp, EBTNodeResult::Failed);
        return;
    }

    const EEnemyMontageActionResult Result = Pawn->GetMontageActionResult(State->ActionId);
    if (Result == EEnemyMontageActionResult::Running)
    {
        return;
    }

    *State = FEnemyActionTaskMemory();
    FinishLatentTask(OwnerComp, Result == EEnemyMontageActionResult::Succeeded
        ? EBTNodeResult::Succeeded : EBTNodeResult::Failed);
}

EBTNodeResult::Type UBT_Task_EnemyAction::AbortTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory)
{
    CancelOwnedAction(NodeMemory);
    return EBTNodeResult::Aborted;
}

void UBT_Task_EnemyAction::CancelOwnedAction(uint8* NodeMemory)
{
    auto* State = reinterpret_cast<FEnemyActionTaskMemory*>(NodeMemory);
    if (!State || State->ActionId == 0)
    {
        return;
    }

    // Possession can change before AbortTask runs. Cancel only this execution's action on the original pawn.
    AEnemy* Pawn = State->Pawn.Get();
    const uint32 ActionId = State->ActionId;
    *State = FEnemyActionTaskMemory();
    if (Pawn)
    {
        Pawn->CancelMontageAction(ActionId);
    }
}
