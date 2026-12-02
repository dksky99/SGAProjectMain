// Fill out your copyright notice in the Description page of Project Settings.


#include "EnemyGarrisonManager.h"
#include "../Character/Enemy/Squad/FactorySquadSpawner.h"
#include "../Character/Enemy/EnemySquad.h"
#include "../MainGameMode.h"


AEnemyGarrisonManager::AEnemyGarrisonManager()
{
    PrimaryActorTick.bCanEverTick = false;
}

void AEnemyGarrisonManager::BeginPlay()
{
    Super::BeginPlay();
    if (HasAuthority())
    {
        InitGarrison();
        if (auto* Mode = GetWorld()->GetAuthGameMode<AMainGameMode>())
        {
            RegisterMapMissionObjectives(*Mode);
        }
    }
}

void AEnemyGarrisonManager::RegisterMapMissionObjectives(AMainGameMode& Mode) const
{
    for (const FGarrisonData& Data : _garrisonDatas)
    {
        // 유효한 분대와 굴이 배치된 주둔지 행만 임무 목록에 표시한다.
        if (IsValid(Data.Squad) && IsValid(Data.RellyPoint)
            && Data.Spawners.ContainsByPredicate([](const AFactorySquadSpawner* Factory) { return IsValid(Factory); }))
        {
            Mode.RegisterOptionalMapObjective(Data._objectiveID, Data.ObjectiveTitle, Data.ObjectiveIcon);
        }
    }
}

void AEnemyGarrisonManager::InitGarrison()
{
    RemainingFactories.SetNumZeroed(_garrisonDatas.Num());
    for (int32 Index = 0; Index < _garrisonDatas.Num(); ++Index)
    {
        const FGarrisonData& Data = _garrisonDatas[Index];
        if (!IsValid(Data.Squad) || !IsValid(Data.RellyPoint))
        {
            UE_LOG(LogTemp, Warning, TEXT("%s skipped garrison %d with an invalid squad or rally point"), *GetName(), Index);
            continue;
        }

        Data.Squad->Command_Stationed(Data.RellyPoint->GetActorLocation());
        for (AFactorySquadSpawner* Factory : Data.Spawners)
        {
            if (!IsValid(Factory) || Factory->IsActivatedSpawner())
            {
                UE_LOG(LogTemp, Warning, TEXT("%s skipped missing or already assigned factory %s in garrison %d"),
                    *GetName(), *GetNameSafe(Factory), Index);
                continue;
            }

            Factory->ActivateSpawner(Data.Squad);
            if (Factory->IsActivatedSpawner())
            {
                RegisteredFactories.Add(Factory, Index);
                ++RemainingFactories[Index];
                Factory->_onFactoryDestroyed.AddUObject(this, &AEnemyGarrisonManager::CheckFactoryDestroyed);
            }
        }
    }
}

void AEnemyGarrisonManager::CheckFactoryDestroyed(AFactorySquadSpawner* Factory)
{
    int32 Index = INDEX_NONE;
    // Removal gives each registered factory exactly one vote, independent of its squad.
    if (RegisteredFactories.RemoveAndCopyValue(Factory, Index) && --RemainingFactories[Index] == 0)
    {
        CheckMissionComplete(_garrisonDatas[Index]);
    }
}

// 검증해서 등록한 주둔 공장 전부의 파괴를 확인한 뒤 임무 완료를 알린다.
void AEnemyGarrisonManager::CheckMissionComplete(const FGarrisonData& Data)
{
    if (!Data._objectiveID.IsNone())
    {
        if (auto* GameMode = GetWorld()->GetAuthGameMode<AMainGameMode>())
        {
            GameMode->OnObjectiveCleared(Data._objectiveID);
        }
    }
}
