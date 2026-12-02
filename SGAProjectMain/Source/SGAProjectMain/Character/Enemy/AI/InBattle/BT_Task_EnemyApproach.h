#pragma once

#include "BehaviorTree/BTTaskNode.h"
#include "../../../AI/ApproachSlotComponent.h"
#include "BT_Task_EnemyApproach.generated.h"

class ACharacterBase;
class AEnemy;
class AEnemyController;

UCLASS()
class SGAPROJECTMAIN_API UBT_Task_EnemyApproach : public UBTTaskNode
{
    GENERATED_BODY()

public:
    UBT_Task_EnemyApproach();

protected:
    virtual EBTNodeResult::Type ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory) override;
    virtual void TickTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, float DeltaSeconds) override;
    virtual void OnTaskFinished(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory,
        EBTNodeResult::Type TaskResult) override;

private:
    void UpdateCombat(AEnemyController& AI, AEnemy& Enemy, ACharacterBase& Target, float Now);
    bool TryStartDistanceAction(AEnemyController& AI, AEnemy& Enemy, ACharacterBase& Target, float Distance, float Now);
    void MoveToSlot(AEnemyController& AI, const FVector& Goal, float AcceptanceRadius);
    void ChaseTarget(AEnemyController& AI, ACharacterBase& Target, float AcceptanceRadius, float Now);
    void RequestMove(AEnemyController& AI, const FAIMoveRequest& Move);
    bool HasActiveMove(const AEnemyController& AI) const;
    void StopApproachMove(AEnemyController& AI, bool bKeepVelocity = false);
    void ResetCombat(AEnemyController* AI);

    // 이 노드는 AI별로 인스턴스화된다. 다른 유닛의 예약과 이동 요청을 덮어쓰지 않는다.
    TWeakObjectPtr<AEnemy> Requester;
    TWeakObjectPtr<ACharacterBase> CombatTarget;
    FAIRequestID MoveRequestId;
    FVector MoveGoal = FVector::ZeroVector;
    float ChaseAcceptanceRadius = 0.f;
    float NextChaseRequestTime = 0.f;
    bool bChasingTarget = false;
    uint32 ActionId = 0;
    float NextAttackTime = 0.f;
    float NextTacticTime = 0.f;
    bool bUsedFarAction = false;
};
