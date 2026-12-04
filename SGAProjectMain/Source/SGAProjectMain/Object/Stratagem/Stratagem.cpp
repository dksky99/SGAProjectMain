// Fill out your copyright notice in the Description page of Project Settings.

#include "Stratagem.h"
#include "GameFramework/ProjectileMovementComponent.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/Character.h"
#include "../../Character/HellDiver/HellDiver.h"
#include "Offensive/BombardmentController.h"
#include "Offensive/EagleStrikeController.h"
#include "../../UI/StratagemEtaWidget.h"
#include "../../MainGameMode.h"

AStratagem::AStratagem()
{
	PrimaryActorTick.bCanEverTick = true;
}

bool AStratagem::Throw(FVector Direction)
{
    if (BeaconState != EBeaconState::Held || !_objectToSpawn || !Super::Throw(Direction))
        return false;

    BeaconState = EBeaconState::InFlight;
    GetWorldTimerManager().SetTimer(_destroyTimerHandle, this, &AStratagem::OnLifeTimeExpired,
        FMath::Max(.1f, _lifeTime), false);
    return true;
}

void AStratagem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	// 1) 아직 ETA가 준비 안 됐으면, 몽타주의 현재 섹션이 Loop인지 확인
	if (!_isEtaReady && BeaconState >= EBeaconState::Anchored)
	{
		if (_animMontage && _mesh)
		{
			if (UAnimInstance* animInst = _mesh->GetAnimInstance())
			{
				if (animInst->Montage_IsPlaying(_animMontage))
				{
					const FName currentSection = animInst->Montage_GetCurrentSection(_animMontage);
					if (currentSection == TEXT("Loop"))
					{
						_isEtaReady = true;
					}
				}
			}
		}
	}

	if (_impactRemain > 0.0f)
	{
		_impactRemain -= DeltaTime;

		if (_impactRemain <= 0.0f)
		{
			// 공격형: 첫 폭격까지 끝났고, 폭격 구간 시간이 남아 있다면 한 번만 교체
			if (_type == EStratagemType::Offensive && _bombardRemain > 0.0f)
			{
				_impactRemain = _bombardRemain;
				_bombardRemain = 0.0f;
			}
		}

		// 남은 시간이 완전히 0이 되면 제거
		if (_impactRemain <= 0.0f && BeaconState == EBeaconState::Deployed)
		{
			DestroySelf();
		}
	}
}

void AStratagem::DeployStratagem()
{
    if (BeaconState != EBeaconState::Anchored)
        return;

    BeaconState = EBeaconState::Deployed;
    if (bAttachedToCharacter)
    {
        // 포드가 생성되는 시점에 비컨의 월드 위치를 고정한다. 이후 낙하는 수직으로 진행한다.
        LandingPoint = GetActorLocation();
        DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);
        bAttachedToCharacter = false;
    }

    if (!_objectToSpawn)
    {
        DestroySelf();
        return;
    }

    FActorSpawnParameters SpawnParams;
    SpawnParams.Owner = this;
    SpawnParams.Instigator = GetInstigator();

    if (_type == EStratagemType::Offensive)
    {
        SetupOffensiveStratagem(LandingPoint, SpawnParams);
        if (_impactRemain <= 0.f && _bombardRemain <= 0.f)
            DestroySelf();
    }
    else if (!SpawnNonAttackDropPod(LandingPoint, SpawnParams) || _impactRemain <= 0.f)
    {
        DestroySelf();
    }
}

void AStratagem::OnHit(UPrimitiveComponent* HitComp, AActor* OtherActor, UPrimitiveComponent* OtherComp,
    FVector NormalImpulse, const FHitResult& Hit)
{
    if (BeaconState != EBeaconState::InFlight || !Hit.bBlockingHit || Hit.ImpactPoint.ContainsNaN())
        return;

    UPrimitiveComponent* Surface = Hit.GetComponent();
    AActor* HitActor = Hit.GetActor();
    if (!IsValid(Surface) || !IsValid(HitActor) || HitActor == this || HitActor == GetOwner())
        return;

    const bool bCharacterHit = _type != EStratagemType::Offensive && HitActor->IsA<ACharacter>();
    if (!bCharacterHit && !IsSurfaceAttachable(Hit))
        return;

    // 부착 전에 상태를 바꿔 같은 프레임의 추가 충돌이 배치를 중복 호출하지 않게 한다.
    BeaconState = EBeaconState::Anchored;
    LandingPoint = Hit.ImpactPoint;
    GetWorldTimerManager().ClearTimer(_destroyTimerHandle);
    _projectileMovement->StopSimulating(Hit);
    SetActorRotation(FRotator::ZeroRotator);

    if (bCharacterHit)
    {
        // 메시 충돌에 본 이름이 있으면 본을, 캡슐이나 히트박스 충돌은 맞은 컴포넌트를 따라간다.
        const FName Bone = !Hit.BoneName.IsNone() && Surface->DoesSocketExist(Hit.BoneName) ? Hit.BoneName : NAME_None;
        bAttachedToCharacter = AttachToComponent(Surface, FAttachmentTransformRules::KeepWorldTransform, Bone);
    }

    if (_animMontage)
    {
        if (UAnimInstance* Anim = _mesh->GetAnimInstance())
            Anim->Montage_Play(_animMontage);
    }

    if (_type == EStratagemType::Offensive)
    {
        DeployStratagem();
        return;
    }

    _impactRemain = ComputeNonAttackTotalLifetime(LandingPoint);
    if (_deployDelay <= 0.f)
        DeployStratagem();
    else
        GetWorldTimerManager().SetTimer(_deployTimerHandle, this, &AStratagem::DeployStratagem, _deployDelay, false);
}

