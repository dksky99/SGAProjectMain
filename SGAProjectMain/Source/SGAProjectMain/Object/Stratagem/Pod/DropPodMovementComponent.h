#pragma once

#include "GameFramework/ProjectileMovementComponent.h"
#include "DropPodMovementComponent.generated.h"

UCLASS()
class UDropPodMovementComponent : public UProjectileMovementComponent
{
    GENERATED_BODY()

protected:
    virtual EHandleBlockingHitResult HandleBlockingHit(const FHitResult& Hit, float TimeTick,
        const FVector& MoveDelta, float& SubTickTimeRemaining) override;
};
