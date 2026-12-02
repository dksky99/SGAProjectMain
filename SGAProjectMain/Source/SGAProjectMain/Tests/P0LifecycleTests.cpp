#include "CoreMinimal.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/DataTable.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Engine/WorldInitializationValues.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/AutomationTest.h"
#include "Misc/PackageName.h"
#include "../MainGameMode.h"
#include "../Data/MissionDataAsset.h"
#include "../Game/PreDeployment/PreDeploymentState.h"
#include "../Character/HellDiver/HellDiverStatComponent.h"
#include "Misc/ScopeExit.h"
#include "UObject/UnrealType.h"
#include "../CGameInstance.h"
#include "../CSaveGame.h"
#include "../Character/CharacterStateComponent.h"
#include "../Character/HellDiver/HellDiver.h"
#include "../Character/StatComponent.h"
#include "../Object/AbnormalityTable.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAbnormalityLifecycleTest, "SGA.Character.Status.AbnormalityLifecycle",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAbnormalityLifecycleTest::RunTest(const FString& Parameters)
{
    const auto Values = UWorld::InitializationValues().AllowAudioPlayback(false).RequiresHitProxies(false)
        .CreatePhysicsScene(false).CreateNavigation(false).CreateAISystem(false)
        .ShouldSimulatePhysics(false).SetTransactional(false).CreateFXSystem(false);
    auto* World = UWorld::CreateWorld(EWorldType::EditorPreview, false,
        MakeUniqueObjectName(GetTransientPackage(), UWorld::StaticClass(), TEXT("AbnormalityLifecycle")),
        nullptr, true, ERHIFeatureLevel::Num, &Values);
    if (!TestNotNull(TEXT("Preview world exists"), World)) return false;
    GEngine->CreateNewWorldContext(EWorldType::EditorPreview).SetCurrentWorld(World);
    ON_SCOPE_EXIT { World->DestroyWorld(false); GEngine->DestroyWorldContext(World); };

    auto* Game = NewObject<UCGameInstance>();
    World->SetGameInstance(Game);
    auto* Table = NewObject<UDataTable>(Game);
    Table->RowStruct = FAbnormalityData::StaticStruct();

    FAbnormalityData Gas;
    Gas._statusID = EAbnormality::Gas;
    Gas._abnormalityType = EAbnormalityType::Gas;
    Gas._stateDuration = 1.f;
    Gas._stateWeight = 0.25f;
    Table->AddRow(TEXT("Gas"), Gas);

    FAbnormalityData Shock;
    Shock._statusID = EAbnormality::Shock;
    Shock._abnormalityType = EAbnormalityType::Shock;
    Shock._stateDuration = 0.5f;
    Shock._stateWeight = 0.5f;
    Table->AddRow(TEXT("Shock"), Shock);

    auto* TableProperty = FindFProperty<FObjectPropertyBase>(UCGameInstance::StaticClass(), TEXT("_abnormalityTable"));
    if (!TestNotNull(TEXT("Abnormality table property exists"), TableProperty)) return false;
    TableProperty->SetObjectPropertyValue_InContainer(Game, Table);
    Game->CachingAbnormalityDataFromTable();

    auto* Pawn = World->SpawnActor<AHellDiver>();
    if (!TestNotNull(TEXT("Helldiver pawn exists"), Pawn)) return false;
    auto* Stats = Pawn->GetStatComponent();
    auto* State = Pawn->GetStateComponent();
    Pawn->RegisterAllComponents();
    State->RegisterAllComponentTickFunctions(true);
    static_cast<UActorComponent*>(Stats)->BeginPlay();
    static_cast<UActorComponent*>(State)->BeginPlay();
    ON_SCOPE_EXIT {
        static_cast<UActorComponent*>(State)->EndPlay(EEndPlayReason::RemovedFromWorld);
        static_cast<UActorComponent*>(Stats)->EndPlay(EEndPlayReason::RemovedFromWorld);
    };

    auto* Movement = Pawn->GetCharacterMovement();
    Stats->ChangeSpeed(600.f);
    TestFalse(TEXT("Idle status component does not tick"), State->IsComponentTickEnabled());
    State->AddAbnormality(EAbnormality::Gas);
    TestTrue(TEXT("Below-threshold gas still schedules meter decay"), State->IsComponentTickEnabled());
    TestFalse(TEXT("A single gas application has not reached the threshold"), State->IsSlow());
    State->AddAbnormality(EAbnormality::Gas);
    TestTrue(TEXT("Gas activates at its exact resistance cap"), State->IsSlow());
    TestEqual(TEXT("Gas reduces speed once"), Movement->MaxWalkSpeed, 450.f);
    State->TickComponent(0.75f, LEVELTICK_All, &State->PrimaryComponentTick);
    State->AddAbnormality(EAbnormality::Gas);
    TestEqual(TEXT("Reapplication preserves the same slow multiplier"), Movement->MaxWalkSpeed, 450.f);
    Stats->ChangeSpeed(400.f);
    TestEqual(TEXT("A movement mode change uses its own slowed speed"), Movement->MaxWalkSpeed, 300.f);
    State->TickComponent(0.5f, LEVELTICK_All, &State->PrimaryComponentTick);
    TestTrue(TEXT("Reapplication extends the active duration"), State->IsSlow());

    State->AddAbnormality(EAbnormality::Shock);
    TestTrue(TEXT("Shock applies the unable state"), State->IsUnable());
    State->TickComponent(0.5f, LEVELTICK_All, &State->PrimaryComponentTick);
    TestFalse(TEXT("Shock expires"), State->IsUnable());
    TestFalse(TEXT("Gas expires"), State->IsSlow());
    TestEqual(TEXT("Expiration restores the latest base speed"), Movement->MaxWalkSpeed, 400.f);
    TestFalse(TEXT("Ticks stop when both effects and buildup are empty"), State->IsComponentTickEnabled());

    State->AddAbnormality(EAbnormality::Gas);
    State->AddAbnormality(EAbnormality::Gas);
    State->Reset();
    TestEqual(TEXT("Reset restores base speed"), Movement->MaxWalkSpeed, 400.f);
    TestFalse(TEXT("Reset stops the status tick"), State->IsComponentTickEnabled());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSaveRecoveryTest, "SGA.Game.Save.InvalidSlotRecovers",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSaveRecoveryTest::RunTest(const FString& Parameters)
{
    auto* Game = NewObject<UCGameInstance>();
    auto* SlotProperty = FindFProperty<FStrProperty>(UCGameInstance::StaticClass(), TEXT("SaveSlotName"));
    if (!TestNotNull(TEXT("Save slot property exists"), SlotProperty)) return false;
    const FString Slot = TEXT("SGA_Automation_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
    SlotProperty->SetPropertyValue_InContainer(Game, Slot);
    ON_SCOPE_EXIT { UGameplayStatics::DeleteGameInSlot(Slot, 0); };

    const TArray<uint8> Original = { 0x7a, 0xff, 0x42 };
    if (!TestTrue(TEXT("A truncated slot is in place"), UGameplayStatics::SaveDataToSlot(Original, Slot, 0)))
    {
        return false;
    }

    Game->LoadGame();

    TArray<FString> Backups;
    IFileManager::Get().FindFiles(Backups, *FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("SaveGames"),
        Slot + TEXT("_Recovery_*.sav")), true, false);
    TestEqual(TEXT("Exactly one recovery copy is created"), Backups.Num(), 1);
    for (const FString& File : Backups)
    {
        const FString BackupSlot = FPaths::GetBaseFilename(File);
        TArray<uint8> SavedBackup;
        TestTrue(TEXT("Recovery copy is byte-for-byte identical to the original"),
            UGameplayStatics::LoadDataFromSlot(SavedBackup, BackupSlot, 0) && SavedBackup == Original);
        UGameplayStatics::DeleteGameInSlot(BackupSlot, 0);
    }
    if (!TestNotNull(TEXT("Load recovers with a valid save object"), Game->GetCurrentSave())) return false;
    TestEqual(TEXT("A recovered save gets the starter currency once"), Game->GetCurrentSave()->GetPlayerCurrency()._requisitionSlips, 50000);
    TestTrue(TEXT("The replacement save persists"), IsValid(Cast<UCSaveGame>(UGameplayStatics::LoadGameFromSlot(Slot, 0))));
    Game->LoadGame();
    TestEqual(TEXT("Reload does not add starting currency twice"), Game->GetCurrentSave()->GetPlayerCurrency()._requisitionSlips, 50000);
    return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMissionPayoutOnceTest, "SGA.Game.Mission.Proto3PayoutOnce",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMissionPayoutOnceTest::RunTest(const FString& Parameters)
{
    auto* World = UWorld::CreateWorld(EWorldType::EditorPreview, false,
        MakeUniqueObjectName(GetTransientPackage(), UWorld::StaticClass(), TEXT("Proto3MissionPayout")));
    if (!TestNotNull(TEXT("Mission preview world exists"), World)) return false;
    auto& Context = GEngine->CreateNewWorldContext(EWorldType::EditorPreview);
    Context.SetCurrentWorld(World);
    ON_SCOPE_EXIT { World->DestroyWorld(false); GEngine->DestroyWorldContext(World); };

    TestTrue(TEXT("Proto3 map exists"), FPackageName::DoesPackageExist(TEXT("/Game/Level/LeveL_Proto3")));
    TestTrue(TEXT("Lobby map exists"), FPackageName::DoesPackageExist(TEXT("/Game/Level/Lobby")));

    auto* Game = NewObject<UCGameInstance>();
    World->SetGameInstance(Game);
    auto* State = NewObject<UPreDeploymentState>(Game);
    auto* StateProperty = FindFProperty<FObjectPropertyBase>(UCGameInstance::StaticClass(), TEXT("_preDeployState"));
    auto* SlotProperty = FindFProperty<FStrProperty>(UCGameInstance::StaticClass(), TEXT("SaveSlotName"));
    if (!TestNotNull(TEXT("Pre-deploy state property exists"), StateProperty)
        || !TestNotNull(TEXT("Save slot property exists"), SlotProperty)) return false;
    StateProperty->SetObjectPropertyValue_InContainer(Game, State);
    const FString Slot = TEXT("SGA_Automation_Mission_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
    SlotProperty->SetPropertyValue_InContainer(Game, Slot);
    ON_SCOPE_EXIT { UGameplayStatics::DeleteGameInSlot(Slot, 0); };
    Game->LoadGame();

    auto* Mission = LoadObject<UMissionDataAsset>(nullptr, TEXT("/Game/Data/Operation/Mission_Broadcast.Mission_Broadcast"));
    auto* Mode = World->SpawnActor<AMainGameMode>();
    if (!TestNotNull(TEXT("Broadcast mission asset exists"), Mission)
        || !TestNotNull(TEXT("Main game mode exists"), Mode)) return false;

    State->SetCurMission(Mission);
    Mode->DispatchBeginPlay();

    int32 CompletionCount = 0;
    const auto Handle = Mode->_missionCompletedEvent.AddLambda([&CompletionCount]() { ++CompletionCount; });
    ON_SCOPE_EXIT { Mode->_missionCompletedEvent.Remove(Handle); };
    Mode->OnObjectiveCleared(Mission->GetMissionID());
    Mode->OnObjectiveCleared(Mission->GetMissionID());
    TestEqual(TEXT("Objective completion is broadcast once"), CompletionCount, 1);

    const int32 Before = Game->GetCurrentCurrency()._requisitionSlips;
    Mode->EndBattle();
    const int32 After = Game->GetCurrentCurrency()._requisitionSlips;
    TestTrue(TEXT("Completing the mission credits requisition"), After > Before);
    TestEqual(TEXT("Results fall back to lobby if the widget is unavailable"), Context.TravelURL, FString(TEXT("/Game/Level/Lobby")));

    Mode->EndBattle();
    TestEqual(TEXT("A duplicate end does not credit the mission again"), Game->GetCurrentCurrency()._requisitionSlips, After);
    Game->LoadGame();
    TestEqual(TEXT("The credited result persists in the selected slot"), Game->GetCurrentCurrency()._requisitionSlips, After);
    return true;
}

#endif

