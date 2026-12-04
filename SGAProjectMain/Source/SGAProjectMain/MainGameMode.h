// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "Kismet/GameplayStatics.h"
#include "Data/MissionResult.h"
#include "MainGameMode.generated.h"

/**
 * 
 */
DECLARE_MULTICAST_DELEGATE_OneParam(FOnObjectiveCompleted, FName)
DECLARE_MULTICAST_DELEGATE(FOnMissionCompleted)
DECLARE_MULTICAST_DELEGATE_OneParam(FOnMapObjectiveAdded, const FMissionObjectiveEntry&)
DECLARE_MULTICAST_DELEGATE_OneParam(FOnTimerUpdated, float)

USTRUCT()
struct FMissionProgress
{
	GENERATED_BODY()

	UPROPERTY()
	class UMissionDataAsset* _curMission = nullptr;

	UPROPERTY()
	TSet<FName> _completedOptionalObjectives;
	
	bool _isMissionCleared = false; // 메인 목표 클리어 여부
	int32 _extractedHelldiversNum = 0; // 탈출한 헬다이버 수
};

UCLASS()
class SGAPROJECTMAIN_API AMainGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
    AMainGameMode();
	virtual void BeginPlay() override;
	virtual void StartPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
    virtual void HandleStartingNewPlayer_Implementation(APlayerController* NewPlayer) override;

	void OnObjectiveCleared(FName objectiveID);
    void RegisterPrimaryMissionSource(FName MissionID);
    void RegisterOptionalMapObjective(FName ObjectiveID, const FText& Title, UTexture2D* Icon);
    const TArray<FMissionObjectiveEntry>& GetOptionalMapObjectives() const { return OptionalMapObjectives; }
	void RegisterExtractionBeacon(class ADropPlaneBeacon* Beacon);
	void CallEscapePlane();
	void EndBattle();

	class AEnemyReinforceManager* GetEnemyReinforceManager() { return _enemyReinforceManager; }
	class AHelldiverReinforceManager* GetHelldiverReinforceManager() { return _helldiverReinforceManager; }
    AActor* GetSuperDestroyer() const { return SuperDestroyer.Get(); }

    class UMissionDataAsset* GetActiveMission() const { return _missionProgress._curMission; }
    float GetRemainingMissionTime() const { return _remainingTime; }
    bool IsObjectiveCompleted(FName ObjectiveID) const;

	bool IsTimeOver() const { return _missionProgress._curMission && _remainingTime <= 0.f; }

	FOnObjectiveCompleted _objectiveCompletedEvent;
	FOnMissionCompleted _missionCompletedEvent;
    FOnMapObjectiveAdded OnMapObjectiveAdded;
	FOnTimerUpdated _timerUpdatedEvent;

protected:
    void InitializeMission();
    void StartMissionTimer();
    bool ContainsOptionalMapObjective(FName ObjectiveID) const;
	void UpdateTimer();
	void UpdateExtractionBeacon();
	void CalculateMissionReward();

	void OnHelldiverExtracted();
	void OpenLobby();

	UPROPERTY()
	FMissionProgress _missionProgress;

    UPROPERTY()
    TArray<FMissionObjectiveEntry> OptionalMapObjectives;

    TArray<FName> MapPrimaryMissionIDs;
	UPROPERTY()
	FMissionResult _missionResult;

	UPROPERTY(EditAnywhere, Category = "Game/UI")
	TSubclassOf<class UUserWidget> _resultWidgetClass;

	UPROPERTY(EditAnywhere, Category = "Game/Plane")
	TSubclassOf<class AEscapePlane> _escapePlaneClass;

	UPROPERTY()
	class AEscapePlane* _escapePlane = nullptr;

	UPROPERTY(EditAnywhere, Category = "Game/Plane")
	FVector _planeSpawnLoc;

	UPROPERTY(EditAnywhere, Category = "Game/Console")
	class ADropPlaneBeacon* _planeBeacon = nullptr;

	UPROPERTY(EditAnywhere, Category = "Game/GamePlay")
	TSubclassOf<class AEnemyReinforceManager> _enemyReinforceManagerClass;


	UPROPERTY(EditAnywhere, Category = "Game/GamePlay")
	TSubclassOf<class AHelldiverReinforceManager> _helldiverReinforceManagerClass;

	UPROPERTY(VisibleAnywhere, Category = "Game/EnemyReinforce")
	class AEnemyReinforceManager* _enemyReinforceManager;
	UPROPERTY(VisibleAnywhere, Category = "Game/EnemyReinforce")
	class AEnemyPatrolManager* _enemyPatrolManager;
	UPROPERTY(VisibleAnywhere, Category = "Game/EnemyReinforce")
	class AEnemyGarrisonManager* _enemyGarrisonManager;
	UPROPERTY(VisibleAnywhere, Category = "Game/EnemyReinforce")
	class AHelldiverReinforceManager* _helldiverReinforceManager;

	bool bBattleEnded = false;
	float _remainingTime = 0.f;
	FTimerHandle _missionTimerHandle;

private:
    bool UsesInitialDeployment() const;
    void CheckInitialDeployment();
    void SpawnSuperDestroyer(const FVector& LandingPoint);
    void FinishInitialDeployment();
    void HandleInitialDeploymentFailure(APlayerController& Player, const TCHAR* Reason);
    void ClearInitialDeployment();

    friend class FSuperDestroyerOrbitalOriginTest;

    UPROPERTY(EditDefaultsOnly, Category = "Game|Initial Deployment")
    TSubclassOf<AActor> SuperDestroyerClass;

    UPROPERTY(EditDefaultsOnly, Category = "Game|Initial Deployment", meta = (ClampMin = "0.0", Units = "cm"))
    float SuperDestroyerHeight = 30000.f;

    TWeakObjectPtr<AActor> SuperDestroyer;
    TWeakObjectPtr<APlayerController> InitialDeploymentPlayer;
    TWeakObjectPtr<AActor> InitialDeploymentStart;
    TWeakObjectPtr<class AHellDiverDropPod> InitialDropPod;

    UPROPERTY(Transient)
    TObjectPtr<class UWorldPartitionStreamingSourceComponent> InitialDeploymentSource;

    FTimerHandle InitialDeploymentTimer;
    double InitialDeploymentDeadline = 0.0;
    bool bInitialDropLaunched = false;
    bool bInitialDeploymentFinished = false;
};
