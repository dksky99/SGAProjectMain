// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "../CharacterBase.h"
#include "Enemy.generated.h"


UENUM(BlueprintType)
enum class EUnitState : uint8
{
	Stay UMETA(DisplayName = "Stay"),					//°¡¸¸È÷ ÀÖ´Â´Ù. ÁøÂ¥ °¡¸¸È÷
	Patrol UMETA(DisplayName = "Patrol"),				//ºñ ÀüÅõ»óÈ²¿¡ Æ¯Á¤ ÁöÁ¡À» ÇâÇØ ÀÌµ¿ÇÏ°Å³ª ÁÖµĞÁö¿¡¼­ ÁÖº¯À» Á¤Âû.
	Weak_Alert UMETA(DisplayName = "Weak_Alert"),		//¾à°£ÀÇ ¼Ò¸®°¡ °¨ÁöµÇ¾î ¾èÀº °æ°è»óÅÂ. ´Ş¸®´Â ¼Ò¸®, ÃÑ¼º,Æø¹ßÀ½ µî ±×°Ô µé¸°±× À§Ä¡·Î ÀÌµ¿ÇØº½.
	Strong_Alert UMETA(DisplayName = "Strong_Alert"),	//Æ÷ÀÎÆ®°¡ ÂïÇô¼­ ±×À§Ä¡·Î °¡¸é¼­ ÀûÀ» Å½»öÇÑ´Ù.¾ÆÁ÷ ÀûÀ» È®ÀÎÇÏÁø ¾Ê¾Ò´Ù. 
	InBattle UMETA(DisplayName = "InBattle"),			//ÀüÅõ »óÈ². ÀûÀ» ¹ß°ßÇÑ »óÅÂ°í ÀûÀÌ Á×À»¶§±îÁö ÃßÀûÇÏ°í °ø°İÇÑ´Ù.
	MAX
};


UENUM(BlueprintType)
enum class EBattleState : uint8
{
	None UMETA(DisplayName = "None"),				//Å¸°ÙÀÌ ¾ø´Ù.
	OutOfRange UMETA(DisplayName = "OutOfRange"),				// Å¸°ÙÀÇ °Å¸®°¡ ³Ê¹« ¸Ö¾î ±ÙÁ¢À» ½Ãµµ¸¸ÇØ¾ßÇÏ´Â°Å¸® Far°Å¸®º¸´Ù ¸Ö´Ù..
	Far UMETA(DisplayName = "Far"),					//¸Å¿ì ¸Ö´Ù. Å¸°ÙÀÇ À§Ä¡·Î ÀÌµ¿À» ÇØ¾ßÇÑ´Ù.Far°Å¸®º¸´Ü Âª°í Middle°Å¸®º¸´Ü ±è. ÇÏÁö¸¸ Æ¯Á¤ À¯´ÖÀº º°µµÀÇ Çàµ¿ÀÌ°¡´É.ex) ¹ÙÀÏ ½ºÇ»¾îÀÇ Æ÷°İ. 
	Middle UMETA(DisplayName = "Middle"),				//½ºÅ³ ½ÃÀü°Å¸® ³». Â÷Àú¶ó¸é µ¹°İÀ» ½ÃÀüÇÒ°ÍÀÌ°í ÇåÅÍ°è¿­Àº µµ¾àÀ» ¾µ°Í. ±â¼úÀÇ »ç¿ëÁ¶°ÇÀÌ ¾È‰ç´Ù¸é ±ÙÁ¢°ø°İ°Å¸®±îÁö °¡±îÀÌ °¡°ÔµÉ°Í. 
	Near UMETA(DisplayName = "Near"),		//±ÙÁ¢. ´Ù¸¥ ±â¼úÀ» ¾²´À´Ï Á»´õ °¡±îÀÌ°¡¼­ ±ÙÁ¢°ø°İÀ¸·Î ÆĞ´Â°Ô ³ªÀº °Å¸®.
	Melee UMETA(DisplayName = "Melee"),		//¸Å¿ì ±ÙÁ¢. ±ÙÁ¢°ø°İÀÌ ´ê´Â°Å¸®.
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

UCLASS(Blueprintable,BlueprintType)
// Àû °øÅë °è¾àÀº ¸ùÅ¸ÁÖ Çàµ¿ÀÇ ¼ÒÀ¯±Ç°ú Ç®¿¡¼­ ´ÙÀ½ »ı¸íÁÖ±â¸¦ ½ÃÀÛÇÏ±â À§ÇÑ ÃÊ±âÈ­ ÁøÀÔÁ¡À» Á¦°øÇÑ´Ù.
class SGAPROJECTMAIN_API AEnemy : public ACharacterBase
{
	GENERATED_BODY()
	
public:
	AEnemy(const FObjectInitializer& ObjectInitializer);

	virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;
    virtual void Spawn() override;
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
	// ½Ã¾ß°¨°¢ Ãø¿¡¼­ ÀûÀ» Ã£¾Æ¼­ ¹èÆ²»óÅÂ·Î º¯È¯.
	virtual void FoundTarget(class ACharacterBase* target);

	//ÁÖº¯ÀÇ ¾Æ±ºµé¿¡°Ô °­ÇÑ °æº¸»óÅÂ·Î ¸¸µé°í ´Ù °°ÀÌ ÀÚ½ÅÀÌ ¹ß°ßÇÑ ÀûÀÇ À§Ä¡¸¦ ¾Ë¸².
	virtual void RaiseAlert();

	//°æº¸¸¦ ¹Ş¾ÆµéÀÓ. ¹ŞÀ¸¸é ¹Ù·Î °­ÇÑ °æ°è. ¹ŞÀº À§Ä¡·Î ÀÌµ¿.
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

	//Ä³¸¯ÅÍ°¡ ÀüÅõ ½Ã¿Í Æò»ó½ÃÀÇ ÀÌµ¿ÀÇ ¼³Á¤¾ç½ÄÀÌ ´Ş¶óÁø´Ù.
	void SetBattleMode();
	void SetNormalMode();

	virtual bool TryNear(AActor* target);
    // Trueì¸ ìœ ë‹›ì€ ë‹ˆì–´ ë ˆì¸ì§€ì—ì„œ ì›ê±°ë¦¬ ê³µê²©ì„ ì¤€ë¹„í•˜ê³  ê·¼ì ‘ ìŠ¬ë¡¯ì„ ì ìœ í•˜ì§€ ì•ŠëŠ”ë‹¤.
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
