#include "DropPodMovementComponent.h"
#include "DropPod.h"

UProjectileMovementComponent::EHandleBlockingHitResult UDropPodMovementComponent::HandleBlockingHit(
    const FHitResult& Hit, float TimeTick, const FVector& MoveDelta, float& SubTickTimeRemaining)
{
    auto* Pod = Cast<ADropPod>(GetOwner());
    AActor* HitActor = Hit.GetActor();
    UPrimitiveComponent* HitComponent = Hit.GetComponent();
    if (!IsValid(Pod) || !IsValid(UpdatedPrimitive))
    {
        return Super::HandleBlockingHit(Hit, TimeTick, MoveDelta, SubTickTimeRemaining);
    }

    if (!IsValid(HitActor) || !IsValid(HitComponent))
    {
        return EHandleBlockingHitResult::AdvanceNextSubstep;
    }

    if (Pod->IsLandableSurface(HitActor, HitComponent))
    {
        if (MoveDelta.Z < 0.f && Hit.ImpactNormal.Z > UE_KINDA_SMALL_NUMBER)
        {
            Pod->HandleGroundLanding(Hit.ImpactPoint);
            return EHandleBlockingHitResult::Abort;
        }

        // 지형 옆면과 스치면 해당 지형을 무시하지 않고 수직 낙하를 계속한다.
        Velocity.X = 0.f;
        Velocity.Y = 0.f;
        return EHandleBlockingHitResult::AdvanceNextSubstep;
    }

    // 현재 충돌체를 지나가고 남은 이동 시간도 처리한다. 지면을 통과시키는 무스윕 이동은 사용하지 않는다.
    UpdatedPrimitive->IgnoreActorWhenMoving(HitActor, true);
    Pod->ApplyDescentImpact(HitActor, HitComponent, Hit);
    return EHandleBlockingHitResult::AdvanceNextSubstep;
}
