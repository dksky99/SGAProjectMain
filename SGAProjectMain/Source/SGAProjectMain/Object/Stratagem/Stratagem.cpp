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

	// 1) ¾ÆÁ÷ ETA°¡ ÁØºñ ¾È µÆÀ¸¸é, ¸ùÅ¸ÁÖÀÇ ÇöÀç ¼½¼ÇÀÌ LoopÀÎÁö È®ÀÎ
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
			// °ø°İÇü: Ã¹ Æø°İ±îÁö ³¡³µ°í, Æø°İ ±¸°£ ½Ã°£ÀÌ ³²¾Æ ÀÖ´Ù¸é ÇÑ ¹ø¸¸ ±³Ã¼
			if (_type == EStratagemType::Offensive && _bombardRemain > 0.0f)
			{
				_impactRemain = _bombardRemain;
				_bombardRemain = 0.0f;
			}
		}

		// ³²Àº ½Ã°£ÀÌ ¿ÏÀüÈ÷ 0ÀÌ µÇ¸é Á¦°Å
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
        // í¬ë“œê°€ ìƒì„±ë˜ëŠ” ì‹œì ì— ë¹„ì»¨ì˜ ì›”ë“œ ìœ„ì¹˜ë¥¼ ê³ ì •í•œë‹¤. ì´í›„ ë‚™í•˜ëŠ” ìˆ˜ì§ìœ¼ë¡œ ì§„í–‰í•œë‹¤.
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

    // ë¶€ì°© ì „ì— ìƒíƒœë¥¼ ë°”ê¿” ê°™ì€ í”„ë ˆì„ì˜ ì¶”ê°€ ì¶©ëŒì´ ë°°ì¹˜ë¥¼ ì¤‘ë³µ í˜¸ì¶œí•˜ì§€ ì•Šê²Œ í•œë‹¤.
    BeaconState = EBeaconState::Anchored;
    LandingPoint = Hit.ImpactPoint;
    GetWorldTimerManager().ClearTimer(_destroyTimerHandle);
    _projectileMovement->StopSimulating(Hit);
    SetActorRotation(FRotator::ZeroRotator);

    if (bCharacterHit)
    {
        // ë©”ì‹œ ì¶©ëŒì— ë³¸ ì´ë¦„ì´ ìˆìœ¼ë©´ ë³¸ì„, ìº¡ìŠì´ë‚˜ íˆíŠ¸ë°•ìŠ¤ ì¶©ëŒì€ ë§ì€ ì»´í¬ë„ŒíŠ¸ë¥¼ ë”°ë¼ê°„ë‹¤.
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
			// Å¬·¡½º°¡ ¼¼ÆÃµÇÁö ¾Ê¾Ò´Ù¸é ¾Æ¹«°Íµµ ÇÏÁö ¾ÊÀ½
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
	// µå¶øÆ÷µå ½ºÆù À§Ä¡: Å¸±ê À§Ä¡ À§·Î _dropHeight ¸¸Å­
	const FVector spawnLocation = targetLocation + FVector(0.0f, 0.0f, _dropHeight);

	const float speed = FMath::Max(_dropSpeed, 1.0f);
	const float distance = FVector::Dist(spawnLocation, targetLocation);
	const float travelTime = distance / speed;

	// ºÎÂø ½ÃÁ¡ ±âÁØ: _deployDelay ´ë±â + travelTime ³«ÇÏ
	return FMath::Max(0.f, _deployDelay) + travelTime;
}

bool AStratagem::SpawnNonAttackDropPod(const FVector& targetLocation, const FActorSpawnParameters& sp)
{
	// ºñ°ø°İÇü: ½ÅÈ£±â ¹Ù·Î À§¿¡¼­ ¶³¾î¶ß¸²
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

	// ÀÏ´Ü ¾×ÅÍ·Î ½ºÆù
	AActor* spawned = GetWorld()->SpawnActor<AActor>(_objectToSpawn, spawnLocation, spawnRotation, sp);
	if (!spawned)
	{
		return;
	}

	// ¸ÕÀú ±Ëµµ Æø°İ ÄÁÆ®·Ñ·¯ÀÎÁö È®ÀÎ
	if (ABombardmentController* bc = Cast<ABombardmentController>(spawned))
	{
		// _deployDelay ÈÄ Æø°İ ½ÃÀÛ
        const auto* GameMode = GetWorld()->GetAuthGameMode<AMainGameMode>();
        bc->InitializeBombardment(_deployDelay, GameMode ? GameMode->GetSuperDestroyer() : nullptr);

		const float firstImpactDelay = bc->GetEstimatedFirstImpactDelay();
		const float bombardDuration = bc->GetEstimatedBombardDuration();

		// 1´Ü°è: Ã¹ Æø°İ±îÁö
		_impactRemain = firstImpactDelay;

		// 2´Ü°è: Æø°İ ±¸°£
		_bombardRemain = bombardDuration;

		return;
	}

	// ±Ëµµ Æø°İÀÌ ¾Æ´Ï¶ó¸é, ÀÌ±Û ÄÁÆ®·Ñ·¯ÀÎÁö È®ÀÎ
	if (AEagleStrikeController* ec = Cast<AEagleStrikeController>(spawned))
	{
		// ÀÌ±Û °ø°İ ÃÊ±âÈ­
		ec->InitializeStrike(_deployDelay);

		// Ã¹ ÆøÅº ETA
		const float firstImpactDelay = ec->ComputeEtaToFirstImpact();

		_impactRemain = firstImpactDelay;
		_bombardRemain = 0.0f; // ÀÌ±ÛÀº "Áö¼Ó Æø°İ ½Ã°£" °³³äÀÌ º°µµ·Î ¾øÀ¸¸é 0.0f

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
