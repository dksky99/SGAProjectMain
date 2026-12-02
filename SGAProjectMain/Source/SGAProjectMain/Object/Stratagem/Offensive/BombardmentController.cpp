// Fill out your copyright notice in the Description page of Project Settings.


#include "BombardmentController.h"
#include "GameFramework/ProjectileMovementComponent.h"

// Sets default values
ABombardmentController::ABombardmentController()
{
 	// Set this actor to call Tick() every frame.  You can turn this off to improve performance if you don't need it.
	PrimaryActorTick.bCanEverTick = false;

}

// Called when the game starts or when spawned
void ABombardmentController::BeginPlay()
{
	Super::BeginPlay();

	
}

void ABombardmentController::SpawnNextWave()
{
	if (_waveIdx >= _waveCount)
	{
		Destroy();
		return;
	}

	_shellIdxInWave = 0;

	GetWorldTimerManager().SetTimer(
		_intraWaveTimer,
		this,
		&ABombardmentController::SpawnNextShell,
		_intraWaveInterval,
		true
	);
}

void ABombardmentController::SpawnNextShell()
{
	if (_shellIdxInWave >= _shellsPerWave)
	{
		GetWorldTimerManager().ClearTimer(_intraWaveTimer);

		_waveIdx++;

		GetWorldTimerManager().SetTimer(
			_waveTimer,
			this,
			&ABombardmentController::SpawnNextWave,
			_waveInterval,
			false
		);
		return;
	}

	const FVector target = SampleTargetLocation();
	SpawnOneShellAt(target);

	_shellIdxInWave++;
}

void ABombardmentController::SpawnOneShellAt(const FVector& target)
{
	if (!_projectileClass)
	{
		return;
	}

	const FVector spawnLocation = GetShellSpawnLocation(target);

	// ¹æÇâ = Å¸±ê - ½ºÆù À§Ä¡
	const FVector direction = (target - spawnLocation).GetSafeNormal();
	const FRotator spawnRotation = direction.Rotation();

	FActorSpawnParameters sp;
	sp.Owner = _owner ? _owner : this;
	sp.Instigator = _owner ? Cast<APawn>(_owner) : nullptr;
	sp.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;

	AActor* shell = GetWorld()->SpawnActor<AActor>(_projectileClass, spawnLocation, spawnRotation, sp);
	if (shell)
	{
		// ProjectileMovement°¡ ÀÖÀ¸¸é ³«ÇÏ ¼Óµµ Àû¿ë
		if (UProjectileMovementComponent* pm = shell->FindComponentByClass<UProjectileMovementComponent>())
		{
			pm->Velocity = direction * _dropSpeed;
		}
	}
}

FVector ABombardmentController::SampleTargetLocation() const
{
	// ·£´ı »êÆ÷: _impactCenter ±âÁØÀ¸·Î ¹İ°æ _scatterRadius ³» ±Õµî »ùÇÃ¸µ
	const float r = _rng.FRandRange(0.0f, _scatterRadius);
	const float th = _rng.FRandRange(0.0f, 2.0f * PI);
	return _impactCenter + FVector(FMath::Cos(th) * r, FMath::Sin(th) * r, 0.0f);
}

FVector ABombardmentController::GetShellSpawnLocation(const FVector& Target) const
{
    if (const AActor* Ship = LaunchActor.Get())
    {
        return Ship->GetActorLocation();
    }

    // êµ¬ì¶•í•¨ì´ ì—†ëŠ” ë ˆë²¨ì—ì„œë„ ì°©íƒ„ì  ìœ„ì—ì„œ í¬íƒ„ì„ ìƒì„±í•œë‹¤.
    return Target + FVector(0.f, 0.f, _dropHeight);
}

void ABombardmentController::InitializeBombardment(float startDelay, AActor* InLaunchActor)
{
	// ÇÇ°İ Áß½ÉÀº ÄÁÆ®·Ñ·¯ ½ºÆù À§Ä¡(= ½ÅÈ£±â À§Ä¡)
	_impactCenter = GetActorLocation();
    LaunchActor = InLaunchActor;

	// ¿À³Ê ÂüÁ¶
	_owner = GetOwner();

	// RNG ÃÊ±âÈ­
	if (_seed != 0)
	{
		_rng.Initialize(_seed);
	}

	_waveIdx = 0;
	_shellIdxInWave = 0;

	_startDelay = FMath::Max(startDelay, 0.0f);

	FTimerHandle startTimer;
	// _startDelay ÈÄ¿¡ Ã¹ ¿şÀÌºê ½ÃÀÛ
	GetWorldTimerManager().SetTimer(
		startTimer,
		this,
		&ABombardmentController::SpawnNextWave,
		_startDelay,
		false
	);
}

float ABombardmentController::GetEstimatedFirstImpactDelay() const
{
	// ¿şÀÌºê³ª Æ÷Åº ¼ö°¡ 0ÀÌ¸é Æø°İÀÌ ÀÏ¾î³ªÁö ¾ÊÀ¸¹Ç·Î 0.0f ¹İÈ¯
	if (_waveCount <= 0 || _shellsPerWave <= 0)
	{
		return 0.0f;
	}

	const float speed = FMath::Max(_dropSpeed, KINDA_SMALL_NUMBER);

	// Ã¹ ¹øÂ° Æ÷Åº ½ºÆù ½ÃÁ¡ = BeginPlay ±âÁØ _startDelay + _intraWaveInterval ÈÄ
	const float firstShellSpawnDelay = _startDelay + _intraWaveInterval;

	const FVector spawnLocation = GetShellSpawnLocation(_impactCenter);

	// µµÂø ÁöÁ¡: Æø°İ Áß½É(_impactCenter) ±ÙÃ³¶ó°í º¸°í, Áß½É±îÁö °Å¸®·Î ±Ù»ç
	const FVector impactLocation = _impactCenter;

	// ½ºÆù À§Ä¡ ¡æ Æø°İ Áß½É±îÁö ½ÇÁ¦ ÀÌµ¿ °Å¸®
	const float travelDistance = FVector::Dist(spawnLocation, impactLocation);
	const float dropTime = travelDistance / speed;

	// BeginPlay ±âÁØ Ã¹ Åº µµÂø±îÁö = ½ºÆù µô·¹ÀÌ + ÀÌµ¿ ½Ã°£
	return firstShellSpawnDelay + dropTime;
}

float ABombardmentController::GetEstimatedBombardDuration() const
{
	// ¿şÀÌºê³ª Æ÷Åº ¼ö°¡ 0ÀÌ¸é Æø°İÀÌ ÀÏ¾î³ªÁö ¾ÊÀ¸¹Ç·Î 0.0f ¹İÈ¯
	if (_waveCount <= 0 || _shellsPerWave <= 0)
	{
		return 0.0f;
	}

	const int32 waves = FMath::Max(_waveCount, 0);
	const int32 shellsPerWaveMinusOne = FMath::Max(_shellsPerWave - 1, 0);
	const int32 wavesMinusOne = FMath::Max(_waveCount - 1, 0);

	const float intraWaveTimeTotal =
		static_cast<float>(waves) * static_cast<float>(shellsPerWaveMinusOne) * _intraWaveInterval;
	const float interWaveTimeTotal =
		static_cast<float>(wavesMinusOne) * _waveInterval;

	// Ã¹ Åº µµÂø ÀÌÈÄ ¡æ ¸¶Áö¸· Åº µµÂø±îÁö °É¸®´Â ½Ã°£
	return intraWaveTimeTotal + interWaveTimeTotal;
}

