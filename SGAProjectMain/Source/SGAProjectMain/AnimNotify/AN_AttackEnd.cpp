// Fill out your copyright notice in the Description page of Project Settings.

#include "AN_AttackEnd.h"
#include "Animation/ActiveMontageInstanceScope.h"
#include "Animation/AnimNotifyQueue.h"
#include "Components/SkeletalMeshComponent.h"
#include "../Character/CharacterBase.h"
#include "../Character/Enemy/Enemy.h"
#include "../Character/HellDiver/HellDiver.h"

FString UAN_AttackEnd::GetNotifyName_Implementation() const
{
    return "EndAttack";
}

// 공격 종료는 적의 현재 재생과 대조한 뒤 처리해 이전 몽타주의 노티파이가 새 행동 잠금을 풀지 않게 한다.
void UAN_AttackEnd::Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference)
{
    Super::Notify(MeshComp, Animation, EventReference);

    ACharacterBase* Unit = MeshComp ? Cast<ACharacterBase>(MeshComp->GetOwner()) : nullptr;
    if (AEnemy* Enemy = Cast<AEnemy>(Unit))
    {
        // A delayed notify from an earlier play must not finish the current attack.
        if (Enemy->CanApplyActionNotify(MeshComp, EventReference))
        {
            Enemy->EndActionFromNotify();
        }
    }
    else if (Unit)
    {
        auto* Diver = Cast<AHellDiver>(Unit);
        if (Diver && Diver->HandleThrowNotify(MeshComp, Animation, EventReference, false))
            return;

        Unit->ActionEnd();
    }
}

void UAN_AttackEnd::BranchingPointNotify(FBranchingPointNotifyPayload& Payload)
{
    // UE 5.4's default branching path drops the montage instance ID.
    FAnimNotifyEventReference EventReference;
    EventReference.AddContextData<UE::Anim::FAnimNotifyMontageInstanceContext>(Payload.MontageInstanceID);
    Notify(Payload.SkelMeshComponent, Payload.SequenceAsset, EventReference);
}
