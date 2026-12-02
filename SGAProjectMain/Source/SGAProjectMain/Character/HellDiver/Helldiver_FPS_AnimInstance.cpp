// Fill out your copyright notice in the Description page of Project Settings.


#include "Helldiver_FPS_AnimInstance.h"
#include "HellDiver.h"
#include "HellDiverStateComponent.h"
#include "../../Gun/GunBase.h"
#include "../../Gun/Component/GunFireComponent.h"

void UHelldiver_FPS_AnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
    Super::NativeUpdateAnimation(DeltaSeconds);

    AHellDiver* Diver = Cast<AHellDiver>(TryGetPawnOwner());
    UHellDiverStateComponent* State = IsValid(Diver) ? Diver->GetStateComponent() : nullptr;
    const bool bAlive = IsValid(State) && State->GetLifeState() == ELifeState::Alive;
    AGunBase* Weapon = bAlive && State->GetWeaponState() == EWeaponType::Gun ? Diver->GetEquippedGun() : nullptr;
    if (!IsValid(Weapon))
    {
        Weapon = nullptr;
    }

    const bool bWeaponChanged = EquippedWeapon != Weapon;
    if (bWeaponChanged)
    {
        // 기존 총기의 장전 연출을 끝낸 뒤 새 총기의 장착 이벤트를 전달한다.
        SetReloading(false);
        EquippedWeapon = Weapon;
        RecoilAlpha = 0.f;
    }

    UGunFireComponent* FireComponent = Weapon ? Weapon->GetFireComponent() : nullptr;
    BindFireComponent(IsValid(FireComponent) ? FireComponent : nullptr);
    EquippedSlotIndex = Weapon ? Weapon->GetGunSlotIndex() : INDEX_NONE;
    FireMode = IsValid(FireComponent) ? FireComponent->GetCurFireMode() : EFireMode::FireAuto;
    bHasWeapon = Weapon != nullptr;
    bIsAiming = bHasWeapon && State->IsAiming();
    bIsFiring = bHasWeapon && State->IsFiring();
    bIsWeaponChanging = bAlive && State->IsWeaponChanging();

    if (bWeaponChanged)
    {
        OnEquippedWeaponChanged(Weapon);
    }
    SetReloading(bHasWeapon && State->IsReloading());
}

void UHelldiver_FPS_AnimInstance::NativeUninitializeAnimation()
{
    BindFireComponent(nullptr);
    EquippedWeapon = nullptr;
    EquippedSlotIndex = INDEX_NONE;
    FireMode = EFireMode::FireAuto;
    Super::NativeUninitializeAnimation();
}

void UHelldiver_FPS_AnimInstance::BindFireComponent(UGunFireComponent* FireComponent)
{
    if (BoundFireComponent.Get() == FireComponent && (FireComponent || !FireDelegateHandle.IsValid()))
    {
        return;
    }

    if (UGunFireComponent* Previous = BoundFireComponent.Get())
    {
        Previous->_fireEvent.Remove(FireDelegateHandle);
    }
    BoundFireComponent = FireComponent;
    FireDelegateHandle.Reset();
    if (FireComponent)
    {
        FireDelegateHandle = FireComponent->_fireEvent.AddUObject(this, &UHelldiver_FPS_AnimInstance::HandleAcceptedShot);
    }
}

void UHelldiver_FPS_AnimInstance::HandleAcceptedShot()
{
    AHellDiver* Diver = Cast<AHellDiver>(TryGetPawnOwner());
    if (IsValid(EquippedWeapon) && IsValid(Diver) && Diver->GetEquippedGun() == EquippedWeapon)
    {
        // 발사 가능 검사를 통과한 한 발마다 FPS 연출을 갱신한다.
        if (UGunFireComponent* FireComponent = BoundFireComponent.Get())
        {
            FireMode = FireComponent->GetCurFireMode();
        }
        NotifyShotFired();
    }
}
