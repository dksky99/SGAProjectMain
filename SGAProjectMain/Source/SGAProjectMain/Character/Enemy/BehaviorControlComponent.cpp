// Fill out your copyright notice in the Description page of Project Settings.


#include "BehaviorControlComponent.h"
#include "Enemy.h"
#include "BehaviorTree/BlackboardComponent.h"
#include "../../Controller/EnemyController.h"
#include "Enemy.h"
// Sets default values for this component's properties
UBehaviorControlComponent::UBehaviorControlComponent()
{
	// Set this component to be initialized when the game starts, and to be ticked every frame.  You can turn these features
	// off to improve performance if you don't need them.
	PrimaryComponentTick.bCanEverTick = false;

	// ...
}


// Called when the game starts
void UBehaviorControlComponent::BeginPlay()
{
	Super::BeginPlay();

	// ...

	Init();
	
}

void UBehaviorControlComponent::Init()
{
	_ownerPawn = Cast<AEnemy>(GetOwner());
	_ownerController = Cast<AEnemyController>(_ownerPawn->GetController());


}


bool UBehaviorControlComponent::CheckUnitType(EUnitState InType)
{
	return  GetCurUnitType() == InType;
}

// 상위 경계 상태를 Pawn에 적용하는 경로에서 감지 갱신도 일어나므로 블랙보드와 상태 진입이 함께 움직인다.
void UBehaviorControlComponent::ChangeUnitType(EUnitState InType)
{
    if (_ownerPawn && _ownerController && _ownerController->GetBlackboardComponent())
    {
        // The pawn owns state entry. Publish its actual state even when a reused Blackboard is stale.
        _ownerPawn->SetUnitState(InType);
        _ownerController->GetBlackboardComponent()->SetValueAsEnum(_unitStateKey, static_cast<uint8>(_ownerPawn->GetUnitState()));
    }
}

bool UBehaviorControlComponent::CheckBattleType(EBattleState InType)
{
	return GetCurBattleType() == InType;
}

void UBehaviorControlComponent::ChangeBattleType(EBattleState InType)
{
	EBattleState type = GetCurBattleType(); // 행동전환시 추가 이벤트가 있는 경우 대비
	_ownerController->GetBlackboardComponent()->SetValueAsEnum(_battleStateKey, (uint8)InType); // 블랙보드에 키와 값 넣기
}

EUnitState UBehaviorControlComponent::GetCurUnitType()
{
    return _ownerPawn ? _ownerPawn->GetUnitState() : EUnitState::Stay;
}

EBattleState UBehaviorControlComponent::GetCurBattleType()
{
	return (EBattleState)_ownerController->GetBlackboardComponent()->GetValueAsEnum(_battleStateKey);
}


void UBehaviorControlComponent::ChangeDistanceValue(float InValue)
{
	_ownerController->GetBlackboardComponent()->SetValueAsFloat(distanceKey, InValue);
}

float UBehaviorControlComponent::GetDistance()
{
	return _ownerController->GetBlackboardComponent()->GetValueAsFloat(distanceKey);

}

void UBehaviorControlComponent::ChangeAlertThreshold(float InValue)
{
	_ownerController->GetBlackboardComponent()->SetValueAsFloat(alertThresholdKey, InValue);
}

float UBehaviorControlComponent::GetAlertThreshold()
{
	return _ownerController->GetAlertStack();
}

bool UBehaviorControlComponent::GetIsAbleToAct()
{
	return _ownerController->GetBlackboardComponent()->GetValueAsBool(IsAbleToActKey);
}

void UBehaviorControlComponent::SetIsAbleToAct(bool condition)
{
	_ownerController->GetBlackboardComponent()->SetValueAsBool(IsAbleToActKey,condition);
}

bool UBehaviorControlComponent::GetIsTargetLookAtMe()
{
	return _ownerController->GetBlackboardComponent()->GetValueAsBool(IsTargetLookAtMeKey);
}

void UBehaviorControlComponent::SetIsTargetLookAtMe(bool condition)
{

	_ownerController->GetBlackboardComponent()->SetValueAsBool(IsTargetLookAtMeKey, condition);
}

bool UBehaviorControlComponent::GetIsTargetAimingMe()
{
	return _ownerController->GetBlackboardComponent()->GetValueAsBool(IsTargetAimingMeKey);

}

void UBehaviorControlComponent::SetIsTargetAimingMe(bool condition)
{
	_ownerController->GetBlackboardComponent()->SetValueAsBool(IsTargetAimingMeKey, condition);
}

bool UBehaviorControlComponent::GetIsUnable()
{
	return _ownerController->GetBlackboardComponent()->GetValueAsBool(IsUnableKey);
}

void UBehaviorControlComponent::SetIsUnable(bool condition)
{
	_ownerController->GetBlackboardComponent()->SetValueAsBool(IsUnableKey, condition);
}


AActor* UBehaviorControlComponent::GetTargetActor()
{
    return IsValid(_ownerController) && _ownerController->GetPawn() == _ownerPawn
        ? _ownerController->GetCurTargetActor() : nullptr;
}

void UBehaviorControlComponent::SetTargetActor(AActor* target)
{

		_ownerController->GetBlackboardComponent()->SetValueAsObject(targetKey, target);
}

FVector UBehaviorControlComponent::GetTargetLoc()
{
    return IsValid(_ownerController) && _ownerController->GetPawn() == _ownerPawn
        ? _ownerController->GetTargetLoc() : FAISystem::InvalidLocation;
}

void UBehaviorControlComponent::SetTargetLoc(FVector Location)
{
    UBlackboardComponent* Blackboard = _ownerController->GetBlackboardComponent();
    if (FAISystem::IsValidLocation(Location))
    {
        Blackboard->SetValueAsVector(targetLocKey, Location);
    }
    else
    {
        Blackboard->ClearValue(targetLocKey);
    }
}
