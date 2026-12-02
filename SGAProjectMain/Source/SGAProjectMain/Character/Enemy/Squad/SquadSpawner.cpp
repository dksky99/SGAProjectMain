// Fill out your copyright notice in the Description page of Project Settings.

#include "SquadSpawner.h"
#include "../EnemySquad.h"

#include "NavigationInvokerComponent.h"
#include "NavigationSystem.h"
#include "TimerManager.h"

ASquadSpawner::ASquadSpawner()
{
    PrimaryActorTick.bCanEverTick = false;

    _navInvokerComponent = CreateDefaultSubobject<UNavigationInvokerComponent>(TEXT("NavInvoker"));
    _navInvokerComponent->SetAutoActivate(false);
    _root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
    SetRootComponent(_root);
    _spawnPoint = CreateDefaultSubobject<USceneComponent>(TEXT("SpawnPoint"));
    _spawnPoint->SetupAttachment(RootComponent);
    _spawnPoint->SetRelativeLocation(FVector::ZeroVector);
}

void ASquadSpawner::ActivateSpawner(AEnemySquad* Squad, FVector)
{
    if (!IsValid(Squad) || IsActivatedSpawner())
    {
        return;
    }

    // A destroyed squad can leave a timer pending until its next scheduled callback.
    CancelSpawnBatch();
    GetWorldTimerManager().ClearTimer(_spawnerTimer);
    _spawnerReady = true;
    _squad = Squad;
    _navInvokerComponent->SetActive(true, true);
}

bool ASquadSpawner::IsActivatedSpawner() const
{
    return IsValid(_squad);
}

void ASquadSpawner::DeactivateSpawner()
{
    CancelSpawnBatch();
    GetWorldTimerManager().ClearTimer(_spawnerTimer);
    _spawnerReady = true;
    _squad = nullptr;
    _navInvokerComponent->SetActive(false);
}

void ASquadSpawner::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    // A destroyed spawner must release its squad even if the first spawn is still pending.
    CancelSpawnBatch();
    GetWorldTimerManager().ClearTimer(_spawnerTimer);
    Super::EndPlay(EndPlayReason);
}

void ASquadSpawner::SpawnUnits()
{
    StartSpawnBatch();
}

// 배치 시작 순간의 준비 슬롯과 최대 생성 수로 예산을 고정해 도중에 반환된 유닛이 이번 생성을 늘리지 않게 한다.
void ASquadSpawner::StartSpawnBatch(float FirstSpawnDelay)
{
    if (!IsActivatedSpawner() || !IsSpawnerReady())
    {
        return;
    }

    // Even an uncapped wave is bounded by the number ready at the start.
    // Units returned during the wave cannot keep extending its spawn budget.
    const int32 AvailableCount = _squad->GetReadyUnitCount();
    _curSpawnCount = _maxSpawnCount < 0 ? AvailableCount : FMath::Min(_maxSpawnCount, AvailableCount);
    SuccessfulSpawnCount = 0;
    if (_curSpawnCount == 0)
    {
        CallFinishAction();
        return;
    }

    bSpawnBatchActive = true;
    _squad->BeginSpawnBatch();
    if (FirstSpawnDelay > 0.f)
    {
        GetWorldTimerManager().SetTimer(_spawnTimer, this, &ASquadSpawner::CallRemainUnit, FirstSpawnDelay, false);
    }
    else
    {
        CallRemainUnit();
    }
}

void ASquadSpawner::CallRemainUnit()
{
    if (!bSpawnBatchActive)
    {
        return;
    }

    AEnemySquad* Squad = _squad;
    const EPatrolSpawnResult Result = IsValid(Squad) ? TrySpawnNextUnit(*Squad) : EPatrolSpawnResult::NoReadyUnit;
    if (!bSpawnBatchActive || _squad != Squad)
    {
        return;
    }
    if (Result == EPatrolSpawnResult::WaitingForNavigation)
    {
        // Keep the slot reserved while the first patrol area streams in and builds navigation.
        GetWorldTimerManager().SetTimer(_spawnTimer, this, &ASquadSpawner::CallRemainUnit, .5f, false);
        return;
    }
    if (Result != EPatrolSpawnResult::Spawned)
    {
        // Another factory may have taken the last ready unit. Finish without spending a slot.
        FinishSpawnBatch();
        return;
    }

    ++SuccessfulSpawnCount;
    if (--_curSpawnCount == 0)
    {
        FinishSpawnBatch();
        return;
    }

    const double LowerInterval = FMath::Min(_minSpawnInterval, _maxSpawnInterval);
    const double UpperInterval = FMath::Max(_minSpawnInterval, _maxSpawnInterval);
    const float Interval = static_cast<float>(FMath::RandRange(LowerInterval, UpperInterval));
    if (FMath::IsFinite(Interval) && Interval > 0.f)
    {
        GetWorldTimerManager().SetTimer(_spawnTimer, this, &ASquadSpawner::CallRemainUnit, Interval, false);
    }
    else
    {
        // A zero interval still yields to the game thread without recursive spawning.
        _spawnTimer = GetWorldTimerManager().SetTimerForNextTick(this, &ASquadSpawner::CallRemainUnit);
    }
}

EPatrolSpawnResult ASquadSpawner::TrySpawnNextUnit(AEnemySquad& Squad)
{
    return Squad.TrySpawnPooledUnit(GetSpawnPoint()) ? EPatrolSpawnResult::Spawned : EPatrolSpawnResult::NoReadyUnit;
}

void ASquadSpawner::FinishSpawnBatch()
{
    CancelSpawnBatch();
    CallFinishAction();
}

void ASquadSpawner::CancelSpawnBatch()
{
    GetWorldTimerManager().ClearTimer(_spawnTimer);
    _curSpawnCount = 0;
    if (bSpawnBatchActive)
    {
        bSpawnBatchActive = false;
        if (IsValid(_squad))
        {
            _squad->EndSpawnBatch();
        }
    }
}

FVector ASquadSpawner::GetSpawnPoint()
{
    const FVector Position = _spawnPoint ? _spawnPoint->GetComponentLocation() : GetActorLocation();
    auto* NavigationSystem = UNavigationSystemV1::GetNavigationSystem(GetWorld());
    FNavLocation RandomLocation;
    if (NavigationSystem && _callRadius > 0.f
        && NavigationSystem->GetRandomPointInNavigableRadius(Position, _callRadius, RandomLocation))
    {
        return RandomLocation.Location;
    }

    // Factories with radius zero use their authored spawn point directly.
    return Position;
}

void ASquadSpawner::SpawnerCoolDownFinish()
{
    _spawnerReady = true;
}

void ASquadSpawner::CallFinishAction()
{
}
