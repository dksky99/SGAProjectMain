// Fill out your copyright notice in the Description page of Project Settings.


#include "HellDiverAnimInstance.h"
#include "HellDiver.h"
#include "../PlayerCharacter.h"
#include "../CharacterAimMath.h"
#include "../Animation/AnimNode_UpperBodyAim.h"
#include "Animation/AnimClassInterface.h"
#include "UObject/UnrealType.h"
#include "../../Gun/GunBase.h"
#include "HellDiverStateComponent.h"
#include "HellDiverStatComponent.h"
#include "HellDiverInvenComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimNode_StateMachine.h"
#include "Animation/AnimInstanceProxy.h"
#include "Perception/AISense_Hearing.h"

#include "Kismet/KismetMathLibrary.h"

UHellDiverAnimInstance::UHellDiverAnimInstance()
{
	
}

void UHellDiverAnimInstance::NativeInitializeAnimation()
{
	Super::NativeInitializeAnimation();

    // 저장된 애님 블루프린트의 노드를 한 번 찾는다. 기존 핀과 그래프를 다시 저장할 필요가 없다.
    UpperBodyAimNodes.Reset();
    if (const IAnimClassInterface* AnimClass = IAnimClassInterface::GetFromClass(GetClass()))
    {
        for (const FStructProperty* Property : AnimClass->GetAnimNodeProperties())
        {
            if (Property->Struct == FAnimNode_UpperBodyAim::StaticStruct())
            {
                UpperBodyAimNodes.Add(Property->ContainerPtrToValuePtr<FAnimNode_UpperBodyAim>(this));
            }
        }
    }

	_hellDiver = Cast<AHellDiver>(TryGetPawnOwner());
	const FTransform suppliedWeaponOffset = _weaponOffset;
	const bool suppliedUseAim = _bUseAim;
	ResetRuntimeSnapshot();
	if (IsValid(_hellDiver))
	{
		// Do not overwrite an offset already supplied for this animation instance.
		_weaponOffset = suppliedWeaponOffset;
		_bUseAim = suppliedUseAim;
	}
	_refreshWeaponOffsetOnNextUpdate = !_bUseAim && !_weaponOffsetExplicitlyDisabled;
	UpdateLeftHandIKSnapshot();
}

