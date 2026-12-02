// Fill out your copyright notice in the Description page of Project Settings.


#include "CharacterStateComponent.h"
#include "CharacterBase.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "StatComponent.h"
#include "GameFramework/Character.h"
#include "Kismet/GameplayStatics.h"
#include "../Object/CDamageType.h"
#include "../CGameInstance.h"
// Sets default values for this component's properties
UCharacterStateComponent::UCharacterStateComponent()
{
	// Set this component to be initialized when the game starts, and to be ticked every frame.  You can turn these features
	// off to improve performance if you don't need them.
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;

	// ...
}


// Called when the game starts
void UCharacterStateComponent::BeginPlay()
{
	Super::BeginPlay();

	_owner =Cast<ACharacterBase>( GetOwner());
	
}

void UCharacterStateComponent::CheckTickOnOff()
{
    SetComponentTickEnabled(_activeAbnormalities != 0 || _activeAbnormalitiesWeight != 0);
}

// Called every frame
void UCharacterStateComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	CalcAbnormalityWeight(DeltaTime);
	CalcAbnormalityTime(DeltaTime);
	CheckTickOnOff();
	// ...
}

void UCharacterStateComponent::AddAbnormality(EAbnormality Abnormality)
{
    UCGameInstance* Game = GetWorld() ? GetWorld()->GetGameInstance<UCGameInstance>() : nullptr;
    if (!_owner || !Game || Abnormality >= EAbnormality::Max)
    {
        return;
    }
    const FProcessedAbnormalityDefinitionData* Data = Game->GetProcessedAbnormalityDefinitionData(Abnormality);
    if (!Data || !FMath::IsFinite(Data->_stateWeight) || Data->_stateWeight <= 0.f)
    {
        return;
    }

    float Threshold = 0.5f;
    float MaxWeight = 1.f;
    switch (Data->_abnormalityType)
    {
    case EAbnormalityType::Fire:
        Threshold = _resistData._minBurn;
        MaxWeight = _resistData._maxBurn;
        break;
    case EAbnormalityType::Gas:
        Threshold = _resistData._minGas;
        MaxWeight = _resistData._maxGas;
        break;
    case EAbnormalityType::Shock:
        Threshold = _resistData._minStun;
        MaxWeight = _resistData._maxStun;
        break;
    default:
        break;
    }

    const bool bWasSlow = IsSlow();
    const bool bWasUnable = IsUnable();
    const uint32 Bit = 1u << static_cast<uint8>(Abnormality);
    const auto Status = static_cast<EAbnormalityState>(Bit);
    float& Weight = _remainWeights.FindOrAdd(Status);
    Weight = FMath::Clamp(Weight + Data->_stateWeight, 0.f, FMath::Max(MaxWeight, 0.f));
    if (Weight > 0.f)
    {
        _activeAbnormalitiesWeight |= Bit;
    }

    // A capped meter can reach its exact threshold. Reapplication refreshes duration while preserving damage cadence.
    if (Weight > 0.f && (CheckAbnormality(Bit) || Weight >= Threshold)
        && FMath::IsFinite(Data->_stateDruration) && Data->_stateDruration > 0.f)
    {
        _remainTimes.Add(Status, Data->_stateDruration);
        _activeAbnormalities |= Bit;
    }

    CheckTickOnOff();
    UpdateAbnormalityEffects(bWasSlow, bWasUnable);
}

void UCharacterStateComponent::SubAbnormality(EAbnormality Abnormality)
{
    if (Abnormality < EAbnormality::Max)
    {
        SubAbnormality(static_cast<EAbnormalityState>(1u << static_cast<uint8>(Abnormality)));
    }
}

void UCharacterStateComponent::SubAbnormality(EAbnormalityState Status)
{
    const uint32 Bit = static_cast<uint32>(Status);
    if (!CheckAbnormality(Bit))
    {
        return;
    }
    const bool bWasSlow = IsSlow();
    const bool bWasUnable = IsUnable();
    _activeAbnormalities &= ~Bit;
    _remainTimes.Remove(Status);
    DamageTickRemainders.Remove(Status);
    CheckTickOnOff();
    UpdateAbnormalityEffects(bWasSlow, bWasUnable);
}

void UCharacterStateComponent::UpdateAbnormalityEffects(bool bWasSlow, bool bWasUnable)
{
    _isUnable = IsUnable();
    if (!_owner)
    {
        return;
    }
    const bool bSlow = IsSlow();
    if (bSlow != bWasSlow)
    {
        _owner->GetStatComponent()->SetMovementSlowed(bSlow);
    }
    if (_isUnable != bWasUnable)
    {
        if (_isUnable)
        {
            ActiveUnable();
        }
        else
        {
            DeactiveUnable();
        }
    }
}

bool UCharacterStateComponent::CheckAbnormality(EAbnormality abnormality)
{
	return abnormality < EAbnormality::Max && CheckAbnormality(1u << static_cast<uint8>(abnormality));

}

bool UCharacterStateComponent::CheckAbnormality(uint32 abnormality)
{
	//여러 상태들중 하나라도 겹치는게 있는지.

	return _activeAbnormalities & abnormality;
}

bool UCharacterStateComponent::IsMoving()
{
	if (_owner == nullptr)
		return false;
	return _owner->GetVelocity().Size2D() > 1.0f;;
}

