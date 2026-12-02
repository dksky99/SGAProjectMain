// Fill out your copyright notice in the Description page of Project Settings.

#include "BT_Service_Enemy.h"

#include "BehaviorTree/BehaviorTreeComponent.h"
#include "BehaviorTree/BlackboardComponent.h"
#include "../BehaviorControlComponent.h"
#include "../Enemy.h"
#include "../PatrolComponent.h"
#include "../../CharacterStateComponent.h"
#include "../../../Controller/EnemyController.h"

// 전투 대상과 조사 좌표를 구분해 게시하고 대상이 사라지거나 바뀌면 이전 이동과 전투 판단을 정리한다.
void UBT_Service_Enemy::TickNode(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, float DeltaSeconds)
{
    Super::TickNode(OwnerComp, NodeMemory, DeltaSeconds);

    auto* Controller = Cast<AEnemyController>(OwnerComp.GetAIOwner());
    auto* Enemy = Controller ? Cast<AEnemy>(Controller->GetPawn()) : nullptr;
    auto* Behavior = Controller ? Controller->GetBehaviorControl() : nullptr;
    auto* Blackboard = Controller ? Controller->GetBlackboardComponent() : nullptr;
    if (!Enemy || !Behavior || !Blackboard)
    {
        return;
    }

    const EUnitState PreviousState = Enemy->GetUnitState();
    AActor* Target = Controller->GetCurTargetActor();
    const float AlertStack = Controller->GetAlertStack();
    const bool bCombatTargetChanged = PreviousState == EUnitState::InBattle
        && (!Target || Blackboard->GetValueAsObject(Behavior->targetKey) != Target);

    Behavior->SetIsUnable(Enemy->GetStateComponent()->IsUnable());
    Behavior->ChangeAlertThreshold(AlertStack);
    Behavior->SetTargetActor(Target);

    EUnitState NextState = EUnitState::Stay;
    if (Target)
    {
        NextState = EUnitState::InBattle;
    }
    else if (AlertStack >= AEnemyController::StrongAlertThreshold)
    {
        NextState = EUnitState::Strong_Alert;
    }
    else if (AlertStack >= 1.f)
    {
        NextState = EUnitState::Weak_Alert;
    }
    else if (Enemy->GetPatrol()->HasPath())
    {
        NextState = EUnitState::Patrol;
    }

    const bool bInvestigating = NextState == EUnitState::Strong_Alert || NextState == EUnitState::Weak_Alert;
    const FVector InvestigationLocation = bInvestigating ? Controller->GetTargetLoc() : FAISystem::InvalidLocation;
    const bool bPreviousStrongAlert = PreviousState == EUnitState::Strong_Alert;
    const bool bInvestigationGoalChanged = bPreviousStrongAlert && NextState == EUnitState::Strong_Alert
        && !Blackboard->GetValueAsVector(Behavior->targetLocKey).Equals(InvestigationLocation, 100.f);
    if (bInvestigating)
    {
        Behavior->SetTargetLoc(InvestigationLocation);
    }
    else if (PreviousState == EUnitState::Strong_Alert || PreviousState == EUnitState::Weak_Alert)
    {
        // Patrol writes the same vector key. Clear it only when leaving an investigation.
        Behavior->SetTargetLoc(FAISystem::InvalidLocation);
    }

    if (bCombatTargetChanged)
    {
        Behavior->ChangeBattleType(EBattleState::None);
        Behavior->ChangeDistanceValue(0.f);
        Behavior->SetIsAbleToAct(false);
        Behavior->SetIsTargetLookAtMe(false);
        Behavior->SetIsTargetAimingMe(false);
        Controller->ClearFocus(EAIFocusPriority::Gameplay);
    }

    if (bCombatTargetChanged || bInvestigationGoalChanged || (bPreviousStrongAlert && NextState != PreviousState))
    {
        // The saved MoveTo nodes do not observe Blackboard changes and may still track the old goal.
        Controller->StopMovement();
    }
    Behavior->ChangeUnitType(NextState);
}