// 갱신마다 유효한 Pawn에서 애니메이션과 조준에 필요한 상태를 읽는다.
void UHellDiverAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);

	// A preview instance, a replaced pawn, or a destroyed owner must not retain a weapon.
	AHellDiver* CurrentOwner = Cast<AHellDiver>(TryGetPawnOwner());
	if (_hellDiver != CurrentOwner)
	{
		FilteredAimWorld.Reset();
		ProneGroundContactAlpha = 0.f;
        PostMoveAimGuard = 0.f;
        _hipMoveLeftHandIKBlendProgress = 0.f;
	}
	_hellDiver = CurrentOwner;
	UHellDiverStateComponent* state = IsValid(_hellDiver) ? _hellDiver->GetStateComponent() : nullptr;
	UHellDiverInvenComponent* inventory = IsValid(_hellDiver) ? _hellDiver->GetInvenComponent() : nullptr;
	if (!IsValid(state) || !IsValid(inventory))
	{
		ResetRuntimeSnapshot();
		UpdateLeftHandIKSnapshot();
		return;
	}

	_characterState = state->GetCharacterState();
    const APlayerCharacter* Player = Cast<APlayerCharacter>(_hellDiver);
    bBlendOutIdleRootYaw = Player && (Player->IsFacingCameraAfterMove()
        || (bBlendOutIdleRootYaw && FMath::Abs(_rootYawOffset) > .5f));
	_actionState = state->GetActionState();
	_weaponState = state->GetWeaponState();
	_lifeState = state->GetLifeState();
	_isFiring = state->IsFiring();
	_isReloading = state->IsReloading();
    const bool bWasRolling = _isRolling;
	_isRolling = state->IsRolling();

    // 정지 회전 콜백이 해제되는 프레임에도 어깨 보정이 갑자기 전부 돌아오지 않게 한다.
    const bool bUseSpineForCurrentPose = !_isRolling
        && (_characterState == ECharacterState::Standing || _characterState == ECharacterState::Crouching);
    PostMoveAimGuard = !bUseSpineForCurrentPose ? 0.f
        : ShouldLimitPostMoveAim() ? 1.f
        : FMath::FInterpConstantTo(PostMoveAimGuard, 0.f, DeltaSeconds, 1.f / .24f);
    const float EasedGuard = FMath::SmoothStep(0.f, 1.f, PostMoveAimGuard);
    // 서기·앉기 조준은 같은 포즈 안에서 척추와 왼손 도달 거리를 함께 평가한다.
    const bool bUseExternalLeftHandIK = bUseAnimGraphLeftHandIK && !bUseSpineForCurrentPose && !UpperBodyAimNodes.IsEmpty();
    for (FAnimNode_UpperBodyAim* Node : UpperBodyAimNodes)
    {
        Node->SetPostMoveAimGuard(EasedGuard);
        Node->SetUseSpineAim(bUseSpineForCurrentPose);
        Node->SetAllowResidualArmAim(!_isRolling);
        Node->SetUseExternalLeftHandIK(bUseExternalLeftHandIK);
    }

    if (_isRolling)
    {
        const FVector LocalDirection = FRotator(0.f, _hellDiver->GetDodgeFacingYaw(), 0.f)
            .UnrotateVector(_hellDiver->GetDodgeDirection());
        if (FMath::Abs(LocalDirection.X) >= FMath::Abs(LocalDirection.Y))
        {
            DodgePoseDirection = LocalDirection.X >= 0. ? ELocomotionDirections::Forward : ELocomotionDirections::Backward;
        }
        else
        {
            DodgePoseDirection = LocalDirection.Y >= 0. ? ELocomotionDirections::Right : ELocomotionDirections::Left;
        }
    }
    else if (bWasRolling && _characterState == ECharacterState::Proning)
    {
        // Keep the same world aim as gameplay switches to the prone body heading.
        _actorYaw = FMath::UnwindDegrees(_actorYaw - _observedActorYawDelta);
    }

    if (_isRolling && !_hellDiver->GetDodgeDirection().IsNearlyZero())
    {
        const UCharacterMovementComponent* Movement = _hellDiver->GetCharacterMovement();
        if (!bWasRolling || !bHasDodgeVisualPose)
        {
            DodgeViewYaw = _hellDiver->GetDodgeFacingYaw();
            DodgeAscentPhase = DodgeDescentTime = DodgeContactTime = 0.f;
            bHasDodgeVisualPose = true;
        }

        if (Movement->IsFalling())
        {
            // Steer the pose without changing the launch velocity or the capsule.
            constexpr float TurnSpeed = 480.f;
            DodgeViewYaw = FMath::FixedTurn(DodgeViewYaw, _hellDiver->GetBaseAimRotation().Yaw, TurnSpeed * DeltaSeconds);
            DodgeTravelAngle = FRotator::NormalizeAxis(_hellDiver->GetDodgeDirection().Rotation().Yaw - DodgeViewYaw);
            const float VelocityRatio = static_cast<float>(Movement->Velocity.Z) / FMath::Max(Movement->JumpZVelocity, 1.f);
            if (bWasRolling || VelocityRatio > 0.f)
            {
                DodgeAscentPhase = FMath::Max(DodgeAscentPhase, FMath::Clamp(1.f - VelocityRatio, 0.f, 1.f));
            }
            if (VelocityRatio <= 0.f && bWasRolling)
            {
                DodgeDescentTime += DeltaSeconds;
            }
        }
        else
        {
            // Hold the last airborne orientation throughout the landing contact.
            DodgeContactTime += DeltaSeconds;
        }
    }
    if (bHasDodgeVisualPose)
    {
        // Preserve the outgoing pose in world space when the capsule adopts the prone heading.
        DodgeVisualYaw = FRotator::NormalizeAxis(DodgeViewYaw - _hellDiver->GetActorRotation().Yaw);
    }
	_isAiming = state->IsAiming();
	_bMotionChanging = state->IsMotionChanging();
    // 서기↔앉기 전환 중에도 상체 조준을 평가한다. 모션 잠금은 유지한다.
    const bool bBlocksAimForMotionChange = _bMotionChanging && !state->IsStandingCrouchTransition();
    _isFocusing = state->IsFocusing(true);
    const bool bAimInput = _isAiming || _isFiring;
	_bWeaponChanging = state->IsWeaponChanging();
	const bool bProneCrawling =	_characterState == ECharacterState::Proning && state->IsMoving();
	const bool bFreeMoveWithoutAim = state->IsMoving() && !_isAiming && !_isFiring&& _characterState != ECharacterState::Proning;

	_actionAimAlpha = !bBlocksAimForMotionChange && !_bWeaponChanging && !_isRolling && !bFreeMoveWithoutAim && !bProneCrawling;

    const auto BlendAimAlpha = [DeltaSeconds](float& Progress, bool bEnabled)
    {
        // Advance in linear time, then ease both ends. Reversing keeps the current weight.
        constexpr float BlendInTime = .15f;
        constexpr float BlendOutTime = .12f;
        const float Step = bEnabled ? DeltaSeconds / BlendInTime : -DeltaSeconds / BlendOutTime;
        Progress = FMath::Clamp(Progress + Step, 0.f, 1.f);
        return FMath::SmoothStep(0.f, 1.f, Progress);
    };
	AGunBase* equippedGun = inventory->GetEquippedGun();
	_curWeapon = IsValid(equippedGun) ? equippedGun : nullptr;
	USkeletalMeshComponent* gunMesh = IsValid(_curWeapon) ? _curWeapon->GetMesh() : nullptr;
	if (_refreshWeaponOffsetOnNextUpdate)
	{
		_refreshWeaponOffsetOnNextUpdate = false;
		USkeletalMeshComponent* characterMesh = _hellDiver->GetMesh();
		// Reinitialization may happen while the weapon is already held. Refresh once,
		// only after checking the same attachment contract used by AttachToHand.
		if (!_bUseAim && !_weaponOffsetExplicitlyDisabled
			&& _weaponState == EWeaponType::Gun && !state->IsWeaponChanging()
			&& IsValid(gunMesh) && IsValid(characterMesh)
			&& _curWeapon->GetOwnerCharacter() == _hellDiver
			&& gunMesh->GetAttachParent() == characterMesh
			&& gunMesh->GetAttachSocketName() == FName(TEXT("cc_weaponbone_r_socket"))
			&& characterMesh->GetAnimInstance() == this)
		{
			_curWeapon->CalculateMuzzleToHand_R();
		}
	}
	_muzzleTrans = FTransform::Identity;
	_muzzleTrans_Relation = FTransform::Identity;
	_leftHandTrans = FTransform::Identity;
	_jointTargetLoc = FVector::ZeroVector;
	if (IsValid(gunMesh) && IsValid(_hellDiver->GetMesh()))
	{
		// Legacy fields retain their original contracts, including hand_r-local LeftGrip.
		_muzzleTrans = _hellDiver->GetMuzzleTransform();
		_muzzleTrans_Relation = _hellDiver->GetMuzzleTransform_Relative();
		_leftHandTrans = _hellDiver->GetLeftHandSocketTransform();
		_jointTargetLoc = _hellDiver->GetJointTargetLocation();
	}
	else
	{
		// An unequipped/destroyed weapon must not keep the previous muzzle offset active.
		_weaponOffset = FTransform::Identity;
		_bUseAim = false;
	}

	// GetAimOffset/GetCurrentMoveNode remain disabled legacy paths.
	CheckEquipChange(state->GetEquipIndex());
	IsUsingLeftHand();
	if (_bWeaponChanging || bBlocksAimForMotionChange)
	{
		_useLeftHand = false;
	}
	UpdateLeftHandIKSnapshot();
	IsUsingFocusing();
	AimFocus(DeltaSeconds);
	// Right-hand aiming is independent of the animated left-hand release curve.
    const bool bHasWeaponAimData = _weaponState == EWeaponType::Gun && _bUseAim
        && _lifeState == ELifeState::Alive && IsValid(gunMesh);
    const bool bCanAimWeapon = bHasWeaponAimData && !state->IsWeaponChanging();
    const bool bDodgeAim = _isRolling && bCanAimWeapon && state->IsActionable() && _hasAimSnapshot;
    const bool bIsProne = _characterState == ECharacterState::Proning;
    // 정지 힙도 조준한다. 이동 중의 비조준 로코모션은 기존 포즈를 사용한다.
    const bool bAimRequested = bCanAimWeapon && _isFocusing && !_isRolling && (bAimInput || !state->IsMoving());
    const bool bUseStandingAim = !bIsProne && !_isActing && !bBlocksAimForMotionChange;
    const bool bUprightAim = bUseStandingAim && bAimRequested;
    const bool bProneAim = bIsProne && bAimRequested && !bProneCrawling && _actionAimAlpha;

    // 비무장 시선은 조준점까지의 거리와 무관하게 캐릭터 기준의 컨트롤러 방향을 사용한다.
    // 게임 스레드에서 상대 각도를 저장하고 애님 평가에서는 저장한 값만 읽는다.
    const bool bUsesUnarmedLook = _weaponState == EWeaponType::None || _weaponState == EWeaponType::Grenade;
    const bool bIsUpright = _characterState == ECharacterState::Standing
        || _characterState == ECharacterState::Crouching || _characterState == ECharacterState::Sprinting;
    UnarmedLookLocalRotation.Reset();
    if (bUsesUnarmedLook && bIsUpright && IsValid(_hellDiver->GetController()))
    {
        const FRotator ControlRotation = _hellDiver->GetControlRotation();
        if (!ControlRotation.ContainsNaN())
        {
            const FVector LocalView = _hellDiver->GetActorQuat().UnrotateVector(ControlRotation.Vector());
            UnarmedLookLocalRotation = LocalView.Rotation();
        }
    }
    const bool bUnarmedLook = UnarmedLookLocalRotation.IsSet() && _actionState == EActionState::None
        && state->IsActionable() && !_isActing && !_isRolling && !bBlocksAimForMotionChange
        && !_bWeaponChanging && !state->IsCookingGrenade() && !_hellDiver->IsThrowInProgress();

    // 정지 Hip도 무기 레이어의 상체 Idle을 유지해 ADS 턴 클립의 상체 회전이 섞이지 않게 한다.
    const bool bUseStableAimUpperBody = bUseSpineForCurrentPose && bUprightAim;
    // Hip Offset은 기존 상체 Hip Idle을, 프론 Offset은 엎드림 방향별 포즈를 먼저 만든다.
    _blendedActionAimAlpha = BlendAimAlpha(_actionAimBlendProgress, bUnarmedLook || bProneAim || (bUprightAim && !bAimInput));
    // 턴의 진입·복귀와 독립적으로 가중치를 보간한다. 골반과 다리는 로코모션 포즈를 사용한다.
    constexpr float AimPoseBlendSpeed = 10.f;
    StableADSUpperBodyWeight = bUseSpineForCurrentPose
        ? FMath::FInterpConstantTo(StableADSUpperBodyWeight, bUseStableAimUpperBody ? 1.f : 0.f,
            DeltaSeconds, AimPoseBlendSpeed)
        : 0.f;
    bStabilizeAimTurnRoot = bUseSpineForCurrentPose && bUprightAim && _hellDiver->GetVelocity().SizeSquared2D() <= FMath::Square(5.f);
    const bool bTurningInPlace = _isTurnLeft || _isTurnRight || FMath::Abs(_rootYawOffset) > 1.f;
    for (FAnimNode_UpperBodyAim* Node : UpperBodyAimNodes)
    {
        Node->SetAimTurnStabilization(bUprightAim || bProneAim, bTurningInPlace);
    }
    const bool bTrackAim = bUprightAim || bDodgeAim || bProneAim;
    const bool bBlendOutAim = _aimRigAlpha > 0.f || _upperBodyAimAlpha > 0.f
        || (_characterState == ECharacterState::Proning && _blendedActionAimAlpha > 0.f);
    const FVector DesiredAim = _targetPos_World - _aimOriginWorld;
    if (_hasAimSnapshot && bHasWeaponAimData && !DesiredAim.IsNearlyZero() && !DesiredAim.ContainsNaN()
        && (bTrackAim || bBlendOutAim))
    {
        // 조준 방향을 먼저 월드 공간에서 따라가게 한다. 캡슐이나 메시가 회전해도 보간하던 방향을 다시 돌리지 않는다.
        // 같은 조준 원점에서 월드 방향을 갱신한 뒤, 실제 본 평가에 쓰는 메시 공간 목표로 변환한다.
        if (!FilteredAimWorld.IsSet())
        {
            FilteredAimWorld = _hellDiver->GetActorForwardVector().Rotation();
        }
        const FRotator TargetRotation = DesiredAim.Rotation();
        if (bTrackAim)
        {
            FilteredAimWorld = CharacterAimMath::AdvanceAimDirection(
                FilteredAimWorld.GetValue(), TargetRotation, DeltaSeconds, _curWeapon->GetGunData().Ergonomics);
        }
        if (!FilteredAimWorld->Equals(TargetRotation, .001f))
        {
            _targetPos_World = _aimOriginWorld + FilteredAimWorld->Vector() * DesiredAim.Size();
        }
        _targetPos_Mesh = _hellDiver->GetMesh()->GetComponentTransform().InverseTransformPosition(_targetPos_World);
    }
    else
    {
        FilteredAimWorld.Reset();
    }

    if (bHasWeaponAimData)
    {
        // 기존 조준 릭과 최종 C++ 노드의 진입 조건은 각각 계산한다. 일반 엎드림은 네 방향 Aim Offset을 사용한다.
        // 닷지는 C++ 노드에서 총구와 그립을 보정하고, BodyUp을 0으로 전달해 몸통 기울기를 클립에 맡긴다.
        if (bUseSpineForCurrentPose)
        {
            // 기존 조준 Control Rig가 먼저 오른팔을 수정하면 새 솔버도 이미 꺾인 포즈를 받는다.
            _aimRigBlendProgress = _aimRigAlpha = 0.f;
        }
        else
        {
            const bool bLegacyRig = bCanAimWeapon && _isFocusing && !_isRolling && !bIsProne && bAimInput;
            _aimRigAlpha = BlendAimAlpha(_aimRigBlendProgress, bLegacyRig);
        }
        _upperBodyAimAlpha = BlendAimAlpha(_upperBodyAimBlendProgress, bDodgeAim || bUprightAim || bProneAim);
    }
    else
    {
        // The weapon transform is no longer usable, including during the fade.
        _aimRigBlendProgress = _upperBodyAimBlendProgress = 0.f;
        _aimRigAlpha = _upperBodyAimAlpha = 0.f;
    }

    const UCharacterMovementComponent* Movement = _hellDiver->GetCharacterMovement();
    const bool bCanUseHipMoveGrip = bUseAnimGraphLeftHandIK && bUseSpineForCurrentPose && bCanAimWeapon
        && !_isReloading && _useLeftHand && _hasValidLeftHandIKTarget && Movement && Movement->IsMovingOnGround();
    // 힙 이동에서는 총구 조준을 끈 채, 최종 오른손 포즈를 기준으로 왼손만 총의 그립에 붙인다.
    const float HipMoveGripAlpha = bCanUseHipMoveGrip
        ? BlendAimAlpha(_hipMoveLeftHandIKBlendProgress, bFreeMoveWithoutAim) : 0.f;
    if (!bCanUseHipMoveGrip)
    {
        _hipMoveLeftHandIKBlendProgress = 0.f;
    }

    _upperBodyLeftHandAlpha = 0.f;
    _upperBodyLeftGripInHand = FTransform::Identity;
    if ((_upperBodyAimAlpha > 0.f || HipMoveGripAlpha > 0.f) && _hasValidLeftHandIKTarget && IsValid(gunMesh)
        && gunMesh->DoesSocketExist(_muzzleSocketName))
    {
        // 총기 기준 LeftGrip을 총구에 상대화한 뒤 hand_r 기준 총구 오프셋으로 옮긴다.
        // 후단 IK가 평가된 hand_r에 이 위치를 합성하므로 두 조준 모드의 최종 위치를 모두 따라간다.
        const FName GripSocket = gunMesh->DoesSocketExist(_leftGripSocketName) ? _leftGripSocketName : FName(TEXT("IK_left"));
        const FTransform GripInGun = gunMesh->GetSocketTransform(GripSocket, RTS_Component);
        const FTransform MuzzleInGun = gunMesh->GetSocketTransform(_muzzleSocketName, RTS_Component);
        const FTransform GripInHand = GripInGun.GetRelativeTransform(MuzzleInGun) * _weaponOffset;
        if (!GripInHand.ContainsNaN())
        {
            _upperBodyLeftGripInHand = GripInHand;
            _upperBodyLeftHandAlpha = _leftHandIKAlpha;
            // 최종 조준 뒤의 보정에 넘긴다. 앞단의 월드 좌표 IK가 동시에 손을 끌지 않게 한다.
            _leftHandIKAlpha = 0.f;
        }
    }
    // 서거나 앉아 조준으로 넘어갈수록 내부 솔버에 그립을 넘기고 후단 IK의 영향은 줄인다.
    // 엎드림과 닷지는 기존 후단 IK 가중치를 사용한다. 두 경우 모두 손 해제 커브를 적용한다.
    const float PostAimGripWeight = bUseExternalLeftHandIK
        ? _upperBodyAimAlpha : HipMoveGripAlpha * (1.f - _upperBodyAimAlpha);
    PostAimLeftHandIKAlpha = PostAimGripWeight * _upperBodyLeftHandAlpha;

    const FTransform MeshWorld = _hellDiver->GetMesh()->GetComponentTransform();
    const bool bProne = _characterState == ECharacterState::Proning;
    // 직립 자세의 Foot Placement와 엎드림 릭이 동시에 골반을 보정하지 않도록 한다.
    // 이 값은 Foot Placement에만 연결되어 있다. 다음 Leg IK의 강도는 별개다.
    GroundFootPlacementAlpha = bProne || _bIsOnAir ? 0.f : 1.f;

    // 캡슐의 경사 정보만으로는 몸 전체의 지면 접촉 위치를 정하기 어렵다.
    // 애님 인스턴스는 지면 기준점과 법선 및 접촉 가중치를 계산한다.
    // 이 값은 뒤쪽 AnimGraph의 Control Rig에서 지면 접촉 보정에 사용한다.
    const bool bHasFloor = Movement->IsMovingOnGround() && Movement->CurrentFloor.IsWalkableFloor();
    if (bHasFloor)
    {
        ProneFloorReference = MeshWorld.InverseTransformPosition(Movement->CurrentFloor.HitResult.ImpactPoint);
        ProneGroundUp = MeshWorld.InverseTransformVectorNoScale(FVector::UpVector).GetSafeNormal();
    }
    // 이동 속도에서 지면 접촉 블렌드의 범위를 결정한다. 정지 판정은 4 cm/s를 기준으로 한다.
    float ContactTarget = 0.f;
    if (bProne && bHasFloor && _lifeState == ELifeState::Alive)
    {
        if (_isRolling && _hellDiver->HasDodgeLanded())
        {
            // 착지 포즈가 진행되는 동안 골반과 가슴의 지면 샘플을 천천히 반영한다.
            ContactTarget = .8f * FMath::SmoothStep(0.f, .16f, DodgeContactTime);
        }
        else if (!_isRolling && !_bMotionChanging)
        {
            // 기어갈 때의 체중 이동은 클립에 맡는다. 공통 몸통 보정은 약하게 적용한다.
            ContactTarget = bProneCrawling ? .30f : Movement->Velocity.SizeSquared2D() <= FMath::Square(4.f) ? 1.f : 0.f;
        }
    }
    // 바닥이 없으면 이전 바닥 위치를 공중 포즈에 남기지 않는다.
    ProneGroundContactAlpha = bHasFloor
        ? FMath::FInterpConstantTo(ProneGroundContactAlpha, ContactTarget, DeltaSeconds, 8.f)
        : 0.f;

    _aimBodyForwardMesh = MeshWorld.InverseTransformVectorNoScale(_hellDiver->GetActorForwardVector()).GetSafeNormal();
    // Dodge clips own the spine and torso roll. The final solver still corrects the gun and grip.
    _aimBodyUpMesh = (_isRolling || bIsProne) ? FVector::ZeroVector
        : MeshWorld.InverseTransformVectorNoScale(_hellDiver->GetActorUpVector()).GetSafeNormal();
	DrawDebugs();
}

