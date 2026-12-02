// Fill out your copyright notice in the Description page of Project Settings.


#include "HelldiverAnimLayerInstance.h"
#include "HellDiverAnimInstance.h"
#include "SequencePlayerLibrary.h"

void UHelldiverAnimLayerInstance::NativeInitializeAnimation()
{
    Super::NativeInitializeAnimation();

    _helldiverBaseAnimInst = Cast<UHellDiverAnimInstance>(GetBaseAnim());
}

void UHelldiverAnimLayerInstance::NativeUpdateAnimation(float DeltaSeconds)
{
    Super::NativeUpdateAnimation(DeltaSeconds);
    _helldiverBaseAnimInst = Cast<UHellDiverAnimInstance>(GetBaseAnim());
    bIsAiming = _helldiverBaseAnimInst && _helldiverBaseAnimInst->_isAiming;
    _actionAimAlpha = _helldiverBaseAnimInst ? _helldiverBaseAnimInst->_blendedActionAimAlpha : 1.f;

    const auto* Base = _helldiverBaseAnimInst;
    DodgeTravelAngle = Base ? Base->GetDodgeTravelAngle() : 0.f;
    DodgeVisualYaw = Base ? Base->GetDodgeVisualYaw() : 0.f;
    DodgeAscentPhase = Base ? Base->GetDodgeAscentPhase() : 0.f;
    // Preserve the cadence of the forward sequence while all directions share one normalized time.
    const float DescentLength = _dodgeLoopAnims.Forward ? _dodgeLoopAnims.Forward->GetPlayLength() : 1.f;
    const float ContactLength = _dodgeEndAnims.Forward ? _dodgeEndAnims.Forward->GetPlayLength() : 1.f;
    DodgeDescentPhase = Base ? FMath::Clamp(Base->GetDodgeDescentTime() / FMath::Max(DescentLength, UE_SMALL_NUMBER), 0.f, 1.f) : 0.f;
    DodgeContactPhase = Base ? FMath::Clamp(Base->GetDodgeContactTime() / FMath::Max(ContactLength, UE_SMALL_NUMBER), 0.f, 1.f) : 0.f;
}

bool UHelldiverAnimLayerInstance::ShouldStartIdleTurn() const
{
    return _helldiverBaseAnimInst && !FMath::IsNearlyZero(_helldiverBaseAnimInst->GetIdleTurnRequestYaw());
}

bool UHelldiverAnimLayerInstance::ShouldUseStanceAimOffset() const
{
    return _helldiverBaseAnimInst && (bIsAiming || _helldiverBaseAnimInst->GetCurrentState() == ECharacterState::Proning);
}

// 서기와 앉기 상체는 Hip 또는 Aim 기본 포즈를 선택하고 전용 시퀀스가 비면 기존 Idle 선택을 사용한다.
void UHelldiverAnimLayerInstance::UpperBodyOnUpdate(const FAnimUpdateContext& Context, const FAnimNodeReference& Node)
{
    auto* Base = _helldiverBaseAnimInst;
    if (!Base)
    {
        return;
    }

    // 비무장 이동은 현재 자세와 방향에 맞는 기존 Cycle로 팔 스윙을 재생한다.
    const bool bUsesUnarmedLocomotion = Base->_weaponState == EWeaponType::None
        || Base->_weaponState == EWeaponType::Grenade;
    if (bUsesUnarmedLocomotion && Base->_actionState == EActionState::None
        && Base->_characterVelocity2D.SizeSquared() > FMath::Square(1.0))
    {
        CycleOnUpdate(Context, Node);
        return;
    }

    // 사격 입력도 애셋의 준비 자세로 전환한다. ADS 카메라 상태와는 별도로 포즈만 선택한다.
    const bool bUseAimedReadyPose = bIsAiming || (Base->_isFiring && Base->_isFocusing);
    UAnimSequenceBase* Sequence;
    if (Base->_actionState == EActionState::Stratagem)
    {
        Sequence = _stratagemDefault;
    }
    else
    {

        switch (Base->GetCurrentState())
        {
        case ECharacterState::Crouching:
        {

            Sequence = bUseAimedReadyPose ? _aimCrouchDefault : _hipCrouchDefault;
            break;
        }
        case ECharacterState::Standing:
        case ECharacterState::Sprinting:
        {

            Sequence = bUseAimedReadyPose ? _aimStandDefault : _hipStandDefault;
            break;
        }
        default:
        {

            Sequence = nullptr;
            break;
        }
        }
    }

    if (!Sequence)
    {
        Sequence = SelectIdleAnimation(Base);
    }
    if (!Sequence)
    {
        return;
    }

    EAnimNodeReferenceConversionResult Result;
    auto Player = USequencePlayerLibrary::ConvertToSequencePlayer(Node, Result);
    if (Result == EAnimNodeReferenceConversionResult::Succeeded)
    {
        USequencePlayerLibrary::SetSequenceWithInertialBlending(Context, Player, Sequence, 0.2f);
    }
}
