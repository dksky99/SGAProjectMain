#pragma once

#include "Animation/AnimNotifies/AnimNotify.h"
#include "AN_HelldiverMovementNoise.generated.h"

UCLASS(meta = (DisplayName = "Helldiver Movement Noise"))
class SGAPROJECTMAIN_API UAN_HelldiverMovementNoise : public UAnimNotify
{
    GENERATED_BODY()

public:
    UPROPERTY(EditAnywhere, Category = "AI Hearing")
    bool bLanding = false;

    virtual void Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
        const FAnimNotifyEventReference& EventReference) override;
    virtual FString GetNotifyName_Implementation() const override;
};
