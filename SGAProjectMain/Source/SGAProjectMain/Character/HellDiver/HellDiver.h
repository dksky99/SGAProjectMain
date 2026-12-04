// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "../CharacterBase.h"
#include "HellDiverStateComponent.h"
#include "../../Interface/HelldiverAnimInterface.h"
#include "HellDiver.generated.h"

class UAnimSequenceBase;

DECLARE_MULTICAST_DELEGATE_TwoParams(FGrenadeChanged, int32, int32);

//헬다이버의 변경할 내용...
//무브먼트 컴포넌트를 오버라이드 한것으로 교체할 예정. 엎드림 상태까지 있는 커스텀 무브먼트 컴포넌트로 교체하는 편이 좋다고 본다.
// 
//
UCLASS()
// 회피 방향과 착지 단계의 수명은 Pawn이 소유해 입력과 애니메이션이 같은 경계를 읽는다.
class SGAPROJECTMAIN_API AHellDiver : public ACharacterBase
{
	GENERATED_BODY()
	friend class FProneRotationPolicyTest;
    friend class FActionTransitionPlaybackTest;
public:

	AHellDiver(const FObjectInitializer& ObjectInitializer);

	virtual void BeginPlay() override;

	virtual void Tick(float DeltaTime) override;

	class UHellDiverStateComponent* GetStateComponent();
	class UHellDiverStatComponent* GetStatComponent();
	class UMotionWarpingComponent* GetMotionWarp() const;
	class UHellDiverInvenComponent* GetInvenComponent();

	// 투척물
	void EquipGrenade();
	void EquipStratagem(TOptional<EWeaponType> PreviousWeapon = {});

	void OnHeldGrenadeExpired(class ATimedGrenadeBase* Grenade);
    bool HandleThrowNotify(USkeletalMeshComponent* Mesh, UAnimSequenceBase* Animation,
        const struct FAnimNotifyEventReference& EventReference, bool bRelease);
	virtual void ActionEnd() override;
	bool IsThrowInProgress() const { return ThrowMontageInstanceId != INDEX_NONE; }
	void StartThrowPreview();
	void StopThrowPreview();
	UFUNCTION()
	void UpdateThrowSpline();
	class AThrowable* GetHeldThrowable() { return _heldThrowable; }

	virtual bool AttackMelee() override;
	// 각성제
	void UseStimPack();

	void StartSprint();
	void FinishSprint();

	void StartCrouch();
	void FinishCrouch();


	void StartProne();
	void FinishProne();

	void Rolling();
	void FinishRolling();
    FVector GetDodgeDirection() const { return DodgeDirection; }
    float GetDodgeFacingYaw() const { return DodgeFacingYaw; }
    bool HasDodgeLanded() const { return bDodgeLanded; }

	void Standing();
	void Sprinting();
	void Crouching();
	void Proning();

	// 총
	virtual void InitWeapon(); // 처음 한 번만 실행
	void EquipGun(int32 index); // 슬롯에서 인덱스로 장착
	virtual void PickupGun(class AGunBase* gun); // 총을 직접 습득
	void SwitchGun(int32 index);
	AGunBase* GetEquippedGun();

	void UnequipGun();	//4번키나 스트라타젬을 입력 완료했을때 손에 쥐었던 장비를 기존의 슬룻에 전부 돌려놓는다.
	
	void SaveLastState(int32 index);
	void BackupLastState();

	void StartFiring();
	void StopFiring();
	void StartAiming();
	void StopAiming();

	void Reload();
	bool CanReloadUsingBackpack(); // gun에서 reload 시 호출

	void EquipBackpack(class ABackpack* backpack);
	void UseBackpack(int32 amount = 1);
	virtual void AddSample(struct FSampleBundle sample);

	// 보급
	void RefillAllItem();
	void RefillSpare();
	void RefillGrenade();
	void RefillStimPack();

	void StratagemInputting();

	void MotionChangeFinish();
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
private:
    void SetRagdollMomentum(FVector Velocity);
    void FinishRagdoll();
    bool FindRagdollRecoveryLocation(FVector& CapsuleLocation) const;

    FTransform RagdollMeshRelativeTransform;
    FName RagdollMeshCollisionProfile;
    FCollisionResponseContainer RagdollMeshResponses;
    ECollisionChannel RagdollMeshObjectType = ECC_Pawn;
    ECollisionEnabled::Type RagdollMeshCollision = ECollisionEnabled::QueryOnly;
    ECollisionEnabled::Type RagdollCapsuleCollision = ECollisionEnabled::QueryAndPhysics;
    FVector RagdollStartBodyLocation = FVector::ZeroVector;
    FVector RagdollLandingNormal = FVector::ZeroVector;
    bool bRagdollActive = false;

    void PrepareMotionChange();
    void UpdateAnimationChanges();
    void CancelAnimationChanges();

    void OnWeaponChangeEnded(UAnimMontage* Montage, bool bInterrupted, uint32 RequestId, bool bEquipping);
    bool PlayWeaponChangePhase(bool bEquipping, uint32 RequestId);
    bool CommitWeaponChange(int32 Index);
	UAnimMontage* GetWeaponChangeAnimation(int32 Index, bool bEquipping) const;
    UAnimMontage* PlayChangeAnimation(UAnimMontage* Sequence, FName Slot);
public:

