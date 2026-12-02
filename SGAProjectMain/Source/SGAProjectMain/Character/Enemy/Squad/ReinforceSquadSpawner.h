// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "SquadSpawner.h"
#include "ReinforceSquadSpawner.generated.h"

/**
 * 
 */
DECLARE_DELEGATE_OneParam(FOnSquadDeploymentFinished, int32);

UCLASS()
// 예약과 배치 종료를 구분해 실제 스폰이 없을 때만 매니저가 호출 비용을 돌려줄 수 있다.
class SGAPROJECTMAIN_API AReinforceSquadSpawner : public ASquadSpawner
{
	GENERATED_BODY()
	
public:
	virtual void ActivateSpawner(class AEnemySquad* squad, FVector loc) override;
    bool TryActivateDeployment(AEnemySquad* Squad, const FVector& Location, FOnSquadDeploymentFinished OnFinished = {});
    virtual void DeactivateSpawner() override;

protected:
    virtual void Destroyed() override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;


	virtual void CallFinishAction() override;
    virtual EPatrolSpawnResult TrySpawnNextUnit(AEnemySquad& Squad) override;

private:
    void RestartPlacementTimeout();
    void OnPlacementTimeout();
    FOnSquadDeploymentFinished DeploymentFinished;
    FTimerHandle PlacementTimeout;
    UPROPERTY(Transient)
    TObjectPtr<class UWorldPartitionStreamingSourceComponent> DeploymentStreamingSource;


};
