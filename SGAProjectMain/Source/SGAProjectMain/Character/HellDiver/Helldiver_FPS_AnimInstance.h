// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "../FPS_AnimInstance.h"
#include "../../Data/GunDataTable.h"
#include "Helldiver_FPS_AnimInstance.generated.h"

class AGunBase;
class UGunFireComponent;

UCLASS()
class SGAPROJECTMAIN_API UHelldiver_FPS_AnimInstance : public UFPS_AnimInstance
{
	GENERATED_BODY()

public:
    virtual void NativeUpdateAnimation(float DeltaSeconds) override;
    virtual void NativeUninitializeAnimation() override;

protected:
    UFUNCTION(BlueprintImplementableEvent, Category = "Animation|First Person|Equipment")
    void OnEquippedWeaponChanged(AGunBase* NewWeapon);

    UPROPERTY(Transient, BlueprintReadOnly, Category = "Animation|First Person|Equipment")
    TObjectPtr<AGunBase> EquippedWeapon;

    UPROPERTY(Transient, BlueprintReadOnly, Category = "Animation|First Person|Equipment")
    int32 EquippedSlotIndex = INDEX_NONE;

    UPROPERTY(Transient, BlueprintReadOnly, Category = "Animation|First Person|Equipment")
    EFireMode FireMode = EFireMode::FireAuto;

private:
    void BindFireComponent(UGunFireComponent* FireComponent);
    void HandleAcceptedShot();

    TWeakObjectPtr<UGunFireComponent> BoundFireComponent;
    FDelegateHandle FireDelegateHandle;
};
