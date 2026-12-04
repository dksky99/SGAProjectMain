// Fill out your copyright notice in the Description page of Project Settings.


#include "ExplosionComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Engine/World.h"
#include "Engine/OverlapResult.h"
#include "TimerManager.h"

#include "../../Character/StatComponent.h"
#include "../../Character/CharacterBase.h"
#include "../../SGAProjectMain.h"

// Sets default values for this component's properties
UExplosionComponent::UExplosionComponent()
{
	// Set this component to be initialized when the game starts, and to be ticked every frame.  You can turn these features
	// off to improve performance if you don't need them.
	PrimaryComponentTick.bCanEverTick = true;

	// ...
}


// Called when the game starts
void UExplosionComponent::BeginPlay()
{
	Super::BeginPlay();

	// ...
	
}


// Called every frame
void UExplosionComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	// ...
}

void UExplosionComponent::Explode(FVector explosionCenter, bool canDamageOwner)
{
	if (!GetOwner())
	{
		return;
	}

	// 파라미터가 (0,0,0)이면 Owner 위치를 사용
	const bool bUseOwnerLocation = explosionCenter.IsNearlyZero(1.0f);
	const FVector centerLocation = bUseOwnerLocation
		? GetOwner()->GetActorLocation()
		: explosionCenter;

	HandleExplosion(centerLocation, canDamageOwner);
}
void UExplosionComponent::HandleExplosion(const FVector& centerLocation, bool canDamageOwner)
{
	// 1) Overlap 검사
	TArray<FOverlapResult> overlaps;
	FCollisionQueryParams params(NAME_None, false, GetOwner());
	GetWorld()->OverlapMultiByChannel(
		overlaps,
		centerLocation,
		FQuat::Identity,
		ECC_GameDamage,
		FCollisionShape::MakeSphere(_radius),
		params
	);

	if (!overlaps.IsEmpty())
	{
		ApplyDamageToOverlaps(overlaps, centerLocation, canDamageOwner);
	}

	// 2) 이펙트 재생
	if (_effect && FMath::IsFinite(_radius) && _radius > 0.f)
	{
		const float ReferenceRadius = FMath::IsFinite(EffectReferenceRadius)
			? FMath::Max(EffectReferenceRadius, 1.f) : 300.f;
		const float EffectScale = _radius / ReferenceRadius;
		UGameplayStatics::SpawnEmitterAtLocation(GetWorld(), _effect, centerLocation,
			FRotator::ZeroRotator, FVector(EffectScale));
	}
}

// 폭발 중심에 가까운 충돌체부터 확인해 같은 유닛의 같은 부위에는 한 번만 피해를 주고 서로 다른 부위는 각각 처리한다.
void UExplosionComponent::ApplyDamageToOverlaps(const TArray<FOverlapResult>& Overlaps, const FVector& centerLocation, bool canDamageOwner)
{
	// 폭심지(폭발 중심)는 보통 이 컴포넌트를 가진 액터의 위치로 사용한다.
	const FVector center = centerLocation;

    // Keep distinct body parts but count a body part only once per blast.
    TMap<ACharacterBase*, TSet<EBodyPart>> HitParts;
    TArray<FOverlapResult> Ordered = Overlaps;
    Ordered.StableSort([&center](const FOverlapResult& A, const FOverlapResult& B)
    {
        const auto* AComp = A.GetComponent();
        const auto* BComp = B.GetComponent();
        return (AComp ? FVector::DistSquared(center, AComp->GetComponentLocation()) : TNumericLimits<double>::Max())
             < (BComp ? FVector::DistSquared(center, BComp->GetComponentLocation()) : TNumericLimits<double>::Max());
    });
    for (const FOverlapResult& overlap : Ordered)
	{
		AActor* hitActor = overlap.GetActor();
		UPrimitiveComponent* hitComp = overlap.GetComponent();

		// 액터나 컴포넌트가 유효하지 않으면 스킵
		if (!IsValid(hitActor) || !IsValid(hitComp))
		{
			continue;
		}

		// 자기 자신에게 피해를 줄 것인가?
		if (!canDamageOwner && hitActor == GetOwner())
		{
			continue;
		}

		// 히트박스가 아닌 콜리전이라면 스킵 (예: HitBox 태그로 구분한다고 가정)
		//if (!hitComp->ComponentTags.Contains("HitBox"))
		//{
		//	continue;
		//}
				
		// 폭심지와 콜리전 위치 사이 거리로 피해 비율 계산
		const FVector colliderLoc = hitComp->GetComponentLocation();
		const float distance = FVector::Dist(center, colliderLoc);
		const float ratio = FMath::Clamp(1.0f - (distance / _radius), 0.0f, 1.0f);
		const float actualDmg = _damage * ratio;

		// 실제 피해량이 0 이하라면 의미가 없으므로 스킵
		if (actualDmg <= 0.0f)
		{
			continue;
		}

		// FPointDamageEvent 기반 필드(FHitResult)를 채워준다.
		FHitResult hitInfo;
		hitInfo.TraceStart = center;
        FVector SurfacePoint;
        // When the blast center is inside a hit box, its own position supplies the side of the hit.
        hitInfo.ImpactPoint = hitComp->GetClosestPointOnCollision(center, SurfacePoint) > 0.f ? SurfacePoint : center;
		hitInfo.Component = hitComp;
		hitInfo.bBlockingHit = true;

		// 이번 콜리전에 대한 커스텀 데미지 이벤트를 새로 생성한다.
		FCDamageEvent damageEvent;
		damageEvent.HitInfo = hitInfo;
		// 폭심지 -> 콜리전 방향(넉백/이펙트 방향 등으로 활용 가능)
		damageEvent.ShotDirection = (colliderLoc - center).GetSafeNormal();

		// 폭발이 주는 실제 피해량을 BaseDamage로 전달
		damageEvent.BaseDamage = static_cast<int32>(actualDmg);
		// 필요하면 여기서 내구 피해/철거 피해를 따로 설정할 수 있다.
		damageEvent.DurabilityDamage = static_cast<int32>(actualDmg);
		damageEvent.DemolitionDamage = static_cast<int32>(_demolitionDamage);
		damageEvent.PenetrationLevel = static_cast<int32>(_penetrationLevel);

		// 폭발 피해 플래그와 이번에 맞은 콜리전 컴포넌트 설정
		damageEvent.IsExplosionDamage = true;
        damageEvent.ColComp = hitComp;

        if (auto* Character = Cast<ACharacterBase>(hitActor))
        {
            if (hitComp->GetCollisionProfileName() != FName(TEXT("HitBox")))
                continue;
            const auto* ResolvedPart = Character->ResolveHitPartStat(damageEvent);
            if (!ResolvedPart)
                continue;
            const EBodyPart Part = ResolvedPart == Character->GetStatComponent()->GetCoreStat()
                ? EBodyPart::Core : Character->GetHittedPart(&damageEvent);
            auto& Parts = HitParts.FindOrAdd(Character);
            if (Parts.Contains(Part))
                continue;
            Parts.Add(Part);
        }

		// 데미지 타입 (나중에 폭발 전용 UCDamageType BP로 교체 가능)
		damageEvent.DamageTypeClass = UCDamageType::StaticClass();

		// 최종적으로 이 액터의 TakeDamage를 호출한다.
		// ACharacterBase라면 FCDamageEvent를 받아서 부위/장갑/폭발저항까지 모두 계산한다.
		hitActor->TakeDamage(
			actualDmg,
			damageEvent,
			GetOwner()->GetInstigatorController(),
			GetOwner()
		);
	}
}