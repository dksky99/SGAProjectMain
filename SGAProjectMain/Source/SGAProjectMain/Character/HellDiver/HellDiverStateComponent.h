#pragma once

#include "CoreMinimal.h"
#include "../CharacterStateComponent.h"
#include "HellDiverStateComponent.generated.h"


UENUM(BlueprintType)
enum class EActionState : uint8
{
	None,
	Stratagem,
	ViewMap,
	InterActing,
	MAX
};

UENUM(BlueprintType)
enum class EWeaponType : uint8
{
	None,
	Gun,
	Grenade,
	StratagemDevice,
	// 필요하면 추가
};

UENUM(BlueprintType)
enum class ELifeState : uint8
{
	Alive,
	Downed,
	Dead,
	Respawning
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnActionStateChanged, EActionState, newState);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnWeaponStateChanged, EWeaponType, newState);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnLifeStateChanged, ELifeState, newState);


UCLASS( ClassGroup=(Custom), meta=(BlueprintSpawnableComponent) )
class SGAPROJECTMAIN_API UHellDiverStateComponent : public UCharacterStateComponent
{
	GENERATED_BODY()

public:
	// Sets default values for this component's properties
	UHellDiverStateComponent();

protected:
	// Called when the game starts
	virtual void BeginPlay() override;

public:


	bool StartSprint();
	bool FinishSprint();

	bool StartCrouch();
	bool FinishCrouch();


	bool StartProne();
	bool FinishProne();

	bool StartRolling();
    // 착지 때 프론을 적용한 뒤 회피 종료까지 독립된 행동 상태를 유지한다.
    bool LandDodge();
	bool FinishRolling();

	bool StartReload();
	bool FinishReload();

	bool StartPakour();
	bool FinishPakour();

	EActionState GetActionState() { return _actionState; }
	void SetActionState(EActionState state) { _actionState = state; }
	ELifeState GetLifeState() { return _lifeState; }
	void SetLifeState(ELifeState state) { _lifeState = state; }

	bool IsRolling() { return _isRolling; }
	bool IsReloading() { return _isReloading; }
	//void SetReloading(bool isReloading) { _isReloading = isReloading; } // 대신 StartReload(), FinishReload() 이용
	bool IsFiring() { return _isFiring; }
	void SetFiring(bool isFiring) { _isFiring = isFiring; }
	bool IsAiming() { return _isAiming; }
	void SetAiming(bool isAiming) { _isAiming = isAiming; }

	bool IsFocusing(bool bAllowStandingCrouchTransition = false);
	bool IsCookingGrenade() { return _isCookingGrenade; }
	void SetCookingGrenade(bool isCookingGrenade) { _isCookingGrenade = isCookingGrenade; }
	bool IsInputtingStratagem(){ return _actionState==EActionState::Stratagem; }
	void SetInputtingStratagem(bool isInputtingStratagem) { if (isInputtingStratagem) _actionState = EActionState::Stratagem;
															else _actionState = EActionState::None; }

	bool IsCheckingMap() { return _actionState == EActionState::ViewMap; }
	void SetCheckingMap(bool isCheckingMap) { if (isCheckingMap) _actionState = EActionState::ViewMap;
											  else _actionState = EActionState::None; }

	bool IsMotionChanging() const { return _isMotionChange; }
	bool IsStandingCrouchTransition() const;
	bool IsWeaponChanging() { return _isWeaponChange; }
	void KnockDown();
	void KnockDownRecovery();
	bool IsShocked() { return _isShocking; }
	void BeShocked() { _isShocking = true; }
	void RecoveryShocked(){ _isShocking = false; }
	void Dead();
	bool IsActionable();
	bool IsMovable();
	//UFUNCTION()
	//void MoveChangeFinish(FString newState);
	//UFUNCTION()
	//void LookChangeFinish(FString newState);

	bool StartTPSAiming();
	bool FinishTPSAiming();
	EWeaponType GetWeaponState() { return _weaponState; }

	void SetWeaponState(EWeaponType weapon) { _weaponState = weapon; }

	void SetEquipIndex(uint8 index) { _curEquipIndex = index; }
	uint8 GetEquipIndex() { return _curEquipIndex; }

	FOnActionStateChanged _actionStateChanged;
	FOnWeaponStateChanged _weaponStateChanged;
	FOnLifeStateChanged _lifeStateChanged;
protected:
	bool TryMotionChange();
	bool TryWeaponChange();
public:
    // Accepted requests own their lock until their matching animation completes.
    bool BeginWeaponChange();
    bool FinishWeaponChange(uint32 RequestId);
    bool FinishMotionChange(uint32 RequestId);
    void CancelAnimationChanges();
    uint32 GetMotionChangeId() const { return _motionChangeId; }
    uint32 GetWeaponChangeId() const { return _weaponChangeId; }
    ECharacterState GetMotionChangeSource() const { return _motionChangeSource; }
    bool CanStartExclusiveAction();
    virtual void Reset() override;
private:
    void BeginMotionChange(ECharacterState Target);
    uint32 _motionChangeId = 0;
    uint32 _weaponChangeId = 0;
    ECharacterState _motionChangeSource = ECharacterState::Standing;
protected:





	EActionState _actionState = EActionState::None;

	EWeaponType _weaponState = EWeaponType::None;

	ELifeState _lifeState = ELifeState::Alive;

	bool _isMoving = false;
	bool _isFiring = false;
	bool _isReloading = false;
	bool _isRolling = false;
	bool _isAiming = false;
	bool _isCookingGrenade = false;
	bool _isShocking = false;

	// _isMotionChange is inherited from UCharacterStateComponent.
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Game/State", meta=(AllowPrivateAccess="true"))
	bool _isWeaponChange = false;
	uint8 _curEquipIndex = 0;

	//FString _waitingMove;
	//FString _waitingLook;
		
};
