#pragma once

#include "BehaviorTree/BTTaskNode.h"
#include "BT_Task_EnemyAction.generated.h"

class AEnemy;

UCLASS(Abstract)
// 같은 BT를 쓰는 적마다 실행 데이터가 분리되도록 NodeMemory를 사용한다.
class SGAPROJECTMAIN_API UBT_Task_EnemyAction : public UBTTaskNode
{
    GENERATED_BODY()

public:
    UBT_Task_EnemyAction();

protected:
    virtual uint16 GetInstanceMemorySize() const override;
    virtual void InitializeMemory(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, EBTMemoryInit::Type InitType) const override;
    virtual void CleanupMemory(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, EBTMemoryClear::Type CleanupType) const override;

    virtual EBTNodeResult::Type ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory) override;
    virtual void TickTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, float DeltaSeconds) override;
    virtual EBTNodeResult::Type AbortTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory) override;

    virtual bool TryAction(AEnemy& Enemy, AActor* Target) const PURE_VIRTUAL(UBT_Task_EnemyAction::TryAction, return false;);

private:
    static void CancelOwnedAction(uint8* NodeMemory);
};