bool UHellDiverAnimInstance::TryGetAimOffsetAngles(CharacterAimMath::FAimAngles& OutAngles) const
{
    if (!UnarmedLookLocalRotation.IsSet())
    {
        return Super::TryGetAimOffsetAngles(OutAngles);
    }

    const FRotator& Look = UnarmedLookLocalRotation.GetValue();
    OutAngles.Yaw = static_cast<float>(Look.Yaw);
    OutAngles.Pitch = static_cast<float>(Look.Pitch);
    return true;
}

bool UHellDiverAnimInstance::ShouldLimitPostMoveAim() const
{
    APlayerCharacter* Player = Cast<APlayerCharacter>(TryGetPawnOwner());
    UHellDiverStateComponent* State = IsValid(Player) ? Player->GetStateComponent() : nullptr;
    if (!IsValid(State) || State->IsRolling())
    {
        return false;
    }

    const ECharacterState Stance = State->GetCharacterState();
    // 정지 후 회전이 예약된 시점부터 루트 오프셋이 풀릴 때까지 조준 보정의 영향을 줄인다.
    const bool bSettlingRootYaw = bBlendOutIdleRootYaw && FMath::Abs(_rootYawOffset) > .5f && !State->IsMoving();
    return (Stance == ECharacterState::Standing || Stance == ECharacterState::Crouching)
        && (Player->HasPendingStopTurn() || bSettlingRootYaw);
}

