// Fill out your copyright notice in the Description page of Project Settings.


#include "GunBulletBase.h"

#include "Components/SphereComponent.h"
#include "Particles/ParticleSystemComponent.h"
#include "GameFramework/ProjectileMovementComponent.h"
#include "Kismet/GameplayStatics.h"

#include "../Data/GunDataTable.h"
#include "../Object/Explosive/ExplosionComponent.h"
#include "../Character/CharacterBase.h"
#include "../Character/Enemy/Squad/FactorySquadSpawner.h"
#include "../Character/StatComponent.h"
#include "../SGAProjectMain.h"

// Sets default values
AGunBulletBase::AGunBulletBase()
{
 	// Set this actor to call Tick() every frame.  You can turn this off to improve performance if you don't need it.
	PrimaryActorTick.bCanEverTick = true;

    _collisionComp = CreateDefaultSubobject<USphereComponent>(TEXT("SphereComp"));
    _collisionComp->SetNotifyRigidBodyCollision(true); // OnHit 이벤트에 필요
    _collisionComp->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
    //_collisionComp->SetCollisionResponseToAllChannels(ECR_Overlap);
    RootComponent = _collisionComp;

    // 이동 컴포넌트
    _projectileMovement = CreateDefaultSubobject<UProjectileMovementComponent>(TEXT("ProjectileMovement"));
    _projectileMovement->InitialSpeed = _projectileData._initialSpeed * 100.f;
    _projectileMovement->MaxSpeed = _projectileData._initialSpeed * 100.f;
    _projectileMovement->bRotationFollowsVelocity = true;
    _projectileMovement->SetUpdatedComponent(_collisionComp);

    // 폭발 컴포넌트
    _explosionComponent = CreateDefaultSubobject<UExplosionComponent>(TEXT("ExplosionComponent"));
}

// Called when the game starts or when spawned
void AGunBulletBase::BeginPlay()
{
	Super::BeginPlay();

    _collisionComp->OnComponentBeginOverlap.AddDynamic(this, &AGunBulletBase::OnBulletOverlap);
    _collisionComp->OnComponentHit.AddDynamic(this, &AGunBulletBase::OnBulletHit);

    if (GetOwner())
        _collisionComp->IgnoreActorWhenMoving(GetOwner(), true);
    if (GetInstigator())
        _collisionComp->IgnoreActorWhenMoving(GetInstigator(), true);

    _prevLoc = GetActorLocation();
    _baseSpeed = _projectileMovement->InitialSpeed;
}

// Called every frame
void AGunBulletBase::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

    FVector curLoc = GetActorLocation();
    _moveDistance += FVector::Dist(curLoc, _prevLoc);
    _prevLoc = curLoc;
    
    // 기본 속도에서 감속량 적용   
	float speedFalloffMultiplier = CalculateSpeedFalloffMultiplier(_moveDistance / 100.f);
	float targetSpeed = _baseSpeed * speedFalloffMultiplier;
	float curSpeed = _projectileMovement->Velocity.Size();
    //UE_LOG(LogTemp, Log, TEXT("CurSpeed: %f"), curSpeed);

	if (curSpeed < 10.f)    // 속도가 거의 0에 도달했으면 파괴
    {
        if (_projectileData._type == EGunProjectileType::Explosive && !_isExploded)
        {
            _isExploded = true;
			Explode();
        }

        if (!IsActorBeingDestroyed() && !IsPendingKillPending())
            Destroy();
        return;
    }
    
    FVector newVelocity = _projectileMovement->Velocity.GetSafeNormal() * targetSpeed;
    _projectileMovement->Velocity = newVelocity;
    _projectileMovement->MaxSpeed = targetSpeed;
}

