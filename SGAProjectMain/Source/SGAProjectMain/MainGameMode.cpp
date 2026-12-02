// Fill out your copyright notice in the Description page of Project Settings.


#include "MainGameMode.h"

#include "Kismet/GameplayStatics.h"
#include "CGameInstance.h"
#include "Character/PlayerCharacter.h"
#include "Character/HellDiver/HellDiverInvenComponent.h"
#include "Character/HellDiver/HelldiverReinforceManager.h"
#include "Object/Map/EscapePlane.h"
#include "Object/Map/DropPlaneBeacon.h"
#include "Object/Map/TerminalConsole.h"
#include "Game/EnemyReinforceManager.h"
#include "Game/EnemyPatrolManager.h"
#include "Game/EnemyGarrisonManager.h"
#include "Game/Mission/MapMissionObjectiveSource.h"
#include "EngineUtils.h"
#include "Game/PreDeployment/PreDeploymentState.h"
#include "Data/OperationDataAsset.h"
#include "Data/MissionDataAsset.h"
#include "UI/MissionResultWidget.h"

void AMainGameMode::BeginPlay()
{
    Super::BeginPlay();

    UCGameInstance* GI = Cast<UCGameInstance>(GetGameInstance());
    if (!GI) return;

    GI->SetGamePhase(EGamePhase::InMission);

    if (!GetActiveMission())
    {
        InitializeMission();
    }

    if(_enemyReinforceManagerClass)
        _enemyReinforceManager = GetWorld()->SpawnActor<AEnemyReinforceManager>(_enemyReinforceManagerClass, FVector::ZeroVector, FRotator::ZeroRotator);

   
    if (_helldiverReinforceManagerClass)
        _helldiverReinforceManager = GetWorld()->SpawnActor<AHelldiverReinforceManager>(_helldiverReinforceManagerClass, FVector::ZeroVector, FRotator::ZeroRotator);
    
    
    //맵의 매니저들 찾기.
    UWorld* World = GetWorld();
    if (!World) return;
    TArray<AActor*> FoundActors;


    UGameplayStatics::GetAllActorsOfClass(World, AEnemyPatrolManager::StaticClass(), FoundActors);
    if (FoundActors.Num() > 0)
    {
        _enemyPatrolManager = Cast<AEnemyPatrolManager>(FoundActors[0]);
    }

    FoundActors.Empty();
    UGameplayStatics::GetAllActorsOfClass(World, AEnemyGarrisonManager::StaticClass(), FoundActors);
    if (FoundActors.Num() > 0)
    {
        _enemyGarrisonManager = Cast<AEnemyGarrisonManager>(FoundActors[0]);
    }
}

void AMainGameMode::InitializeMission()
{
    auto* GI = GetGameInstance<UCGameInstance>();
    if (!GI)
    {
        return;
    }

    // HUD가 만들어지기 전에 현재 로드된 레벨의 목표 액터에서 등록 정보를 모은다.
    for (TActorIterator<AActor> It(GetWorld()); It; ++It)
    {
        if (const auto* Source = Cast<IMapMissionObjectiveSource>(*It))
        {
            Source->RegisterMapMissionObjectives(*this);
        }
    }

    const auto IsPlayable = [](UMissionDataAsset* Mission)
    {
        return Mission && FMath::IsFinite(Mission->GetTimeLimitSeconds()) && Mission->GetTimeLimitSeconds() > 0.f;
    };
    const auto* Deployment = GI->GetPreDeployState();
    UMissionDataAsset* Mission = Deployment ? Deployment->GetCurMission() : nullptr;
    if (!IsPlayable(Mission) || (!MapPrimaryMissionIDs.IsEmpty() && !MapPrimaryMissionIDs.Contains(Mission->GetMissionID())))
    {
        Mission = nullptr;
        MapPrimaryMissionIDs.Sort(FNameLexicalLess());
        for (FName ID : MapPrimaryMissionIDs)
        {
            if (auto* Candidate = GI->GetMissionDataAsset(ID); IsPlayable(Candidate))
            {
                Mission = Candidate;
                break;
            }
        }
    }

    if (Mission)
    {
        _missionProgress._curMission = Mission;
        _remainingTime = Mission->GetTimeLimitSeconds();
    }
}

void AMainGameMode::RegisterPrimaryMissionSource(FName MissionID)
{
    if (!MissionID.IsNone())
    {
        MapPrimaryMissionIDs.AddUnique(MissionID);
    }
}

bool AMainGameMode::ContainsOptionalMapObjective(FName ObjectiveID) const
{
    return OptionalMapObjectives.ContainsByPredicate([ObjectiveID](const FMissionObjectiveEntry& Entry)
    {
        return Entry.ID == ObjectiveID;
    });
}