void UHellDiverAnimInstance::ResetRuntimeSnapshot()
{
    PostMoveAimGuard = 0.f;
    StableADSUpperBodyWeight = 0.f;
    bStabilizeAimTurnRoot = false;
    PreviousAimTurnCurve.Reset();
    PostAimLeftHandIKAlpha = 0.f;
    _hipMoveLeftHandIKBlendProgress = 0.f;
    for (FAnimNode_UpperBodyAim* Node : UpperBodyAimNodes)
    {
        Node->SetPostMoveAimGuard(0.f);
        Node->SetUseSpineAim(false);
        Node->SetAllowResidualArmAim(false);
        Node->SetUseExternalLeftHandIK(false);
        Node->SetAimTurnStabilization(false, false);
    }
    ProneGroundContactAlpha = 0.f;
    ProneFloorReference = FVector::ZeroVector;
    ProneGroundUp = FVector::UpVector;
    GroundFootPlacementAlpha = 1.f;
    bBlendOutIdleRootYaw = false;
    _actionAimAlpha = false;
    _actionAimBlendProgress = _aimRigBlendProgress = _upperBodyAimBlendProgress = 0.f;
    _blendedActionAimAlpha = 0.f;
    FilteredAimWorld.Reset();
    UnarmedLookLocalRotation.Reset();
	_aimRigAlpha = 0.f;
    _upperBodyAimAlpha = 0.f;
    _upperBodyLeftHandAlpha = 0.f;
    _upperBodyLeftGripInHand = FTransform::Identity;
    _aimBodyForwardMesh = FVector(0,1,0);
    _aimBodyUpMesh = FVector::UpVector;
	_refreshWeaponOffsetOnNextUpdate = false;
	_curWeapon = nullptr;
	_characterState = ECharacterState::Standing;
	_actionState = EActionState::None;
	_weaponState = EWeaponType::None;
	_lifeState = ELifeState::Alive;
	_isFiring = false;
	_isReloading = false;
	_isRolling = false;
    DodgePoseDirection = ELocomotionDirections::Forward;
    bHasDodgeVisualPose = false;
    DodgeViewYaw = DodgeTravelAngle = DodgeVisualYaw = 0.f;
    DodgeAscentPhase = DodgeDescentTime = DodgeContactTime = 0.f;
	_isFocusing = false;
	_isAiming = false;
	_useLeftHand = false;
	_useLeftHandIk = false;
	_useFocusing = false;
	_changeWeapon = false;
	_curEquipIndex = 0;
	_focusRotate = FRotator::ZeroRotator;
	_focusAlpha = 0.f;
	_weaponOffset = FTransform::Identity;
	_bUseAim = false;
	_leftHandTrans = FTransform::Identity;
	_muzzleTrans = FTransform::Identity;
	_muzzleTrans_Relation = FTransform::Identity;
	_jointTargetLoc = FVector::ZeroVector;
	_currentMoveState.Empty();
	_currentLookState.Empty();
}