void AGunBulletBase::OnBulletOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp, int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult)
{
    if (IsActorBeingDestroyed() || IsPendingKillPending())
        return;

    if (_isExploded) // 폭발했다면 OnHit 발생 안함
        return;

    if (OtherActor && OtherActor != this)
    {
        if (_hitComponents.Contains(OtherComp))
            return; // 같은 부위를 두 번 공격하지 않음

        if (OtherComp->GetCollisionProfileName() != FName(TEXT("HitBox")))
            return; // 히트박스 콜리전만 공격

        FCDamageEvent damageEvent;
        damageEvent.ColComp = OtherComp;
        damageEvent.HitInfo = SweepResult;
        if (!bFromSweep)
        {
            const FVector Origin = GetActorLocation();
            FVector SurfacePoint;
            damageEvent.HitInfo.ImpactPoint = OtherComp->GetClosestPointOnCollision(Origin, SurfacePoint) > 0.f
                ? SurfacePoint : Origin;
            damageEvent.HitInfo.ImpactNormal = (Origin - OtherComp->GetComponentLocation()).GetSafeNormal();
        }

        int32 armorValue = 0;
        if (auto* Character = Cast<ACharacterBase>(OtherActor))
            if (const auto* Part = Character->ResolveHitPartStat(damageEvent))
                armorValue = Part->_partAV;

        int32 ap = 0;
        EHitOutcome outcome = CalculateHitOutcome(armorValue, damageEvent.HitInfo, ap);

        UE_LOG(LogTemp, Log, TEXT("AV=%d"), armorValue);

        // 속도에 비례하는 최종 데미지
        int32 finalBaseDamage = _projectileData._baseDamage
            * (_projectileMovement->Velocity.Size() / _baseSpeed); 
		int32 finalDurabilityDamage = _projectileData._vsDurableDamage
			* (_projectileMovement->Velocity.Size() / _baseSpeed);

        FVector shotDirection = _projectileMovement->Velocity.GetSafeNormal(); // 데미지 방향

        // 과관통이거나 도탄이 아닐 경우 총알 정지
        if (outcome != EHitOutcome::OverPenetrating && outcome != EHitOutcome::Ricochet)
        {
            _projectileMovement->StopMovementImmediately();
            _collisionComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            _collisionComp->SetGenerateOverlapEvents(false);
        }

		// 커스텀 데미지 이벤트 생성
		// FPointDamageEvent 기반 정보 세팅
		damageEvent.ShotDirection = shotDirection;

		// 일반 피해 / 내구 피해를 동일 값으로 두면,
		// StatComponent에서 Durability 비율로 섞어도 최종 크기는 유지됩니다.
		damageEvent.BaseDamage = finalBaseDamage;
		damageEvent.DurabilityDamage = finalDurabilityDamage;
		damageEvent.DemolitionDamage = _projectileData._demolitionDamage;
		damageEvent.PenetrationLevel = ap; 
		damageEvent.Stagger = _projectileData._stagger;
		damageEvent.PushForce = _projectileData._pushForce;

		damageEvent.IsExplosionDamage = false;     // 총알은 폭발이 아님
		damageEvent.ColComp = OtherComp;

		// 데미지 타입: 나중에 총알별 UCDamageType BP를 만들어서 바꿔주셔도 됩니다.
		damageEvent.DamageTypeClass = UCDamageType::StaticClass();

		// 실제 데미지 적용
		OtherActor->TakeDamage(
            finalBaseDamage,             // DamageAmount (이벤트/로그용)
			damageEvent,                 // 커스텀 데미지 이벤트
			GetInstigatorController(),   // 가해자 컨트롤러
			this                         // 데미지 발생 주체 (총알)
		);

		PlayImpactEffect(SweepResult);

        UE_LOG(LogTemp, Warning, TEXT("DamageAmount: %d"), finalBaseDamage);

        if (_bulletHitEvent.IsBound())
            _bulletHitEvent.Broadcast(outcome);

        _hitComponents.Add(OtherComp); // 공격한 부위 저장 -> 중복 방지

        ProcessHitOutcome(outcome, damageEvent.HitInfo);

        if (_projectileData._type == EGunProjectileType::Explosive)
        {
            _isExploded = true;
            Explode();
            if (!IsActorBeingDestroyed() && !IsPendingKillPending())
                Destroy();
        }
    }

    UE_LOG(LogTemp, Log, TEXT("Bullet Hit!"));
}

