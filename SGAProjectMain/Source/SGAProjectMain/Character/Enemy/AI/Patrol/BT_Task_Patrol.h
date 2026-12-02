#pragma once
#include "CoreMinimal.h"
#include "BehaviorTree/BTTaskNode.h"
#include "BT_Task_Patrol.generated.h"

// Selects a validated local goal; the following BT MoveTo owns movement.
UCLASS()
// 순찰 후보와 재시도 시간은 적마다 달라 태스크 인스턴스에 보관한다.
class SGAPROJECTMAIN_API UBT_Task_Patrol : public UBTTaskNode
{
    GENERATED_BODY()
    friend class FPatrolNavigationRetryTest;
public:
    UBT_Task_Patrol();
protected:
    virtual EBTNodeResult::Type ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory) override;
    virtual void TickTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, float DeltaSeconds) override;
    virtual EBTNodeResult::Type AbortTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory) override;
    UPROPERTY(EditAnywhere, Category="Patrol|Navigation", meta=(ClampMin="50"))
    float LocalGoalDistance = 2000.f;
    UPROPERTY(EditAnywhere, Category="Patrol|Navigation")
    FVector ProjectionExtent = FVector(500.f,500.f,2000.f);
    UPROPERTY(EditAnywhere, Category="Patrol|Navigation", meta=(ClampMin="0.1"))
    float RetryInterval = .5f;
    UPROPERTY(EditAnywhere, Category="Patrol|Navigation", meta=(ClampMin="0.5"))
    float NavigationWaitTimeout = 10.f;
private:
    EBTNodeResult::Type TryResolveGoal(UBehaviorTreeComponent& OwnerComp);
    void ClearTarget(UBehaviorTreeComponent& OwnerComp) const;
    float WaitElapsed = 0.f;
    float RetryElapsed = 0.f;
    FString WaitReason;
    FVector LastCandidate = FVector::ZeroVector;
    FString LastNavData;
};