void UHellDiverAnimInstance::UpdateLeftHandIKSnapshot()
{
	// Called only from NativeInitialize/NativeUpdateAnimation on the game thread.
	_leftHandIKTargetWorld = FVector::ZeroVector;
	_leftHandIKAlpha = 0.f;
	_hasValidLeftHandIKTarget = false;

	USkeletalMeshComponent* characterMesh = GetSkelMeshComponent();
	if (IsValid(characterMesh))
	{
		const FVector fallbackWorld = characterMesh->DoesSocketExist(TEXT("hand_l"))
			? characterMesh->GetSocketLocation(TEXT("hand_l"))
			: characterMesh->GetComponentLocation();
		if (!fallbackWorld.ContainsNaN())
		{
			_leftHandIKTargetWorld = fallbackWorld;
		}
	}

	USkeletalMeshComponent* gunMesh = IsValid(_curWeapon) ? _curWeapon->GetMesh() : nullptr;
	const FName LegacyGripSocket(TEXT("IK_left"));
	const FName SnapshotSocket = IsValid(gunMesh) && gunMesh->DoesSocketExist(LegacyGripSocket)
		? LegacyGripSocket : _leftGripSocketName;
	if (IsValid(_hellDiver) && IsValid(gunMesh) && gunMesh->DoesSocketExist(SnapshotSocket))
	{
		const FVector targetWorld = gunMesh->GetSocketLocation(SnapshotSocket);
		if (!targetWorld.ContainsNaN())
		{
			_leftHandIKTargetWorld = targetWorld;
			_hasValidLeftHandIKTarget = true;
			// Preserve the existing animated release/reacquisition curve.
			const float disableLeftHandIK = GetCurveValue(TEXT("DisableLeftHandIK"));
			const float curveAlpha = FMath::IsFinite(disableLeftHandIK)
				? FMath::Clamp(1.f - disableLeftHandIK, 0.f, 1.f) : 0.f;
			_leftHandIKAlpha = _useLeftHand ? curveAlpha : 0.f;
		}
	}

	// Keep the eligibility flag separate from the left-hand release weight.
}

