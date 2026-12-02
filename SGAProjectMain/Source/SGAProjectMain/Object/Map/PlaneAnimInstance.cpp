// Fill out your copyright notice in the Description page of Project Settings.


#include "PlaneAnimInstance.h"

#include "EscapePlane.h"
#include "../../MainGameMode.h"
#include "Kismet/GameplayStatics.h"

bool UPlaneAnimInstance::PlayMontageFromSection(UAnimMontage* Montage, FName Section)
{
    if (!Montage || Montage->GetSectionIndex(Section) == INDEX_NONE || Montage_Play(Montage) <= 0.f)
    {
        return false;
    }

    Montage_JumpToSection(Section, Montage);
    return true;
}

void UPlaneAnimInstance::AnimNotify_OpenHatch()
{
    if (auto* Plane = Cast<AEscapePlane>(GetOwningActor()))
    {
        Plane->EnableTriggerBox();
    }
}

void UPlaneAnimInstance::AnimNotify_Exit()
{
    if (auto* GameMode = Cast<AMainGameMode>(UGameplayStatics::GetGameMode(this)))
    {
        GameMode->EndBattle();
    }
}
