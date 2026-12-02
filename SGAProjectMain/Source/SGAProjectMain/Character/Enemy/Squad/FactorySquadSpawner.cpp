// Fill out your copyright notice in the Description page of Project Settings.


#include "FactorySquadSpawner.h"
#include "../EnemySquad.h"
#include "TimerManager.h"
#include "Kismet/GameplayStatics.h"
#include "../../../Object/CDamageType.h"
AFactorySquadSpawner::AFactorySquadSpawner():Super()
{

    PrimaryActorTick.bCanEverTick = true; 

    PrimaryActorTick.bStartWithTickEnabled = false;
    PrimaryActorTick.TickInterval = 0.5f;
    _callRadius = 0.0f;

    _minSpawnInterval = 4.0f;
    _maxSpawnInterval = 6.0f;

    _maxSpawnCount = 4;
}
void AFactorySquadSpawner::BeginPlay()
{

    Super::BeginPlay();
}
void AFactorySquadSpawner::Tick(float DeltaTime)
{

	Super::Tick(DeltaTime);

    CheckDistanceToTarget();

}

void AFactorySquadSpawner::ActivateSpawner(AEnemySquad* Squad, FVector Location)
{
    if (!HasAuthority() || bFactoryDestroyed || !IsValid(Squad) || IsActivatedSpawner())
    {
        return;
    }

    Super::ActivateSpawner(Squad, Location);
    SetActorTickEnabled(true);
}

void AFactorySquadSpawner::DeactivateSpawner()
{
    SetActorTickEnabled(false);
    Super::DeactivateSpawner();
}

void AFactorySquadSpawner::CheckDistanceToTarget()
{
    if (!IsActivatedSpawner() || !IsSpawnerReady())
    {
        return;
    }

    // 인덱스 0은 항상 첫 번째 로컬 플레이어입니다.
    APlayerController* PlayerController0 = UGameplayStatics::GetPlayerController(
        GetWorld(),
        0 
    );

    if (PlayerController0)
    {
        auto pawn = PlayerController0->GetPawn();
        if (pawn == nullptr)
            return;
        float distance = GetDistanceTo(pawn);
        if (distance < _alertRange)
        {

            SpawnUnits();
        }
    }
}

float AFactorySquadSpawner::TakeDamage(float DamageAmount, const FDamageEvent& DamageEvent,
    AController* EventInstigator, AActor* DamageCauser)
{
    if (HasAuthority() && DamageEvent.GetTypeID() == FCDamageEvent::ClassID)
    {
        ProcessDamage(static_cast<const FCDamageEvent*>(&DamageEvent));
    }
    return Super::TakeDamage(DamageAmount, DamageEvent, EventInstigator, DamageCauser);
}

void AFactorySquadSpawner::ProcessDamage(const FCDamageEvent* DamageEvent)
{
    if (DamageEvent)
    {
        // Damage without a hit component gets the outside-surface threshold.
        const bool bCore = IsValid(DamageEvent->ColComp) && DamageEvent->ColComp->ComponentHasTag(TEXT("Core"));
        if (DamageEvent->DemolitionDamage >= (bCore ? 20.f : 40.f))
        {
            DestroyFactory();
        }
    }
}

// 공장이 파괴될 때 진행 중인 배치와 분대 연결을 정리해 파괴 후 추가 생성이 이어지지 않게 한다.
void AFactorySquadSpawner::DestroyFactory()
{
    if (!bFactoryDestroyed)
    {
        bFactoryDestroyed = true;
        DeactivateSpawner();
        _onFactoryDestroyed.Broadcast(this);
    }
}

void AFactorySquadSpawner::CallFinishAction()
{
    if (SuccessfulSpawnCount > 0 && _spawnerCoolTime > 0.f)
    {
        // Start cooldown after a real batch. An empty pool can be checked again on the next proximity tick.
        _spawnerReady = false;
        GetWorldTimerManager().SetTimer(_spawnerTimer, this, &ASquadSpawner::SpawnerCoolDownFinish, _spawnerCoolTime, false);
    }
}