void UHellDiverAnimInstance::GetCurrentMoveNode()
{
	const int32 moveIndex = GetStateMachineIndex(TEXT("Move"));
	const int32 lookIndex = GetStateMachineIndex(TEXT("Look"));
	FString temp1 = moveIndex != INDEX_NONE ? GetCurrentStateName(moveIndex).ToString() : FString();
	FString temp2 = lookIndex != INDEX_NONE ? GetCurrentStateName(lookIndex).ToString() : FString();
	MoveStateChanged(temp1);
	LookStateChanged(temp2);
}

void UHellDiverAnimInstance::AnimNotify_Reload()
{
	UE_LOG(LogTemp, Log, TEXT("ReloadNotify"));
	if (IsValid(_hellDiver))
	{
		if (AGunBase* gun = _hellDiver->GetEquippedGun(); IsValid(gun))
		{
			gun->OnReloadSectionEnded();
		}
	}
}

void UHellDiverAnimInstance::AnimNotify_FootStep()
{
	
	if (AHellDiver* Diver = Cast<AHellDiver>(TryGetPawnOwner()))
	{
		Diver->ReportMovementNoise(false);
	}

}

void UHellDiverAnimInstance::SetWeaponOffset(FTransform offset,bool useAim)
{
	// An explicit holster/disable event must win over deferred initialization.
	_refreshWeaponOffsetOnNextUpdate = false;
	_weaponOffsetExplicitlyDisabled = !useAim;
	_bUseAim = useAim;

	_weaponOffset = offset;


}

bool UHellDiverAnimInstance::MoveStateChanged(FString curState)
{
	if (_currentMoveState==curState)
	{
		return false;
	}

	UE_LOG(LogTemp, Error, TEXT("Move : %s"), *curState);
	_currentMoveState = curState;
	if (_moveChanged.IsBound())
	{
		//상태 변화가 생겼을떄 브로드캐스트
		_moveChanged.Broadcast(curState);
	}
	return true;

}

bool UHellDiverAnimInstance::LookStateChanged(FString curState)
{
	if (_currentLookState == curState)
	{
		return false;
	}

	UE_LOG(LogTemp, Error, TEXT("Look : %s"), *curState);
	_currentLookState = curState;
	if (_lookChanged.IsBound())
	{
		_lookChanged.Broadcast(curState);
	}
	return true;
}

void UHellDiverAnimInstance::AimFocus(float DeltaSeconds)
{
	
	if(_useFocusing)
	{
		FRotator temp = _hellDiver->Focusing();
		double dot = temp.Roll;
		temp.Roll = 0.0f;
		_focusRotate += temp * DeltaSeconds * _rotateSpeed * dot;
		_focusAlpha = FMath::Clamp(_focusAlpha + _focusSpeed * DeltaSeconds, 0, 1);
	}
	else
	{
		// 부드럽게 원래 자세로 돌아감
		_focusRotate = FMath::RInterpTo(_focusRotate, FRotator::ZeroRotator, DeltaSeconds, _rotateSpeed);

		_focusAlpha = FMath::Clamp(_focusAlpha - _focusSpeed * DeltaSeconds, 0, 1);

	}
}

bool UHellDiverAnimInstance::IsStableState_Move()
{

	if (_currentMoveState == "Sprinting")
		return true;
	if (_currentLookState == "Crouching")
		return true;
	if (_currentMoveState == "Standing")
		return true;
	if (_currentLookState == "Proning")
		return true;
	return false;
}

bool UHellDiverAnimInstance::IsStableState_Look()
{
	if(_currentLookState=="UnArmed")
		return true;
	if (_currentLookState == "Gun")
		return true;
	return false;
}

bool UHellDiverAnimInstance::IsUsingLeftHand()
{
	auto gun=_curWeapon;
	_useLeftHand = false;

	if (_lifeState != ELifeState::Alive)
		return false;
	if (_characterState == ECharacterState::Knockdown)
		return false;
	if (_actionState != EActionState::None)
		return false;
	if (_isActing)
		return false;
	if (!IsValid(gun))
		return false;
	if (_weaponState!=EWeaponType::Gun)
	{
		return false;
	}
	_useLeftHand = true;
	return true;
}

