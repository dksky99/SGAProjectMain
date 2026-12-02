// Fill out your copyright notice in the Description page of Project Settings.


#include "HitscanDamageComponent.h"

#include "Kismet/GameplayStatics.h"
#include "../../../SGAProjectMain.h"
#include "../../../Character/CharacterBase.h"
#include "../../GunBase.h"
#include "../../../Object/CDamageType.h"

// 라인 트레이스의 실제 피격 컴포넌트를 피해 이벤트로 전달해 부위 판정과 장갑 조회에 쓰게 한다.
void UHitscanDamageComponent::DoFireShot(FVector fireLocation, FVector fireDirection)
{
	FColor drawColor = FColor::Green; // 디버깅용

	FVector end = fireLocation + fireDirection * 10000.f;

	FHitResult hitResult;
	GetWorld()->LineTraceSingleByChannel(
		hitResult,
		fireLocation,
		end,
		ECC_GameDamage);

	if (hitResult.bBlockingHit)
	{
		drawColor = FColor::Red;
		float distance = FVector::Dist(hitResult.TraceStart, hitResult.ImpactPoint);
		float finalDamage = CalculateDamage(distance / 100.f);

		if (finalDamage < 0) return;

		if (ACharacterBase* character = Cast<ACharacterBase>(hitResult.GetActor()))
		{
            FCDamageEvent Event(UCDamageType::StaticClass());
            Event.ColComp = hitResult.GetComponent();
            Event.HitInfo = hitResult;
            Event.ShotDirection = fireDirection.GetSafeNormal();
            Event.BaseDamage = FMath::RoundToInt(finalDamage);
            const float FalloffMultiplier = _baseDamage > 0.f ? finalDamage / _baseDamage : 0.f;
            Event.DurabilityDamage = FMath::RoundToInt(_vsDurableDamage * FalloffMultiplier);
            // Hitscan weapons carry a penetration class instead of angle-specific projectile AP.
            switch (_penetrateTrait)
            {
                case EPenetrateTrait::Medium: Event.PenetrationLevel = 3; break;
                case EPenetrateTrait::Heavy: Event.PenetrationLevel = 4; break;
                case EPenetrateTrait::AntiTank: Event.PenetrationLevel = 5; break;
                default: Event.PenetrationLevel = 2; break;
            }
            character->TakeDamage(finalDamage, Event, _gun->GetInstigatorController(), _gun);
		}
	}

	FVector hitPoint = hitResult.bBlockingHit ? hitResult.ImpactPoint : hitResult.TraceEnd;
	DrawDebugLine(GetWorld(), hitResult.TraceStart, hitPoint, drawColor, false, 1.0f);
}