void AGunBulletBase::OnBulletHit(UPrimitiveComponent* HitComp, AActor* OtherActor, UPrimitiveComponent* OtherComp, FVector NormalImpulse, const FHitResult& Hit)
{
    if (IsActorBeingDestroyed() || IsPendingKillPending())
        return;

    if (!IsValid(OtherActor) || !IsValid(OtherComp) || _isExploded) return;

	FVector velocity = _projectileMovement->Velocity;
    _projectileMovement->StopMovementImmediately();

    int32 finalBaseDamage = _projectileData._baseDamage * (velocity.Size() / _baseSpeed);

    const FVector ShotDirection = velocity.GetSafeNormal();
    if (OtherActor->IsA<AFactorySquadSpawner>())
    {
        // 굴의 표면 메시도 피격 부위로 넘겨 기존 철거 기준을 적용한다.
        FCDamageEvent DamageEvent(UCDamageType::StaticClass());
        DamageEvent.Damage = finalBaseDamage;
        DamageEvent.BaseDamage = finalBaseDamage;
        DamageEvent.ShotDirection = ShotDirection;
        DamageEvent.HitInfo = Hit;
        DamageEvent.ColComp = OtherComp;
        DamageEvent.DemolitionDamage = static_cast<int32>(_projectileData._demolitionDamage);
        OtherActor->TakeDamage(finalBaseDamage, DamageEvent, GetInstigatorController(), this);
    }
    else
    {
        const FPointDamageEvent DamageEvent(finalBaseDamage, Hit, ShotDirection, UCDamageType::StaticClass());
        OtherActor->TakeDamage(finalBaseDamage, DamageEvent, GetInstigatorController(), this);
    }

	PlayImpactEffect(Hit);
    
    if (_projectileData._type == EGunProjectileType::Explosive)
    {
        _isExploded = true;
        Explode();
    }

    if (!IsActorBeingDestroyed() && !IsPendingKillPending())
        Destroy();
}

void AGunBulletBase::Explode()
{
    if (_explosionComponent)
    {
        if (_projectileData._explosionDemolitionDamage != INDEX_NONE)
        {
            _explosionComponent->SetDemolitionDamage(_projectileData._explosionDemolitionDamage);
        }
        _explosionComponent->Explode();
    }

    //UGameplayStatics::ApplyRadialDamageWithFalloff(
    //    this,
    //    _bulletData._explosionDamage,   // 중심 폭발 피해
    //    0.f,                            // 최소 피해
    //    GetActorLocation(),             // 폭발 위치
    //    _bulletData._innerRadius,       // 최대 피해 거리
    //    _bulletData._outerRadius,       // 최소 피해 거리
    //    1.0f,                           // 거리에 비례하여 피해 감소
    //    UDamageType::StaticClass(),     
    //    TArray<AActor*>(),              // 무시 액터 목록
    //    this,
    //    GetInstigatorController(),
    //    ECC_Visibility
    //);

    //// 디버깅용
    //FColor drawColor = FColor::Red;
    //DrawDebugSphere(GetWorld(), GetActorLocation(), _bulletData._innerRadius, 10, drawColor, false, 1.0f);
    //DrawDebugSphere(GetWorld(), GetActorLocation(), _bulletData._outerRadius, 10, drawColor, false, 1.0f);
}

float AGunBulletBase::CalculateSpeedFalloffMultiplier(float distance)
{
    float falloff = 0.0f;

    if (distance <= 25.f) // 25m까지
    {
        float alpha = distance / 25.0f;
        falloff = FMath::Lerp(0.0f, _projectileData._falloff25, alpha);
    }
    else if (distance <= 50.f) // 50m까지
    {
        float alpha = (distance - 25.0f) / 25.0f;
        falloff = FMath::Lerp(_projectileData._falloff25, _projectileData._falloff50, alpha);
    }
    else if (distance <= 100.f) // 100m까지
    {
        float alpha = (distance - 50.0f) / 50.0f;
        falloff = FMath::Lerp(_projectileData._falloff50, _projectileData._falloff100, alpha);
    }
    else
    {
        // 50~100m 구간의 감속 기울기
        float perMeterFalloff = (_projectileData._falloff100 - _projectileData._falloff50) / 50.0f;

        // 100m 이후부터는 50~100m 구간의 감속 기울기 사용
        float extraFalloff = perMeterFalloff * ((distance - 100.f));
        falloff = _projectileData._falloff100 + extraFalloff;
    }

    falloff = FMath::Clamp(falloff, 0.f, 1.f);
    return 1.0f - falloff;
}

