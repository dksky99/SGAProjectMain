#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "../CGameInstance.h"
#include "../Character/PlayerCharacter.h"
#include "../Data/MissionDataAsset.h"
#include "../Game/PreDeployment/PreDeploymentState.h"
#include "../Game/EnemyGarrisonManager.h"
#include "../Character/Enemy/EnemySquad.h"
#include "../Character/Enemy/Squad/FactorySquadSpawner.h"
#include "../Object/Map/BroadcastTower.h"
#include "../Object/CDamageType.h"
#include "../MainGameMode.h"
#include "../Object/Map/DestructableObject.h"
#include "../Object/Item/ItemBase.h"
#include "../Object/Explosive/Bomb/BombProjectile.h"
#include "../Object/Stratagem/Offensive/BombardmentController.h"
#include "../Object/Stratagem/Stratagem.h"
#include "../Object/Stratagem/Pod/DropPod.h"
#include "../Object/Stratagem/Pod/HellDiverDropPod.h"
#include "../Object/Stratagem/Pod/HellPodBase.h"
#include "../UI/MissionWidget.h"
#include "../UI/MissionTimerWidget.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/VerticalBox.h"
#include "Components/TextBlock.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/ProjectileMovementComponent.h"
#include "TimerManager.h"
#include "UObject/UnrealType.h"

namespace
{
    struct FScopedPlayWorld
    {
        UWorld* World = nullptr;

        explicit FScopedPlayWorld(const TCHAR* MapName)
        {
            if (!GEngine)
            {
                return;
            }
            UPackage* Package = CreatePackage(*FString::Printf(TEXT("/Temp/SGARepair/%s/%s"),
                *FGuid::NewGuid().ToString(EGuidFormats::Digits), MapName));
            UWorld::InitializationValues Init;
            Init.AllowAudioPlayback(false).RequiresHitProxies(false).CreatePhysicsScene(true)
                .CreateNavigation(false).CreateAISystem(true).ShouldSimulatePhysics(false)
                .SetTransactional(false).CreateFXSystem(false);
            World = UWorld::CreateWorld(EWorldType::Game, false, FName(MapName), Package, true,
                ERHIFeatureLevel::Num, &Init);
            if (World)
            {
                GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
            }
        }

        ~FScopedPlayWorld()
        {
            if (World)
            {
                GEngine->DestroyWorldContext(World);
                World->DestroyWorld(false);
            }
        }
    };

