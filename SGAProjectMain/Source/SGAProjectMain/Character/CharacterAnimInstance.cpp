// Fill out your copyright notice in the Description page of Project Settings.


#include "CharacterAnimInstance.h"
#include "CharacterAimMath.h"

#include "CharacterBase.h"
#include "PlayerCharacter.h"
#include "CharacterStateComponent.h"
#include "Enemy/Enemy.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/PlayerController.h"
#include "HellDiver/HellDiverStateComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PawnMovementComponent.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimExecutionContext.h"


#include "KismetAnimationLibrary.h"

UCharacterAnimInstance::UCharacterAnimInstance()
{
}

void UCharacterAnimInstance::NativeInitializeAnimation()
{
	Super::NativeInitializeAnimation();


	_pawn = Cast<ACharacterBase>(TryGetPawnOwner());
	_hasLocationSnapshot = false;
	_proneSector = 0;
	_pronePoseDirection = ELocomotionDirections::Forward;
	_stanceTransitionSource = _currentState;
	_hasAimSnapshot = false;
	_hasObservedActorYaw = false;
	_hasValidAimDirection = false;
	_observedActorYawDelta = 0.f;
	_aimYawFullRange = 0.f;
    _stanceTransitionRequested = false;
    _stanceTransitionComplete = false;
    _stanceTransitionRequestId = 0;
    _stanceTransitionPlaying = false;
    _stanceTransitionEvaluated = false;

}

void UCharacterAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);

	ACharacterBase* currentOwner = Cast<ACharacterBase>(TryGetPawnOwner());
	if (!IsValid(currentOwner)) currentOwner = nullptr;
	if (_pawn != currentOwner)
	{
		_pawn = currentOwner;
		EnemyGroundContactAlpha = 0.f;
		_hasLocationSnapshot = false;
		_hasObservedActorYaw = false;
		_rootYawOffset = 0.f;
	}

    _stanceTransitionEvaluated = false;
    _stanceTransitionMoving = _pawn && _pawn->GetVelocity().SizeSquared2D() > 9.f;
    const auto* StanceState = _pawn ? Cast<UHellDiverStateComponent>(_pawn->GetStateComponent()) : nullptr;
    if (StanceState && StanceState->IsMotionChanging())
    {
        if (_stanceTransitionRequestId != StanceState->GetMotionChangeId())
        {
            _stanceTransitionRequestId = StanceState->GetMotionChangeId();
            _stanceTransitionRequested = true;
            _stanceTransitionComplete = false;
            _stanceTransitionPlaying = false;
            _stanceTransitionSource = StanceState->GetMotionChangeSource();
        }
    }
    else
    {
        _stanceTransitionRequested = false;
        if (_stanceTransitionPlaying) _stanceTransitionComplete = true;
        _stanceTransitionPlaying = false;
    }
	_hasAimSnapshot = false;
	_observedActorYawDelta = 0.f;
    const auto* Player = Cast<APlayerCharacter>(_pawn);
    IdleTurnRequestYaw = Player ? Player->GetIdleTurnRequestYaw() : 0.f;
	if (!_pawn)
	{
		_hasObservedActorYaw = false;
		_hasLocationSnapshot = false;
		_hasValidAimDirection = false;
	}

	if (_pawn)
	{
		_speed = _pawn->GetVelocity().Size();
		_isFalling = _pawn->GetMovementComponent()->IsFalling();

		_deltaAngle = _pawn->MyDeltaAngle();
		_isActing = _pawn->GetStateComponent()->IsActing();

		FRotator controlRotation = _pawn->GetControlRotation();
		FRotator actorRotation = _pawn->GetActorRotation();

		_moveRotation = UKismetAnimationLibrary::CalculateDirection(_pawn->GetVelocity(), actorRotation);

		_isTurnLeft = _pawn->_isTurnLeft;
		_isTurnRight = _pawn->_isTurnRight;
			
	}

	if (_pawn)
	{
		_characterVelocity = _pawn->GetCharacterMovement()->Velocity;
		
		_acceleration = _pawn->GetCharacterMovement()->GetCurrentAcceleration();
		

		const FVector currentLocation = _pawn->GetActorLocation();
		_lastFrameWorldLocation = _hasLocationSnapshot ? _worldLocation : currentLocation;
		_worldLocation = currentLocation;
		_hasLocationSnapshot = true;

		_worldRotation = _pawn->GetActorRotation();

		const float currentActorWorldYaw = static_cast<float>(_worldRotation.Yaw);
		_observedActorYawDelta = _hasObservedActorYaw
			? CharacterAimMath::CalculateActorYawDelta(_previousObservedActorYaw, currentActorWorldYaw)
			: 0.f;
		_previousObservedActorYaw = currentActorWorldYaw;
		_hasObservedActorYaw = true;
		//Å¸°ÙÀÌ ¹Ù¶óºÁ¾ßÇÒ À§Ä¡. ¿ùµå ÁÂÇ¥·Î ¿À°ÚÁö¸¸ ¾Ö´ÔÀÎ½ºÅÏ½º³ª ÄÁÆ®·Ñ¸¯¿¡¼­ ¾²·Á¸é ¸Þ½¬ ½ºÆäÀÌ½º·Î º¯È¯ÇØÁà¾ßÇÔ.
		_targetPos_World = _pawn->GetFocusingLoc();

		_targetPos_Mesh = _pawn->GetMesh()->GetComponentTransform().InverseTransformPosition(_targetPos_World);

		// Capture the bone position on the game thread; worker updates use values only.
		_aimOriginWorld = GetAimBone().GetLocation();
		_hasAimSnapshot = true;
		
		// _aimPitch retains its filtered result between animation updates.

		_incommingState = _pawn->GetStateComponent()->GetCharacterState();
		GetCharacterState(DeltaSeconds);

		if (_pawn->IsA<AEnemy>())
		{
			// Àû Control Rig´Â Áö¸é Å½»ö ³× ¹ø°ú ´Ù¸® IK¸¦ Æò°¡ÇÑ´Ù. Ã¹ ÇÃ·¹ÀÌ¾î ÄÁÆ®·Ñ·¯ÀÇ Pawn°ú °¡±î¿ï ¶§¸¸ °­µµ¸¦ ¿Ã¸°´Ù.
			// °ø°Ý¡¤ÇÇ°Ý ¸ùÅ¸ÁÖ, °øÁß ÀÌµ¿, Ç® ¹ÝÈ¯ ¶Ç´Â ¹°¸® ½Ã¹Ä·¹ÀÌ¼Ç ÁßÀÌ¸é ¿ø·¡ µ¿ÀÛ Æ÷Áî ÂÊÀ¸·Î º¹±ÍÇÑ´Ù.
			const UCharacterMovementComponent* Movement = _pawn->GetCharacterMovement();
			const APlayerController* Viewer = _pawn->GetWorld()->GetFirstPlayerController();
			const APawn* ViewPawn = Viewer ? Viewer->GetPawn() : nullptr;
			float TargetAlpha = 0.f;
			if (ViewPawn && Movement->IsMovingOnGround() && Movement->CurrentFloor.IsWalkableFloor()
				&& !_isActing && !IsAnyMontagePlaying() && !_pawn->IsHidden()
				&& !_pawn->GetMesh()->IsSimulatingPhysics())
			{
				const float Distance = FVector::Dist(_worldLocation, ViewPawn->GetActorLocation());
				// 22 m ¾È¿¡¼­´Â ÀüÃ¼ °­µµ´Ù. 22~32 m »çÀÌ¿¡¼­ ¼±ÇüÀ¸·Î ÁÙÀÌ°í, 32 mºÎÅÍ ¸ñÇ¥ °­µµ´Â 0ÀÌ´Ù.
				TargetAlpha = FMath::GetMappedRangeValueClamped(FVector2f(2200.f, 3200.f), FVector2f(1.f, 0.f), Distance);
				if (TargetAlpha > 0.f)
				{
					const FTransform& MeshWorld = _pawn->GetMesh()->GetComponentTransform();
					// ¸¯ÀÌ ¹Þ´Â ±âÁØ ¹Ù´ÚÁ¡°ú À§ ¹æÇâÀº ¸Þ½Ã °ø°£ÀÌ´Ù. ¹Ù´ÚÁ¡¿¡´Â À§Ä¡, ¹æÇâ¿¡´Â È¸Àü ¿ªº¯È¯À» ¾´´Ù.
					EnemyFloorReference = MeshWorld.InverseTransformPosition(Movement->CurrentFloor.HitResult.ImpactPoint);
					EnemyGroundUp = MeshWorld.InverseTransformVectorNoScale(FVector::UpVector).GetSafeNormal();
				}
			}
			// °Å¸®³ª Çàµ¿ ¶§¹®¿¡ º¸Á¤ÀÌ ²¨Áú ¶§µµ ¾à 0.125ÃÊ¿¡ °ÉÃÄ ±âÁ¸ Æ÷Áî·Î µ¹¾Æ°¡°Ô ÇÑ´Ù.
			EnemyGroundContactAlpha = FMath::FInterpConstantTo(EnemyGroundContactAlpha, TargetAlpha, DeltaSeconds, 8.f);
		}


	}
}

