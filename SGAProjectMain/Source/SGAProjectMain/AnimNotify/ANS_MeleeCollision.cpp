// Fill out your copyright notice in the Description page of Project Settings.

#include "ANS_MeleeCollision.h"
#include "Animation/ActiveMontageInstanceScope.h"
#include "Animation/AnimNotifies/AnimNotify.h"
#include "Animation/AnimNotifyEndDataContext.h"
#include "Animation/AnimNotifyQueue.h"
#include "Animation/AnimTypes.h"
#include "Components/SkeletalMeshComponent.h"
#include "../Character/CharacterBase.h"
#include "../Character/Enemy/Enemy.h"

FString UANS_MeleeCollision::GetNotifyName_Implementation() const
{
    return "MeleeCollision";
}

// 노티파이 창이 현재 적 행동에 속할 때만 근접 판정을 켜야 중단된 공격의 종료 이벤트가 재사용된 유닛에 영향을 주지 않는다.
void UANS_MeleeCollision::NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float TotalDuration, const FAnimNotifyEventReference& EventReference)
{
    Super::NotifyBegin(MeshComp, Animation, TotalDuration, EventReference);

    ACharacterBase* Unit = MeshComp ? Cast<ACharacterBase>(MeshComp->GetOwner()) : nullptr;
    AEnemy* Enemy = Cast<AEnemy>(Unit);
    if (Unit && (!Enemy || Enemy->CanApplyActionNotify(MeshComp, EventReference)))
    {
        Unit->ActivateMeleeColision();
    }
}

void UANS_MeleeCollision::NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference)
{
    Super::NotifyEnd(MeshComp, Animation, EventReference);

    ACharacterBase* Unit = MeshComp ? Cast<ACharacterBase>(MeshComp->GetOwner()) : nullptr;
    AEnemy* Enemy = Cast<AEnemy>(Unit);
    // An old hit window must not close the colliders installed by a newer play.
    if (Unit && (!Enemy || Enemy->CanApplyActionNotify(MeshComp, EventReference)))
    {
        Unit->DeactivateMeleeColision();
    }
}

void UANS_MeleeCollision::BranchingPointNotifyBegin(FBranchingPointNotifyPayload& Payload)
{
    FAnimNotifyEventReference EventReference;
    EventReference.AddContextData<UE::Anim::FAnimNotifyMontageInstanceContext>(Payload.MontageInstanceID);
    const float Duration = Payload.NotifyEvent ? Payload.NotifyEvent->GetDuration() : 0.f;
    NotifyBegin(Payload.SkelMeshComponent, Payload.SequenceAsset, Duration, EventReference);
}

void UANS_MeleeCollision::BranchingPointNotifyEnd(FBranchingPointNotifyPayload& Payload)
{
    FAnimNotifyEventReference EventReference;
    EventReference.AddContextData<UE::Anim::FAnimNotifyMontageInstanceContext>(Payload.MontageInstanceID);
    if (Payload.bReachedEnd)
    {
        EventReference.AddContextData<UE::Anim::FAnimNotifyEndDataContext>(true);
    }
    NotifyEnd(Payload.SkelMeshComponent, Payload.SequenceAsset, EventReference);
}
