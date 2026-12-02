// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "../Enemy.h"
#include "Enemy_Standard.generated.h"

/**
 * 기본형은 중거리에 상대에 다가가기위해 너무 멀리돌아가야하거나 갈수없는위치에있다면 땅파기로 적의 위치에 나타나는 기능을 가짐.
 * 공격방식은 두가지로 하나는 적에게하는 공격, 방해되는 장애물을 박살내는 공격(겸사겸사 피격시 피해)
 * 콜링은 
 */
UCLASS()
class SGAPROJECTMAIN_API AEnemy_Standard : public AEnemy
{
	GENERATED_BODY()

public:

	AEnemy_Standard(const FObjectInitializer& ObjectInitializer);


	

	virtual bool CheckAbleTryNear(AActor* target) override;
	virtual bool CheckAbleTryMiddle(AActor* target) override;
	virtual bool CheckAbleTryFar(AActor* target) override;

	virtual bool TryNear(AActor* target)   override;
	virtual bool TryMiddle(AActor* target) override;
	virtual bool TryFar(AActor* target)    override;
	bool TryCalling(AActor* target);
	void CallingReinforce();
	bool TryBurrow(AActor* target);
	void BurrowIn();
	void BurrowOut();


protected:

	virtual void PartInit() override;
	virtual void OnMontageActionCancelled() override;
	virtual void ResetPooledUnitState() override;


protected:


	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Game/Ability/Burrow", meta = (AllowPrivateAccess = "true"))
	class UAnimMontage* _burrowOut_Animation;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Game/Ability/Burrow", meta = (AllowPrivateAccess = "true"))
	class UAnimMontage* _burrowIn_Animation;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Game/Ability/Calling", meta = (AllowPrivateAccess = "true"))
	class UAnimMontage* _callReinforce_Animation;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Game/Ability/Burrow", meta = (AllowPrivateAccess = "true", ClampMin = "0.0"))
	float _burrowOutDelay = 2.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Game/Ability/Burrow", meta = (AllowPrivateAccess = "true", ClampMin = "0.0"))
	float _burrowCoolDown = 10.0f;

private:
	// 행동 진입과 선택 조건에 같은 쿨다운 및 풀 상태를 적용해 재사용할 때도 중복 굴파기를 막는다.
	bool CanStartBurrow(AActor* Target) const;
	void FinishBurrowWait(uint32 ActionId);
	void RestoreBurrowState();

	FVector _burrowOutLoc = FVector::ZeroVector;
	FTimerHandle _burrowExitTimer;
	FTimerHandle _burrowCooldownTimer;

	struct FBurrowState
	{
		uint32 ActionId = 0;
		float GravityScale = 1.f;
		EMovementMode MovementMode = MOVE_Walking;
		uint8 CustomMovementMode = 0;
		bool bHidden = false;
		bool bCollisionEnabled = true;
		bool bTickEnabled = true;
	};

	FBurrowState _burrowState;


};
