// Fill out your copyright notice in the Description page of Project Settings.


#include "DropPod.h"
#include "DropPodMovementComponent.h"

#include "Kismet/GameplayStatics.h"
#include "LandscapeHeightfieldCollisionComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/CapsuleComponent.h"
#include "GeometryCollection/GeometryCollectionComponent.h"
#include "CollisionQueryParams.h"
#include "Engine/EngineTypes.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "Engine/OverlapResult.h"
#include "Kismet/KismetMathLibrary.h"
#include "Engine/DamageEvents.h"

#include "HellPodBase.h"
#include "../../Map/BroadcastTower.h"
#include "../../Map/DestructFieldActor.h"
#include "../../../SGAProjectMain.h"

// Sets default values
ADropPod::ADropPod()
{
 	// Set this actor to call Tick() every frame.  You can turn this off to improve performance if you don't need it.
	PrimaryActorTick.bCanEverTick = false;

	_mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	_mesh->SetNotifyRigidBodyCollision(true);
	_mesh->SetGenerateOverlapEvents(true);

	RootComponent = _mesh;

	_projectile = CreateDefaultSubobject<UDropPodMovementComponent>(TEXT("Projectile"));
	_projectile->ProjectileGravityScale = 0.0f;
	_projectile->InitialSpeed = 0.f;
	_projectile->MaxSpeed = 10000.f;
	_projectile->bRotationFollowsVelocity = false;
	_projectile->UpdatedComponent = _mesh;
}

// Called when the game starts or when spawned
void ADropPod::BeginPlay()
{
	Super::BeginPlay();

	if (_mesh)
	{
		_mesh->OnComponentBeginOverlap.AddDynamic(this, &ADropPod::OnBeginOverlap);

		_mesh->SetNotifyRigidBodyCollision(true);

		_mesh->SetCollisionResponseToChannel(ECC_GameDamage, ECR_Overlap);
	}
	
}

void ADropPod::OnBeginOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor,
    UPrimitiveComponent* OtherComp, int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult)
{
    const ACharacter* Character = Cast<ACharacter>(OtherActor);
    if (IsValid(OtherComp) && (OtherComp->GetCollisionProfileName() == FName(TEXT("HitBox"))
        || (Character && OtherComp == Character->GetCapsuleComponent())))
    {
        ApplyDescentImpact(OtherActor, OtherComp, bFromSweep ? SweepResult : FHitResult());
    }
}

void ADropPod::ApplyDescentImpact(AActor* Actor, UPrimitiveComponent* Component, const FHitResult& Hit)
{
    if (!HasAuthority() || _isGrounded || !IsValid(Actor) || Actor == this || !IsValid(Component))
    {
        return;
    }

    // 한 번의 낙하에서 캡슐과 부위 히트박스 또는 여러 컴포넌트가 겹쳐도 한 번만 피해를 준다.
    bool bAlreadyDamaged = false;
    DamagedActors.Add(TWeakObjectPtr<AActor>(Actor), &bAlreadyDamaged);
    if (bAlreadyDamaged)
    {
        return;
    }

    FCDamageEvent DamageEvent(UCDamageType::StaticClass());
    DamageEvent.HitInfo = Hit;
    DamageEvent.HitInfo.Component = Component;
    if (!Hit.GetComponent())
    {
        DamageEvent.HitInfo.ImpactPoint = Component->GetComponentLocation();
        DamageEvent.HitInfo.Location = DamageEvent.HitInfo.ImpactPoint;
    }
    DamageEvent.ShotDirection = _projectile->Velocity.GetSafeNormal();
    DamageEvent.Damage = _damage;
    DamageEvent.BaseDamage = static_cast<int32>(_damage);
    DamageEvent.DurabilityDamage = DamageEvent.BaseDamage;
    DamageEvent.DemolitionDamage = LandingDemolitionDamage;
    DamageEvent.PenetrationLevel = 10;
    DamageEvent.ColComp = Component;
    Actor->TakeDamage(_damage, DamageEvent, GetInstigatorController(), this);

    // The broadcast tower already applies its own fracture field when it receives damage.
    if (IsValid(Actor) && IsValid(Component) && Component->IsA<UGeometryCollectionComponent>()
        && !Actor->IsA<ABroadcastTower>())
    {
        if (auto* Field = GetWorld()->SpawnActor<ADestructFieldActor>(DamageEvent.HitInfo.ImpactPoint, FRotator::ZeroRotator))
        {
            Field->ActivateField(DamageEvent.HitInfo.ImpactPoint);
        }
    }
}

bool ADropPod::IsLandableSurface(const AActor* OtherActor, const UPrimitiveComponent* OtherComp) const
{
    if (!IsValid(OtherActor) || !IsValid(OtherComp) || OtherActor->IsA<ACharacter>())
    {
        return false;
    }

    // 야외는 Landscape 충돌을 바닥으로 사용한다. 인공 착륙장은 태그로 명시한다.
    const FName LandingTag(TEXT("HellpodLandingSurface"));
    return OtherComp->IsA<ULandscapeHeightfieldCollisionComponent>()
        || OtherComp->ComponentHasTag(LandingTag) || OtherActor->ActorHasTag(LandingTag);
}

