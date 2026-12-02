// Fill out your copyright notice in the Description page of Project Settings.


#include "StatComponent.h"
#include "CharacterStateComponent.h"
#include "UnitDataTable.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "../CGameInstance.h"
#include "../Object/CDamageType.h"
#include "CharacterBase.h"

// Sets default values for this component's properties
UStatComponent::UStatComponent()
{
	// Set this component to be initialized when the game starts, and to be ticked every frame.  You can turn these features
	// off to improve performance if you don't need them.
	PrimaryComponentTick.bCanEverTick = false;

	
}

void UStatComponent::InitData(const FProcessedUnitData* data)
{
	if (data == nullptr)
		return;
	_partDatas = data->_partDatas;
	_battleMovementSpeed= data->_battleMovementSpeed;
	_defaultMovementSpeed= data->_defaultMovementSpeed;
	

}


// Called when the game starts
void UStatComponent::BeginPlay()
{
	Super::BeginPlay();

	_owner = Cast<ACharacterBase>(GetOwner());

	// 복합적인 피해 판정을 위해 데미지 이벤트와 데미지 타입을 써야해서 이 방식으론 불가. 데미지이벤트를 받아올 방법이 없다.
	// 그러니 TakeDamage에 데미지이벤트를 충돌한 컴포넌트를 포함하게 작성.
	//if (_owner)
	//{
	//	// 포인트 데미지 이벤트 바인딩
	//	_owner->OnTakePointDamage.AddDynamic(this, &UStatComponent::HandlePointDamage);
	//}
	
}


void UStatComponent::Reset()
{
	StartRegen();
}

bool UStatComponent::IsDead()
{
    const FUnitPartStat* Core = GetCoreStat();
    return !Core || Core->_curHP <= 0.f;
}

float UStatComponent::GetCurStateSpeed()
{
	
	return GetDefaultSpeed();
}

void UStatComponent::ChangeSpeed(float Speed)
{
    const float BaseSpeed = FMath::Max(Speed, 0.f);
    if (_owner)
    {
        _owner->GetCharacterMovement()->MaxWalkSpeed = BaseSpeed * (bMovementSlowed ? 0.75f : 1.f);
    }
    UnslowedWalkSpeed = BaseSpeed;
}

void UStatComponent::SetMovementSlowed(bool bSlowed)
{
    if (!_owner || bMovementSlowed == bSlowed)
    {
        return;
    }

    // Capture the current unslowed movement mode once. ChangeSpeed can then replace that value during the effect.
    const float BaseSpeed = bMovementSlowed && UnslowedWalkSpeed.IsSet()
        ? UnslowedWalkSpeed.GetValue() : _owner->GetCharacterMovement()->MaxWalkSpeed;
    bMovementSlowed = bSlowed;
    ChangeSpeed(BaseSpeed);
}
/*
void UStatComponent::HandlePointDamage(AActor* DamagedActor, float Damage, AController* InstigatedBy, FVector HitLocation, UPrimitiveComponent* HitComponent, FName BoneName, FVector ShotFromDirection, const UDamageType* DamageType, AActor* DamageCauser)
{
	EBodyPart Part = EBodyPart::Core;

	// 태그 검사로 부위 판별
	if (HitComponent->ComponentHasTag("Head"))
		Part = EBodyPart::Head;
	else if (HitComponent->ComponentHasTag("Torso"))
		Part = EBodyPart::Torso;
	else if (HitComponent->ComponentHasTag("LeftArm"))
		Part = EBodyPart::LeftArm;
	else if (HitComponent->ComponentHasTag("RightArm"))
		Part = EBodyPart::RightArm;
	else if (HitComponent->ComponentHasTag("LeftLeg"))
		Part = EBodyPart::LeftLeg;
	else if (HitComponent->ComponentHasTag("RightLeg"))
		Part = EBodyPart::RightLeg;

	ProcessDamage(Part, Damage);
}
*/
void UStatComponent::ChangeHp(FUnitPartStat* Part, float Amount)
{
    if (!Part || !FMath::IsFinite(Amount))
        return;

    const float OldHP = Part->_curHP;
    const float MaxHP = FMath::Max(0.f, static_cast<float>(Part->_partHP));
    const float NewHP = FMath::Clamp(OldHP + Amount, 0.f, MaxHP);
    if (NewHP == OldHP)
        return;

    Part->_curHP = NewHP;
    if (Part == GetCoreStat())
        _coreHpChanged.Broadcast(MaxHP > 0.f ? NewHP / MaxHP : 0.f);

    if (OldHP > 0.f && NewHP <= 0.f)
        Part->_onPartDestroyed.Broadcast();
    else if (OldHP <= 0.f && NewHP > 0.f)
        Part->_onPartRestored.Broadcast();
}