void AStratagem::ShowEtaAtScreenPosition(const FVector2D& screenPosition, int32 etaSec, APlayerController* ownerPC)
{
	if (_impactRemain <= 0.0f)
	{
		return;
	}

	if (!ownerPC)
	{
		return;
	}

	if (!_etaWidget)
	{
		if (!_etaWidgetClass)
		{
			// 클래스가 세팅되지 않았다면 아무것도 하지 않음
			return;
		}

		_etaWidget = CreateWidget<UStratagemEtaWidget>(ownerPC, _etaWidgetClass);
		if (_etaWidget)
		{
			_etaWidget->AddToViewport(150);
		}
	}

	if (_etaWidget)
	{
		_etaWidget->SetEtaSeconds(etaSec);
		_etaWidget->SetWidgetScreenPosition(screenPosition);
		_etaWidget->SetIndicatorVisible(true);
	}
}

void AStratagem::HideEta()
{
	if (_etaWidget)
	{
		_etaWidget->SetIndicatorVisible(false);
	}
}

bool AStratagem::IsSurfaceAttachable(const FHitResult& Hit) const
{
    const UPrimitiveComponent* Surface = Hit.GetComponent();
    const AActor* HitActor = Hit.GetActor();
    return !HitActor->IsA<APawn>() && Surface->GetCollisionObjectType() == ECC_WorldStatic
        && FVector::DotProduct(Hit.ImpactNormal, FVector::UpVector) > 0.5f;
}

float AStratagem::ComputeNonAttackTotalLifetime(const FVector& targetLocation) const
{
	// 드랍포드 스폰 위치: 타깃 위치 위로 _dropHeight 만큼
	const FVector spawnLocation = targetLocation + FVector(0.0f, 0.0f, _dropHeight);

	const float speed = FMath::Max(_dropSpeed, 1.0f);
	const float distance = FVector::Dist(spawnLocation, targetLocation);
	const float travelTime = distance / speed;

	// 부착 시점 기준: _deployDelay 대기 + travelTime 낙하
	return FMath::Max(0.f, _deployDelay) + travelTime;
}

bool AStratagem::SpawnNonAttackDropPod(const FVector& targetLocation, const FActorSpawnParameters& sp)
{
	// 비공격형: 신호기 바로 위에서 떨어뜨림
	const FVector spawnLocation = targetLocation + FVector(0.0f, 0.0f, _dropHeight);

	const FVector direction = (targetLocation - spawnLocation).GetSafeNormal();
	const FRotator spawnRotation = FRotator(0.0f, direction.Rotation().Yaw, 0.0f);

	const float speed = FMath::Max(_dropSpeed, 1.0f);

	if (AActor* spawned = GetWorld()->SpawnActor<AActor>(_objectToSpawn, spawnLocation, spawnRotation, sp))
	{
		if (UProjectileMovementComponent* projectile = spawned->FindComponentByClass<UProjectileMovementComponent>())
		{
			projectile->Velocity = direction * speed;
		}
		return true;
	}
	return false;
}

void AStratagem::SetupOffensiveStratagem(const FVector& targetLocation, const FActorSpawnParameters& sp)
{
	const FVector spawnLocation = targetLocation;
	const FRotator spawnRotation = FRotator::ZeroRotator;

	// 일단 액터로 스폰
	AActor* spawned = GetWorld()->SpawnActor<AActor>(_objectToSpawn, spawnLocation, spawnRotation, sp);
	if (!spawned)
	{
		return;
	}

	// 먼저 궤도 폭격 컨트롤러인지 확인
	if (ABombardmentController* bc = Cast<ABombardmentController>(spawned))
	{
		// _deployDelay 후 폭격 시작
        const auto* GameMode = GetWorld()->GetAuthGameMode<AMainGameMode>();
        bc->InitializeBombardment(_deployDelay, GameMode ? GameMode->GetSuperDestroyer() : nullptr);

		const float firstImpactDelay = bc->GetEstimatedFirstImpactDelay();
		const float bombardDuration = bc->GetEstimatedBombardDuration();

		// 1단계: 첫 폭격까지
		_impactRemain = firstImpactDelay;

		// 2단계: 폭격 구간
		_bombardRemain = bombardDuration;

		return;
	}

	// 궤도 폭격이 아니라면, 이글 컨트롤러인지 확인
	if (AEagleStrikeController* ec = Cast<AEagleStrikeController>(spawned))
	{
		// 이글 공격 초기화
		ec->InitializeStrike(_deployDelay);

		// 첫 폭탄 ETA
		const float firstImpactDelay = ec->ComputeEtaToFirstImpact();

		_impactRemain = firstImpactDelay;
		_bombardRemain = 0.0f; // 이글은 "지속 폭격 시간" 개념이 별도로 없으면 0.0f

		return;
	}
}

void AStratagem::DestroySelf()
{
    GetWorldTimerManager().ClearTimer(_deployTimerHandle);
    Super::DestroySelf();
}

void AStratagem::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    if (IsValid(_etaWidget))
        _etaWidget->RemoveFromParent();

    Super::EndPlay(EndPlayReason);
}
