#include "AN_HelldiverMovementNoise.h"

#include "../Character/HellDiver/HellDiver.h"
#include "Components/SkeletalMeshComponent.h"

void UAN_HelldiverMovementNoise::Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
    const FAnimNotifyEventReference& EventReference)
{
    // Resolve the pawn through the mesh. A linked layer need not receive a named event on the main AnimInstance.
    if (AHellDiver* Diver = MeshComp ? Cast<AHellDiver>(MeshComp->GetOwner()) : nullptr)
    {
        Diver->ReportMovementNoise(bLanding);
    }
}

FString UAN_HelldiverMovementNoise::GetNotifyName_Implementation() const
{
    return bLanding ? TEXT("Helldiver Landing") : TEXT("Helldiver Footstep");
}