void AMainGameMode::RegisterOptionalMapObjective(FName ObjectiveID, const FText& Title, UTexture2D* Icon)
{
    if (bBattleEnded || ObjectiveID.IsNone() || Title.IsEmpty()
        || MapPrimaryMissionIDs.Contains(ObjectiveID) || ContainsOptionalMapObjective(ObjectiveID))
    {
        return;
    }

    FMissionObjectiveEntry Entry;
    Entry.ID = ObjectiveID;
    Entry.Title = Title;
    Entry.Icon = Icon;
    OptionalMapObjectives.Add(Entry);
    OnMapObjectiveAdded.Broadcast(Entry);
}

bool AMainGameMode::IsObjectiveCompleted(FName ObjectiveID) const
{
    return (_missionProgress._isMissionCleared && GetActiveMission() && GetActiveMission()->GetMissionID() == ObjectiveID)
        || _missionProgress._completedOptionalObjectives.Contains(ObjectiveID);
}

void AMainGameMode::StartPlay()
{
    // Super가 Pawn과 HUD의 BeginPlay를 실행하기 전에 임무와 처음 제한 시간을 확정한다.
    InitializeMission();
    Super::StartPlay();

    if (!IsValid(_planeBeacon))
    {
        RegisterExtractionBeacon(Cast<ADropPlaneBeacon>(
            UGameplayStatics::GetActorOfClass(this, ADropPlaneBeacon::StaticClass())));
    }

    if (!UsesInitialDeployment() || bInitialDeploymentFinished)
    {
        StartMissionTimer();
    }
}

void AMainGameMode::StartMissionTimer()
{
    if (GetActiveMission() && !bBattleEnded && !IsTimeOver()
        && !GetWorldTimerManager().IsTimerActive(_missionTimerHandle))
    {
        GetWorldTimerManager().SetTimer(_missionTimerHandle, this, &AMainGameMode::UpdateTimer, 1.f, true);
    }
}

void AMainGameMode::OnObjectiveCleared(FName ObjectiveID)
{
    auto* Mission = _missionProgress._curMission;
    if (bBattleEnded || !Mission)
    {
        return;
    }

    if (Mission->GetMissionID() == ObjectiveID)
    {
        if (!_missionProgress._isMissionCleared)
        {
            _missionProgress._isMissionCleared = true;
            UpdateExtractionBeacon();
            _objectiveCompletedEvent.Broadcast(ObjectiveID);
            _missionCompletedEvent.Broadcast();
        }
        return;
    }

    if (ContainsOptionalMapObjective(ObjectiveID) && !_missionProgress._completedOptionalObjectives.Contains(ObjectiveID))
    {
        _missionProgress._completedOptionalObjectives.Add(ObjectiveID);
        _objectiveCompletedEvent.Broadcast(ObjectiveID);
    }
}

void AMainGameMode::RegisterExtractionBeacon(ADropPlaneBeacon* Beacon)
{
    if (!IsValid(Beacon)) return;

    _planeBeacon = Beacon;
    UpdateExtractionBeacon();
}

void AMainGameMode::UpdateExtractionBeacon()
{
    if (IsValid(_planeBeacon))
    {
        _planeBeacon->SetInteractable(!bBattleEnded && _missionProgress._isMissionCleared && !IsValid(_escapePlane));
    }
}

void AMainGameMode::CallEscapePlane()
{
    UWorld* World = GetWorld();
    if (bBattleEnded || !World || !_escapePlaneClass || IsValid(_escapePlane))
    {
        return;
    }

    if (!IsValid(_planeBeacon))
    {
        RegisterExtractionBeacon(Cast<ADropPlaneBeacon>(
            UGameplayStatics::GetActorOfClass(this, ADropPlaneBeacon::StaticClass())));
    }

    // Use the authored landing area beside the Proto3 beacon, outside the console's footprint.
    const FRotator SpawnRotation(0.f, 90.f, 0.f);
    FActorSpawnParameters SpawnParameters;
    SpawnParameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    _escapePlane = World->SpawnActor<AEscapePlane>(_escapePlaneClass, _planeSpawnLoc, SpawnRotation, SpawnParameters);
    if (IsValid(_escapePlane))
    {
        _escapePlane->_helldiverExtractEvent.AddUObject(this, &AMainGameMode::OnHelldiverExtracted);
        UpdateExtractionBeacon();
    }
}

