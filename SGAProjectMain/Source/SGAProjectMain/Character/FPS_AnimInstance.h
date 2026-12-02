// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "FPS_AnimInstance.generated.h"

class UAnimMontage;

UCLASS()
class SGAPROJECTMAIN_API UFPS_AnimInstance : public UAnimInstance
{
	GENERATED_BODY()

public:
    virtual void NativeUpdateAnimation(float DeltaSeconds) override;
    virtual void NativeUninitializeAnimation() override;

    UFUNCTION(BlueprintCallable, Category = "Animation|First Person")
    bool PlayFPSMontage(UAnimMontage* Montage, float PlayRate = 1.f, FName StartSection = NAME_None);

    UFUNCTION(BlueprintCallable, Category = "Animation|First Person")
    void StopFPSMontage(UAnimMontage* Montage, float BlendOutTime = 0.1f);

protected:
    void NotifyShotFired();
    void SetReloading(bool bNewReloading);

    UFUNCTION(BlueprintImplementableEvent, Category = "Animation|First Person")
    void OnShotFired();

    UFUNCTION(BlueprintImplementableEvent, Category = "Animation|First Person")
    void OnReloadStarted();

    UFUNCTION(BlueprintImplementableEvent, Category = "Animation|First Person")
    void OnReloadEnded();

    UPROPERTY(Transient, BlueprintReadOnly, Category = "Animation|First Person")
    bool bHasWeapon = false;

    UPROPERTY(Transient, BlueprintReadOnly, Category = "Animation|First Person")
    bool bIsAiming = false;

    UPROPERTY(Transient, BlueprintReadOnly, Category = "Animation|First Person")
    bool bIsFiring = false;

    UPROPERTY(Transient, BlueprintReadOnly, Category = "Animation|First Person")
    bool bIsReloading = false;

    UPROPERTY(Transient, BlueprintReadOnly, Category = "Animation|First Person")
    bool bIsWeaponChanging = false;

    UPROPERTY(Transient, BlueprintReadOnly, Category = "Animation|First Person")
    float GroundSpeed = 0.f;

    // 화면 속 총과 팔의 반동을 블렌딩하는 값이다. 실제 탄도에는 영향을 주지 않는다.
    UPROPERTY(Transient, BlueprintReadOnly, Category = "Animation|First Person|Recoil")
    float RecoilAlpha = 0.f;

    UPROPERTY(EditDefaultsOnly, Category = "Animation|First Person|Recoil", meta = (ClampMin = "0.01", Units = "s"))
    float RecoilRecoveryTime = 0.12f;
};
