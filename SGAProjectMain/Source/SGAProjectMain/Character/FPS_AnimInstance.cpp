// Fill out your copyright notice in the Description page of Project Settings.


#include "FPS_AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "GameFramework/Pawn.h"

void UFPS_AnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
    Super::NativeUpdateAnimation(DeltaSeconds);

    const APawn* Pawn = TryGetPawnOwner();
    GroundSpeed = IsValid(Pawn) ? Pawn->GetVelocity().Size2D() : 0.f;
    const float RecoveryTime = FMath::Max(RecoilRecoveryTime, 0.01f);
    RecoilAlpha = FMath::FInterpConstantTo(RecoilAlpha, 0.f, DeltaSeconds, 1.f / RecoveryTime);
}

void UFPS_AnimInstance::NativeUninitializeAnimation()
{
    bHasWeapon = bIsAiming = bIsFiring = bIsReloading = bIsWeaponChanging = false;
    GroundSpeed = RecoilAlpha = 0.f;
    Super::NativeUninitializeAnimation();
}

bool UFPS_AnimInstance::PlayFPSMontage(UAnimMontage* Montage, float PlayRate, FName StartSection)
{
    if (!IsValid(Montage) || !FMath::IsFinite(PlayRate) || PlayRate <= 0.f
        || (!StartSection.IsNone() && !Montage->IsValidSectionName(StartSection)))
    {
        return false;
    }

    if (Montage_Play(Montage, PlayRate, EMontagePlayReturnType::MontageLength, 0.f, false) <= 0.f)
    {
        return false;
    }

    if (!StartSection.IsNone())
    {
        Montage_JumpToSection(StartSection, Montage);
    }
    return true;
}

void UFPS_AnimInstance::StopFPSMontage(UAnimMontage* Montage, float BlendOutTime)
{
    if (IsValid(Montage))
    {
        Montage_Stop(FMath::Max(0.f, BlendOutTime), Montage);
    }
}

void UFPS_AnimInstance::NotifyShotFired()
{
    RecoilAlpha = 1.f;
    OnShotFired();
}

void UFPS_AnimInstance::SetReloading(bool bNewReloading)
{
    if (bIsReloading == bNewReloading)
    {
        return;
    }

    bIsReloading = bNewReloading;
    if (bIsReloading)
    {
        OnReloadStarted();
    }
    else
    {
        OnReloadEnded();
    }
}