bool UHellDiverAnimInstance::IsUsingFocusing()
{
	_useFocusing = false;
	if (!IsValid(_hellDiver) || !IsValid(_hellDiver->GetStateComponent()))
		return false;
	if (_lifeState != ELifeState::Alive)
		return false;
	if (_characterState == ECharacterState::Knockdown)
		return false;
	if (_actionState != EActionState::None)
		return false;
	if (_isActing)
		return false;
	if (_hellDiver->GetStateComponent()->IsWeaponChanging())
		return false;
	if (!_isFocusing && IsMoving())
		return false;
	if (IsStableState_Look() == false)
		return false;
	if (_isReloading)
		return false;
	_useFocusing = true;
	return true;
}

void UHellDiverAnimInstance::CheckEquipChange(uint8 index)
{
	if (_curEquipIndex == index)
	{
		_changeWeapon = false;
		return;
	}
	_changeWeapon = true;
	_curEquipIndex = index;

}


//캐릭터의 메시가 돌아가게되는 60도마다의 turnleft나 turnright때 이전 로테이션에서의 에임오프셋때문에 조준이 튄다. 즉 에임오프셋에 메시의 로테이션이 관여해야한다.
//기존은 메시의 z와 y축을 기준으로 평면에 정면과 목표선을 투영해 각도를 판단했었다.
//0. 이전 yaw pitch를 구함
//1. 우선 기본적인 에임오프셋을 구함.
//2. 총구의 forward와 목표선의 필요한 추가적인 yaw와 pitch를 구함.(중요한건 이 값은 시간에따라 계속 변동될것이라는것.
//3. 우선 이 둘을 합산하여 목표 값을 찾아본다. 그리고 이전 yaw pitch에서 lerp시킨다.
//3. 이전 yaw와 이전 로테이션의 변화도 가지고있어보자. 그리고 이전로테이션과 지금의 로테이션의 변화를 가산해야할 값에 추가해놓는것이다 그러면 자연스러운 로테이션변화가 가능할것같다.
// 메시가 아닌 액터의 로테이션이다
void UHellDiverAnimInstance::GetAimOffset(float deltaTime)
{
	float actorYaw = _hellDiver->GetActorRotation().Yaw;
	float yawChange = FMath::FindDeltaAngleDegrees( _prevActorYaw, actorYaw);
	_prevActorYaw = actorYaw;

	CalcYaw();
	CalcPitch();

	if (_weaponState != EWeaponType::Gun || _hellDiver->GetEquippedGun() == nullptr||_isActing||_isMoving&&!_isFocusing||!(_isFiring||_isFocusing))
	{
		_addYaw = 0.f;
		_addPitch = 0.f;
	}
	else
	{
		float prevAddYaw = _addYaw;
		float prevAddPitch = _addPitch;
		CalcAimYaw(deltaTime);
		CalcAimPitch(deltaTime);

		float interpSpeed = 50.f;

		_addYaw = FMath::FInterpTo(prevAddYaw, _addYaw, deltaTime,interpSpeed );
		_addPitch = FMath::FInterpTo(prevAddPitch, _addPitch, deltaTime, interpSpeed);
	}

	// 4. 최종 값 계산 (이전과 동일)
	_finalYaw = FMath::Clamp(_yaw + _addYaw - yawChange, -100.f, 100.f);
	_finalPitch = FMath::Clamp(_pitch + _addPitch, -130.f, 130.f);
}

void UHellDiverAnimInstance::CalcYaw()
{
	if (!_hellDiver)
	{
		auto pawn = TryGetPawnOwner();
		if (pawn) _hellDiver = Cast<AHellDiver>(pawn);
	}
	if (!_hellDiver) return;

	USkeletalMeshComponent* mesh = _hellDiver->GetMesh();
	if (!mesh) return;

	FTransform spineTransform = mesh->GetSocketTransform(TEXT("root"), RTS_World);
	FVector spineUp = spineTransform.GetUnitAxis(EAxis::Z).GetSafeNormal();
	FVector spineRight = spineTransform.GetUnitAxis(EAxis::X).GetSafeNormal();
	FVector spineFwd = spineTransform.GetUnitAxis(EAxis::Y).GetSafeNormal();

	FTransform aimTransform = mesh->GetSocketTransform(TEXT("spine_03"), RTS_World);
	FTransform temp = spineTransform;
	temp.SetLocation(aimTransform.GetLocation());

	FVector controlForward = (_targetPos_Mesh - aimTransform.GetLocation()).GetSafeNormal();
	FVector charForward = spineFwd.GetSafeNormal();

	charForward = FVector::VectorPlaneProject(charForward, spineUp).GetSafeNormal();
	controlForward = FVector::VectorPlaneProject(controlForward, spineUp).GetSafeNormal();

	float dot = FVector::DotProduct(charForward, controlForward);
	float angleInDegree = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(dot, -1.0f, 1.0f)));
	FVector crossProduct = FVector::CrossProduct(charForward, controlForward);
	float directionSign = FVector::DotProduct(crossProduct, spineUp);
	float signedAngle = angleInDegree * FMath::Sign(directionSign);
	_yaw = signedAngle;
}

void UHellDiverAnimInstance::CalcPitch()
{
	if (!_hellDiver)
	{
		auto pawn = TryGetPawnOwner();
		if (pawn) _hellDiver = Cast<AHellDiver>(pawn);
	}
	if (!_hellDiver) return;

	USkeletalMeshComponent* mesh = _hellDiver->GetMesh();
	if (!mesh) return;

	FTransform spineTransform = mesh->GetSocketTransform(TEXT("root"), RTS_World);
	FVector spineUp = spineTransform.GetUnitAxis(EAxis::Z).GetSafeNormal();
	FVector spineRight = spineTransform.GetUnitAxis(EAxis::X).GetSafeNormal();
	FVector spineFwd = spineTransform.GetUnitAxis(EAxis::Y).GetSafeNormal();

	FTransform aimTransform = mesh->GetSocketTransform(TEXT("spine_03"), RTS_World);
	FTransform temp = spineTransform;
	temp.SetLocation(aimTransform.GetLocation());

	FVector controlForward = (_targetPos_Mesh - aimTransform.GetLocation()).GetSafeNormal();
	FVector charForward = spineFwd.GetSafeNormal();

	charForward = FVector::VectorPlaneProject(charForward, spineRight).GetSafeNormal();
	controlForward = FVector::VectorPlaneProject(controlForward, spineRight).GetSafeNormal();

	float dot = FVector::DotProduct(charForward, controlForward);
	float angleInDegree = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(dot, -1.0f, 1.0f)));
	FVector crossProduct = FVector::CrossProduct(charForward, controlForward);
	float directionSign = FVector::DotProduct(crossProduct, spineRight);
	float signedAngle = angleInDegree * FMath::Sign(directionSign);
	_pitch = signedAngle;
}

