// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimTypes.h"
#include "../CharacterBase.h"
#include "Enemy.generated.h"


UENUM(BlueprintType)
enum class EUnitState : uint8
{
	Stay UMETA(DisplayName = "Stay"),					//가만히 있는다. 진짜 가만히
	Patrol UMETA(DisplayName = "Patrol"),				//비 전투상황에 특정 지점을 향해 이동하거나 주둔지에서 주변을 정찰.
	Weak_Alert UMETA(DisplayName = "Weak_Alert"),		//약간의 소리가 감지되어 얕은 경계상태. 달리는 소리, 총성,폭발음 등 그게 들린그 위치로 이동해봄.
	Strong_Alert UMETA(DisplayName = "Strong_Alert"),	//포인트가 찍혀서 그위치로 가면서 적을 탐색한다.아직 적을 확인하진 않았다. 
	InBattle UMETA(DisplayName = "InBattle"),			//전투 상황. 적을 발견한 상태고 적이 죽을때까지 추적하고 공격한다.
	MAX
};


UENUM(BlueprintType)
enum class EBattleState : uint8
{
	None UMETA(DisplayName = "None"),				//타겟이 없다.
	OutOfRange UMETA(DisplayName = "OutOfRange"),				// 타겟의 거리가 너무 멀어 근접을 시도만해야하는거리 Far거리보다 멀다..
	Far UMETA(DisplayName = "Far"),					//매우 멀다. 타겟의 위치로 이동을 해야한다.Far거리보단 짧고 Middle거리보단 김. 하지만 특정 유닛은 별도의 행동이가능.ex) 바일 스퓨어의 포격. 
	Middle UMETA(DisplayName = "Middle"),				//스킬 시전거리 내. 차저라면 돌격을 시전할것이고 헌터계열은 도약을 쓸것. 기술의 사용조건이 안됬다면 근접공격거리까지 가까이 가게될것. 
	Near UMETA(DisplayName = "Near"),		//근접. 다른 기술을 쓰느니 좀더 가까이가서 근접공격으로 패는게 나은 거리.
	Melee UMETA(DisplayName = "Melee"),		//매우 근접. 근접공격이 닿는거리.
	MAX
};
/**
 * 
 */
// The BT consumes the result of its own action, identified by a nonzero ID.
enum class EEnemyMontageActionResult : uint8
{
    None,
    Running,
    Succeeded,
    Interrupted
};

struct FAnimNotifyEventReference;
struct FAnimMontageInstance;
class AFactorySquadSpawner;

UCLASS(Blueprintable,BlueprintType)
// 적 공통 계약은 몽타주 행동의 소유권과 풀에서 다음 생명주기를 시작하기 위한 초기화 진입점을 제공한다.
class SGAPROJECTMAIN_API AEnemy : public ACharacterBase
{
	GENERATED_BODY()
	
public:
	AEnemy(const FObjectInitializer& ObjectInitializer);

	virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;
    virtual void Spawn() override;
    void SpawnFromFactory(AFactorySquadSpawner& Factory, const FVector& ExitLocation);
    bool IsFactoryExitClear(const FVector& Center) const;
    virtual void ResetUnit() override;
    virtual void UnitDeactivate() override;
    virtual void UnitActivate() override;
    virtual void RecoverFromKnockDown() override;
    virtual void RecoverFromDead() override;

    bool IsInEnemyPool() const { return bInEnemyPool; }
    bool CanSpawnFromPool() const;
    virtual void UnitUnable() override;
    virtual void KnockDown(float Time = 3.f) override;
    virtual bool AttackMelee() override;
    virtual void ActionEnd() override;

    uint32 GetActiveMontageActionId() const { return ActiveMontageActionId; }
    EEnemyMontageActionResult GetMontageActionResult(uint32 ActionId) const;
    void CancelMontageAction(uint32 ActionId);
    bool CanApplyActionNotify(USkeletalMeshComponent* MeshComp, const FAnimNotifyEventReference& EventReference) const;
    void EndActionFromNotify();

	//virtual float TakeDamage(float damageAmount, FDamageEvent const& damageEvent, AController* eventInstigator, AActor* damageCauser) override;

	virtual void PossessedBy(AController* NewController) override;

	virtual void UnPossessed() override;

	bool SetOwnController(AController* controller);
	bool CombineController();

	class AEnemyController* GetCachedController() { return _controller; }
	// 시야감각 측에서 적을 찾아서 배틀상태로 변환.
	virtual void FoundTarget(class ACharacterBase* target);

	//주변의 아군들에게 강한 경보상태로 만들고 다 같이 자신이 발견한 적의 위치를 알림.
	virtual void RaiseAlert();

	//경보를 받아들임. 받으면 바로 강한 경계. 받은 위치로 이동.
	virtual void RecieveAlert(const FVector& TargetLocation);

	bool AddToSquad(class AEnemySquad* temp);


	class UPatrolComponent* GetPatrol() { return _patrolComponent; }
	virtual void Dead() override;
	virtual void SpawnGhost() override;
	void SetCombatMovementMode(bool bEnable);
	void MoveNormal();
	void MoveBattle();

	class UBlackboardData* GetBlackboardData() { return _blackBoard; }

	class UBehaviorTree* GetBehaviorTree() { return _behaviorTree; }
	
	class UBehaviorControlComponent* GetBehaviorControl() { return _behaviorControlComponent; }

	EUnitState GetUnitState() { return _unitState; }
	void SetUnitState(EUnitState state);
	void SetStay();
	void SetPatrol();
	void SetWeak_Alert();
	void SetStrong_Alert();
	void SetInBattle();