	void ReportMovementNoise(bool bLanding);
	virtual void Landed(const FHitResult& Hit) override;
	virtual void OnMovementModeChanged(EMovementMode PreviousMovementMode, uint8 PreviousCustomMode) override;

	void SoftLanding();
	void HardLanding();

	void FinishLanding(class UAnimMontage* Montage, bool bInterrupted);

	UFUNCTION(BlueprintCallable)
	virtual FRotator Focusing();

	void Throwing();

	//virtual float TakeDamage(float DamageAmount, FDamageEvent const& DamageEvent, AController* EventInstigator, AActor* DamageCauser) override;

	FTransform GetLeftHandSocketTransform() const;
	FTransform GetMuzzleTransform() const;
	FTransform GetMuzzleTransform_Relative() const;
	FVector GetJointTargetLocation() { return _jointTargetLoc; }

	FGrenadeChanged _grenadeChanged;

	virtual void KnockDown(float time=3.0f) override;
    virtual void CharacterToRagdoll() override;
    virtual void RecoverFromKnockDown() override;
    virtual void ApplyStaggerImpulse(const FCDamageEvent& Damage) override;
    bool IsRagdollActive() const { return bRagdollActive; }
    FVector GetRagdollDisplacement() const;
    FVector GetRagdollBodyLocation() const;
	virtual void Dead() override;
	virtual void AfterDead();
	virtual void RecoverFromDead() override;


	virtual void StrongStagger(float time) override;

	virtual void TryChangeLayer(int32 n) override;


protected:

    bool StartDodge(const FVector2D& MoveInput);

	virtual void PossessedBy(AController* NewController) override;

	virtual void UnPossessed() override;


	FTransform GetHandSocketTransform() const;
	FTransform GetEquip1SocketTransform() const;
	FTransform GetEquip2SocketTransform() const;
	FTransform GetEquip3SocketTransform() const;



	UFUNCTION()
	void SetCollisionState(ECharacterState newState);
	void SetCollisionCamera(class UCollisionCameraDataAsset data);
	virtual void SetStandingCollisionCamera();
	virtual void SetCrouchingCollisionCamera();
	virtual void SetProningCollisionCamera() ;

	// 플레이어에서 위젯 관리 위치 (순서 보장)
	virtual void OnPreSwitchGun(class AGunBase* prevGun) {};
	virtual void OnPostSwitchGun(class AGunBase* newGun) {};

private:
    void ClearDodge();
    FVector DodgeDirection = FVector::ZeroVector;
    float DodgeFacingYaw = 0.f;
    double DodgeStartMeshZ = 0.;
    float DodgeCollisionBlendElapsed = 0.f;
    bool bDodgeLanded = false;
    bool bDodgeSavedControllerYaw = false;
    bool bDodgeSavedDesiredRotation = false;
    bool bDodgeSavedOrientToMovement = false;

	void ClearThrowSpline(); 
	void DrawThrowSplineMeshes();
	void UpdateRotationSettings();
	void SetIdleType();
	void SetDefaultIdle();
	void SetProneIdle();
	void SetMoveType();
	void SetFocusMove();
	void SetDefaultMove();

protected: 
	UPROPERTY()
	TScriptInterface<IHelldiverAnimInterface> _cachedHelldiverAnimInterface;



	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Game/Animation/AnimLayer", meta = (AllowPrivateAccess = "true"))
	TSubclassOf<class UCharacterAnimLayerInstance>  _pistolAnimLayer;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Game/Animation/AnimLayer", meta = (AllowPrivateAccess = "true"))
	TSubclassOf<class UCharacterAnimLayerInstance>  _rifleAnimLayer;

	FTimerHandle _rollingTimerHandle;

	// 상태
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Game/HellDiver/State", meta = (AllowPrivateAccess = "true"))
	class UHellDiverStateComponent* _stateComponent;
	
	UPROPERTY()
	class UHellDiverStatComponent* _statComp;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Game/HellDiver/Pakour", meta = (AllowPrivateAccess = "true"))
	class UPakourComponent* _pakourComponent;
	
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Game/HellDiver/akour", meta = (AllowPrivateAccess = "true"))
	class UMotionWarpingComponent* _motionWarpComponent;

	// 스프린트 관리
	FTimerHandle _sprintCooldownHandle;
	bool _isSprintCoolTime = false;

	// 인벤토리
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Game/Inventory", meta = (AllowPrivateAccess = "true"))
	class UHellDiverInvenComponent* _invenComponent;

	// 투척물
	UPROPERTY()
	class AThrowable* _heldThrowable = nullptr;
	UPROPERTY(EditDefaultsOnly, Category = "Game/Throwables", meta = (AllowPrivateAccess = "true"))
	TSubclassOf<class ATimedGrenadeBase> _grenadeClass;

	UPROPERTY(EditDefaultsOnly, Category = "Game/Throwables")
	int32 _maxGrenade = 4;

