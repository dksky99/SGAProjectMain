// Fill out your copyright notice in the Description page of Project Settings.


#include "EnemyPatrolManager.h"
#include "../Character/Enemy/Squad/ReinforceSquadSpawner.h"
#include "../Character/Enemy/EnemySquad.h"
#include "Components/SplineComponent.h"
#include "../Character/Enemy/AI/Patrol/CPatrolPath.h"

AEnemyPatrolManager::AEnemyPatrolManager()
{
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.TickInterval = 5.f;
}

void AEnemyPatrolManager::BeginPlay()
{
    Super::BeginPlay();
    if (HasAuthority())
    {
        Init();
    }
    else
    {
        SetActorTickEnabled(false);
    }
}

void AEnemyPatrolManager::Init()
{
    TArray<FPatrolDeployment> Deployments = PatrolDeployments;
    if (Deployments.IsEmpty())
    {
        // Preserve the loaded order of the two legacy fields for maps saved before explicit assignments.
        for (const auto& Entry : _squadList)
        {
            for (int32 Index = 0; Index < Entry.Value && Deployments.Num() < _paths.Num(); ++Index)
            {
                const int32 PathIndex = Deployments.Num();
                auto& Deployment = Deployments.AddDefaulted_GetRef();
                Deployment.Path = _paths[PathIndex];
                Deployment.SquadClass = Entry.Key;
            }
        }
        if (Deployments.Num() != _paths.Num())
        {
            UE_LOG(LogTemp, Warning, TEXT("%s has %d patrol paths but only %d legacy squad assignments"),
                *GetName(), _paths.Num(), Deployments.Num());
        }
    }

    FActorSpawnParameters Params;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    for (const auto& Deployment : Deployments)
    {
        const auto* Spline = IsValid(Deployment.Path) ? Deployment.Path->GetSpline() : nullptr;
        if (!Spline || Spline->GetNumberOfSplinePoints() < 2 || !Deployment.SquadClass
            || DeploymentPaths.Contains(Deployment.Path))
        {
            UE_LOG(LogTemp, Warning, TEXT("%s skipped invalid or duplicate patrol assignment for %s"),
                *GetName(), *GetNameSafe(Deployment.Path.Get()));
            continue;
        }

        auto* Spawner = GetWorld()->SpawnActor<AReinforceSquadSpawner>(
            AReinforceSquadSpawner::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, Params);
        if (!Spawner)
        {
            continue;
        }
        auto* Squad = GetWorld()->SpawnActor<AEnemySquad>(
            Deployment.SquadClass, FVector::ZeroVector, FRotator::ZeroRotator, Params);
        if (!Squad)
        {
            Spawner->Destroy();
            continue;
        }
        DeploymentPaths.Add(Deployment.Path);
        _squadPool.Add(Squad);
        _spawners.Add(Spawner);
    }
}

void AEnemyPatrolManager::Tick(float DeltaTime)
{
    Super::Tick(DeltaTime);
    GetExtraCallableSquad();
}

void AEnemyPatrolManager::GetExtraCallableSquad()
{
    for (int32 Index = 0; Index < DeploymentPaths.Num(); ++Index)
    {
        DeploySquad(_squadPool[Index], _spawners[Index], DeploymentPaths[Index]);
    }
}

// 배치 시 분대와 스플라인을 함께 결정하여 유닛이 경로 시작점부터 순찰할 수 있게 한다.
bool AEnemyPatrolManager::DeploySquad(AEnemySquad* Squad, AReinforceSquadSpawner* Spawner, ACPatrolPath* Path)
{
    const auto* Spline = IsValid(Path) ? Path->GetSpline() : nullptr;
    if (!Spline || Spline->GetNumberOfSplinePoints() < 2 || !CheckRestoredSquad(Squad, Spawner))
    {
        return false;
    }

    const TWeakObjectPtr<ACPatrolPath> WeakPath(Path);
    if (GetWorld()->GetTimeSeconds() < NextDeploymentAttempt.FindRef(WeakPath))
    {
        return false;
    }

    const FVector Start = Spline->GetLocationAtSplinePoint(0, ESplineCoordinateSpace::World);
    auto OnFinished = FOnSquadDeploymentFinished::CreateWeakLambda(this, [this, WeakPath](int32 Spawned)
    {
        if (Spawned == 0 && WeakPath.IsValid())
        {
            NextDeploymentAttempt.Add(WeakPath, GetWorld()->GetTimeSeconds() + 30.);
        }
    });
    if (!Spawner->TryActivateDeployment(Squad, Start, MoveTemp(OnFinished)))
    {
        NextDeploymentAttempt.Add(WeakPath, GetWorld()->GetTimeSeconds() + 30.);
        return false;
    }

    Squad->Command_Patrol(Path);
    return true;
}

bool AEnemyPatrolManager::CheckRestoredSquad(AEnemySquad* Squad, AReinforceSquadSpawner* Spawner)
{
    return IsValid(Squad) && IsValid(Spawner) && Squad->IsCallableSquad() && !Spawner->IsActivatedSpawner();
}