void UCharacterAnimInstance::NativePostEvaluateAnimation()
{
    Super::NativePostEvaluateAnimation();
    // Worker node callbacks report values only. Gameplay locks are changed here on the game thread.
    auto* State = _pawn ? Cast<UHellDiverStateComponent>(_pawn->GetStateComponent()) : nullptr;
    if (_stanceTransitionPlaying && (_stanceTransitionComplete || !_stanceTransitionEvaluated))
    {
        if (State) State->FinishMotionChange(_stanceTransitionRequestId);
        _stanceTransitionComplete = true;
        _stanceTransitionRequested = false;
        _stanceTransitionPlaying = false;
    }
}

void UCharacterAnimInstance::NativeThreadSafeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeThreadSafeUpdateAnimation(DeltaSeconds);


	GetVelocityData();
	GetAccelerationData();
	GetLocationData();
	GetRotationData(DeltaSeconds);
	UpdateOrientationData();
	UpdateRootYawOffset(DeltaSeconds);

}



float  UCharacterAnimInstance::PlayAnimMontage(UAnimMontage* animMontage, float playRate )
{
	if (!Montage_IsPlaying(animMontage))
	{
		return Montage_Play(animMontage,playRate);
	}
	return 0.0f;
}


void UCharacterAnimInstance::JumpToSection(int32 sectionIndex)
{
	FName sectionName = FName(*FString::Printf(TEXT("Section%d"), sectionIndex));
	Montage_JumpToSection(sectionName);
}

bool UCharacterAnimInstance::IsMoving()
{
	_isMoving= 0.1 <= (_vertical * _vertical + _horizontal * _horizontal);
	return _isMoving;
}

void UCharacterAnimInstance::AnimNotify_Attack()
{

}




UCharacterMovementComponent* UCharacterAnimInstance::GetCharacterMovement()
{
	return TryGetCBOwner()->GetCharacterMovement();
}

ACharacterBase* UCharacterAnimInstance::TryGetCBOwner()
{

	if (_pawn == nullptr)
	{

		_pawn = Cast<ACharacterBase>(TryGetPawnOwner());
	}
	return _pawn;
}

