#pragma once

#include "CoreMinimal.h"
#include "BehaviorTree/BTTaskNode.h"
#include "BT_Task_SurroudingMove.generated.h"

// Configuration is shared by the tree; direction belongs to each AI's blackboard.
UCLASS()
// 공유 BT 노드의 멤버에 좌우 방향을 두면 같은 트리를 쓰는 적들이 함께 돌아선다.
class SGAPROJECTMAIN_API UBT_Task_SurroudingMove : public UBTTaskNode
{
    GENERATED_BODY()
public:
    UBT_Task_SurroudingMove();
    virtual void InitializeFromAsset(UBehaviorTree& Asset) override;
    virtual uint16 GetInstanceMemorySize() const override;
    virtual void InitializeMemory(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, EBTMemoryInit::Type InitType) const override;
    virtual void CleanupMemory(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, EBTMemoryClear::Type CleanupType) const override;
    virtual EBTNodeResult::Type ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory) override;
    virtual void TickTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, float DeltaSeconds) override;
    virtual EBTNodeResult::Type AbortTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory) override;
    virtual void OnTaskFinished(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, EBTNodeResult::Type TaskResult) override;

protected:
    UPROPERTY(EditAnywhere, Category = "Blackboard")
    FBlackboardKeySelector TargetActorKey;

    // True moves right relative to the direction towards the target. Never Instance Synced.
    UPROPERTY(EditAnywhere, Category = "Blackboard")
    FBlackboardKeySelector StrafeDirectionKey;

    // Keep the existing serialized property name for Behavior Tree asset compatibility.
    UPROPERTY(EditAnywhere, Category = "Node", meta = (ClampMin = "0", ClampMax = "180"))
    float _angleTolerence = 45.f;

private:
    void RestoreMovement(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory) const;
};
