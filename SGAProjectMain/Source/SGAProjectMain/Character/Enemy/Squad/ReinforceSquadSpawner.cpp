// Fill out your copyright notice in the Description page of Project Settings.

#include "ReinforceSquadSpawner.h"
#include "../EnemySquad.h"
#include "AITypes.h"
#include "Engine/World.h"
#include "NavigationInvokerComponent.h"
#include "NavigationSystem.h"
#include "Components/WorldPartitionStreamingSourceComponent.h"
#include "WorldPartition/WorldPartition.h"

#include "TimerManager.h"

void AReinforceSquadSpawner::ActivateSpawner(AEnemySquad* Squad, FVector Location)
{
    TryActivateDeployment(Squad, Location);
}

// 증원은 배치 가능 여부를 먼저 보고 로컬 내비가 준비되는 동안 제한된 시간 안에서 배치를 재시도한다.
bool AReinforceSquadSpawner::TryActivateDeployment(AEnemySquad* Squad, const FVector& Location, FOnSquadDeploymentFinished OnFinished)
{
    if (!HasAuthority() || !IsValid(Squad) || IsActivatedSpawner() || !Squad->IsCallableSquad()
        || Squad->GetReadyUnitCount() == 0 || _maxSpawnCount == 0 || !FAISystem::IsValidLocation(Location)
        || !SetActorLocation(Location))
    {
        return false;
    }

    const UWorldPartition* Partition = GetWorld()->GetWorldPartition();
    if (GetWorld()->IsGameWorld() && Partition && Partition->IsStreamingEnabled())
    {
        // The invoker needs the streamed collision before it can generate tiles.
        if (!DeploymentStreamingSource)
        {
            DeploymentStreamingSource = NewObject<UWorldPartitionStreamingSourceComponent>(this, NAME_None, RF_Transient);
            DeploymentStreamingSource->Priority = EStreamingSourcePriority::Low;
            auto& Shape = DeploymentStreamingSource->Shapes.AddDefaulted_GetRef();
            Shape.bUseGridLoadingRange = false;
            Shape.Radius = 6000.f;
            DeploymentStreamingSource->RegisterComponent();
        }
        DeploymentStreamingSource->EnableStreamingSource();
    }

    Super::ActivateSpawner(Squad, Location);
    if (DeploymentStreamingSource && DeploymentStreamingSource->IsStreamingSourceEnabled())
    {
        _navInvokerComponent->Deactivate();
    }

    DeploymentFinished = MoveTemp(OnFinished);
    RestartPlacementTimeout();
    StartSpawnBatch(3.f);
    return true;
}

void AReinforceSquadSpawner::DeactivateSpawner()
{
    const int32 Spawned = SuccessfulSpawnCount;
    AEnemySquad* Squad = _squad;
    auto Finished = MoveTemp(DeploymentFinished);
    DeploymentFinished.Unbind();
    GetWorldTimerManager().ClearTimer(PlacementTimeout);
    if (DeploymentStreamingSource)
    {
        DeploymentStreamingSource->DisableStreamingSource();
    }

    Super::DeactivateSpawner();
    if (Spawned == 0 && IsValid(Squad))
    {
        Squad->Command_Deactivate();
    }
    Finished.ExecuteIfBound(Spawned);
}

void AReinforceSquadSpawner::Destroyed()
{
    // Explicit destruction cancels an outstanding call even before BeginPlay.
    if (IsActivatedSpawner())
    {
        DeactivateSpawner();
    }
    Super::Destroyed();
}

void AReinforceSquadSpawner::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    GetWorldTimerManager().ClearTimer(PlacementTimeout);
    DeploymentFinished.Unbind();
    Super::EndPlay(EndPlayReason);
}

EPatrolSpawnResult AReinforceSquadSpawner::TrySpawnNextUnit(AEnemySquad& Squad)
{
    if (!_navInvokerComponent->IsActive())
    {
        if (DeploymentStreamingSource && !DeploymentStreamingSource->IsStreamingCompleted())
        {
            return EPatrolSpawnResult::WaitingForNavigation;
        }

        // Streamed collision becoming visible may not dirty navigation on its own.
        _navInvokerComponent->Activate();
        if (auto* Navigation = UNavigationSystemV1::GetCurrent(GetWorld()))
        {
            const FVector Extent(1200., 1200., 1500.);
            const FVector Center = GetActorLocation();
            Navigation->AddDirtyArea(FBox(Center - Extent, Center + Extent), ENavigationDirtyFlag::All, TEXT("SquadDeployment"));
        }
        return EPatrolSpawnResult::WaitingForNavigation;
    }

    const auto Result = Squad.TrySpawnNavigationUnit(GetActorLocation(), _callRadius);
    if (Result == EPatrolSpawnResult::Spawned)
    {
        RestartPlacementTimeout();
        if (SuccessfulSpawnCount == 0)
        {
            UE_LOG(LogTemp, Display, TEXT("Squad %s started at %s"), *Squad.GetName(), *GetActorLocation().ToString());
        }
    }
    return Result;
}

void AReinforceSquadSpawner::RestartPlacementTimeout()
{
    // Allow each placement to wait for local streaming without keeping the reservation indefinitely.
    GetWorldTimerManager().SetTimer(PlacementTimeout, this, &AReinforceSquadSpawner::OnPlacementTimeout, 15.f, false);
}

void AReinforceSquadSpawner::OnPlacementTimeout()
{
    UE_LOG(LogTemp, Warning, TEXT("Squad deployment placement timed out at %s. Units deployed: %d"),
        *GetActorLocation().ToString(), SuccessfulSpawnCount);
    DeactivateSpawner();
}

void AReinforceSquadSpawner::CallFinishAction()
{
    DeactivateSpawner();
}
