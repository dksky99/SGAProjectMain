// Fill out your copyright notice in the Description page of Project Settings.


#include "Enemy_Standard.h"
#include "Components/ShapeComponent.h"
#include "Components/CapsuleComponent.h"
#include "../../CharacterStateComponent.h"
#include "../../StatComponent.h"
#include "../../CharacterAnimInstance.h"
#include "../../../Data/UnitAttackDataAsset.h"
#include "NavigationSystem.h"
#include "TimerManager.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "../../../Helper/AIActingHelperLibrary.h"
#include "../../../MainGameMode.h"
#include "../../../Game/EnemyReinforceManager.h"
#include "../../../Controller/EnemyController.h"
#include "../BehaviorControlComponent.h"

AEnemy_Standard::AEnemy_Standard(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer)
{
	

}


bool AEnemy_Standard::CheckAbleTryNear(AActor* target)
{
	if (target == nullptr)
		return false;
	return true;
}

bool AEnemy_Standard::CheckAbleTryMiddle(AActor* target)
{
	if (target == nullptr)
		return false;

	AMainGameMode* GM = Cast<AMainGameMode>(UGameplayStatics::GetGameMode(this));
	if (!GM)return false;
	if (!GM->GetEnemyReinforceManager()) return false;
	if (GM->GetEnemyReinforceManager()->IsCallable() == false)
		return false;
	return true;
}

bool AEnemy_Standard::CheckAbleTryFar(AActor* target)
{
	return CanStartBurrow(target);
}

bool AEnemy_Standard::CanStartBurrow(AActor* Target) const
{
	// The timer owns readiness, including pending or paused cooldowns.
	return IsValid(Target) && !bInEnemyPool && _burrowState.ActionId == 0
		&& !GetWorldTimerManager().TimerExists(_burrowCooldownTimer);
}

bool AEnemy_Standard::TryNear(AActor* target)
{
	if (CheckAbleTryNear(target) == false)
		return false;
	if (AttackMelee())
		return true;


	return false;
}

bool AEnemy_Standard::TryMiddle(AActor* target)
{
	if (CheckAbleTryMiddle(target) == false)
		return false;
	if (TryCalling(target))
		return true;
	
	return false;
}

bool AEnemy_Standard::TryFar(AActor* target)
{
	if (CheckAbleTryFar(target) == false)
		return false;
	return TryBurrow(target);
}

bool AEnemy_Standard::TryCalling(AActor* target)
{
	if (!IsValid(target))
		return false;

	return StartMontageAction(_callReinforce_Animation,
		FReservedFunctionDelegate::CreateUObject(this, &AEnemy_Standard::CallingReinforce));
}

void AEnemy_Standard::CallingReinforce()
{

	UWorld* World = GEngine->GetWorldFromContextObjectChecked(this);
	if (!World) return;

	AMainGameMode* GM = Cast<AMainGameMode>(UGameplayStatics::GetGameMode(this));
	if (!GM)return;
	if (!GM->GetEnemyReinforceManager()) return;

	

	APlayerController* PC = UGameplayStatics::GetPlayerController(World, 0);
	if (!PC) return;

	ACharacterBase* MyChar = Cast<ACharacterBase>(PC->GetPawn());
	if (!MyChar)return;

	

	if (!GetCachedController())return;
	AActor* target=GetBehaviorControl()->GetTargetActor();
	
	FVector loc = target != nullptr ? target->GetActorLocation() : GetActorLocation();




	GM->GetEnemyReinforceManager()->TryReinforceCall( MyChar->GetActorLocation(), loc,target);
}


// 굴파기는 입장과 지하 대기 및 출현을 하나의 행동으로 추적하며 취소 시 저장해 둔 이동과 표시 상태를 복구한다.
bool AEnemy_Standard::TryBurrow(AActor* target)
{
	// Direct callers must pass the same gate before doing a navigation query.
	if (!CanStartBurrow(target))
		return false;

	UNavigationSystemV1* Navigation = UNavigationSystemV1::GetNavigationSystem(GetWorld());
	FNavLocation BurrowOutLocation;
	if (!IsValid(Navigation) || !Navigation->GetRandomPointInNavigableRadius(target->GetActorLocation(), 300.f, BurrowOutLocation))
		return false;

	if (!StartMontageAction(_burrowIn_Animation,
		FReservedFunctionDelegate::CreateUObject(this, &AEnemy_Standard::BurrowIn)))
		return false;

	_burrowOutLoc = BurrowOutLocation;
	UE_LOG(LogTemp, Display, TEXT("Try Burrow"));
	return true;
}