void UHellDiverAnimInstance::CalcAimPitch(float deltaTime)
{
	if (!_hellDiver)
	{
		auto pawn = TryGetPawnOwner();
		if (pawn) _hellDiver = Cast<AHellDiver>(pawn);
	}
	if (!_hellDiver) return;

	USkeletalMeshComponent* mesh = _hellDiver->GetMesh();
	if (!mesh) return;

	FTransform gunTrans = _curWeapon->GetMuzzleTrans();
	FTransform spineTransform = mesh->GetSocketTransform(TEXT("root"), RTS_World);

	FVector spineUp = spineTransform.GetUnitAxis(EAxis::Z).GetSafeNormal();
	FVector spineRight = spineTransform.GetUnitAxis(EAxis::X).GetSafeNormal();

	FVector charForward = gunTrans.GetRotation().Vector().GetSafeNormal();
	FVector controlForward = (_targetPos_Mesh - gunTrans.GetLocation()).GetSafeNormal();

	charForward = FVector::VectorPlaneProject(charForward, spineRight).GetSafeNormal();
	controlForward = FVector::VectorPlaneProject(controlForward, spineRight).GetSafeNormal();

	float dot = FVector::DotProduct(charForward, controlForward);
	if (dot > 0.9999f) return;

	float angleInDegree = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(dot, -1.0f, 1.0f)));
	FVector crossProduct = FVector::CrossProduct(charForward, controlForward);
	float directionSign = FVector::DotProduct(crossProduct, spineRight);
	float signedAngle =  FMath::Sign(directionSign);

	_addPitch += signedAngle * 100.f * (1.1 - dot) * (1.1 - dot);
	_addPitch = FMath::Clamp(_addPitch, -45.f, 45.f);
}

void UHellDiverAnimInstance::CalcAimYaw(float deltaTime)
{
	if (!_hellDiver)
	{
		auto pawn = TryGetPawnOwner();
		if (pawn) _hellDiver = Cast<AHellDiver>(pawn);
	}
	if (!_hellDiver) return;

	USkeletalMeshComponent* mesh = _hellDiver->GetMesh();
	if (!mesh) return;

	FTransform gunTrans = _curWeapon->GetMuzzleTrans();
	FTransform spineTransform = mesh->GetSocketTransform(TEXT("root"), RTS_World);

	FVector spineUp = spineTransform.GetUnitAxis(EAxis::Z).GetSafeNormal();
	FVector spineRight = spineTransform.GetUnitAxis(EAxis::X).GetSafeNormal();

	FVector charForward = gunTrans.GetRotation().Vector().GetSafeNormal();
	FVector controlForward = (_targetPos_Mesh - gunTrans.GetLocation()).GetSafeNormal();

	charForward = FVector::VectorPlaneProject(charForward, spineUp).GetSafeNormal();
	controlForward = FVector::VectorPlaneProject(controlForward, spineUp).GetSafeNormal();

	float dot = FVector::DotProduct(charForward, controlForward);
	if (dot > 0.9999f) return;

	float angleInDegree = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(dot, -1.0f, 1.0f)));
	FVector crossProduct = FVector::CrossProduct(charForward, controlForward);
	float directionSign = FVector::DotProduct(crossProduct, spineUp);
	float signedAngle =  FMath::Sign(directionSign);

	_addYaw += signedAngle * 100.f * (1.1 - dot) * (1.1 - dot);
	_addYaw = FMath::Clamp(_addYaw, -45.f, 45.f);
}

void UHellDiverAnimInstance::DrawDebugs()
{
	if (!IsValid(_pawn) || !IsValid(_hellDiver) || !_pawn->GetController() || !GetWorld())
		return;
	USkeletalMeshComponent* mesh = _hellDiver->GetMesh();
	if (!mesh) return;
	FTransform handTransform = mesh->GetSocketTransform(TEXT("hand_r"), RTS_World);
	FTransform muzzleTransform = _weaponOffset * handTransform;
	DrawDebugLine(GetWorld(), handTransform.GetLocation(), muzzleTransform.GetLocation(), FColor::Red);

	FVector muzzleEnd = muzzleTransform.GetLocation() + muzzleTransform.GetUnitAxis(EAxis::X) * 100.f;
	DrawDebugLine(GetWorld(),  muzzleTransform.GetLocation(), muzzleEnd, FColor::Green);


		DrawDebugSphere(
			GetWorld(),
			_targetPos_Mesh,          // 우리가 눈으로 확인할 그 문제의 타겟 좌표!
			15.0f,              // 구의 크기 (반지름)
			12,                 // 구의 디테일 (세그먼트 수)
			FColor::Red,        // 색상 (눈에 띄는 빨간색 추천)
			false,              // 영구 지속 여부 (매 프레임 업데이트 할 것이므로 false)
			-1.0f,              // 화면에 유지되는 시간 (-1.0f로 두면 한 프레임만 보이고 사라집니다)
			0,                  // Depth Priority (0이면 물체에 가려지고, 1이상이면 벽을 뚫고 보입니다)
			2.0f                // 선 두께
		);
	


}

bool UHellDiverAnimInstance::SetLeftHandLocation(FVector inHandLocation)
{
	return false;
}