// 탄환이 충돌한 부위 기준으로 방어력을 조회해 명중한 부위와 관통 계산이 일치하도록 한다.
EHitOutcome AGunBulletBase::CalculateHitOutcome(int32 AV, const FHitResult& SweepResult, int32& AP)
{
    FVector incidentVec = (-_projectileMovement->Velocity).GetSafeNormal(); // 입사 벡터
    FVector normalVec = SweepResult.ImpactNormal.GetSafeNormal(); // 노말 벡터
    float cos = FMath::Clamp(FVector::DotProduct(incidentVec, normalVec), -1.f, 1.f);
    float IncidenceDeg = FMath::RadiansToDegrees(FMath::Acos(cos)); // 입사각

    // 입사각에 따른 관통력 정도
    FArmorPenetration armorPenetration = _projectileData._armorPenetration;
    if (IncidenceDeg < 25.f)            AP = armorPenetration._direct;   
    else if (IncidenceDeg < 60.f)       AP = armorPenetration._slightAngle;     
    else if (IncidenceDeg < 80.f)       AP = armorPenetration._largeAngle;    
    else                                AP = armorPenetration._extremeAngle;

    AP -= _penetrationCount; // 한 번 관통할 때마다 관통력 감소

    if (AP > AV + 1) return EHitOutcome::OverPenetrating; // 2단계 이상 많으면 과관통
    else if (AP > AV) return EHitOutcome::FullPenetrate; // 1단계 많으면 완전 관통
    else if (AP == AV) return EHitOutcome::Penetrate;   // 같으면 관통
    else return EHitOutcome::Ricochet;                  // 적으면 도탄
}

void AGunBulletBase::ProcessHitOutcome(EHitOutcome outcome, const FHitResult& SweepResult)
{
    switch (outcome)
    {
    case EHitOutcome::OverPenetrating:
    {
        _penetrationCount++;
        _baseSpeed *= (1.f - _projectileData._falloffPenetration); // 기본 속도 감소
        FVector newVelocity = _projectileMovement->Velocity * (1.f - _projectileData._falloffPenetration);
        _projectileMovement->Velocity = newVelocity;
        _projectileMovement->MaxSpeed = newVelocity.Size();
        _projectileMovement->UpdateComponentVelocity();
        break;
    }

    case EHitOutcome::FullPenetrate:
    case EHitOutcome::Penetrate:
        if (!IsActorBeingDestroyed() && !IsPendingKillPending())
            Destroy();
        break;

    case EHitOutcome::Ricochet:
    {
        FVector vector = _projectileMovement->Velocity;
        FVector normalVec = SweepResult.ImpactNormal.GetSafeNormal();
        FVector reflected = FMath::GetReflectionVector(vector, normalVec);  // 반사각 계산
        _projectileMovement->Velocity = reflected * 0.6f;
        _projectileMovement->UpdateComponentVelocity();
        break;
    }

    default:
        break;
    }
}

int32 AGunBulletBase::SurfaceToAV(EPhysicalSurface surface)
{
    switch (surface)
    {
    case SurfaceType1: return 0; // AV0_UnarmoredI
    case SurfaceType2: return 1; // AV1_UnarmoredII
    case SurfaceType3: return 2; // AV2_Light
    case SurfaceType4: return 3; // AV3_Medium
    case SurfaceType5: return 4; // AV4_Heavy
    case SurfaceType6: return 5; // AV5_TankI
    case SurfaceType7: return 6; // AV6_TankII
    default:           return 0;
    }
}

void AGunBulletBase::PlayImpactEffect(const FHitResult& HitResult)
{
    if (_effect)
    {
        UParticleSystemComponent* PSC =
            UGameplayStatics::SpawnEmitterAtLocation(
            GetWorld(),
            _effect,
			HitResult.ImpactPoint
        );
    }
}

void AGunBulletBase::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    if (_collisionComp)
    {
        _collisionComp->OnComponentBeginOverlap.RemoveAll(this);
        _collisionComp->OnComponentHit.RemoveAll(this);
    }

    _hitComponents.Empty();

    Super::EndPlay(EndPlayReason);
}

void AGunBulletBase::InitializeProjectile(FGunProjectileData data)
{
    _projectileData = data;
    _projectileMovement->InitialSpeed = data._initialSpeed * 100.f;
    _projectileMovement->MaxSpeed = data._initialSpeed * 100.f;
    _baseSpeed = _projectileMovement->InitialSpeed;
    _prevLoc = GetActorLocation();
}