FTransform UCharacterAnimInstance::GetAimBone()
{
	if (TryGetCBOwner() == nullptr)
		return FTransform();

	// 1. ¸Þ½Ã ÄÄÆ÷³ÍÆ®°¡ À¯È¿ÇÑÁö ¸ÕÀú È®ÀÎÇÕ´Ï´Ù.
	if (TryGetCBOwner()->GetMesh())
	{
		// 2. º»ÀÇ ÀÎµ¦½º¸¦ °¡Á®¿É´Ï´Ù.
		int32 BoneIndex = _pawn->GetMesh()->GetBoneIndex(_aimBoneName);

		// 3. ÀÎµ¦½º°¡ INDEX_NONEÀÌ ¾Æ´Ï¶ó¸é À¯È¿ÇÑ º»ÀÔ´Ï´Ù.
		if (BoneIndex != INDEX_NONE)
		{

			return _pawn->GetMesh()->GetBoneTransform(_aimBoneName);
		}
		else
		{
			return _pawn->GetTransform();
		}
	}
	return TryGetCBOwner()->GetTransform();
}

void UCharacterAnimInstance::GetVelocityData()
{
	_characterVelocity2D = _characterVelocity * FVector(1.f, 1.f, 0.f);
}

void UCharacterAnimInstance::GetAccelerationData()
{
	_acceleration2D = _acceleration * FVector(1.f, 1.f, 0.f);

	_bIsAccelerating = !FMath::IsNearlyEqual(_acceleration2D.Size2D(), 0.f);
	

}

void UCharacterAnimInstance::GetLocationData()
{
	if (!_hasLocationSnapshot)
	{
		_deltaLocation = 0.f;
		return;
	}
	FVector temp = _worldLocation - _lastFrameWorldLocation;
	const float horizontalDistance = temp.Size2D();
	// Spawning and teleporting must not advance a distance-matched clip.
	_deltaLocation = FMath::IsFinite(horizontalDistance) && horizontalDistance < 1000.f
		? horizontalDistance : 0.f;
}

bool UCharacterAnimInstance::TryGetAimOffsetAngles(CharacterAimMath::FAimAngles& OutAngles) const
{
    return _hasAimSnapshot && CharacterAimMath::TryCalculateAimAngles(
        _aimOriginWorld, _targetPos_World, _worldRotation, OutAngles);
}

// È¸ÇÇ¿Í ÇÁ·Ð¿¡¼­¸¸ Ä«¸Þ¶óÀÇ ÀüÃ¼ Yaw ¹üÀ§¸¦ º¸°£ÇØ µÚÂÊÀ» º¸´Â Æ÷Áî ÀÔ·ÂÀ» ÀÒÁö ¾Ê°Ô ÇÑ´Ù.
void UCharacterAnimInstance::GetRotationData(float deltaTime)
{
	_lastFrameActorYaw = _actorYaw;
	_deltaActorYaw = _observedActorYawDelta;
	CharacterAimMath::FAimAngles aimAngles;
	_hasValidAimDirection = TryGetAimOffsetAngles(aimAngles);
	if (!_hasValidAimDirection)
	{
		return;
	}

	_aimYawFullRange = aimAngles.Yaw;
	// Dodge and prone use the full heading when the camera looks around the body.
	_actorYaw = _currentState == ECharacterState::Proning || IsDodgePoseActive()
		? CharacterAimMath::InterpolateFullAimYaw(_actorYaw, aimAngles.Yaw, deltaTime)
		: CharacterAimMath::InterpolateLimitedAimAngle(_actorYaw, aimAngles.Yaw, deltaTime);
	_aimPitch = CharacterAimMath::InterpolateLimitedAimAngle(_aimPitch, aimAngles.Pitch, deltaTime);

	// Pose selection and the additive AO consume the same filtered heading.
	const float proneHeading = _currentState == ECharacterState::Proning ? _actorYaw : _aimYawFullRange;
	_proneSector = CharacterAimMath::SelectProneSector(proneHeading, _proneSector);
	static const ELocomotionDirections directions[] = {
		ELocomotionDirections::Forward, ELocomotionDirections::Right,
		ELocomotionDirections::Backward, ELocomotionDirections::Left };
	_pronePoseDirection = directions[_proneSector];
	// Diagnostic only: do not feed residual coordinates to absolute-yaw AO assets.
	_proneResidualYaw = CharacterAimMath::CalculateProneResidualYaw(proneHeading, _proneSector);
}
void UCharacterAnimInstance::UpdateOrientationData()
{
	_lastFrameVelocityLocomotionDirection = _velocityLocomotionDirection;

	_velocityLocomotionAngle = CalculateDirection(_characterVelocity2D, _worldRotation);

	_velocityLocomotionAngleWithOffset= UKismetMathLibrary::NormalizeAxis(_velocityLocomotionAngle - _rootYawOffset);

	_accelerationLocomotionAngle = CalculateDirection(_acceleration2D, _worldRotation);

	_velocityLocomotionDirection = CalculateLocomotionDirection(_velocityLocomotionAngle, _velocityLocomotionDirection);
	_accelerationLocomotionDirection = CalculateLocomotionDirection(_accelerationLocomotionAngle, _accelerationLocomotionDirection);
}