	UPROPERTY(VisibleAnywhere, Category = "Game/Throwables")
	int32 _curGrenade = 2;

	UPROPERTY(EditDefaultsOnly, Category = "Game/Stratagem", meta = (AllowPrivateAccess = "true"))
	class UStratagemComponent* _stratagemComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Game/Throwables/Trajectory", meta = (AllowPrivateAccess = "true"))
	class USplineComponent* _trajectorySpline;

	FTimerHandle _throwPreviewTimer;

	bool _isPreviewingThrow = false;

	UPROPERTY(EditDefaultsOnly, Category = "Game/Throwables/Trajectory")
	UStaticMesh* _trajectoryMesh;

	UPROPERTY(EditDefaultsOnly, Category = "Game/Throwables/Trajectory")
	UMaterialInterface* _trajectoryMaterial;

	//각성제
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Game/StimPack")
	class UStimPackComponent* _stimPackComponent;
	

	int32 _lastState = INDEX_NONE;

	// 생성된 메쉬 저장용
	UPROPERTY()
	TArray<class USplineMeshComponent*> _trajectoryMeshPool;

	// 자세
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Game/Stance", meta = (AllowPrivateAccess = "true"))
	class UCollisionCameraDataAsset* _standingStance;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Game/Stance", meta=(AllowPrivateAccess = "true"))
	class UCollisionCameraDataAsset* _crouchingStance;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Game/Stance", meta=(AllowPrivateAccess = "true"))
	class UCollisionCameraDataAsset* _proningStance;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Game/Anim")
	FVector _jointTargetLoc = FVector(20,45,-90);


	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Game/Animation", meta = (AllowPrivateAccess = "true"))
	UAnimMontage* _softLandingMontage;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Game/Animation", meta = (AllowPrivateAccess = "true"))
	UAnimMontage* _hardLandingMontage;


	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Game/Animation", meta = (AllowPrivateAccess = "true"))
	UAnimMontage* _throwingMontage;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Game/Animation", meta = (AllowPrivateAccess = "true"))
	UAnimMontage* _stratagemInputMontage;


	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Game/Animation", meta = (AllowPrivateAccess = "true"))
	class UUnitAttackDataAsset* _oneHandedMelee;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Game/Animation", meta = (AllowPrivateAccess = "true"))
	class UUnitAttackDataAsset* _twoHandedMelee;

private:
	UPROPERTY(EditDefaultsOnly, Category = "Audio|Movement")
	TObjectPtr<class USoundBase> FootstepSound;

	UPROPERTY(EditDefaultsOnly, Category = "Audio|Movement")
	TObjectPtr<class USoundBase> LandingSound;

	UPROPERTY(EditDefaultsOnly, Category = "Audio|Movement")
	TObjectPtr<class USoundAttenuation> MovementSoundAttenuation;

	double LastFootstepNoiseTime = -1.0;
	bool bAwaitingLandingNoise = false;
	void ReportLandingNoise(float DownwardSpeed);

	bool LoadGrenadeInHand();
	void ConsumeGrenade();
	void RestoreAfterThrow(EWeaponType ReleasedWeapon);
	void OnThrowReleased();
    void OnThrowMontageEnded(UAnimMontage* Montage, bool bInterrupted, int32 InstanceId);
    void FinishThrow(bool bStopMontage, bool bRestoreEquipment = true);
    void CleanupHeldThrow(bool bDropLitGrenade);
    FVector GetThrowDirection() const;
    TWeakObjectPtr<UAnimInstance> ThrowMontageHost;
    TWeakObjectPtr<AThrowable> PendingThrowable;
    int32 ThrowMontageInstanceId = INDEX_NONE;
    int32 HeldStratagemSlot = INDEX_NONE;
	EWeaponType ReleasedThrowable = EWeaponType::None;
	EWeaponType StratagemReturnWeapon = EWeaponType::None;


	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Game/Animation/WeaponChange", meta = (AllowPrivateAccess = "true"))
	TSoftObjectPtr<UAnimMontage> _rifleEquipMontage;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Game/Animation/WeaponChange", meta = (AllowPrivateAccess = "true"))
	TSoftObjectPtr<UAnimMontage> _rifleUnequipMontage; 
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Game/Animation/WeaponChange", meta = (AllowPrivateAccess = "true"))
	TSoftObjectPtr<UAnimMontage> _pistolEquipMontage; 
	UPROPERTY(EditAnywhere, BlueprintReadOnly,  Category = "Game/Animation/WeaponChange", meta = (AllowPrivateAccess = "true"))
	TSoftObjectPtr<UAnimMontage> _pistolUnequipMontage;  
	
	int32 _pendingSwitchIndex = INDEX_NONE;
	uint32 _playingMotionChangeId = 0;
	uint32 _playingWeaponChangeId = 0;

	UPROPERTY(Transient) UAnimMontage* _weaponChangeMontage = nullptr;
    int32 _weaponChangeMontageInstanceId = INDEX_NONE;
	TWeakObjectPtr<UAnimInstance> _changeAnimationHost;
	TWeakObjectPtr<AGunBase> _pendingSwitchGun;

};