bool UCharacterStateComponent::ActionBegin()
{
	if (_isActing)
		return false;

	UCharacterMovementComponent* MoveComp = _owner->GetCharacterMovement();
	if (MoveComp)
	{

		MoveComp->SetAvoidanceEnabled(false);
	}

	_isActing = true;
	return true;
}

bool UCharacterStateComponent::IsUnable()
{
	uint32 temp=(uint32)EAbnormalityState::Shock | (uint32)EAbnormalityState::StrongStagger;
	return CheckAbnormality(temp);
}

bool UCharacterStateComponent::IsSlow()
{

	uint32 temp = (uint32)EAbnormalityState::AcidBubble | (uint32)EAbnormalityState::AcidStream | (uint32)EAbnormalityState::Gas | (uint32)EAbnormalityState::Thornbush | (uint32)EAbnormalityState::LightStagger ;
	return CheckAbnormality(temp);
}

void UCharacterStateComponent::ActiveUnable()
{
	_owner->UnitUnable();
}

void UCharacterStateComponent::DeactiveUnable()
{
	_owner->UnitRecoverFromUnable();
}

void UCharacterStateComponent::CalcAbnormalityTime(float deltaTime)
{
	uint32 flags = _activeAbnormalities;

	while (flags != 0)
	{
		uint32 active = flags & (~flags + 1);
		flags = flags & (flags - 1);          
		CalcActivates(active, deltaTime);
	}

	//_owner->GetStatComponent()->ReceiveDirectDamage(damage);
}

void UCharacterStateComponent::CalcAbnormalityWeight(float deltaTime)
{

	uint32 flags = _activeAbnormalitiesWeight;

	while (flags != 0)
	{
		uint32 active = flags & (~flags + 1);
		flags = flags & (flags - 1);

		CalcActivatesWeight(active, deltaTime);
	}

}

void UCharacterStateComponent::CalcActivatesWeight(uint32 Bit, float DeltaTime)
{
    const auto Status = static_cast<EAbnormalityState>(Bit);
    float* Weight = _remainWeights.Find(Status);
    if (Weight && *Weight > DeltaTime)
    {
        *Weight -= DeltaTime;
        return;
    }
    _remainWeights.Remove(Status);
    _activeAbnormalitiesWeight &= ~Bit;
}

int UCharacterStateComponent::CalcActivates(uint32 Bit, float DeltaTime)
{
    if (!CheckAbnormality(Bit))
    {
        return 0;
    }
    const auto Status = static_cast<EAbnormalityState>(Bit);
    float* Remaining = _remainTimes.Find(Status);
    if (!Remaining)
    {
        SubAbnormality(Status);
        return 0;
    }

    constexpr float DamageInterval = 0.25f;
    const float Elapsed = FMath::Min(*Remaining, DeltaTime);
    *Remaining -= Elapsed;
    const bool bExpired = *Remaining <= KINDA_SMALL_NUMBER;
    float& Remainder = DamageTickRemainders.FindOrAdd(Status);
    const float TotalElapsed = Remainder + Elapsed;
    const int32 Pulses = FMath::FloorToInt((TotalElapsed + KINDA_SMALL_NUMBER) / DamageInterval);
    Remainder = FMath::Max(0.f, TotalElapsed - Pulses * DamageInterval);

    // Damage callbacks may kill or recycle the owner and clear the status storage.
    int32 Applied = 0;
    for (; Applied < Pulses && CheckAbnormality(Bit); ++Applied)
    {
        CalcDamage(static_cast<EAbnormality>(FMath::FloorLog2(Bit)));
    }
    if (bExpired)
    {
        SubAbnormality(Status);
    }
    return Applied;
}

void UCharacterStateComponent::CalcDamage(EAbnormality Status)
{
    UCGameInstance* Game = GetWorld() ? GetWorld()->GetGameInstance<UCGameInstance>() : nullptr;
    if (_owner && Game)
    {
        if (const FCDamageEvent* Damage = Game->GetAbnormalDamageEventData(Status))
        {
            _owner->TakeDamage(0.f, *Damage, nullptr, nullptr);
        }
    }
}

void UCharacterStateComponent::Reset()
{
    const bool bWasSlow = IsSlow();
    const bool bWasUnable = IsUnable();
    _remainTimes.Reset();
    _remainWeights.Reset();
    DamageTickRemainders.Reset();
    _activeAbnormalities = 0;
    _activeAbnormalitiesWeight = 0;
    CheckTickOnOff();
    UpdateAbnormalityEffects(bWasSlow, bWasUnable);
}

void UCharacterStateComponent::CheckStagger( const struct FCDamageEvent* damageEvent )
{
	if (damageEvent->Stagger >= _resistData._strongStaggerWeight)
	{
		_owner->StrongStagger(_resistData._strongStaggerTime);
		_owner->KnockBack(damageEvent->PushForce * damageEvent->ShotDirection * -1.f);

	}
	if (damageEvent->Stagger >= _resistData._lowStaggerWeight)
	{
		_owner->WeakStagger(_resistData._lowStaggerTime);
	}
}

void UCharacterStateComponent::RecieveMotionFinish()
{
	_isMotionChange = false;
}

