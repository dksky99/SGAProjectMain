// Fill out your copyright notice in the Description page of Project Settings.


#include "EnemyReinforceManager.h"
#include "../Character/Enemy/Enemy.h"
#include "../Character/Enemy/EnemySquad.h"
#include "../Character/Enemy/Squad/ReinforceSquadSpawner.h"
#include "TimerManager.h"

// Sets default values
AEnemyReinforceManager::AEnemyReinforceManager()
{
 	// Set this actor to call Tick() every frame.  You can turn this off to improve performance if you don't need it.
	PrimaryActorTick.bCanEverTick = true;

}

bool AEnemyReinforceManager::TryReinforceCall(FVector CallPoint, FVector TargetPoint, AActor* Target)
{
    return IsCallable() && TryDeploy(CallPoint, TargetPoint, Target, true);
}

bool AEnemyReinforceManager::TryMissionCall(FVector CallPoint, FVector TargetPoint, AActor* Target)
{
    return TryDeploy(CallPoint, TargetPoint, Target, false);
}

bool AEnemyReinforceManager::TryDeploy(FVector CallPoint, FVector TargetPoint, AActor* Target, bool bSpendCharge)
{
    auto* Spawner = GetExtraSpawner();
    auto* Squad = GetExtraCallableSquad();
    if (!Spawner || !Squad)
    {
        return false;
    }

    FOnSquadDeploymentFinished Finished;
    if (bSpendCharge)
    {
        Finished.BindUObject(this, &AEnemyReinforceManager::OnPaidDeploymentFinished);
    }
    if (!Spawner->TryActivateDeployment(Squad, CallPoint, MoveTemp(Finished)))
    {
        return false;
    }

    // The warm-up reserves the pool before commands are applied or a charge is spent.
    if (IsValid(Target))
    {
        Squad->Command_Attack(Target);
    }
    else
    {
        Squad->Command_Search(TargetPoint);
    }

    if (bSpendCharge)
    {
        _callAbleCount = FMath::Min(_callAbleCount, _maxCallAbleCount) - 1;
        _isCallable = false;
        SetNextCallableTimer();
        SetCallCountTimer();
    }
    return true;
}

// 유료 호출은 실제로 배치된 유닛이 없을 때만 횟수를 환불한다.
void AEnemyReinforceManager::OnPaidDeploymentFinished(int32 SpawnedCount)
{
    if (SpawnedCount == 0)
    {
        // A refund preserves the current recharge schedule when another charge is still missing.
        const int32 Capacity = FMath::Max(0, _maxCallAbleCount);
        _callAbleCount = FMath::Clamp(_callAbleCount + 1, 0, Capacity);
        if (_callAbleCount == Capacity)
        {
            GetWorldTimerManager().ClearTimer(_callCountTimer);
        }
    }
}

// Called when the game starts or when spawned
void AEnemyReinforceManager::BeginPlay()
{
	Super::BeginPlay();
	_callAbleCount = FMath::Max(0, _maxCallAbleCount);
	Init();
	
}

void AEnemyReinforceManager::Init()
{

	FActorSpawnParameters param;
	param.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	for (auto pair : _squadList)
	{
		for (int i = 0; i < pair.Value; i++)
		{
			auto temp = GetWorld()->SpawnActor< AEnemySquad>(pair.Key, FVector::ZeroVector, FRotator::ZeroRotator, param);
			_squadPool.Add(temp);
		}
	}

	for (int i = 0; i < 5; i++)
	{
		
		auto temp = GetWorld()->SpawnActor< AReinforceSquadSpawner>(AReinforceSquadSpawner::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, param);
		_spawnerPool.Add(temp);
	}

}

AReinforceSquadSpawner* AEnemyReinforceManager::GetExtraSpawner()
{
	for (auto squad : _spawnerPool)
	{
		if (IsValid(squad) && !squad->IsActivatedSpawner())
			return squad;
	}

	return nullptr;
}

// Called every frame
void AEnemyReinforceManager::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

}

AEnemySquad* AEnemyReinforceManager::GetExtraCallableSquad()
{
    for (AEnemySquad* Squad : _squadPool)
    {
        if (IsValid(Squad) && Squad->IsCallableSquad() && Squad->GetReadyUnitCount() > 0)
        {
            return Squad;
        }
    }

    return nullptr;
}



void AEnemyReinforceManager::SetNextCallableTimer()
{
    if (_nextReinforceCallTime > 0.f)
    {
        GetWorldTimerManager().SetTimer(_nextReinforceTimer, this, &AEnemyReinforceManager::SetReinforceCallable, _nextReinforceCallTime, false);
    }
    else
    {
        SetReinforceCallable();
    }
}

void AEnemyReinforceManager::SetCallCountTimer()
{
    const int32 Capacity = FMath::Max(0, _maxCallAbleCount);
    if (_callAbleCount >= Capacity || GetWorldTimerManager().TimerExists(_callCountTimer))
    {
        return;
    }

    // Spending a second charge must not restart the first charge's recharge.
    if (_countAddTime > 0.f)
    {
        GetWorldTimerManager().SetTimer(_callCountTimer, this, &AEnemyReinforceManager::AddCallableCount, _countAddTime, false);
    }
    else
    {
        _callAbleCount = Capacity;
    }
}

void AEnemyReinforceManager::AddCallableCount()
{
    GetWorldTimerManager().ClearTimer(_callCountTimer);
    const int32 Capacity = FMath::Max(0, _maxCallAbleCount);
    _callAbleCount = FMath::Clamp(_callAbleCount, 0, Capacity);
    if (_callAbleCount < Capacity)
    {
        ++_callAbleCount;
    }
    SetCallCountTimer();
}

void AEnemyReinforceManager::SetReinforceCallable()
{
	_isCallable = true;
}

bool AEnemyReinforceManager::IsCallable()
{
    return _maxCallAbleCount > 0 && _callAbleCount > 0 && _isCallable;
}
