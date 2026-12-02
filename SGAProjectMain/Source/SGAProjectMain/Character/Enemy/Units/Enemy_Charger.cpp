// Fill out your copyright notice in the Description page of Project Settings.


#include "Enemy_Charger.h"

#include "Components/ShapeComponent.h"
#include "Components/CapsuleComponent.h"
#include "../../CharacterStateComponent.h"
#include "../../CharacterAnimInstance.h"
#include "../../../Data/UnitAttackDataAsset.h"
#include "NavigationSystem.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "../../StatComponent.h"

AEnemy_Charger::AEnemy_Charger(const FObjectInitializer& ObjectInitializer) :Super(ObjectInitializer)
{
}

// 차저는 피격 컴포넌트와 부위 정보를 함께 사용해 장갑과 실제 피해 레이어를 같은 부위로 해석한다.
FUnitPartStat* AEnemy_Charger::GetHittedPartStat(EBodyPart Part, const UPrimitiveComponent* Collider, FVector HitLocation)
{
    auto* Data = GetStatComponent()->GetPartData(Part);
    if (!Data)
        return nullptr;

    auto& PartLayers = Data->PartStats;
    int32 Index = 0;
    if (Part == EBodyPart::Torso && Collider)
    {
        // Evaluate the contacted side in the character's frame, even on slopes.
        const FVector Offset = GetActorTransform().InverseTransformVectorNoScale(HitLocation - Collider->GetComponentLocation());
        if (FMath::Abs(Offset.Z) >= FMath::Abs(Offset.Y))
            Index = Offset.Z < 0.f ? 2 : 0;
        else
            Index = 1;
    }
    else if (Part == EBodyPart::Tail || Part == EBodyPart::LeftArm || Part == EBodyPart::RightArm
        || Part == EBodyPart::LeftLeg || Part == EBodyPart::RightLeg)
    {
        Index = PartLayers[0]._curHP <= 0.f ? 1 : 0;
    }
    return &PartLayers[PartLayers.IsValidIndex(Index) ? Index : 0];
}

bool AEnemy_Charger::CheckAbleTryNear(AActor* target)
{
    return Super::CheckAbleTryNear(target);
}

bool AEnemy_Charger::CheckAbleTryMiddle(AActor* target)
{
    return false;
}

bool AEnemy_Charger::TryNear(AActor* target)
{
    return Super::TryNear(target);
}

bool AEnemy_Charger::TryMiddle(AActor* target)
{
    return false;
}

bool AEnemy_Charger::TryFar(AActor* target)
{
    return false;
}

void AEnemy_Charger::StartCharging()
{



}

void AEnemy_Charger::FinishCharging()
{

}

void AEnemy_Charger::CancelCharging()
{
}

void AEnemy_Charger::SetDefaultState()
{
    GetStatComponent()->ChangeSpeed(GetStatComponent()->GetDefaultSpeed());

}

void AEnemy_Charger::SetChargingState()
{
    GetStatComponent()->ChangeSpeed(_chargingMoveSpeed);

}
