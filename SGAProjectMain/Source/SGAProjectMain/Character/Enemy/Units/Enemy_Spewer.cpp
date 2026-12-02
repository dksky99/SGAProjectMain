// Fill out your copyright notice in the Description page of Project Settings.


#include "Enemy_Spewer.h"
#include "../../StatComponent.h"

AEnemy_Spewer::AEnemy_Spewer(const FObjectInitializer& ObjectInitializer) :Super(ObjectInitializer)
{
	_errorDegree = 15.0f;
}

// 스퓨어의 머리 아래쪽을 맞혔을 때 해당 부위에 두 번째 레이어가 있으면 그 레이어로 피해를 보낸다.
FUnitPartStat* AEnemy_Spewer::GetHittedPartStat(EBodyPart Part, const UPrimitiveComponent* Collider, FVector HitLocation)
{
    auto* Data = _statComponent->GetPartData(Part);
    if (!Data)
        return nullptr;

    const bool bLowerHit = Collider && GetActorTransform().InverseTransformVectorNoScale(HitLocation - Collider->GetComponentLocation()).Z < 0.f;
    const int32 Index = Part == EBodyPart::Head && bLowerHit && Data->PartStats.IsValidIndex(1) ? 1 : 0;
    return &Data->PartStats[Index];
}

bool AEnemy_Spewer::CheckAbleTryNear(AActor* target)
{

	if (target == nullptr)
		return false;
	return true;
}

bool AEnemy_Spewer::TryNear(AActor* target)
{
	if (CheckAbleTryNear(target) == false)
		return false;
	if (AttackMelee())
		return true;


	return false;
}

void AEnemy_Spewer::PartInit()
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

		if (part->PartStats.IsEmpty() == false)
		{
			//머리
			part->PartStats[0]._onPartDestroyed.AddDynamic(this, &AEnemy_Spewer::Critical);
			if (part->PartStats.IsValidIndex(1))
			{
				//입
				part->PartStats[1]._onPartDestroyed.AddDynamic(this, &AEnemy_Spewer::Critical);
			}
		}
		
	}
	part = partDatas->Find(EBodyPart::Torso);
	if (part)
	{
		//등
		if (part->PartStats.IsEmpty() == false)
			part->PartStats[0]._onPartDestroyed.AddDynamic(this, &AEnemy_Spewer::Critical);
	}
	part = partDatas->Find(EBodyPart::Tail);
	if (part)
	{
		//엉덩이 
		if (part->PartStats.IsEmpty() == false)
		{
			part->PartStats[0]._onPartDestroyed.AddDynamic(this, &AEnemy_Spewer::AcidbagDestroyed);
			part->PartStats[0]._onPartDestroyed.AddDynamic(this, &AEnemy_Spewer::Critical);

		}
	}
}




