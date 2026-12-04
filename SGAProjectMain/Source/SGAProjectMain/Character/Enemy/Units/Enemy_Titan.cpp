// Fill out your copyright notice in the Description page of Project Settings.


#include "Enemy_Titan.h"
#include "../../StatComponent.h"

AEnemy_Titan::AEnemy_Titan(const FObjectInitializer& ObjectInitializer) :Super(ObjectInitializer)
{
}

void AEnemy_Titan::AcidbagDestroyed()
{

    //타이탄의 담즙낭 파괴시 폭발하진 않고 대신 산성토사 기술을 사용할 수 없어짐.
    
    if (GetWorld() && _spitTimer.IsValid())
    {
        // 타이머를 즉시 멈춥니다. 콜백 함수는 실행되지 않습니다.
        GetWorld()->GetTimerManager().ClearTimer(_spitTimer);

        _spitTimer.Invalidate();
    }
    _isSpitReady = false;
}

// 타이탄은 실제 피격 부위 정보를 사용해 머리와 산성 주머니 등 개별 레이어에 피해를 전달한다.
FUnitPartStat* AEnemy_Titan::GetHittedPartStat(EBodyPart Part, const UPrimitiveComponent* Collider, FVector HitLocation)
{
    auto* Data = _statComponent->GetPartData(Part);
    if (!Data)
        return nullptr;

    auto& PartLayers = Data->PartStats;
    const bool bLowerHit = Collider && GetActorTransform().InverseTransformVectorNoScale(HitLocation - Collider->GetComponentLocation()).Z < 0.f;
    int32 Index = 0;
    switch (Part)
    {
        case EBodyPart::Torso:
            Index = bLowerHit ? 1 : 0;
            break;
        case EBodyPart::Tail:
            if (bLowerHit)
                Index = PartLayers.IsValidIndex(1) && PartLayers[1]._curHP <= 0.f ? 2 : 1;
            break;
        case EBodyPart::LeftArm:
        case EBodyPart::RightArm:
        case EBodyPart::LeftLeg:
        case EBodyPart::RightLeg:
            Index = PartLayers[0]._curHP <= 0.f ? 1 : 0;
            break;
        default:
            break;
    }
    return &PartLayers[PartLayers.IsValidIndex(Index) ? Index : 0];
}

void AEnemy_Titan::ResetPooledUnitState()
{
    Super::ResetPooledUnitState();
    _isBleeding = false;
}

void AEnemy_Titan::Titan_Bleeding()
{

    if (_isBleeding)
        return;
    _isBleeding = true;
    //체력을 추가체력만남기고 전부 소거, 
    if (const FUnitPartStat* Core = _statComponent->GetCoreStat(); Core && Core->_curHP > _additiveHP)
        _statComponent->ChangeCoreHp(_additiveHP - Core->_curHP);
}

void AEnemy_Titan::PartInit()
{
    ACharacterBase::PartInit();
    if (_statComponent == nullptr)
        return;
    auto partDatas = _statComponent->GetPartDatas();

    if (partDatas->IsEmpty())
        return;
    auto part = partDatas->Find(EBodyPart::Head);
    if (part)
    {
        //기본적인 사망효과.
        //머리
        if (part->PartStats.IsEmpty() == false)
            part->PartStats[0]._onPartDestroyed.AddDynamic(this, &AEnemy_Titan::Critical);
    }
    part = partDatas->Find(EBodyPart::Torso);
    if (part)
    {
        if (part->PartStats.IsEmpty() == false)
        {
            //옆구리
            if (part->PartStats.IsValidIndex(1))
                part->PartStats[1]._onPartDestroyed.AddDynamic(this, &AEnemy_Titan::Critical);
        }
    }
    part = partDatas->Find(EBodyPart::Tail);
    if (part)
    {
        if (part->PartStats.IsEmpty() == false)
        {
            //엉덩이 장갑.
            part->PartStats[0]._onPartDestroyed.AddDynamic(this, &AEnemy_Titan::Critical);
            //담즙낭
            if (part->PartStats.IsValidIndex(1))
                part->PartStats[1]._onPartDestroyed.AddDynamic(this, &AEnemy_Titan::AcidbagDestroyed);
            //내장
            if (part->PartStats.IsValidIndex(2))
                part->PartStats[2]._onPartDestroyed.AddDynamic(this, &AEnemy_Titan::Critical);
        }
    }
    //다리들.
    part = partDatas->Find(EBodyPart::LeftArm);
    if (part)
    {
        if (part->PartStats.IsEmpty() == false)
        {
            if (part->PartStats.IsValidIndex(1))
                part->PartStats[1]._onPartDestroyed.AddDynamic(this, &AEnemy_Titan::Titan_Bleeding);
        }
    }
    part = partDatas->Find(EBodyPart::LeftLeg);
    if (part)
    {
        if (part->PartStats.IsEmpty() == false)
        {
            if (part->PartStats.IsValidIndex(1))
                part->PartStats[1]._onPartDestroyed.AddDynamic(this, &AEnemy_Titan::Titan_Bleeding);
        }
    }
    part = partDatas->Find(EBodyPart::RightArm);
    if (part)
    {
        if (part->PartStats.IsEmpty() == false)
        {
            if (part->PartStats.IsValidIndex(1))
                part->PartStats[1]._onPartDestroyed.AddDynamic(this, &AEnemy_Titan::Titan_Bleeding);
        }
    }
    part = partDatas->Find(EBodyPart::RightLeg);
    if (part)
    {
        if (part->PartStats.IsEmpty() == false)
        {
            if (part->PartStats.IsValidIndex(1))
                part->PartStats[1]._onPartDestroyed.AddDynamic(this, &AEnemy_Titan::Titan_Bleeding);
        }
    }
}
