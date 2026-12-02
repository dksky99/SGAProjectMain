// Fill out your copyright notice in the Description page of Project Settings.


#include "Enemy_Hunter.h"

#include "../BehaviorControlComponent.h"
#include "../../../Controller/EnemyController.h"
#include "../../../Helper/AIActingHelperLibrary.h"
#include "Animation/AnimInstance.h"             // UAnimInstance, Montage_Play(), GetActiveInstanceForMontage()
#include "Animation/AnimMontage.h"              // UAnimMontage

#include "../../CharacterAnimInstance.h"
#include "../../CharacterStateComponent.h"
#include "../../StatComponent.h"
#include "../../../Data/UnitAttackDataAsset.h"


bool AEnemy_Hunter::CheckAbleTryFar(AActor* target)
{
    if (_behaviorControlComponent->GetIsTargetAimingMe())
    {
        return true;
    }
    return false;
}

bool AEnemy_Hunter::TryFar(AActor* target)
{
    if (_behaviorControlComponent->GetIsTargetAimingMe())
    {
        if (TryDodge(target))
        {
            return true;
        }
    }
    return false;
}

// 회피 몽타주가 재생된 뒤에만 회피 이동을 적용해 시작 실패가 이동과 잠금을 남기지 않게 한다.
bool AEnemy_Hunter::TryDodge(AActor* target)
{
    if (!IsValid(target))
        return false;

    const float JumpSign = FMath::RandBool() ? 1.f : -1.f;
    const FVector ToTarget = (target->GetActorLocation() - GetActorLocation()).GetSafeNormal();
    const FVector SideDirection = FVector::CrossProduct(ToTarget, FVector::UpVector).GetSafeNormal();
    const FVector DodgeDirection = (SideDirection * JumpSign + FVector::UpVector).GetSafeNormal();

    if (!StartMontageAction(_dodgeMontage))
        return false;

    LaunchCharacter(DodgeDirection * _jumpPower * 0.5f, true, true);
    return true;
}

void AEnemy_Hunter::PartInit()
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
        if (part->PartStats.IsEmpty() == false)
            part->PartStats[0]._onPartDestroyed.AddDynamic(this, &AEnemy_Hunter::Critical);
    }
}