void AMainGameMode::EndBattle()
{
    if (bBattleEnded || !_missionProgress._curMission) return;

    auto* GI = GetGameInstance<UCGameInstance>();
    auto* PreDeployState = GI ? GI->GetPreDeployState() : nullptr;
    if (!PreDeployState) return;

    // Latch before saving or showing UI. Plane notifies and player death can both reach this path.
    bBattleEnded = true;
    GetWorldTimerManager().ClearTimer(_missionTimerHandle);
    UpdateExtractionBeacon();

    const float TimeLimit = _missionProgress._curMission->GetTimeLimitSeconds();
    _missionResult._remainingTimeRatio = TimeLimit > 0.f ? FMath::Clamp(_remainingTime / TimeLimit, 0.f, 1.f) : 0.f;
    _missionResult._operation = PreDeployState->GetCurOperation();
    _missionResult._mission = _missionProgress._curMission;
    _missionResult._completedOptionalObjectives = _missionProgress._completedOptionalObjectives;
    _missionResult.OptionalMapObjectives = OptionalMapObjectives;
    _missionResult._extractedHelldiversNum = _missionProgress._extractedHelldiversNum;
    _missionResult._isMissionCleared = _missionProgress._isMissionCleared;

    for (const auto& [Mission, State] : PreDeployState->GetMissionStates())
    {
        if (Mission && State == EMissionState::Cleared)
        {
            _missionResult.ClearedMissionIDs.Add(Mission->GetMissionID());
        }
    }
    if (_missionResult._isMissionCleared)
    {
        _missionResult.ClearedMissionIDs.Add(_missionResult._mission->GetMissionID());
    }
    _missionResult._clearedMissionNum = _missionResult.ClearedMissionIDs.Num();

    CalculateMissionReward();
    GI->ApplyMissionResult(_missionResult);

    if (auto* ResultWidget = _resultWidgetClass ? CreateWidget<UMissionResultWidget>(GetWorld(), _resultWidgetClass) : nullptr)
    {
        ResultWidget->_rewardFlowFinishedEvent.BindUObject(this, &AMainGameMode::OpenLobby);
        ResultWidget->AddToViewport();
        ResultWidget->InitializeWidget(_missionResult);
        return;
    }

    OpenLobby();
}

void AMainGameMode::UpdateTimer()
{
    _remainingTime = FMath::Max(0.f, _remainingTime - 1.f);
    _timerUpdatedEvent.Broadcast(_remainingTime);
    if (bBattleEnded || !IsTimeOver())
    {
        return;
    }

    GetWorldTimerManager().ClearTimer(_missionTimerHandle);
    if (IsValid(_planeBeacon))
    {
        CallEscapePlane();
    }
    if (IsValid(_escapePlane))
    {
        _escapePlane->StartTimerToTakeOff();
    }
    else
    {
        // A timed-out mission must still end if the extraction cell was never streamed in.
        EndBattle();
    }
}

void AMainGameMode::CalculateMissionReward()
{
	// 메인 목표 클리어 보상
    FMissionReward mainReward;
    mainReward._category = ERewardCategory::MainObjective;
    if (_missionProgress._isMissionCleared)
    {   
		mainReward._experience = 100;
        mainReward._requisitionSlips = 500;

        // 메달은 메인 목표 성공 시에만 지급
        if (auto op = _missionResult._operation)
        {
            if (op->GetRewardMedals().IsValidIndex(_missionResult._clearedMissionNum - 1))
            {
                int32 medal = op->GetRewardMedals()[_missionResult._clearedMissionNum - 1];
                _missionResult._totalReward.Add(ECurrencyType::Medals, medal);
			}
        }
	}
    _missionResult._missionRewards.Add(mainReward);

	// 추가 목표 클리어 보상
	FMissionReward optionalReward;
	optionalReward._category = ERewardCategory::OptionalObjectives;
    optionalReward._experience = 50 * _missionProgress._completedOptionalObjectives.Num();
    optionalReward._requisitionSlips = 200 * _missionProgress._completedOptionalObjectives.Num();
    _missionResult._missionRewards.Add(optionalReward);

	// 헬다이버 추출 보상
    FMissionReward extractionReward;
	extractionReward._category = ERewardCategory::HelldiversExtracted;
    extractionReward._experience = 20 * _missionProgress._extractedHelldiversNum;
    extractionReward._requisitionSlips = 50 * _missionProgress._extractedHelldiversNum;
    _missionResult._missionRewards.Add(extractionReward);

    // 남은 시간 보상
    FMissionReward remainingTimeReward;
	remainingTimeReward._category = ERewardCategory::MissionTimeRemaining;
    remainingTimeReward._experience = 100 * _missionResult._remainingTimeRatio;
    remainingTimeReward._requisitionSlips = 400 * _missionResult._remainingTimeRatio;
    _missionResult._missionRewards.Add(remainingTimeReward);

    // 탈출한 헬다이버가 있다면 샘플 획득
    if (_missionProgress._extractedHelldiversNum > 0)
    {
        APlayerCharacter* player = Cast<APlayerCharacter>(UGameplayStatics::GetPlayerCharacter(GetWorld(), 0));
        if (player)
        {
            FSampleBundle earnedSample = player->GetInvenComponent()->GetSampleBundle();
            _missionResult._totalReward.AddSample(earnedSample);
        }
    }

    for (const FMissionReward& reward : _missionResult._missionRewards)
    {
        if (reward._experience != 0)
			_missionResult._totalExperience += reward._experience;
        if (reward._requisitionSlips != 0)
            _missionResult._totalReward.Add(ECurrencyType::RequisitionSlips, reward._requisitionSlips);
    }
}

void AMainGameMode::OnHelldiverExtracted()
{
    if (!bBattleEnded)
    {
        ++_missionProgress._extractedHelldiversNum;
    }
}

void AMainGameMode::OpenLobby()
{
	UGameplayStatics::OpenLevel(this, FName(TEXT("/Game/Level/Lobby")));
}