ELocomotionDirections UCharacterAnimInstance::CalculateLocomotionDirection(float currentLocomotionAngle, ELocomotionDirections currentDirection, float backwardMin, float backwardMax, float forwardMin, float forwardMax, float deadZone)
{

	switch (currentDirection)
	{
	case ELocomotionDirections::Forward:
	{
		if (UKismetMathLibrary::InRange_FloatFloat(currentLocomotionAngle, forwardMin - deadZone, forwardMax + deadZone))
			return ELocomotionDirections::Forward;

	}
		break;
	case ELocomotionDirections::Backward:
	{
		if (currentLocomotionAngle > backwardMax - deadZone || currentLocomotionAngle < backwardMin + deadZone)
			return ELocomotionDirections::Backward;

	}
		break;
	case ELocomotionDirections::Right:
	{
		if (UKismetMathLibrary::InRange_FloatFloat(currentLocomotionAngle, forwardMax - deadZone, backwardMax + deadZone))
			return ELocomotionDirections::Right;

	}
		break;
	case ELocomotionDirections::Left:
	{
		if (UKismetMathLibrary::InRange_FloatFloat(currentLocomotionAngle, backwardMin - deadZone, forwardMin + deadZone))
			return ELocomotionDirections::Left;

	}
		break;
	default:
		break;
	}

	//¸®ÅÏÀÌ ¾È‰ç´Ù¸é »óÅÂ°¡ ¹Ù²ï°Í.

	if (currentLocomotionAngle > backwardMax  || currentLocomotionAngle < backwardMin )
		return ELocomotionDirections::Backward;
	if (UKismetMathLibrary::InRange_FloatFloat(currentLocomotionAngle, forwardMin , forwardMax ))
		return ELocomotionDirections::Forward;
	if(currentLocomotionAngle>0)
		return ELocomotionDirections::Right;

	return ELocomotionDirections::Left;



}

void UCharacterAnimInstance::UpdateStanceState()
{
	_lastFrameState = _currentState;
	if (_currentState != _incommingState)
	{
		_stanceTransitionSource = _currentState;
	}
	_currentState = _incommingState;
	_bIsStateChanged = _currentState != _lastFrameState;

}