void AEnemy_Standard::BurrowIn()
{
	UCharacterMovementComponent* Move = GetCharacterMovement();
	if (!Move || !WaitForMontageContinuation())
		return;

	// The same action owns the underground wait and the exit montage.
	const uint32 ActionId = GetActiveMontageActionId();
	_burrowState.ActionId = ActionId;
	_burrowState.GravityScale = Move->GravityScale;
	_burrowState.MovementMode = Move->MovementMode;
	_burrowState.CustomMovementMode = Move->CustomMovementMode;
	_burrowState.bHidden = IsHidden();
	_burrowState.bCollisionEnabled = GetActorEnableCollision();
	_burrowState.bTickEnabled = IsActorTickEnabled();

	UE_LOG(LogTemp, Display, TEXT("Burrow In"));
	Move->StopMovementImmediately();
	Move->GravityScale = 0.f;
	Move->DisableMovement();
	if (ActionId != _burrowState.ActionId)
		return;

	SetActorTickEnabled(false);
	SetActorHiddenInGame(true);
	SetActorEnableCollision(false);
	if (ActionId != _burrowState.ActionId)
		return;

	if (!FMath::IsFinite(_burrowOutDelay) || _burrowOutDelay <= 0.f)
	{
		FinishBurrowWait(ActionId);
		return;
	}
	const FTimerDelegate Exit = FTimerDelegate::CreateUObject(this, &AEnemy_Standard::FinishBurrowWait, ActionId);
	GetWorldTimerManager().SetTimer(_burrowExitTimer, Exit, _burrowOutDelay, false);
}

void AEnemy_Standard::BurrowOut()
{
	FinishBurrowWait(_burrowState.ActionId);
}

void AEnemy_Standard::FinishBurrowWait(uint32 ActionId)
{
	// A delayed exit from a previous action must never move a reused pawn.
	if (ActionId == 0 || ActionId != _burrowState.ActionId || ActionId != GetActiveMontageActionId())
		return;

	GetWorldTimerManager().ClearTimer(_burrowExitTimer);
	if (!ResumeMontageAction(_burrowOut_Animation))
		return; // The common cancel path restores the underground state.

	// Commit the cooldown only after the exit montage starts. A zero duration leaves the ability ready.
	if (FMath::IsFinite(_burrowCoolDown) && _burrowCoolDown > 0.f)
		GetWorldTimerManager().SetTimer(_burrowCooldownTimer, _burrowCoolDown, false);

	UE_LOG(LogTemp, Display, TEXT("Burrow Out"));
	const FVector ExitLocation = _burrowOutLoc;
	SetActorLocation(ExitLocation);
	RestoreBurrowState();
}

void AEnemy_Standard::OnMontageActionCancelled()
{
	Super::OnMontageActionCancelled();
	if (_burrowState.ActionId == 0)
		return;

	GetWorldTimerManager().ClearTimer(_burrowExitTimer);
	RestoreBurrowState();
}

void AEnemy_Standard::ResetPooledUnitState()
{
	// Even a completed burrow can still have an active cooldown when the pawn returns to the pool.
	FTimerManager& Timers = GetWorldTimerManager();
	Timers.ClearTimer(_burrowExitTimer);
	Timers.ClearTimer(_burrowCooldownTimer);
	RestoreBurrowState();
	_burrowOutLoc = FVector::ZeroVector;
	Super::ResetPooledUnitState();
}

void AEnemy_Standard::RestoreBurrowState()
{
	if (_burrowState.ActionId == 0)
		return;

	const FBurrowState SavedState = _burrowState;
	_burrowState = {};
	_burrowOutLoc = FVector::ZeroVector;
	if (UCharacterMovementComponent* Move = GetCharacterMovement())
	{
		Move->GravityScale = SavedState.GravityScale;
		Move->SetMovementMode(SavedState.MovementMode, SavedState.CustomMovementMode);
	}
	SetActorHiddenInGame(SavedState.bHidden);
	SetActorTickEnabled(SavedState.bTickEnabled);
	SetActorEnableCollision(SavedState.bCollisionEnabled);
}

void AEnemy_Standard::PartInit()
{
	ACharacterBase::PartInit();
	if (_statComponent == nullptr)
		return;
	auto partDatas = _statComponent->GetPartDatas();

	if (partDatas->IsEmpty())
		return;
	auto part = partDatas->Find(EBodyPart::Head);
	if (part)
	{
		//기본적인 사망효과.
		if (part->PartStats.IsEmpty() == false)
			part->PartStats[0]._onPartDestroyed.AddDynamic(this, &AEnemy_Standard::Critical);
	}
	part = partDatas->Find(EBodyPart::LeftArm);
	if (part)
	{
		//기본적인 사망효과.
		if (part->PartStats.IsEmpty() == false)
			part->PartStats[0]._onPartDestroyed.AddDynamic(this, &AEnemy_Standard::Critical);
	}
	part = partDatas->Find(EBodyPart::LeftLeg);
	if (part)
	{
		//기본적인 사망효과.
		if (part->PartStats.IsEmpty() == false)
			part->PartStats[0]._onPartDestroyed.AddDynamic(this, &AEnemy_Standard::Critical);
	}
	part = partDatas->Find(EBodyPart::RightArm);
	if (part)
	{
		//기본적인 사망효과.
		if (part->PartStats.IsEmpty() == false)
			part->PartStats[0]._onPartDestroyed.AddDynamic(this, &AEnemy_Standard::Critical);
	}
	part = partDatas->Find(EBodyPart::RightLeg);
	if (part)
	{
		//기본적인 사망효과.
		if (part->PartStats.IsEmpty() == false)
			part->PartStats[0]._onPartDestroyed.AddDynamic(this, &AEnemy_Standard::Critical);
	}
}