void UStatComponent::ChangeCoreHp(float Amount)
{
    ChangeHp(GetCoreStat(), Amount);
}

void UStatComponent::RestoreDamagedParts()
{
    // A stim restores broken limbs immediately. Living parts and Core heal over time.
    for (auto& Entry : _partDatas)
    {
        if (Entry.Key == EBodyPart::Core)
            continue;
        for (auto& Layer : Entry.Value.PartStats)
            if (Layer._curHP <= 0.f)
                ChangeHp(&Layer, static_cast<float>(Layer._partHP));
    }
}

void UStatComponent::StartRegen()
{
    // Reset the existing layers in place so their destruction delegates stay bound.
    for (auto& Part : _partDatas)
    {
        for (auto& Layer : Part.Value.PartStats)
        {
            Layer._curHP = Layer._partHP;
        }
    }
    if (const FUnitPartStat* Core = GetCoreStat())
    {
        _coreHpChanged.Broadcast(Core->_partHP > 0 ? Core->_curHP / Core->_partHP : 0.f);
    }
}

FUnitPartStat* UStatComponent::GetCoreStat()
{
	if(_partDatas.Find(EBodyPart::Core)==nullptr)
		return nullptr;
	if (_partDatas[EBodyPart::Core].PartStats.Num()==0)
		return nullptr;
	return &_partDatas[EBodyPart::Core].PartStats[0];

}

FUnitPartStat* UStatComponent::GetPartStat(EBodyPart Part)
{
    FUnitPartStatArrayWrapper* Data = GetPartData(Part);
    return Data ? &Data->PartStats[0] : nullptr;
}

FUnitPartStat* UStatComponent::GetPartStat(FName PartName)
{
    const EBodyPart* Part = ACharacterBase::GetPartTagMap().Find(PartName);
    return Part ? GetPartStat(*Part) : nullptr;
}

FUnitPartStatArrayWrapper* UStatComponent::GetPartData(EBodyPart part)
{
	FUnitPartStatArrayWrapper* PartDataPtr = _partDatas.Find(part);

	if (PartDataPtr && PartDataPtr->PartStats.Num() > 0)
	{
		return PartDataPtr;
	}


	return nullptr;
}

// 부위 피해와 코어 피해를 구분해 적용하고 파괴 상태와 코어 체력 갱신을 해당 레이어에서 처리한다.
void UStatComponent::ProcessDamage(FUnitPartStat* Part, const FCDamageEvent* Event, EDamageType /*DamageType*/)
{
    if (!Part || !Event || Part->_partAV > Event->PenetrationLevel)
        return;

    const float Penetration = Part->_partAV == Event->PenetrationLevel ? 0.65f : 1.f;
    const float Explosion = Event->IsExplosionDamage
        ? 1.f - FMath::Clamp(Part->_partExplosionImmunity, 0.f, 1.f) : 1.f;
    const float Durability = FMath::Clamp(Part->_partDurability, 0.f, 1.f);
    const float Damage = Penetration * Explosion
        * FMath::Lerp(static_cast<float>(Event->BaseDamage), static_cast<float>(Event->DurabilityDamage), Durability);
    if (Damage <= 0.f)
        return;

    FUnitPartStat* Core = GetCoreStat();
    const float CoreDamage = Damage * FMath::Max(0.f, Part->_partInfluence);
    ChangeHp(Part, -Damage);
    // A direct Core hit is already applied above.
    if (Part != Core)
        ChangeHp(Core, -CoreDamage);
}