void UCharacterAnimInstance::GetCharacterState(float deltaTime)
{
	//»óÅÂº¯È¯ ÀÌÀü ÇÁ·¹ÀÓ°ú »óÅÂ°¡ º¯È­ÇÏ¸é ¾Ë¼ö ÀÖÀ½. 
	//ÀÌÀüÇÁ·¹ÀÓÀÇ »óÅÂ¿Í ÀÌ¹ø¿¡µé¾î¿Â »óÅÂ, ÇöÀç»óÅÂ¸¦ °®°íÀÖÀ½. ºí·çÇÁ¸°Æ®¿¡¼­ cpp·Î ¿Å±â¸é¼­ ÀýÂ÷°¡ »ìÂ¦ ¹Ù²ð¼ö¹Û¿¡ ¾ø¾ú´Âµ¥ ±×°Í¶§¹®¿¡ ¹®Á¦°¡ »ý±æ¼ö ÀÖÀ½.
	//
	UpdateStanceState();



	_bIsOnAir = _pawn->GetCharacterMovement()->MovementMode == EMovementMode::MOVE_Falling;
	_bIsJumping = _bIsOnAir && _characterVelocity.Z > 0.f;
	_bIsFalling = _bIsOnAir && _characterVelocity.Z < 0.f;
	if (_bIsJumping)
	{
		//Todo : ÃÖ°íÁ¡ µµ´Þ ½Ã°£ ¼³Á¤. 0À¸·Î ³ª´©¸é ¾ÈµÇ´Âµ¥ ÀÌ°É ¾î¶»°Ô ¼³Á¤ÇØ¾ßÇÒ±î ¿¹¿ÜÃ³¸®½Ã ¾î¶»°Ô ÇØ¾ßÇÒ±î ÃÖ´ë°ªÀ¸·Î ÇØ¾ßÇÒ±î 0À¸·ÎÇØ¾ßÇÒ±î 
		float temp = _pawn->GetCharacterMovement()->GetGravityZ();
		if ( FMath::Abs(temp) > 0.1f)
		{
			_timeToJumpApex = UKismetMathLibrary::SafeDivide(_characterVelocity.Z, -temp);

		}
		else
		{
			//´ÙÀ½ ½ºÅ×ÀÌÆ®·Î³Ñ¾î°¡±âÀ§ÇÑ ÀÓ°èÄ¡º¸´Ù ³»·Á°¡Áö¸¸ ¾ÊÀ¸¸é ¹®Á¦°¡ ¾ø´Ù. 1·Î°íÁ¤ÇÏÀÚ.
			_timeToJumpApex = 1.f;
		}

	}
	else
	{
		_timeToJumpApex = 0.f;
	}

	if (_bIsFalling)
	{
		_timeFalling = _timeFalling + deltaTime;

	}
	else
	{
		if (_bIsJumping)
			_timeFalling = 0.f;
	}
	
		
}

// È¸ÇÇ¿Í ÇÁ·Ð¿¡¼­´Â Æ÷Áî°¡ ¸öÀÇ È¸ÀüÀ» ´ã´çÇÏ¹Ç·Î ¼­±â¿ë ·çÆ® Yaw ¿ÀÇÁ¼ÂÀ» 0À¸·Î Áö¿î´Ù.
void UCharacterAnimInstance::UpdateRootYawOffset(float deltaTime)
{
    if (!bStabilizeAimTurnRoot || _rootYawOffsetMode != ERootYawOffsetMode::Accumulate)
    {
        PreviousAimTurnCurve.Reset();
    }
	// The authored body pose supplies the roll while the dodge or prone is active.
	if (_currentState == ECharacterState::Proning || IsDodgePoseActive())
	{
		SetRootYawOffset(0.f);
		_rootYawOffsetSpringState.Reset();
		_rootYawOffsetMode = ERootYawOffsetMode::Hold;
		return;
	}
    if (bBlendOutIdleRootYaw)
    {
        _rootYawOffsetMode = ERootYawOffsetMode::BlendOut;
    }
	if (_rootYawOffsetMode == ERootYawOffsetMode::Accumulate)
	{
		SetRootYawOffset(_rootYawOffset + (_deltaActorYaw * -1));
	}
	if (_rootYawOffsetMode == ERootYawOffsetMode::BlendOut)
	{
		const float Goal = UKismetMathLibrary::FloatSpringInterp(_rootYawOffset, 0.f, _rootYawOffsetSpringState,
            100.f, 1.f, deltaTime, 1.f, 0.5f);
        if (bStabilizeAimTurnRoot)
        {
            // í„´ì—ì„œ ë¹ ì ¸ë‚˜ì˜¬ ë•Œ ë‚¨ì€ ì˜¤í”„ì…‹ì´ í•œ í”„ë ˆìž„ì— í’€ë¦¬ì§€ ì•Šê²Œ í•œë‹¤.
            const float RateLimited = FMath::FixedTurn(_rootYawOffset, Goal, CharacterAimMath::AimTurnRootYawRate * FMath::Max(0.f, deltaTime));
            if (FMath::Abs(FMath::FindDeltaAngleDegrees(RateLimited, Goal)) > KINDA_SMALL_NUMBER)
            {
                _rootYawOffsetSpringState.Reset();
            }
            SetRootYawOffset(RateLimited);
        }
        else
        {
            SetRootYawOffset(Goal);
        }
	}

	_rootYawOffsetMode = ERootYawOffsetMode::BlendOut;
}