	//캐릭터가 전투 시와 평상시의 이동의 설정양식이 달라진다.
	void SetBattleMode();
	void SetNormalMode();

	virtual bool TryNear(AActor* target);
    // True인 유닛은 니어 레인지에서 원거리 공격을 준비하고 근접 슬롯을 점유하지 않는다.
    virtual bool IsNearAttackRanged() const { return false; }
	virtual bool TryMiddle(AActor* target) { return false; }
	virtual bool TryFar(AActor* target) { return false; }

	virtual bool CheckAbleTryNear(AActor* target);
	virtual bool CheckAbleTryMiddle(AActor* target) { return false; }
	virtual bool CheckAbleTryFar(AActor* target) { return false; }

	float GetMeleeRange() { return _meleeRange; }
	float GetNearRange() { return _nearRange; }
	float GetMiddleRange() { return _middleRange; }
	float GetFarRange() { return _farRange; }

	void TurningBack();


	virtual FVector GetTargetLoc() override;

protected:
    // Commit movement, cooldowns and attack data only after the montage starts.
    bool StartMontageAction(UAnimMontage* Montage, FReservedFunctionDelegate NotifyEffect = {}, float PlayRate = 1.f);
    // Burrow keeps the same action ID while its timer hands off between montages.
    bool WaitForMontageContinuation();
    bool ResumeMontageAction(UAnimMontage* Montage);
    virtual void OnMontageActionCancelled() {}

private:
    bool PlayActionMontage(UAnimMontage* Montage, FReservedFunctionDelegate NotifyEffect, float PlayRate);
    void FinishMontageAction(uint32 ActionId, EEnemyMontageActionResult Result, bool bStopMontage);
    void OnActionMontageEnded(UAnimMontage* Montage, bool bInterrupted, uint32 ActionId, int32 InstanceId);
    void OnActionMontageBlendingOut(UAnimMontage* Montage, bool bInterrupted, uint32 ActionId, int32 InstanceId);

    void ResetPoolTransients();
    void TickFactoryEmergence(const FAnimMontageInstance& Instance);
    void FinishFactoryEmergence();

    struct FFactoryEmergence
    {
        TWeakObjectPtr<AFactorySquadSpawner> Factory;
        TWeakObjectPtr<UAnimInstance> Anim;
        FVector Start = FVector::ZeroVector;
        FVector Exit = FVector::ZeroVector;
        FVector AuthoredRootDelta = FVector::ZeroVector;
        float Progress = 0.f;
        ECollisionEnabled::Type CapsuleCollision = ECollisionEnabled::NoCollision;
        ERootMotionMode::Type RootMotionMode = ERootMotionMode::RootMotionFromMontagesOnly;
    };
    TOptional<FFactoryEmergence> FactoryEmergence;
    void SaveRagdollSetup();

    FTransform RagdollMeshTransform;
    FName RagdollMeshCollisionProfile;
    ECollisionEnabled::Type RagdollCapsuleCollision = ECollisionEnabled::NoCollision;
    bool bRagdollCapsuleAbsoluteRotation = false;
    bool bHasRagdollSetup = false;
    bool bAwaitingDeathRecovery = false;
    FTimerHandle CorpseRecoveryTimer;

    TWeakObjectPtr<UAnimInstance> ActionAnimInstance;
    uint32 MontageActionSequence = 0;
    uint32 ActiveMontageActionId = 0;
    uint32 LastFinishedMontageActionId = 0;
    EEnemyMontageActionResult LastMontageActionResult = EEnemyMontageActionResult::None;
    int32 ActionMontageInstanceId = INDEX_NONE;
    bool bWaitingForMontageContinuation = false;

protected:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Game/UI", meta = (AllowPrivateAccess = "true"))
	class UWidgetComponent* _hpBarWidget;

    // Subclasses cancel their own timers before the pool can reuse this actor.
    virtual void ResetPooledUnitState() {}
    bool bInEnemyPool = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Game/Patrol", meta = (AllowPrivateAccess = "true"))
	class UPatrolComponent* _patrolComponent;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Game/Nav", meta = (AllowPrivateAccess = "true"))
	class UNavigationInvokerComponent* _navInvokerComponent;


	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Behavior", meta = (AllowPrivateAccess = "true"))
	class UBehaviorControlComponent* _behaviorControlComponent;


	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Game/Animation", meta = (AllowPrivateAccess = "true"))
	class UAnimMontage* _warCryMontage;


	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Game/AI", meta = (AllowPrivateAccess = "true"))
	float _meleeRange=250.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Game/AI", meta = (AllowPrivateAccess = "true"))
	float _nearRange = 600.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Game/AI", meta = (AllowPrivateAccess = "true"))
	float _middleRange = 1500.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Game/AI", meta = (AllowPrivateAccess = "true"))
	float _farRange = 3500.f;


	UPROPERTY()
	EUnitState _unitState=EUnitState::Stay;



	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Game/AI", meta = (AllowPrivateAccess = "true"))
	class AEnemyController* _controller;
	UPROPERTY()
	class AEnemySquad* _squad;


	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Game/AI", meta = (AllowPrivateAccess = "true"))
	class UBlackboardData* _blackBoard;



	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Game/AI", meta = (AllowPrivateAccess = "true"))
	class UBehaviorTree* _behaviorTree;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Game/AI", meta = (AllowPrivateAccess = "true"))
	float _unitRVOWeight = 0.5f;

};
