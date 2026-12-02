// Fill out your copyright notice in the Description page of Project Settings.

#include "AN_CallFunction.h"
#include "Animation/ActiveMontageInstanceScope.h"
#include "Animation/AnimNotifyQueue.h"
#include "Components/SkeletalMeshComponent.h"
#include "../Character/CharacterBase.h"
#include "../Character/Enemy/Enemy.h"
#include "../Character/HellDiver/HellDiver.h"

FString UAN_CallFunction::GetNotifyName_Implementation() const
{
    return "CallFunc";
}

// 예약 효과는 현재 적 공격의 노티파이에서만 실행해 취소된 재생이 투사체나 후속 효과를 발동하지 않게 한다.
void UAN_CallFunction::Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference)
{
    Super::Notify(MeshComp, Animation, EventReference);

    ACharacterBase* Unit = MeshComp ? Cast<ACharacterBase>(MeshComp->GetOwner()) : nullptr;
    if (AEnemy* Enemy = Cast<AEnemy>(Unit))
    {
        if (Enemy->CanApplyActionNotify(MeshComp, EventReference))
        {
            // Burrow can release its reserved callback while moving to the next phase.
            FReservedFunctionDelegate Effect = Enemy->_reservedFunction;
            Effect.ExecuteIfBound();
        }
    }
    else if (Unit)
    {
        auto* Diver = Cast<AHellDiver>(Unit);
        if (Diver && Diver->HandleThrowNotify(MeshComp, Animation, EventReference, true))
            return;

        Unit->_reservedFunction.ExecuteIfBound();
    }
}

void UAN_CallFunction::BranchingPointNotify(FBranchingPointNotifyPayload& Payload)
{
    // Route both montage notify modes through the same playback ownership check.
    FAnimNotifyEventReference EventReference;
    EventReference.AddContextData<UE::Anim::FAnimNotifyMontageInstanceContext>(Payload.MontageInstanceID);
    Notify(Payload.SkelMeshComponent, Payload.SequenceAsset, EventReference);
}