void UCharacterAnimInstance::SetRootYawOffset(float angle)
{
	_rootYawOffset = UKismetMathLibrary::NormalizeAxis(angle);
}

void UCharacterAnimInstance::UpdateIdleState(const FAnimUpdateContext& Context, const FAnimNodeReference& Node)
{
    if (bBlendOutIdleRootYaw)
    {
        _rootYawOffsetMode = ERootYawOffsetMode::BlendOut;
        _turnYawCurveValue = _lastFrameTurnYawCurveValue = 0.f;
        PreviousAimTurnCurve.Reset();
        return;
    }
	_rootYawOffsetMode = ERootYawOffsetMode::Accumulate;
    if (bStabilizeAimTurnRoot)
    {
        const float DeltaSeconds = Context.GetContext() ? Context.GetContext()->GetDeltaTime() : 0.f;
        const float Delta = CharacterAimMath::SampleAimTurnCurve(PreviousAimTurnCurve,
            GetCurveValue(TEXT("IsTurning")), GetCurveValue(TEXT("root_rotation_Z")), DeltaSeconds);
        SetRootYawOffset(CharacterAimMath::ConsumeTurnCurve(_rootYawOffset, Delta));
    }
    else
    {
        ProcessTurnYawCurve();
    }
}

void UCharacterAnimInstance::ProcessTurnYawCurve()
{
	_lastFrameTurnYawCurveValue = _turnYawCurveValue;
	const float turningWeight = GetCurveValue(TEXT("IsTurning"));
	if (_currentState == ECharacterState::Proning || turningWeight < 1.f)
	{
		_turnYawCurveValue = 0.f;
		_lastFrameTurnYawCurveValue = 0.f;
		return;
	}
	_turnYawCurveValue = GetCurveValue(TEXT("root_rotation_Z")) / turningWeight;
	if (!FMath::IsNearlyZero(_lastFrameTurnYawCurveValue))
	{
		// This callback can run on a worker. Movement owns the actor transform.
		SetRootYawOffset(CharacterAimMath::ConsumeTurnCurve(
			_rootYawOffset, _turnYawCurveValue - _lastFrameTurnYawCurveValue));
	}
}

void UCharacterAnimInstance::SetupPivotState(const FAnimUpdateContext& Context, const FAnimNodeReference& Node)
{
	_pivotAcceleration2D = _acceleration2D;
}

void UCharacterAnimInstance::SetupJumpApexPose(const FAnimUpdateContext& Context, const FAnimNodeReference& Node)
{
	_timeFalling = 0.f;
}

void UCharacterAnimInstance::SetupStateTransition(const FAnimUpdateContext& Context, const FAnimNodeReference& Node)
{



}

void UCharacterAnimInstance::FinishStateTransition(const FAnimUpdateContext& Context, const FAnimNodeReference& Node)
{
}

void UCharacterAnimInstance::RecieveGroundDistance(float dist) 
{
	_groundDistance = dist;
}

void UCharacterAnimInstance::RecieveCharacterStateChange(int32 n)
{
	if (n < 0 || n >= (int32)ECharacterState::MAX)
		return;
	_incommingState = (ECharacterState)n;
}