void ADropPod::LaunchOverlappedActors(const FVector& hitPoint)
{
	FVector origin = hitPoint;
	FVector extent = _mesh->Bounds.BoxExtent;

	TArray<FOverlapResult> overlaps;
	FCollisionShape box = FCollisionShape::MakeBox(extent);
	FCollisionQueryParams params;
	params.AddIgnoredActor(this);

	// 이미 튕겨낸 액터 저장용
	TSet<AActor*> ejectedActors;

	// 헬포드 전체 높이 계산 (cm 단위)
	float hellpodHeight = extent.Z * 2.0f;
	constexpr float g = 980.f;  // 중력 가속도(cm/s²)
	// 헬포드 높이에 도달하기 위한 최소 초기속도
	float minVelocity = FMath::Sqrt(2.f * g * hellpodHeight);

	ECollisionChannel channelsToCheck[] = { ECC_Pawn, ECC_PhysicsBody };
	for (ECollisionChannel channel : channelsToCheck)
	{
		if (GetWorld()->OverlapMultiByChannel(overlaps, origin, FQuat::Identity, channel, box, params))
		{
			for (auto& result : overlaps)
			{
				AActor* overlappedActor = result.GetActor();
				if (!overlappedActor) continue;

				UPrimitiveComponent* primComp = Cast<UPrimitiveComponent>(result.Component.Get());
				if (!primComp) continue;

				// 이미 처리한 액터는 스킵
				if (ejectedActors.Contains(overlappedActor))
					continue;

				// ── 캐릭터 처리: 히트박스 컴포넌트인지 확인 ──
				if (ACharacter* character = Cast<ACharacter>(overlappedActor))
				{
					const bool bIsHitBoxProfile = (primComp->GetCollisionProfileName() == FName(TEXT("HitBox")));

					// 히트박스가 아니면 캐릭터는 튕기지 않음
					if (!(bIsHitBoxProfile)) continue;

					// 중복 방지 마킹
					ejectedActors.Add(overlappedActor);

					// 기존 질량역수 방식 속도 + 최소 보장 속도
					const float mass = FMath::Max(primComp->GetMass(), 1.0f);
					float rawVelocity = 800.0f / mass;
					float finalVelocityZ = FMath::Max(rawVelocity, minVelocity);

					character->LaunchCharacter(FVector(0.0f, 0.0f, finalVelocityZ), true, true);
					continue;
				}

				// ── 물리 오브젝트(아이템) 튕김 ──
				if (primComp->IsSimulatingPhysics())
				{
					ejectedActors.Add(overlappedActor);

					float mass = FMath::Max(primComp->GetMass(), 1.0f);
					float rawImpulseZ = mass * 300.0f;
					float minImpulseZ = mass * minVelocity;
					float finalImpulseZ = FMath::Max(rawImpulseZ, minImpulseZ);

					primComp->AddImpulse(FVector(0.0f, 0.0f, finalImpulseZ), NAME_None, true);
				}
			}
			overlaps.Reset();
		}
	}
}

void ADropPod::SpawnInternalActor(const FVector& SpawnLocation)
{
	if (!_dropPodToSpawn)
		return;

	FActorSpawnParameters spawnParams;
	spawnParams.Owner = this;
	spawnParams.Instigator = GetInstigator();
	spawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	// 헬포드면: 높이만큼 아래에서 스폰 준비
	if (_dropPodToSpawn->IsChildOf(AHellPodBase::StaticClass()))
	{
		float hellHeight = 0.0f;
		if (const AActor* cdo = _dropPodToSpawn->GetDefaultObject<AActor>())
		{
			if (const UPrimitiveComponent* primOnCDO = cdo->FindComponentByClass<UPrimitiveComponent>())
			{
				hellHeight = primOnCDO->Bounds.BoxExtent.Z * 2.0f;
			}
		}
		if (hellHeight <= 0.0f)
			hellHeight = 200.0f;  // 안전값

		// 아래로 내린 시작 위치 계산
		const FVector startBelow = SpawnLocation - FVector::UpVector * hellHeight;

		// 콜리전 끄고 아래에서 스폰
		AActor* spawned = GetWorld()->SpawnActorDeferred<AActor>(
			_dropPodToSpawn,
			FTransform(GetActorRotation(), startBelow),
			this,
			nullptr,
			ESpawnActorCollisionHandlingMethod::AlwaysSpawn
		);

		if (!spawned)
			return;

		if (UPrimitiveComponent* rootPrim = Cast<UPrimitiveComponent>(spawned->GetRootComponent()))
		{
			rootPrim->SetCollisionEnabled(ECollisionEnabled::NoCollision);  // 바닥과 충돌 방지
		}

		UGameplayStatics::FinishSpawningActor(spawned, spawned->GetActorTransform());

		return; 
	}

	// 헬포드가 아니면 원래 위치에 바로 스폰
	GetWorld()->SpawnActor<AActor>(_dropPodToSpawn, SpawnLocation, GetActorRotation(), spawnParams);
}

void ADropPod::HandleGroundLanding(const FVector& hitPoint)
{
    if (_isGrounded)
    {
        return;
    }
    _isGrounded = true;
	// 포드를 착지 지점으로 이동 (회전은 그대로: 수직 유지)
	_projectile->StopMovementImmediately();
	_projectile->SetComponentTickEnabled(false);
	SetActorLocation(hitPoint, false);

	_mesh->SetGenerateOverlapEvents(false);
	_mesh->SetCollisionProfileName(UCollisionProfile::BlockAllDynamic_ProfileName);

	LaunchOverlappedActors(hitPoint);
	SpawnInternalActor(hitPoint);
}

void ADropPod::DestroySelf()
{
	SetLifeSpan(1.0f); // 자기 자신을 1초뒤에 지운다
}