    AActor* AddBlockingBox(UWorld& World, const FVector& Center, const FVector& Extent, bool bIsLandingPad)
    {
        AActor* Actor = World.SpawnActor<AActor>();
        UBoxComponent* Box = NewObject<UBoxComponent>(Actor);
        Actor->SetRootComponent(Box);
        Actor->AddInstanceComponent(Box);
        Box->SetBoxExtent(Extent);
        Box->SetCollisionProfileName(TEXT("BlockAll"));
        Box->RegisterComponent();
        Box->SetWorldLocation(Center);
        if (bIsLandingPad)
        {
            Box->ComponentTags.Add(TEXT("HellpodLandingSurface"));
        }
        return Actor;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSuperDestroyerOrbitalOriginTest, "SGA.Game.InitialDeployment.SuperDestroyerOrbitalOrigin",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSuperDestroyerOrbitalOriginTest::RunTest(const FString& Parameters)
{
    FScopedPlayWorld Fixture(TEXT("SuperDestroyerOrbitalOrigin"));
    if (!TestNotNull(TEXT("An isolated world exists"), Fixture.World)) return false;
    UWorld& World = *Fixture.World;
    World.SetGameInstance(NewObject<UGameInstance>(GEngine));
    FURL URL;
    URL.AddOption(TEXT("game=/Script/SGAProjectMain.MainGameMode"));
    if (!TestTrue(TEXT("The game mode starts"), World.SetGameMode(URL))) return false;
    auto* Mode = World.GetAuthGameMode<AMainGameMode>();
    if (!TestNotNull(TEXT("The world uses MainGameMode"), Mode)) return false;

    const FVector Ground(18051.72, 17519.74, -5424.31);
    Mode->SpawnSuperDestroyer(Ground);
    const AActor* Ship = Mode->GetSuperDestroyer();
    if (!TestNotNull(TEXT("The Super Destroyer spawns"), Ship)) return false;
    TestEqual(TEXT("The actor uses the shipped Super Destroyer Blueprint"), Ship->GetClass()->GetPathName(),
        FString(TEXT("/Game/Blueprints/SuperDestroyer/BP_SuperDestroyer.BP_SuperDestroyer_C")));
    const FVector Origin = Ground + FVector(0., 0., 30000.);
    TestTrue(TEXT("The ship is directly above the first landing position"), Ship->GetActorLocation().Equals(Origin, .01));
    TestFalse(TEXT("The ship allows the pod and shells to pass through"), Ship->GetActorEnableCollision());
    Mode->SpawnSuperDestroyer(Ground + FVector(500., 0., 0.));
    TestTrue(TEXT("A repeated deployment check leaves the same ship at its original position"),
        Mode->GetSuperDestroyer() == Ship && Ship->GetActorLocation().Equals(Origin, .01));

    const auto* PlayerClass = LoadClass<AHellDiver>(nullptr,
        TEXT("/Game/Blueprints/HellDiver/BP_HellDiver_MK2.BP_HellDiver_MK2_C"));
    if (!TestNotNull(TEXT("The actual player mesh is available"), PlayerClass)) return false;
    auto* Diver = World.SpawnActor<AHellDiver>();
    if (!TestNotNull(TEXT("A thrower is available"), Diver)) return false;
    Diver->GetMesh()->SetSkeletalMesh(PlayerClass->GetDefaultObject<AHellDiver>()->GetMesh()->GetSkeletalMeshAsset());
    const FVector StrikeTarget = Ground + FVector(7000., -5000., 0.);
    auto* GroundActor = AddBlockingBox(World, StrikeTarget - FVector(0., 0., 40.), FVector(1500., 1500., 40.), true);
    auto* Surface = GroundActor->FindComponentByClass<UBoxComponent>();
    const auto TickTimers = [&World](float Seconds)
    {
        ++GFrameCounter;
        World.GetTimerManager().Tick(Seconds);
    };

    for (const TCHAR* Path : {
        TEXT("/Game/Blueprints/Object/Stratagem/BP_OrbitalPrecisionStrikeStratagem.BP_OrbitalPrecisionStrikeStratagem_C"),
        TEXT("/Game/Blueprints/Object/Stratagem/BP_Orbital380mmHEBarrageStratagem.BP_Orbital380mmHEBarrageStratagem_C")})
    {
        UClass* BeaconClass = LoadClass<AStratagem>(nullptr, Path);
        if (!TestNotNull(TEXT("The orbital beacon Blueprint exists"), BeaconClass)) return false;
        FActorSpawnParameters Spawn;
        Spawn.Owner = Diver;
        auto* Beacon = World.SpawnActor<AStratagem>(BeaconClass, StrikeTarget + FVector(0., 0., 150.), FRotator::ZeroRotator, Spawn);
        if (!TestNotNull(TEXT("The orbital beacon spawns"), Beacon)) return false;
        Beacon->AttachToHand(TEXT("cc_weaponbone_r_socket"));
        if (!TestTrue(TEXT("The orbital beacon can be thrown"), Beacon->Throw(FVector::ForwardVector))) return false;
        FHitResult Hit(GroundActor, Surface, StrikeTarget, FVector::UpVector);
        Hit.bBlockingHit = true;
        Hit.ImpactPoint = StrikeTarget;
        Hit.ImpactNormal = FVector::UpVector;
        Beacon->OnHit(Beacon->GetMesh(), GroundActor, Surface, FVector::ZeroVector, Hit);

        ABombardmentController* Strike = nullptr;
        for (TActorIterator<ABombardmentController> It(&World); It; ++It)
        {
            if (It->GetOwner() == Beacon)
            {
                Strike = *It;
                break;
            }
        }
        if (!TestNotNull(TEXT("Beacon contact creates its bombardment controller"), Strike)) return false;
        const double TimeOfFlight = FVector::Distance(Origin, StrikeTarget) / 8000.;
        TestTrue(TEXT("The first-impact ETA includes the actual ship-to-target travel time"),
            Strike->GetEstimatedFirstImpactDelay() > 5.0 + TimeOfFlight);

        TickTimers(.01f);
        TickTimers(5.01f);
        TickTimers(.51f);
        ABombProjectile* Shell = nullptr;
        for (TActorIterator<ABombProjectile> It(&World); It; ++It)
        {
            if (It->GetOwner() == Beacon)
            {
                Shell = *It;
                break;
            }
        }
        if (!TestNotNull(TEXT("The orbital controller launches a shell"), Shell)) return false;
        TestTrue(TEXT("The actual shell starts at the ship's world location"), Shell->GetActorLocation().Equals(Origin, .01));
        auto* Movement = Shell->FindComponentByClass<UProjectileMovementComponent>();
        if (!TestNotNull(TEXT("The shell has projectile movement"), Movement)) return false;
        TestTrue(TEXT("The shell travels toward the beacon area"), FVector::DotProduct(
            Movement->Velocity.GetSafeNormal(), (StrikeTarget - Origin).GetSafeNormal()) > .99);
        Strike->Destroy();
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDropPodGroundImpactTest, "SGA.Game.DropPod.PassThroughAndLand",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDropPodGroundImpactTest::RunTest(const FString& Parameters)
{
    FScopedPlayWorld Fixture(TEXT("DropPodImpact"));
    auto* SupplyClass = LoadClass<ADropPod>(nullptr,
        TEXT("/Game/Blueprints/Object/Stratagem/DropPod/BP_SupplyBoxDropPod.BP_SupplyBoxDropPod_C"));
    if (!TestNotNull(TEXT("The fixture world exists"), Fixture.World)
        || !TestNotNull(TEXT("The shipped supply drop Blueprint exists"), SupplyClass))
    {
        return false;
    }
    UWorld& World = *Fixture.World;
    World.InitializeActorsForPlay(FURL());
    World.SetBegunPlay(true);
    const auto* ModeProperty = FindFProperty<FObjectPropertyBase>(World.GetClass(), TEXT("AuthorityGameMode"));
    auto* Mode = World.SpawnActor<AGameModeBase>();
    if (!TestNotNull(TEXT("A game mode is required to damage a pawn"), ModeProperty) || !Mode)
    {
        return false;
    }
    ModeProperty->SetObjectPropertyValue_InContainer(&World, Mode);

    FActorSpawnParameters Spawn;
    Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    AddBlockingBox(World, FVector(0, 0, -40), FVector(500, 500, 40), true);
    AddBlockingBox(World, FVector(0, 0, 650), FVector(140, 140, 35), false);

    auto* Breakable = World.SpawnActor<ADestructableObject>(FVector(0, 0, 350), FRotator::ZeroRotator, Spawn);
    auto* Barrier = Breakable->FindComponentByClass<UBoxComponent>();
    Barrier->SetCollisionProfileName(TEXT("BlockAll"));

    auto* Pawn = World.SpawnActor<ACharacter>(FVector(0, 0, 950), FRotator::ZeroRotator, Spawn);
    auto* DamageProbe = World.SpawnActor<ADestructableObject>(FVector(1000, 0, 0), FRotator::ZeroRotator, Spawn);
    const auto* HealthProperty = FindFProperty<FFloatProperty>(DamageProbe->GetClass(), TEXT("Health"));
    if (!TestNotNull(TEXT("The damage recorder health exists"), HealthProperty))
    {
        return false;
    }
    HealthProperty->SetPropertyValue_InContainer(DamageProbe, 10000.f);
    Pawn->SetCanBeDamaged(true);
    Pawn->GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_GameTraceChannel1, ECR_Block);
    Pawn->OnTakeAnyDamage.AddDynamic(DamageProbe, &ADestructableObject::HandleDamage);

    auto* Pod = World.SpawnActor<ADropPod>(SupplyClass, FVector(0, 0, 1550), FRotator::ZeroRotator, Spawn);
    auto* Movement = Pod ? Pod->FindComponentByClass<UProjectileMovementComponent>() : nullptr;
    if (!TestNotNull(TEXT("The supply pod has projectile movement"), Movement))
    {
        return false;
    }
    TestEqual(TEXT("Existing Blueprint uses the continuous drop movement"),
        Movement->GetClass()->GetFName(), FName(TEXT("DropPodMovementComponent")));
    const auto* PodDamage = FindFProperty<FFloatProperty>(Pod->GetClass(), TEXT("_damage"));
    if (!TestNotNull(TEXT("The supply asset exposes impact damage"), PodDamage))
    {
        return false;
    }
    // Force a blocking pawn collision in addition to the shipped overlap profile.
    CastChecked<UPrimitiveComponent>(Pod->GetRootComponent())->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
    Movement->Velocity = FVector(0, 0, -9000);
    for (int32 Step = 0; Step < 30 && Movement->IsComponentTickEnabled(); ++Step)
    {
        Movement->TickComponent(1.f / 60.f, LEVELTICK_All, nullptr);
    }

    TestEqual(TEXT("The character receives one pod impact"), HealthProperty->GetPropertyValue_InContainer(DamageProbe),
        10000.f - PodDamage->GetPropertyValue_InContainer(Pod));
    TestEqual(TEXT("The destructible object's blocking collision is removed"), Barrier->GetCollisionEnabled(),
        ECollisionEnabled::NoCollision);
    TestTrue(TEXT("The supply pod reaches the ground beneath both obstacles"),
        FMath::IsNearlyZero(Pod->GetActorLocation().Z, 3.0) && !Movement->IsComponentTickEnabled());
    int32 Payloads = 0;
    AHellPodBase* SupplyPayload = nullptr;
    for (TActorIterator<AHellPodBase> It(&World); It; ++It)
    {
        if (It->GetOwner() == Pod)
        {
            SupplyPayload = *It;
            ++Payloads;
        }
    }
    TestEqual(TEXT("The shipped payload is created exactly once after ground contact"), Payloads, 1);
    int32 SpawnedItems = 0;
    if (SupplyPayload)
    {
        for (TActorIterator<AItemBase> It(&World); It; ++It)
        {
            SpawnedItems += It->GetOwner() == SupplyPayload ? 1 : 0;
        }
    }
    TestTrue(TEXT("The landed supply container creates its real items"), SpawnedItems > 0);

    auto* PlayerPodClass = LoadClass<AHellDiverDropPod>(nullptr,
        TEXT("/Game/Blueprints/Object/Stratagem/DropPod/BP_HellDiverDropPod.BP_HellDiverDropPod_C"));
    if (!TestNotNull(TEXT("The shipped player pod Blueprint exists"), PlayerPodClass))
    {
        return false;
    }

    const FVector PlayerPad(2500, 0, 0);
    AddBlockingBox(World, PlayerPad - FVector(0, 0, 40), FVector(500, 500, 40), true);
    // Hold BeginPlay while creating a native unpossessed pawn. The fixture has no campaign loadout or input controller.
    World.SetBegunPlay(false);
    auto* Passenger = World.SpawnActor<APlayerCharacter>(PlayerPad + FVector(1000, 0, 100), FRotator::ZeroRotator, Spawn);
    World.SetBegunPlay(true);

    auto* PlayerPod = World.SpawnActor<AHellDiverDropPod>(PlayerPodClass, PlayerPad + FVector(0, 0, 1200),
        FRotator::ZeroRotator, Spawn);
    auto* PlayerMovement = PlayerPod ? PlayerPod->FindComponentByClass<UProjectileMovementComponent>() : nullptr;
    if (!TestNotNull(TEXT("The passenger pawn exists"), Passenger)
        || !TestNotNull(TEXT("The player pod movement is active"), PlayerMovement))
    {
        return false;
    }
    PlayerPod->SetPreSpawnedPlayer(Passenger);
    PlayerMovement->Velocity = FVector(0, 0, -9000);
    for (int32 Step = 0; Step < 30 && PlayerMovement->IsComponentTickEnabled(); ++Step)
    {
        PlayerMovement->TickComponent(1.f / 60.f, LEVELTICK_All, nullptr);
    }
    TestTrue(TEXT("The passenger's collision is disabled until the rise finishes"),
        Passenger->GetCapsuleComponent()->GetCollisionEnabled() == ECollisionEnabled::NoCollision);
    PlayerPod->TickActor(3.f, LEVELTICK_All, PlayerPod->PrimaryActorTick);
    const double CapsuleBottom = Passenger->GetActorLocation().Z - Passenger->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
    TestTrue(TEXT("The passenger's capsule bottom is above the landing surface"), FMath::IsNearlyEqual(CapsuleBottom, 2.0, 3.0));
    TestEqual(TEXT("The passenger's capsule collision is restored"),
        Passenger->GetCapsuleComponent()->GetCollisionEnabled(), ECollisionEnabled::QueryAndPhysics);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProto3MissionHUDTest, "SGA.Game.Mission.Proto3DirectLaunchHUD",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProto3MissionHUDTest::RunTest(const FString& Parameters)
{
    FScopedPlayWorld Fixture(TEXT("LeveL_Proto3"));
    auto* Broadcast = LoadObject<UMissionDataAsset>(nullptr,
        TEXT("/Game/Data/Operation/Mission_Broadcast.Mission_Broadcast"));
    auto* WidgetClass = LoadClass<UMissionWidget>(nullptr,
        TEXT("/Game/Blueprints/UI/BP_MissionWidget.BP_MissionWidget_C"));
    if (!TestNotNull(TEXT("The local Proto3 test world exists"), Fixture.World)
        || !TestNotNull(TEXT("The saved broadcast mission exists"), Broadcast)
        || !TestNotNull(TEXT("The actual objective widget Blueprint exists"), WidgetClass))
    {
        return false;
    }
    UWorld& World = *Fixture.World;
    auto* Game = NewObject<UCGameInstance>(GEngine);
    World.SetGameInstance(Game);
    auto* Deployment = NewObject<UPreDeploymentState>(Game);
    const auto* DeploymentProperty = FindFProperty<FObjectPropertyBase>(Game->GetClass(), TEXT("_preDeployState"));
    const auto* MissionMapProperty = FindFProperty<FMapProperty>(Game->GetClass(), TEXT("_missionMap"));
    const auto* ModeProperty = FindFProperty<FObjectPropertyBase>(World.GetClass(), TEXT("AuthorityGameMode"));
    if (!DeploymentProperty || !MissionMapProperty || !ModeProperty)
    {
        AddError(TEXT("Could not connect the test world's normal mission data"));
        return false;
    }
    DeploymentProperty->SetObjectPropertyValue_InContainer(Game, Deployment);
    MissionMapProperty->ContainerPtrToValuePtr<TMap<FName, UMissionDataAsset*>>(Game)->Add(Broadcast->GetMissionID(), Broadcast);

    World.InitializeActorsForPlay(FURL());
    auto* Mode = World.SpawnActor<AMainGameMode>();
    ModeProperty->SetObjectPropertyValue_InContainer(&World, Mode);

    auto* Tower = World.SpawnActor<ABroadcastTower>();
    auto* Manager = World.SpawnActor<AEnemyGarrisonManager>();
    const auto* TowerID = FindFProperty<FNameProperty>(Tower->GetClass(), TEXT("_objectiveID"));
    const auto* GarrisonData = FindFProperty<FArrayProperty>(Manager->GetClass(), TEXT("_garrisonDatas"));
    if (!TestNotNull(TEXT("The placed tower owns the primary objective ID"), TowerID)
        || !TestNotNull(TEXT("The placed manager has configurable outpost groups"), GarrisonData))
    {
        return false;
    }
    TowerID->SetPropertyValue_InContainer(Tower, Broadcast->GetMissionID());
    auto& Rows = *GarrisonData->ContainerPtrToValuePtr<TArray<FGarrisonData>>(Manager);
    const FName OutpostA(TEXT("BugOutpost_A"));
    const FName OutpostB(TEXT("BugOutpost_B"));
    for (FName ID : {OutpostA, OutpostB})
    {
        FGarrisonData& Group = Rows.AddDefaulted_GetRef();
        Group.Squad = World.SpawnActor<AEnemySquad>();
        Group.RellyPoint = World.SpawnActor<AActor>();
        Group._objectiveID = ID;
        Group.ObjectiveTitle = FText::FromName(ID);
        Group.Spawners.Add(World.SpawnActor<AFactorySquadSpawner>());
        if (ID == OutpostA)
        {
            Group.Spawners.Add(World.SpawnActor<AFactorySquadSpawner>());
        }
    }

    Mode->StartPlay();
    TestNull(TEXT("Direct launch starts without a lobby selection"), Deployment->GetCurMission());
    TestEqual(TEXT("Proto3 starts the registered broadcast mission"), Mode->GetActiveMission(), Broadcast);
    TestEqual(TEXT("The mission already has its starting time before the HUD appears"), Mode->GetRemainingMissionTime(),
        Broadcast->GetTimeLimitSeconds());

    auto* Widget = NewObject<UMissionWidget>(&World, WidgetClass);
    if (TestNotNull(TEXT("The actual mission widget is instantiated"), Widget))
    {
        TestTrue(TEXT("The shipping widget builds its bound controls"), Widget->Initialize());
        const auto SlateWidget = Widget->TakeWidget();
        auto* Slots = Cast<UVerticalBox>(Widget->GetWidgetFromName(TEXT("_missionSlots")));
        if (TestNotNull(TEXT("The objective list is present"), Slots))
        {
            TestEqual(TEXT("The placed tower and two outposts appear in the objective list"), Slots->GetChildrenCount(), 3);

            FCDamageEvent Demolition;
            Demolition.DemolitionDamage = 40;
            static_cast<AActor*>(Rows[0].Spawners[0])->TakeDamage(40, Demolition, nullptr, nullptr);
            TestFalse(TEXT("The first outpost requires every hole"), Mode->IsObjectiveCompleted(OutpostA));
            static_cast<AActor*>(Rows[0].Spawners[1])->TakeDamage(40, Demolition, nullptr, nullptr);
            TestTrue(TEXT("All holes in the first outpost clear it"), Mode->IsObjectiveCompleted(OutpostA));
            TestFalse(TEXT("The second outpost remains independent"), Mode->IsObjectiveCompleted(OutpostB));
            static_cast<AActor*>(Rows[1].Spawners[0])->TakeDamage(40, Demolition, nullptr, nullptr);
            TestTrue(TEXT("The second outpost clears independently"), Mode->IsObjectiveCompleted(OutpostB));
            TestFalse(TEXT("Optional outposts don't clear the broadcast mission"), Mode->IsObjectiveCompleted(Broadcast->GetMissionID()));

            const FName Later(TEXT("LateObjective"));
            Mode->RegisterOptionalMapObjective(Later, FText::FromName(Later), nullptr);
            Mode->RegisterOptionalMapObjective(Later, FText::FromName(Later), nullptr);
            TestEqual(TEXT("A later objective appears once without rebuilding the HUD"), Slots->GetChildrenCount(), 4);
            const FName Missing(TEXT("UnplacedObjective"));
            Mode->OnObjectiveCleared(Missing);
            TestFalse(TEXT("A non-map objective cannot be credited"), Mode->IsObjectiveCompleted(Missing));
            Mode->OnObjectiveCleared(Broadcast->GetMissionID());
            TestEqual(TEXT("The completed mission adds an extraction row"), Slots->GetChildrenCount(), 5);
        }
    }


    auto* TimerClass = LoadClass<UMissionTimerWidget>(nullptr,
        TEXT("/Game/Blueprints/UI/BP_MissionTimerWidget.BP_MissionTimerWidget_C"));
    if (TestNotNull(TEXT("The shipped mission timer widget exists"), TimerClass))
    {
        auto* TimerWidget = NewObject<UMissionTimerWidget>(&World, TimerClass);
        TimerWidget->Initialize();
        const auto SlateTimer = TimerWidget->TakeWidget();
        auto* TimerText = Cast<UTextBlock>(TimerWidget->GetWidgetFromName(TEXT("_timerText")));
        if (TestNotNull(TEXT("The timer text is bound"), TimerText))
        {
            TestEqual(TEXT("The HUD shows the full starting time immediately"), TimerText->GetText().ToString(),
                FString(TEXT("20:00")));
        }
    }

    auto* LobbySelection = NewObject<UMissionDataAsset>(Game);
    const auto* Time = FindFProperty<FFloatProperty>(LobbySelection->GetClass(), TEXT("_timeLimitSeconds"));
    if (!TestNotNull(TEXT("The mission exposes its time limit"), Time))
    {
        return false;
    }
    const auto* SelectionID = FindFProperty<FNameProperty>(LobbySelection->GetClass(), TEXT("_missionID"));
    if (!TestNotNull(TEXT("The selected mission has a primary ID"), SelectionID))
    {
        return false;
    }
    SelectionID->SetPropertyValue_InContainer(LobbySelection, Broadcast->GetMissionID());
    Time->SetPropertyValue_InContainer(LobbySelection, 90.f);
    Deployment->SetCurMission(LobbySelection);
    auto* NextMode = World.SpawnActor<AMainGameMode>();
    NextMode->StartPlay();
    TestEqual(TEXT("A selection from the lobby wins over the fallback"), NextMode->GetActiveMission(), LobbySelection);
    return true;
}

#endif
