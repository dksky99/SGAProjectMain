// Fill out your copyright notice in the Description page of Project Settings.


#include "TimedGrenadeBase.h"

#include "SGAProjectMain/SGAProjectMain.h"
#include "../ExplosionComponent.h"
#include "../../../Character/HellDiver/HellDiver.h"

#include "Engine/EngineTypes.h"
#include "Engine/OverlapResult.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetMathLibrary.h"
#include "Engine/DamageEvents.h"
#include "Engine/OverlapResult.h"
#include "TimerManager.h"

ATimedGrenadeBase::ATimedGrenadeBase()
{
	_explosionComponent = CreateDefaultSubobject<UExplosionComponent>(TEXT("ExplosionComponent"));
}

void ATimedGrenadeBase::StartCookingGrenade()
{
    if (bFuseLit || _isExploded || !GetWorld())
        return;

    // 점화가 시작되면 입력이나 몽타주가 중단되어도 같은 타이머가 계속 흐른다.
    bFuseLit = true;
    _cookedTime = GetWorld()->GetTimeSeconds();
    FuseEndTime = _cookedTime + _totalFuseTime;
    if (_totalFuseTime <= 0.f)
    {
        ExplodeGrenade();
        return;
    }

    GetWorldTimerManager().SetTimer(_explosionTimerHandle, this, &ATimedGrenadeBase::ExplodeGrenade, _totalFuseTime, false);
}

bool ATimedGrenadeBase::Throw(FVector Direction)
{
    if (!IsFuseLit())
        return false;

    if (!IsFuseTimeRemaining())
    {
        ExplodeGrenade();
        return false;
    }

    return Super::Throw(Direction);
}

void ATimedGrenadeBase::ExplodeGrenade()
{
    if (!IsFuseLit())
        return;

    _isExploded = true;
    GetWorldTimerManager().ClearTimer(_explosionTimerHandle);
    if (IsValid(_owner))
        _owner->OnHeldGrenadeExpired(this);
    _explosionComponent->Explode();
    DestroySelf();
}

bool ATimedGrenadeBase::IsFuseTimeRemaining() const
{
    return IsFuseLit() && GetRemainingFuseTime() > 0.f;
}

float ATimedGrenadeBase::GetRemainingFuseTime() const
{
    return IsFuseLit() && GetWorld() ? FMath::Max(0.f, FuseEndTime - GetWorld()->GetTimeSeconds()) : 0.f;
}
