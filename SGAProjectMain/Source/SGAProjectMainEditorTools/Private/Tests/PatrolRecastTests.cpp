#include "CoreMinimal.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_RECAST
#include "Misc/AutomationTest.h"
#include "BehaviorTree/BehaviorTree.h"
#include "BehaviorTree/BehaviorTreeComponent.h"
#include "BehaviorTree/BlackboardComponent.h"
#include "Navigation/PathFollowingComponent.h"
#include "Navigation/CrowdFollowingComponent.h"
#include "Navigation/CrowdManager.h"
#include "Perception/AIPerceptionComponent.h"
#include "Perception/AISense_Sight.h"
#include "UObject/Script.h"
#include "../../../SGAProjectMain/Character/Enemy/AI/InBattle/BT_Task_EnemyApproach.h"
#include "../../../SGAProjectMain/Character/Enemy/Units/Enemy_Hunter.h"
#include "../../../SGAProjectMain/Character/Enemy/Units/Enemy_Pouncer.h"
#include "../../../SGAProjectMain/Character/Enemy/Units/Enemy_Spitter.h"
#include "../../../SGAProjectMain/Character/Enemy/Units/Enemy_Warrior.h"
#include "../../../SGAProjectMain/Character/StatComponent.h"
#include "../../../SGAProjectMain/CGameInstance.h"
#include "Components/BoxComponent.h"
#include "Components/SphereComponent.h"
#include "Misc/ScopeExit.h"
#include "../../../SGAProjectMain/SGAProjectMain.h"
#include "../../../SGAProjectMain/Character/Enemy/Squad/FactorySquadSpawner.h"
#include "../../../SGAProjectMain/Character/AI/ApproachSlotComponent.h"
#include "../../../SGAProjectMain/Character/PlayerCharacter.h"
#include "Components/CapsuleComponent.h"
#include "Components/SplineComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "../../../SGAProjectMain/Character/CharacterAnimInstance.h"
#include "../../../SGAProjectMain/Character/CharacterStateComponent.h"
#include "../../../SGAProjectMain/Data/UnitAttackDataAsset.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "NavigationSystem.h"
#include "NavigationPath.h"
#include "NavMesh/NavMeshBoundsVolume.h"
#include "NavMesh/RecastNavMesh.h"
#include "TimerManager.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"
#include "../../../SGAProjectMain/Character/Enemy/AI/Patrol/CPatrolPath.h"
#include "../../../SGAProjectMain/Character/Enemy/Enemy.h"
#include "../../../SGAProjectMain/Character/Enemy/EnemySquad.h"
#include "../../../SGAProjectMain/Character/Enemy/PatrolComponent.h"
#include "../../../SGAProjectMain/Character/Enemy/Squad/ReinforceSquadSpawner.h"
#include "../../../SGAProjectMain/Controller/EnemyController.h"
#include "../../../SGAProjectMain/Game/EnemyPatrolManager.h"

namespace PatrolRecastTests
{
    // Only this transient preview world is built. No project map, asset, CDO,
    // default configuration, gameplay BeginPlay, or disk package is changed.
    struct FScopedWorld
    {
        UWorld* World = nullptr;
        FScopedWorld()
        {
            UWorld::InitializationValues Values;
            Values.AllowAudioPlayback(false).RequiresHitProxies(false)
                .CreatePhysicsScene(true).CreateNavigation(true).CreateAISystem(true)
                .ShouldSimulatePhysics(false).SetTransactional(false).CreateFXSystem(false);
            World = UWorld::CreateWorld(EWorldType::EditorPreview, false,
                MakeUniqueObjectName(GetTransientPackage(), UWorld::StaticClass(), TEXT("PatrolRecastTest")),
                nullptr, true, ERHIFeatureLevel::Num, &Values);
            if (World)
                GEngine->CreateNewWorldContext(EWorldType::EditorPreview).SetCurrentWorld(World);
        }
        ~FScopedWorld()
        {
            if (World)
            {
                if (UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World))
                    Nav->CancelBuild();
                World->DestroyWorld(false);
                GEngine->DestroyWorldContext(World);
            }
        }
    };

    bool SetInstanceBool(UObject& Object, const TCHAR* Name, bool bValue)
    {
        // These protected configuration flags have no public setters in 5.4.
        // Reflection changes the fixture instance, never its class defaults.
        FBoolProperty* Property = FindFProperty<FBoolProperty>(Object.GetClass(), Name);
        if (!Property) return false;
        Property->SetPropertyValue_InContainer(&Object, bValue);
        return true;
    }

    void ConfigureSmallMesh(ARecastNavMesh& Mesh)
    {
        Mesh.TileSizeUU = 1000.f;
        Mesh.TilePoolSize = 128;
        Mesh.bFixedTilePoolSize = true;
        Mesh.bIsWorldPartitioned = false;
        Mesh.AgentMaxSlope = 45.f;
        Mesh.MaxSimultaneousTileGenerationJobsCount = 2;
        for (int32 Index = 0; Index < static_cast<int32>(ENavigationDataResolution::MAX); ++Index)
        {
            const auto Resolution = static_cast<ENavigationDataResolution>(Index);
            Mesh.SetCellSize(Resolution, 20.f);
            Mesh.SetCellHeight(Resolution, 10.f);
            Mesh.SetAgentMaxStepHeight(Resolution, 35.f);
        }
    }

    ARecastNavMesh* BuildNavigation(UWorld& World, UNavigationSystemV1& Nav, FAutomationTestBase& Test)
    {
        if (!Test.TestTrue(TEXT("Invoker-only generation is disabled only on the fixture instance"),
                SetInstanceBool(Nav, TEXT("bGenerateNavigationOnlyAroundNavigationInvokers"), false))
            || !Test.TestTrue(TEXT("Only the explicitly created fixture nav data is used"),
                SetInstanceBool(Nav, TEXT("bAutoCreateNavigationData"), false))) return nullptr;

        FActorSpawnParameters Spawn;
        Spawn.ObjectFlags |= RF_Transient;
        Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        AActor* FloorActor = World.SpawnActor<AActor>(FVector::ZeroVector, FRotator::ZeroRotator, Spawn);
        ANavMeshBoundsVolume* Bounds = World.SpawnActor<ANavMeshBoundsVolume>(FVector::ZeroVector, FRotator::ZeroRotator, Spawn);
        ARecastNavMesh* Mesh = World.SpawnActor<ARecastNavMesh>(FVector::ZeroVector, FRotator::ZeroRotator, Spawn);
        if (!Test.TestNotNull(TEXT("The fixture floor exists"), FloorActor)
            || !Test.TestNotNull(TEXT("The fixture navigation bounds exist"), Bounds)
            || !Test.TestNotNull(TEXT("The fixture Recast data exists"), Mesh)) return nullptr;

        UBoxComponent* Floor = NewObject<UBoxComponent>(FloorActor, TEXT("NavigationFloor"), RF_Transient);
        FloorActor->AddInstanceComponent(Floor);
        FloorActor->SetRootComponent(Floor);
        Floor->SetMobility(EComponentMobility::Static);
        Floor->SetBoxExtent(FVector(3000, 3000, 50));
        Floor->SetRelativeLocation(FVector(0, 0, -50));
        Floor->SetCollisionProfileName(TEXT("BlockAll"));
        Floor->bDynamicObstacle = false;
        Floor->SetCanEverAffectNavigation(true);
        Floor->RegisterComponent();

        // NavigationSystem::GatherNavigationBounds uses the volume's complete
        // component bounds. This avoids editor brush construction and BSP assets.
        UBoxComponent* BoundsShape = NewObject<UBoxComponent>(Bounds, TEXT("NavigationBoundsShape"), RF_Transient);
        Bounds->AddInstanceComponent(BoundsShape);
        BoundsShape->SetupAttachment(Bounds->GetRootComponent());
        BoundsShape->SetMobility(EComponentMobility::Static);
        BoundsShape->SetBoxExtent(FVector(3100, 3100, 500));
        BoundsShape->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        BoundsShape->SetCanEverAffectNavigation(false);
        BoundsShape->RegisterComponent();

        ConfigureSmallMesh(*Mesh);
        Nav.OnWorldInitDone(FNavigationSystemRunMode::EditorMode);
        // Registration can apply the project's agent step-height override.
        ConfigureSmallMesh(*Mesh);
        Nav.Build();
        return Mesh;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPatrolRecastLocalPathTest, "SGA.AI.Patrol.RecastLocalPath",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// Recast가 제공하는 실제 연결 경로가 있을 때만 순찰이나 배치가 진행되는지 검사한다.
bool FPatrolRecastLocalPathTest::RunTest(const FString& Parameters)
{
    PatrolRecastTests::FScopedWorld Fixture;
    if (!TestNotNull(TEXT("An isolated preview world exists"), Fixture.World)) return false;
    TestFalse(TEXT("The fixture never starts gameplay"), Fixture.World->HasBegunPlay());
    UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(Fixture.World);
    if (!TestNotNull(TEXT("The preview world has its own navigation system"), Nav)) return false;
    ARecastNavMesh* Mesh = PatrolRecastTests::BuildNavigation(*Fixture.World, *Nav, *this);
    if (!Mesh) return false;

    const ANavigationData* Data = Nav->GetNavDataForProps(Mesh->GetConfig(), FVector::ZeroVector);
    if (!TestEqual(TEXT("The matching agent resolves this fixture's Recast data"), Data,
        static_cast<const ANavigationData*>(Mesh))) return false;
    FNavLocation Start, Goal;
    const FVector Extent(100, 100, 200);
    if (!TestTrue(TEXT("A start point projects onto generated floor navigation"),
            Nav->ProjectPointToNavigation(FVector::ZeroVector, Start, Extent, Data))
        || !TestTrue(TEXT("A local patrol goal projects onto generated floor navigation"),
            Nav->ProjectPointToNavigation(FVector(1500, 0, 0), Goal, Extent, Data))) return false;

    FPathFindingQuery Query(nullptr, *Data, Start.Location, Goal.Location, Data->GetDefaultQueryFilter());
    Query.SetAllowPartialPaths(false);
    const FPathFindingResult Result = Nav->FindPathSync(Mesh->GetConfig(), Query);
    TestTrue(TEXT("The generated Recast mesh supplies a successful complete local path"), Result.IsSuccessful());
    if (TestTrue(TEXT("The result contains a valid navigation path"), Result.Path.IsValid()))
    {
        TestFalse(TEXT("The local path is not a partial path"), Result.Path->IsPartial());
        TestTrue(TEXT("The path connects distinct projected floor positions"), Result.Path->GetPathPoints().Num() >= 2);
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPatrolRecastDeploymentTest, "SGA.AI.Patrol.DeploymentWaitsForGround",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPatrolRecastDeploymentTest::RunTest(const FString& Parameters)
{
    const TSharedRef<PatrolRecastTests::FScopedWorld> Fixture = MakeShared<PatrolRecastTests::FScopedWorld>();
    if (!TestNotNull(TEXT("An isolated preview world exists"), Fixture->World)) return false;
    UWorld& World = *Fixture->World;
    auto* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(&World);
    if (!TestNotNull(TEXT("The preview world has a navigation system"), Nav)) return false;

    FActorSpawnParameters Spawn;
    Spawn.ObjectFlags |= RF_Transient;
    Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    auto* Manager = World.SpawnActor<AEnemyPatrolManager>(FVector::ZeroVector, FRotator::ZeroRotator, Spawn);
    auto* Squad = World.SpawnActor<AEnemySquad>(FVector::ZeroVector, FRotator::ZeroRotator, Spawn);
    auto* Spawner = World.SpawnActor<AReinforceSquadSpawner>(FVector::ZeroVector, FRotator::ZeroRotator, Spawn);
    auto* Route = World.SpawnActor<ACPatrolPath>(FVector::ZeroVector, FRotator::ZeroRotator, Spawn);
    auto* Pawn = World.SpawnActor<AEnemy>(FVector::ZeroVector, FRotator::ZeroRotator, Spawn);
    auto* Controller = World.SpawnActor<AEnemyController>(FVector::ZeroVector, FRotator::ZeroRotator, Spawn);
    if (!TestNotNull(TEXT("The patrol manager exists"), Manager) || !TestNotNull(TEXT("The squad exists"), Squad)
        || !TestNotNull(TEXT("The spawner exists"), Spawner) || !TestNotNull(TEXT("The patrol spline exists"), Route)
        || !TestNotNull(TEXT("The pooled pawn exists"), Pawn) || !TestNotNull(TEXT("The cached controller exists"), Controller)) return false;

    const FVector StartPoint(500.f, 0.f, 0.f);
    const FVector EndPoint(2000.f, 0.f, 0.f);
    USplineComponent* Spline = Route->GetSpline();
    Spline->SetSplinePoints({StartPoint, EndPoint}, ESplineCoordinateSpace::World);
    Spline->SetClosedLoop(false);

    const auto* Array = FindFProperty<FArrayProperty>(Squad->GetClass(), TEXT("_unitPool"));
    const auto* Element = Array ? CastField<FObjectPropertyBase>(Array->Inner) : nullptr;
    if (!TestNotNull(TEXT("The native pool holds enemy references"), Element)) return false;
    FScriptArrayHelper Entries(Array, Array->ContainerPtrToValuePtr<void>(Squad));
    Element->SetObjectPropertyValue(Entries.GetRawPtr(Entries.AddValue()), Pawn);
    Pawn->SetOwnController(Controller);
    Pawn->AddToSquad(Squad);
    Squad->ReturnUnitToPool(Pawn);

    World.GetTimerManager().Tick(0.f);
    if (!TestTrue(TEXT("The manager accepts a ready patrol squad"), Manager->DeploySquad(Squad, Spawner, Route))) return false;
    TestTrue(TEXT("The spawner stays reserved during the warm-up"), Spawner->IsActivatedSpawner());

    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Fixture, Nav, Squad, Spawner, Pawn]
    {
        FTimerManager& Timers = Fixture->World->GetTimerManager();
        if (Timers.HasBeenTickedThisFrame()) return false;
        Timers.Tick(3.1f);
        TestEqual(TEXT("A patrol with no ground keeps the ready slot"), Squad->GetReadyUnitCount(), 1);
        TestNull(TEXT("The pawn is never possessed at an unvalidated location"), Pawn->GetController());
        TestTrue(TEXT("The unready spawn leaves the pawn hidden"), Pawn->IsHidden());
        TestTrue(TEXT("The batch stays reserved while waiting for navigation"), Spawner->IsActivatedSpawner());
        PatrolRecastTests::BuildNavigation(*Fixture->World, *Nav, *this);
        return true;
    }));

    const auto ReinforceSpawned = MakeShared<int32>(INDEX_NONE);
    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Fixture, Nav, Squad, Spawner, Pawn, Controller, StartPoint, EndPoint, Route, ReinforceSpawned]
    {
        FTimerManager& Timers = Fixture->World->GetTimerManager();
        if (Timers.HasBeenTickedThisFrame()) return false;
        Timers.Tick(1.f);
        TestEqual(TEXT("The same patrol batch deploys once ground navigation is available"), Squad->CheckActivateUnitCount(), 1);
        if (!TestEqual(TEXT("The pawn uses its cached controller"), Pawn->GetController(), static_cast<AController*>(Controller))) return true;
        TestFalse(TEXT("The pawn is visible after deployment"), Pawn->IsHidden());
        TestFalse(TEXT("The completed batch releases the spawner"), Spawner->IsActivatedSpawner());
        TestTrue(TEXT("The spawned pawn enters the patrol state"), Pawn->GetUnitState() == EUnitState::Patrol);
        const float HalfHeight = Pawn->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
        TestTrue(TEXT("The spawn location places the capsule center above the floor"), Pawn->GetActorLocation().Z >= HalfHeight - 10.f);
        const FVector AgentStart = Pawn->GetNavAgentLocation();
        TestTrue(TEXT("The spawn remains near the route start"), FVector::DistSquared2D(AgentStart, StartPoint) <= FMath::Square(500.f));

        UPatrolComponent* Patrol = Pawn->GetPatrol();
        Patrol->UpdateReachedNavigationGoal(AgentStart);
        FVector Candidate;
        bool bFinalWaypoint = false;
        if (!TestTrue(TEXT("Patrol supplies its next waypoint"), Patrol->GetNavigationGoal(AgentStart, 2500.f, Candidate, bFinalWaypoint))) return true;
        TestTrue(TEXT("A pawn at the start selects the end waypoint"), bFinalWaypoint && Candidate.Equals(EndPoint, 1.f));

        const auto& Agent = Pawn->GetNavAgentPropertiesRef();
        const ANavigationData* Data = Nav->GetNavDataForProps(Agent, AgentStart);
        if (!TestNotNull(TEXT("The deployed pawn has matching navigation data"), Data)) return true;
        FNavLocation ProjectedEnd;
        if (!TestTrue(TEXT("The patrol endpoint projects onto the floor"),
                Nav->ProjectPointToNavigation(Candidate, ProjectedEnd, FVector(100.f, 100.f, 200.f), Data))) return true;
        FPathFindingQuery Query(Controller, *Data, AgentStart, ProjectedEnd.Location, Data->GetDefaultQueryFilter());
        Query.SetAllowPartialPaths(false);
        const FPathFindingResult Result = Nav->FindPathSync(Agent, Query);
        TestTrue(TEXT("The first patrol request has a complete path from the real spawn"),
            Result.IsSuccessful() && Result.Path.IsValid() && !Result.Path->IsPartial());
        Patrol->RememberNavigationGoal(ProjectedEnd.Location, true);
        Patrol->UpdateReachedNavigationGoal(ProjectedEnd.Location);
        TestTrue(TEXT("An open route reverses at the endpoint"),
            Patrol->GetNavigationGoal(ProjectedEnd.Location, 2500.f, Candidate, bFinalWaypoint)
            && bFinalWaypoint && Candidate.Equals(StartPoint, 1.f));

        Squad->Command_Search(EndPoint);
        TestFalse(TEXT("An explicit search order clears the old patrol route"), Patrol->HasPath());
        Squad->Command_Patrol(Route);
        Squad->Command_Attack(Spawner);
        TestFalse(TEXT("An explicit attack order clears the old patrol route"), Patrol->HasPath());
        Squad->ReturnUnitToPool(Pawn);
        auto Finished = FOnSquadDeploymentFinished::CreateLambda([ReinforceSpawned](int32 Count)
        {
            *ReinforceSpawned = Count;
        });
        TestTrue(TEXT("The squad can deploy again after all units return"),
            Spawner->TryActivateDeployment(Squad, EndPoint, MoveTemp(Finished)));
        return true;
    }));

    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Fixture, Spawner, Squad, ReinforceSpawned]
    {
        FTimerManager& Timers = Fixture->World->GetTimerManager();
        if (Timers.HasBeenTickedThisFrame()) return false;
        Timers.Tick(3.1f);
        TestEqual(TEXT("A normal call reports one validated spawn"), *ReinforceSpawned, 1);
        TestEqual(TEXT("The reused squad actually deployed"), Squad->CheckActivateUnitCount(), 1);
        TestFalse(TEXT("A successful repeat deployment releases the spawner"), Spawner->IsActivatedSpawner());
        return true;
    }));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FApproachSlotRecastTest, "SGA.AI.ApproachSlots.ReservationAndGeometry",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FApproachSlotRecastTest::RunTest(const FString& Parameters)
{
    PatrolRecastTests::FScopedWorld Fixture;
    if (!TestNotNull(TEXT("Preview world"), Fixture.World)) return false;
    UWorld& World = *Fixture.World;
    auto* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(&World);
    if (!TestNotNull(TEXT("Navigation system"), Nav)) return false;

    TestNotNull(TEXT("CharacterBase owns a slot component"), GetDefault<ACharacterBase>()->GetApproachSlots());
    TestNotNull(TEXT("Players share the component"), GetDefault<APlayerCharacter>()->GetApproachSlots());
    TestNotNull(TEXT("Enemies share the component"), GetDefault<AEnemy>()->GetApproachSlots());

    FActorSpawnParameters Spawn;
    Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    const auto Make = [&](const FVector& Location)
    {
        auto* Character = World.SpawnActor<ACharacter>(Location, FRotator::ZeroRotator, Spawn);
        check(Character);
        NewObject<UApproachSlotComponent>(Character)->RegisterComponent();
        return Character;
    };
    const auto MoveToGoal = [](ACharacter& Character, const FApproachSlotGoal& Goal)
    {
        const double HalfHeight = Character.GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
        Character.SetActorLocation(Goal.Location + FVector(0, 0, HalfHeight), false, nullptr, ETeleportType::TeleportPhysics);
    };
    const auto Is = [this](const TCHAR* Label, EApproachSlotResult Actual, EApproachSlotResult Expected)
    {
        return TestEqual(Label, static_cast<uint8>(Actual), static_cast<uint8>(Expected));
    };
    const auto Phase = [this](const TCHAR* Label, const FApproachSlotGoal& Goal, EApproachSlotPhase Expected)
    {
        return TestEqual(Label, static_cast<uint8>(Goal.Phase), static_cast<uint8>(Expected));
    };

    const FVector Center(0, 0, 100);
    ACharacter* Target = Make(Center);
    auto* Slots = Target->FindComponentByClass<UApproachSlotComponent>();
    ACharacter* Front[] = {Make(FVector(1000, 0, 100)), Make(FVector(0, 1000, 100)), Make(FVector(-1000, 0, 100))};
    ACharacter* Fourth = Make(FVector(0, -1000, 100));
    FApproachSlotGoal Goal, FrontGoals[3];
    Is(TEXT("Missing navigation returns a retry result"), Slots->UpdateApproachSlot(*Front[0], Goal),
        EApproachSlotResult::NavigationUnavailable);
    if (!PatrolRecastTests::BuildNavigation(World, *Nav, *this)) return false;

    // Only two front directions here. East is clearly shorter for both requesters,
    // so the approach penalty must still allow them to walk toward the same slot.
    ACharacter* RaceTarget = Make(FVector(0, -2000, 100));
    auto* Race = RaceTarget->FindComponentByClass<UApproachSlotComponent>();
    auto* Sectors = FindFProperty<FIntProperty>(UApproachSlotComponent::StaticClass(), TEXT("SlotsPerRing"));
    if (!TestNotNull(TEXT("Sector count property"), Sectors)) return false;
    Sectors->SetPropertyValue_InContainer(Race, 2);
    ACharacter* Slow = Make(FVector(850, -2150, 100));
    ACharacter* Fast = Make(FVector(720, -2000, 100));
    FApproachSlotGoal SlowGoal, FastGoal;
    if (!Is(TEXT("Slow warrior expresses intent"), Race->UpdateApproachSlot(*Slow, SlowGoal), EApproachSlotResult::Success)
        || !Is(TEXT("Faster warrior can chase the same spot"), Race->UpdateApproachSlot(*Fast, FastGoal), EApproachSlotResult::Success))
    {
        return false;
    }
    Phase(TEXT("The first requester owns no position from a distance"), SlowGoal, EApproachSlotPhase::Approaching);
    TestEqual(TEXT("An intent does not exclude a second requester"), SlowGoal.SlotIndex, FastGoal.SlotIndex);
    MoveToGoal(*Fast, FastGoal);
    if (!Is(TEXT("The first arrival takes the contested slot"), Race->UpdateApproachSlot(*Fast, FastGoal), EApproachSlotResult::Success)
        || !Phase(TEXT("Only arrival creates occupancy"), FastGoal, EApproachSlotPhase::Occupied)
        || !Is(TEXT("The displaced requester finds the next front slot"), Race->UpdateApproachSlot(*Slow, SlowGoal), EApproachSlotResult::Success))
    {
        return false;
    }
    Phase(TEXT("The replacement is still a goal until arrival"), SlowGoal, EApproachSlotPhase::Approaching);
    TestNotEqual(TEXT("Only the first arrival owns the east slot"), SlowGoal.SlotIndex, FastGoal.SlotIndex);

    for (int32 Index = 0; Index < UE_ARRAY_COUNT(Front); ++Index)
    {
        if (!Is(TEXT("Warrior begins a front approach"), Slots->UpdateApproachSlot(*Front[Index], FrontGoals[Index]), EApproachSlotResult::Success)
            || !Phase(TEXT("It has not occupied yet"), FrontGoals[Index], EApproachSlotPhase::Approaching))
            return false;
    }
    if (!Is(TEXT("A fourth warrior can still approach a free front position"),
            Slots->UpdateApproachSlot(*Fourth, Goal), EApproachSlotResult::Success)
        || !Phase(TEXT("Approachers do not start a second row"), Goal, EApproachSlotPhase::Approaching)) return false;

    for (int32 Index = 0; Index < UE_ARRAY_COUNT(Front); ++Index)
    {
        MoveToGoal(*Front[Index], FrontGoals[Index]);
        if (!Is(TEXT("A lead warrior can claim the position it has reached"),
                Slots->UpdateApproachSlot(*Front[Index], FrontGoals[Index]), EApproachSlotResult::Success)
            || !Phase(TEXT("The lead warrior is now occupying"), FrontGoals[Index], EApproachSlotPhase::Occupied))
            return false;
    }
    Target->SetActorRotation(FRotator(0, 90, 0));
    if (!Is(TEXT("A stationary lead keeps the same world-oriented slot"),
        Slots->UpdateApproachSlot(*Front[0], Goal), EApproachSlotResult::Success)) return false;
    TestTrue(TEXT("Target yaw does not rotate the front goal"), Goal.Location.Equals(FrontGoals[0].Location, 1.));

    if (!Is(TEXT("A full occupied front forms a second row"), Slots->UpdateApproachSlot(*Fourth, Goal), EApproachSlotResult::Success)
        || !Phase(TEXT("Only an arrived lead earns a follower"), Goal, EApproachSlotPhase::Waiting)) return false;
    const FVector WaitingLocation = Goal.Location;
    TestTrue(TEXT("The waiting position is behind the front"),
        FVector::Dist2D(WaitingLocation, Target->GetNavAgentLocation())
        > FVector::Dist2D(FrontGoals[0].Location, Target->GetNavAgentLocation()) + 60.);

    Target->SetActorLocation(Center + FVector(220, 0, 0));
    Is(TEXT("The following goal stops when the front units are separated from their current slots"),
        Slots->UpdateApproachSlot(*Fourth, Goal), EApproachSlotResult::AtCapacity);
    for (int32 Step = 0; Step < 10; ++Step)
    {
        World.Tick(LEVELTICK_TimeOnly, .05f);
    }
    if (!Is(TEXT("The front opens when the player stays out of range"), Slots->UpdateApproachSlot(*Fourth, Goal),
            EApproachSlotResult::Success)
        || !Phase(TEXT("The waiting warrior searches the player's front slots again"), Goal, EApproachSlotPhase::Approaching))
        return false;

    Slots->ClearReservations();
    Target->SetActorLocation(Center);
    auto* Obstacle = World.SpawnActor<AActor>(Center, FRotator::ZeroRotator, Spawn);
    if (!TestNotNull(TEXT("Obstacle actor"), Obstacle)) return false;
    auto* Box = NewObject<UBoxComponent>(Obstacle);
    Obstacle->SetRootComponent(Box);
    Box->SetBoxExtent(FVector(450, 450, 125));
    Box->SetCollisionProfileName(TEXT("BlockAll"));
    Box->SetCanEverAffectNavigation(false);
    Box->RegisterComponent();
    Box->SetWorldLocation(Center);
    Is(TEXT("A slot inside blocking collision cannot be a walk goal"), Slots->UpdateApproachSlot(*Fourth, Goal),
        EApproachSlotResult::NoReachableSlot);
    return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSharedEnemyApproachTreeTest, "SGA.AI.ApproachSlots.SharedEnemyBehaviorTrees",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSharedEnemyApproachTreeTest::RunTest(const FString& Parameters)
{
    auto* Tree = LoadObject<UBehaviorTree>(nullptr, TEXT("/Game/Blueprints/Enemy/BT_EnemyHammer.BT_EnemyHammer"));
    auto* Anvil = LoadObject<UBehaviorTree>(nullptr, TEXT("/Game/Blueprints/Enemy/BT_EnemyAnvil.BT_EnemyAnvil"));
    if (!TestNotNull(TEXT("The saved Hammer tree is loadable"), Tree)
        || !TestNotNull(TEXT("The saved Anvil tree is loadable"), Anvil)) return false;

    const TCHAR* UnitAssets[] = {
        TEXT("Units/Warrior_Base/BP_Warrior"),
        TEXT("Units/Hunter/BP_Hunter"),
        TEXT("Units/SCAVENGER_Base/Scavenger/BP_Scavenger"),
        TEXT("Units/SCAVENGER_Base/Pouncer/BP_Pouncer"),
        TEXT("Units/SCAVENGER_Base/Bile_Spitter/BP_BileSpitter"),
        TEXT("Units/Spewer/BP_Spewer"),
        TEXT("Units/Titan/BP_Titan"),
        TEXT("Units/Warrior_Base/BP_HiveGuard"),
        TEXT("Units/BROOD_COMMANDER/BP_BroodCommander"),
        TEXT("Units/Charger/BP_Charger"),
        TEXT("Hulk/BP_Hulk_mk2"),
    };
    TMap<FName, UClass*> UnitClasses;
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(UnitAssets); ++Index)
    {
        const FString Name = FPaths::GetCleanFilename(UnitAssets[Index]);
        const FString Path = FString::Printf(TEXT("/Game/Blueprints/Enemy/%s.%s_C"), UnitAssets[Index], *Name);
        UClass* UnitClass = LoadClass<AEnemy>(nullptr, *Path);
        if (!TestNotNull(*Path, UnitClass)) return false;
        UnitClasses.Add(*Name, UnitClass);
        auto* Defaults = UnitClass->GetDefaultObject<AEnemy>();
        auto* ExpectedTree = Index < 2 ? Tree : Anvil;
        TestEqual(*FString::Printf(TEXT("%s uses the intended live combat tree"), *Name), Defaults->GetBehaviorTree(), ExpectedTree);
        TestTrue(*FString::Printf(TEXT("%s has the matching blackboard"), *Name),
            Defaults->GetBlackboardData() && ExpectedTree->BlackboardAsset == Defaults->GetBlackboardData());
    }

    UClass* ControllerClass = LoadClass<AEnemyController>(nullptr,
        TEXT("/Game/Blueprints/Enemy/AI/BP_EnemyController.BP_EnemyController_C"));
    if (!TestNotNull(TEXT("The game's controller Blueprint still loads"), ControllerClass)) return false;
    TestNotNull(TEXT("The saved controller Blueprint inherits Detour path following"),
        Cast<UCrowdFollowingComponent>(ControllerClass->GetDefaultObject<AEnemyController>()->GetPathFollowingComponent()));

    PatrolRecastTests::FScopedWorld Fixture;
    if (!TestNotNull(TEXT("Preview world"), Fixture.World)) return false;
    UWorld& World = *Fixture.World;
    auto* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(&World);
    if (!Nav || !PatrolRecastTests::BuildNavigation(World, *Nav, *this)) return false;

    FActorSpawnParameters Spawn;
    Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    Spawn.ObjectFlags |= RF_Transient;
    FProcessedUnitData LivingData;
    LivingData._partDatas.FindOrAdd(EBodyPart::Core).PartStats.AddDefaulted();

    const auto MakeTarget = [&](const FVector& Position)
    {
        ACharacterBase* Target = World.SpawnActor<ACharacterBase>(Position, FRotator::ZeroRotator, Spawn);
        AAIController* Controller = World.SpawnActor<AAIController>(Position, FRotator::ZeroRotator, Spawn);
        if (!Target || !Controller) return static_cast<ACharacterBase*>(nullptr);

        Target->GetStatComponent()->InitData(&LivingData);
        Controller->Possess(Target);
        Target->SetGenericTeamId(FGenericTeamId(0));
        Controller->SetGenericTeamId(FGenericTeamId(0));
        return Target;
    };
    ACharacterBase* Target = MakeTarget(FVector(0, 0, 100));
    ACharacterBase* OtherTarget = MakeTarget(FVector(0, -900, 100));
    if (!TestNotNull(TEXT("Original target"), Target) || !TestNotNull(TEXT("Replacement target"), OtherTarget)) return false;

    const auto MakeEnemy = [&](UClass* Class, const FVector& Position, ACPatrolPath* Patrol = nullptr, UBehaviorTree* PawnTree = nullptr)
    {
        auto* Pawn = World.SpawnActor<AEnemy>(Class, Position, FRotator::ZeroRotator, Spawn);
        auto* AI = World.SpawnActor<AEnemyController>(ControllerClass, Position, FRotator::ZeroRotator, Spawn);
        if (!Pawn || !AI) return static_cast<AEnemyController*>(nullptr);

        const auto* TreeProperty = FindFProperty<FObjectPropertyBase>(Pawn->GetClass(), TEXT("_behaviorTree"));
        const auto* BoardProperty = FindFProperty<FObjectPropertyBase>(Pawn->GetClass(), TEXT("_blackBoard"));
        if (!TreeProperty || !BoardProperty) return static_cast<AEnemyController*>(nullptr);

        UBehaviorTree* Selected = PawnTree ? PawnTree : Tree;
        TreeProperty->SetObjectPropertyValue_InContainer(Pawn, Selected);
        BoardProperty->SetObjectPropertyValue_InContainer(Pawn, Selected->BlackboardAsset);
        Pawn->GetStatComponent()->InitData(&LivingData);
        if (Patrol)
        {
            Pawn->GetPatrol()->SetPatrolPath(Patrol);
        }
        AI->Possess(Pawn);
        if (auto* BT = Cast<UBehaviorTreeComponent>(AI->GetBrainComponent()))
        {
            // Preview worlds do not initialize the BrainComponent through BeginPlay.
            BT->CacheBlackboardComponent(AI->GetBlackboardComponent());
        }
        Pawn->GetCharacterMovement()->SetUpdatedComponent(Pawn->GetCapsuleComponent());
        return AI;
    };
    const auto Sense = [](AEnemyController& AI, AActor& Actor, FAIStimulus::FResult Result)
    {
        UAIPerceptionComponent* Perception = AI.GetAIPerceptionComponent();
        Perception->RegisterStimulus(&Actor, FAIStimulus(*GetDefault<UAISense_Sight>(), 1.f,
            Actor.GetActorLocation(), AI.GetPawn()->GetActorLocation(), Result));
        FEditorScriptExecutionGuard ScriptExecution;
        Perception->ProcessStimuli();
    };
    const auto Brain = [](AEnemyController& AI) { return Cast<UBehaviorTreeComponent>(AI.GetBrainComponent()); };
    const auto Advance = [&](TConstArrayView<AEnemyController*> Controllers, int32 Steps = 24)
    {
        for (int32 Step = 0; Step < Steps; ++Step)
        {
            World.Tick(LEVELTICK_TimeOnly, .05f);
            for (AEnemyController* AI : Controllers)
                Brain(*AI)->TickComponent(.05f, LEVELTICK_All, nullptr);
        }
    };
    const auto Active = [&](AEnemyController& AI) -> const UBT_Task_EnemyApproach*
    {
        const UBehaviorTreeComponent* BT = Brain(AI);
        const auto* Task = BT ? Cast<UBT_Task_EnemyApproach>(BT->GetActiveNode()) : nullptr;
        return Task && BT->GetTaskStatus(Task) == EBTTaskStatus::Active ? Task : nullptr;
    };
    const auto MoveGoal = [](const AEnemyController& AI) { return AI.GetPathFollowingComponent()->GetPathDestination(); };
    const auto MoveToFixtureGoal = [](AEnemyController& AI, const FVector& Floor)
    {
        auto* Pawn = CastChecked<ACharacter>(AI.GetPawn());
        const double HalfHeight = Pawn->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
        Pawn->SetActorLocation(Floor + FVector(0, 0, HalfHeight), false, nullptr, ETeleportType::TeleportPhysics);
    };

    TArray<AEnemyController*> Front;
    for (const FVector& Start : {FVector(500, 0, 100), FVector(0, 500, 100), FVector(-500, 0, 100)})
    {
        auto* AI = MakeEnemy(AEnemy_Warrior::StaticClass(), Start);
        if (!TestNotNull(TEXT("Front warrior controller"), AI) || !TestNotNull(TEXT("Front warrior behavior tree"), Brain(*AI)))
            return false;
        Sense(*AI, *Target, FAIStimulus::SensingSucceeded);
        Front.Add(AI);
    }
    auto* Waiting = MakeEnemy(AEnemy_Warrior::StaticClass(), FVector(0, -1100, 100));
    if (!TestNotNull(TEXT("Fourth warrior controller"), Waiting) || !TestNotNull(TEXT("Fourth warrior behavior tree"), Brain(*Waiting)))
        return false;

    // An enemy can enter through the existing five-second Stay branch.
    Advance(Front, 144);
    TArray<FVector> FrontGoals;
    for (AEnemyController* AI : Front)
    {
        if (!TestTrue(FString::Printf(TEXT("Hammer activates slot combat (current %s, sight %s)"),
                *GetNameSafe(Brain(*AI)->GetActiveNode()), *GetNameSafe(AI->GetCurTargetActor())), Active(*AI) != nullptr)
            || !TestTrue(TEXT("Warrior sent a real path following request"), AI->GetMoveStatus() == EPathFollowingStatus::Moving))
            return false;
        FrontGoals.Add(MoveGoal(*AI));
    }
    TestTrue(TEXT("Each warrior received a distinct front goal"),
        !FrontGoals[0].Equals(FrontGoals[1], 10.f) && !FrontGoals[0].Equals(FrontGoals[2], 10.f)
        && !FrontGoals[1].Equals(FrontGoals[2], 10.f));

    Sense(*Waiting, *Target, FAIStimulus::SensingSucceeded);
    AEnemyController* OnlyWaiting[] = {Waiting};
    Advance(OnlyWaiting, 144);
    TestNotNull(TEXT("Fourth warrior enters Middle combat"), Active(*Waiting));
    TestTrue(TEXT("Middle range uses an actor chase with a real move request"),
        Waiting->GetMoveStatus() == EPathFollowingStatus::Moving
        && Waiting->GetPathFollowingComponent()->GetMoveGoal() == Target);
    MoveToFixtureGoal(*Waiting, FVector(0, -500, 0));
    Advance(OnlyWaiting);
    TestNull(TEXT("The Near move uses a slot coordinate, not an actor goal"),
        Waiting->GetPathFollowingComponent()->GetMoveGoal());
    const double FrontRadius = FVector::Dist2D(FrontGoals[0], Target->GetNavAgentLocation());
    TestTrue(TEXT("The fourth warrior pursues a front goal before any occupancy"),
        Waiting->GetMoveStatus() == EPathFollowingStatus::Moving
        && FVector::Dist2D(MoveGoal(*Waiting), Target->GetNavAgentLocation()) < FrontRadius + 55.);

    for (int32 Index = 0; Index < Front.Num(); ++Index)
    {
        MoveToFixtureGoal(*Front[Index], FrontGoals[Index]);
        APawn* Lead = Front[Index]->GetPawn();
        Lead->SetActorRotation((Target->GetActorLocation() - Lead->GetActorLocation()).GetSafeNormal2D().Rotation());
    }
    Advance(Front);
    Advance(OnlyWaiting);
    if (!TestTrue(TEXT("Fourth warrior now moves to a follower position"), Waiting->GetMoveStatus() == EPathFollowingStatus::Moving))
        return false;
    const FVector WaitingGoal = MoveGoal(*Waiting);
    AEnemyController* Reinforcement = MakeEnemy(AEnemy_Warrior::StaticClass(), FVector(1050, -700, 100));
    if (!TestNotNull(TEXT("Reinforcement controller"), Reinforcement)) return false;
    Sense(*Reinforcement, *Target, FAIStimulus::SensingSucceeded);
    AEnemyController* OnlyReinforcement[] = {Reinforcement};
    Advance(OnlyReinforcement, 144);
    TestTrue(TEXT("The next reinforcement still pursues the target actor after the three front positions are occupied"),
        Reinforcement->GetMoveStatus() == EPathFollowingStatus::Moving
        && Reinforcement->GetPathFollowingComponent()->GetMoveGoal() == Target);
    TestTrue(TEXT("Follower destination is beyond the front row"),
        FVector::Dist2D(WaitingGoal, Target->GetNavAgentLocation()) > FrontRadius + 60.);
    TestEqual(TEXT("The original target is still the Blackboard combat actor"),
        Waiting->GetBlackboardComponent()->GetValueAsObject(TEXT("Target")), static_cast<UObject*>(Target));

    Brain(*Front[0])->StopTree(EBTStopMode::Forced);
    Front[0]->GetPawn()->SetActorLocation(FVector(1700, 0, 100));
    Advance(OnlyWaiting);
    const FVector PromotedGoal = MoveGoal(*Waiting);
    TestTrue(TEXT("The aborted warrior releases its reservation so the follower can move into the front row"),
        Waiting->GetMoveStatus() == EPathFollowingStatus::Moving
        && FVector::Dist2D(PromotedGoal, Target->GetNavAgentLocation()) < FrontRadius + 55.);

    Sense(*Waiting, *Target, FAIStimulus::SensingFailed);
    Sense(*Waiting, *OtherTarget, FAIStimulus::SensingSucceeded);
    Advance(OnlyWaiting);
    TestEqual(TEXT("Perception switches to the new combat actor"),
        Waiting->GetCurTargetActor(), static_cast<AActor*>(OtherTarget));
    TestNotNull(TEXT("Slot movement stays active after retargeting"), Active(*Waiting));
    TestEqual(TEXT("The slot task focuses the replacement combat target"),
        Waiting->GetFocusActorForPriority(EAIFocusPriority::Gameplay), static_cast<AActor*>(OtherTarget));

    // At 210 cm the real Warrior can start a montage, while its front slot is still farther than the arrival tolerance.
    auto* AttackAI = MakeEnemy(AEnemy_Warrior::StaticClass(), FVector(210, -900, 100));
    if (!TestNotNull(TEXT("Local attacker"), AttackAI)) return false;
    auto* Attacker = CastChecked<AEnemy_Warrior>(AttackAI->GetPawn());
    Attacker->SetActorRotation(FRotator(0.f, 180.f, 0.f));
    const UClass* WarriorClass = LoadClass<AEnemy_Warrior>(nullptr,
        TEXT("/Game/Blueprints/Enemy/Units/Warrior_Base/BP_Warrior.BP_Warrior_C"));
    const auto* RealWarrior = WarriorClass ? WarriorClass->GetDefaultObject<AEnemy_Warrior>() : nullptr;
    USkeletalMesh* Mesh = RealWarrior ? RealWarrior->GetMesh()->GetSkeletalMeshAsset() : nullptr;
    const auto* AttackAsset = LoadObject<UUnitAttackDataAsset>(nullptr,
        TEXT("/Game/Blueprints/Enemy/Units/Warrior_Base/AttackData/DA_Warrior_Attack1.DA_Warrior_Attack1"));
    if (!TestNotNull(TEXT("Saved Warrior mesh"), Mesh) || !TestNotNull(TEXT("Saved attack data"), AttackAsset)) return false;

    UActorComponent* State = Attacker->GetStateComponent();
    State->RegisterAllComponentTickFunctions(true);
    State->BeginPlay();
    Attacker->GetMesh()->SetSkeletalMeshAsset(Mesh);
    Attacker->GetMesh()->SetAnimInstanceClass(UCharacterAnimInstance::StaticClass());
    const auto* AttackProperty = FindFProperty<FArrayProperty>(ACharacterBase::StaticClass(), TEXT("_meleeAttackDatas"));
    const auto* AttackElement = AttackProperty ? CastField<FObjectPropertyBase>(AttackProperty->Inner) : nullptr;
    if (!TestNotNull(TEXT("The attack array has object entries"), AttackElement)) return false;
    UUnitAttackDataAsset* AttackData = NewObject<UUnitAttackDataAsset>(Attacker);
    AttackData->Motion = AttackAsset->Motion;
    FScriptArrayHelper Attacks(AttackProperty, AttackProperty->ContainerPtrToValuePtr<void>(Attacker));
    Attacks.EmptyValues();
    AttackElement->SetObjectPropertyValue(Attacks.GetRawPtr(Attacks.AddValue()), AttackData);

    TArray<ACharacter*> OtherAttackers;
    for (int32 Index = 0; Index < 3; ++Index)
    {
        auto* Holder = World.SpawnActor<ACharacter>(FVector(2200, -1200 - Index * 120, 100), FRotator::ZeroRotator, Spawn);
        if (!TestNotNull(TEXT("Permit fixture character"), Holder)) return false;
        TestTrue(TEXT("The target grants each of three independent attack permits"),
            OtherTarget->GetApproachSlots()->TryAcquireMeleeAttack(*Holder));
        OtherAttackers.Add(Holder);
    }
    Sense(*AttackAI, *OtherTarget, FAIStimulus::SensingSucceeded);
    AEnemyController* OnlyAttacker[] = {AttackAI};
    Advance(OnlyAttacker, 144);
    TestEqual(TEXT("A fourth attacker cannot start a montage while the limit is reached"), Attacker->GetActiveMontageActionId(), 0u);
    OtherTarget->GetApproachSlots()->ReleaseMeleeAttack(*OtherAttackers[0]);
    Advance(OnlyAttacker);
    TestTrue(TEXT("Releasing one permit lets the Warrior attack without reaching its slot"), Attacker->GetActiveMontageActionId() != 0);
    TestTrue(TEXT("The attacker starts its real montage without walking to the reserved point"),
        Attacker->GetActorLocation().Equals(FVector(210, -900, 100), 1.f)
        && AttackAI->GetMoveStatus() == EPathFollowingStatus::Idle);
    Brain(*AttackAI)->StopTree(EBTStopMode::Forced);
    TestEqual(TEXT("Stopping the combat tree cancels its own attack"), Attacker->GetActiveMontageActionId(), 0u);
    TestTrue(TEXT("Stopping the combat tree returns its permit"), OtherTarget->GetApproachSlots()->TryAcquireMeleeAttack(*OtherAttackers[0]));

    auto* Hunter = MakeEnemy(AEnemy_Hunter::StaticClass(), FVector(850, -400, 100));
    if (!TestNotNull(TEXT("Hunter controller"), Hunter) || !TestNotNull(TEXT("Hunter uses the same Hammer tree"), Brain(*Hunter)))
        return false;
    const auto* WarriorCrowd = Cast<UCrowdFollowingComponent>(Front[1]->GetPathFollowingComponent());
    const auto* HunterCrowd = Cast<UCrowdFollowingComponent>(Hunter->GetPathFollowingComponent());
    if (!TestNotNull(TEXT("Warriors use engine crowd following"), WarriorCrowd)
        || !TestNotNull(TEXT("Other allied units are part of the same crowd"), HunterCrowd)) return false;
    const uint8 EnemyTeam = Hunter->GetGenericTeamId().GetId();
    const int32 EnemyMask = static_cast<int32>(1u << EnemyTeam);
    const int32 PlayerMask = 1 << static_cast<uint8>(ETeamID::HellDiver);
    TestEqual(TEXT("The live warrior publishes its enemy mask"), WarriorCrowd->GetCrowdAgentAvoidanceGroup(), EnemyMask);
    TestEqual(TEXT("The live warrior avoids only its own team"), WarriorCrowd->GetCrowdAgentGroupsToAvoid(), EnemyMask);
    TestEqual(TEXT("The hunter is visible to the warrior's avoidance"), HunterCrowd->GetCrowdAgentAvoidanceGroup(), EnemyMask);
    TestTrue(TEXT("Player team is filtered"), (WarriorCrowd->GetCrowdAgentGroupsToIgnore() & PlayerMask) != 0);
    TestTrue(TEXT("Separation is enabled"), WarriorCrowd->IsCrowdSeparationEnabled());
    UCrowdManager* CrowdManager = UCrowdManager::GetCurrent(&World);
    if (TestNotNull(TEXT("The fixture has a real Detour crowd manager"), CrowdManager))
    {
        TestTrue(TEXT("The warrior is registered with the Detour crowd"), CrowdManager->IsAgentValid(WarriorCrowd));
        TestTrue(TEXT("The allied hunter is registered with the Detour crowd"), CrowdManager->IsAgentValid(HunterCrowd));
    }
    TestFalse(TEXT("No second avoidance calculation in Character Movement"),
        CastChecked<ACharacter>(Hunter->GetPawn())->GetCharacterMovement()->bUseRVOAvoidance);

    Sense(*Hunter, *Target, FAIStimulus::SensingSucceeded);
    AEnemyController* OnlyHunter[] = {Hunter};
    Advance(OnlyHunter, 144);
    TestNotNull(TEXT("Hunter uses the common combat task"), Active(*Hunter));
    TestTrue(TEXT("Hunter makes a real Middle actor chase when no special action starts"),
        Hunter->GetMoveStatus() == EPathFollowingStatus::Moving
        && Hunter->GetPathFollowingComponent()->GetMoveGoal() == Target);
    TestEqual(TEXT("Hunter still runs with the existing combat actor"),
        Hunter->GetBlackboardComponent()->GetValueAsObject(TEXT("Target")), static_cast<UObject*>(Target));

    // Anvil shares the same approach semantics and dispatches class-specific actions.
    auto* AbilityTarget = MakeTarget(FVector(1500, 1700, 100));
    auto* PouncerAI = MakeEnemy(AEnemy_Pouncer::StaticClass(), FVector(700, 1500, 100), nullptr, Anvil);
    auto* SpitterAI = MakeEnemy(AEnemy_Spitter::StaticClass(), FVector(1050, 1700, 100), nullptr, Anvil);
    if (!TestNotNull(TEXT("Anvil target"), AbilityTarget) || !TestNotNull(TEXT("Anvil Pouncer"), PouncerAI)
        || !TestNotNull(TEXT("Anvil Spitter"), SpitterAI)) return false;

    const auto CopyAbility = [this, &UnitClasses](AEnemy& Pawn, FName SavedUnit, FName Property)
    {
        auto* Defaults = UnitClasses.FindChecked(SavedUnit)->GetDefaultObject<AEnemy>();
        const auto* Ability = FindFProperty<FObjectPropertyBase>(Pawn.GetClass(), Property);
        if (!TestNotNull(TEXT("The ability property is available"), Ability)) return false;
        UObject* Attack = Ability->GetObjectPropertyValue_InContainer(Defaults);
        USkeletalMesh* UnitMesh = Defaults->GetMesh()->GetSkeletalMeshAsset();
        if (!TestNotNull(TEXT("A saved ability is configured"), Attack)
            || !TestNotNull(TEXT("The ability has the saved character mesh"), UnitMesh)) return false;

        UActorComponent* State = Pawn.GetStateComponent();
        State->RegisterAllComponentTickFunctions(true);
        State->BeginPlay();
        Pawn.GetMesh()->SetSkeletalMeshAsset(UnitMesh);
        Pawn.GetMesh()->SetAnimInstanceClass(UCharacterAnimInstance::StaticClass());
        Ability->SetObjectPropertyValue_InContainer(&Pawn, Attack);
        return true;
    };

    auto* Pouncer = CastChecked<AEnemy_Pouncer>(PouncerAI->GetPawn());
    auto* Spitter = CastChecked<AEnemy_Spitter>(SpitterAI->GetPawn());
    if (!CopyAbility(*Pouncer, TEXT("BP_Pouncer"), TEXT("_jumpAttackData"))
        || !CopyAbility(*Spitter, TEXT("BP_BileSpitter"), TEXT("_spitAttack_Animation"))) return false;

    auto* Charger = UnitClasses.FindChecked(TEXT("BP_Charger"))->GetDefaultObject<AEnemy>();
    auto* Hulk = UnitClasses.FindChecked(TEXT("BP_Hulk_mk2"))->GetDefaultObject<AEnemy>();
    TestTrue(TEXT("Charger offers its configured regular melee actions"), Charger->CheckAbleTryNear(AbilityTarget));
    TestFalse(TEXT("Hulk without configured melee assets does not try to play a missing attack"), Hulk->CheckAbleTryNear(AbilityTarget));
    TestTrue(TEXT("Bile Spitter has a ranged Near attack"), Spitter->IsNearAttackRanged());
    TestFalse(TEXT("Spewer still has a melee Near attack"), UnitClasses.FindChecked(TEXT("BP_Spewer"))->GetDefaultObject<AEnemy>()->IsNearAttackRanged());

    Sense(*PouncerAI, *AbilityTarget, FAIStimulus::SensingSucceeded);
    Sense(*SpitterAI, *AbilityTarget, FAIStimulus::SensingSucceeded);
    AEnemyController* AnvilAttackers[] = {PouncerAI, SpitterAI};
    Advance(AnvilAttackers, 144);
    TestNotNull(TEXT("Pouncer uses the shared task on Anvil"), Active(*PouncerAI));
    TestNotNull(TEXT("Spitter uses the shared task on Anvil"), Active(*SpitterAI));
    TestTrue(TEXT("Pouncer still starts its own Middle jump montage"), Pouncer->GetActiveMontageActionId() != 0);
    TestTrue(TEXT("Spitter still starts its acidic Near attack outside melee distance"), Spitter->GetActiveMontageActionId() != 0
        && Spitter->GetDistanceTo(AbilityTarget) > Spitter->GetMeleeRange());
    TestEqual(TEXT("Spitter fires from its current position"), static_cast<uint8>(SpitterAI->GetMoveStatus()),
        static_cast<uint8>(EPathFollowingStatus::Idle));

    ACharacterBase* BeyondTiles = MakeTarget(FVector(0, 4500, 100));
    auto* EdgeAI = MakeEnemy(AEnemy_Warrior::StaticClass(), FVector(0, 1900, 100));
    if (!TestNotNull(TEXT("Target beyond the available tiles"), BeyondTiles)
        || !TestNotNull(TEXT("The approaching warrior with a partial path"), EdgeAI)) return false;
    Sense(*EdgeAI, *BeyondTiles, FAIStimulus::SensingSucceeded);
    AEnemyController* OnlyAtEdge[] = {EdgeAI};
    Advance(OnlyAtEdge, 144);
    const auto PartialPath = EdgeAI->GetPathFollowingComponent()->GetPath();
    TestTrue(TEXT("The Warrior keeps the reachable portion of an actor chase when the target tile is missing"),
        EdgeAI->GetMoveStatus() == EPathFollowingStatus::Moving && PartialPath.IsValid() && PartialPath->IsPartial());

    auto* Route = World.SpawnActor<ACPatrolPath>(FVector::ZeroVector, FRotator::ZeroRotator, Spawn);
    if (!TestNotNull(TEXT("Patrol route"), Route)) return false;
    Route->GetSpline()->SetSplinePoints({FVector(-1450, 1400, 0), FVector(-800, 1400, 0)}, ESplineCoordinateSpace::World);
    Route->GetSpline()->SetClosedLoop(false);
    auto* Patroller = MakeEnemy(AEnemy_Warrior::StaticClass(), FVector(-2100, 1400, 100), Route);
    if (!TestNotNull(TEXT("Patrol controller"), Patroller) || !Brain(*Patroller)) return false;
    AEnemyController* OnlyPatroller[] = {Patroller};
    Advance(OnlyPatroller);
    auto* PatrolCrowd = CastChecked<UCrowdFollowingComponent>(Patroller->GetPathFollowingComponent());
    TestEqual(TEXT("The real tree keeps the unit in Patrol"),
        static_cast<uint8>(CastChecked<AEnemy>(Patroller->GetPawn())->GetUnitState()), static_cast<uint8>(EUnitState::Patrol));
    TestTrue(TEXT("The real Patrol branch moves with same-team crowd separation"),
        Patroller->GetMoveStatus() == EPathFollowingStatus::Moving && PatrolCrowd->IsCrowdSeparationActive()
        && CrowdManager && CrowdManager->IsAgentValid(PatrolCrowd));

    if (CrowdManager)
    {
        auto* PatrolPawn = CastChecked<AEnemy>(Patroller->GetPawn());
        UCharacterMovementComponent* PatrolMovement = PatrolPawn->GetCharacterMovement();
        PatrolMovement->SetMovementMode(MOVE_Walking);
        const FVector StartLocation = PatrolPawn->GetActorLocation();
        // Use Detour's real steering and UE movement for a short run on the fixture Recast tiles.
        for (int32 Step = 0; Step < 20; ++Step)
        {
            World.Tick(LEVELTICK_TimeOnly, .05f);
            CrowdManager->Tick(.05f);
            PatrolMovement->TickComponent(.05f, LEVELTICK_All, nullptr);
        }
        TestTrue(TEXT("The patrol pawn physically progresses under crowd steering"),
            (PatrolPawn->GetActorLocation() - StartLocation).X > 30.f);

        Brain(*Patroller)->StopTree(EBTStopMode::Forced);
        Patroller->StopMovement();
        CrowdManager->UnregisterAgent(PatrolCrowd);
        const FAIMoveRequest PatrolProbe(FVector(-1500, 1450, 10));
        TestEqual(TEXT("A missing Detour entry falls back to a real standard path request"),
            static_cast<uint8>(Patroller->MoveTo(PatrolProbe).Code), static_cast<uint8>(EPathFollowingRequestResult::RequestSuccessful));
        TestFalse(TEXT("The unregistered agent uses standard path following"), PatrolCrowd->IsCrowdSimulationEnabled());
        Patroller->StopMovement();
        Patroller->MoveTo(PatrolProbe);
        TestTrue(TEXT("The next move re-enrolls the agent when a crowd place is available"),
            PatrolCrowd->IsCrowdSeparationActive() && CrowdManager->IsAgentValid(PatrolCrowd));
    }
    return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFactoryEmergenceNavigationTest, "SGA.AI.Factory.WaitsForUsableExit",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFactoryEmergenceNavigationTest::RunTest(const FString& Parameters)
{
    PatrolRecastTests::FScopedWorld Fixture;
    if (!TestNotNull(TEXT("The preview world exists"), Fixture.World)) return false;
    UWorld& World = *Fixture.World;
    auto* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(&World);
    if (!TestNotNull(TEXT("The preview world has navigation"), Nav)) return false;

    auto* Factory = World.SpawnActor<AFactorySquadSpawner>();
    auto* Squad = World.SpawnActor<AEnemySquad>();
    auto* Pawn = World.SpawnActor<AEnemy>();
    auto* Controller = World.SpawnActor<AEnemyController>();
    if (!Factory || !Squad || !Pawn || !Controller) return false;

    const FVector Start(0., 0., 110.);
    for (USceneComponent* Component : TInlineComponentArray<USceneComponent*>(Factory))
    {
        if (Component->GetFName() == TEXT("SpawnPoint"))
            Component->SetWorldLocation(Start);
    }
    UBoxComponent* Plane = NewObject<UBoxComponent>(Factory, TEXT("Plane"));
    Factory->AddInstanceComponent(Plane);
    Plane->SetupAttachment(Factory->GetRootComponent());
    Plane->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Plane->SetRelativeRotation(FRotator(-60., 0., 0.));
    Plane->RegisterComponent();
    Factory->DispatchBeginPlay();

    const auto* Array = FindFProperty<FArrayProperty>(Squad->GetClass(), TEXT("_unitPool"));
    const auto* Element = Array ? CastField<FObjectPropertyBase>(Array->Inner) : nullptr;
    if (!TestNotNull(TEXT("The native pool exists"), Element)) return false;
    FScriptArrayHelper Entries(Array, Array->ContainerPtrToValuePtr<void>(Squad));
    Element->SetObjectPropertyValue(Entries.GetRawPtr(Entries.AddValue()), Pawn);
    Pawn->SetOwnController(Controller);
    Pawn->AddToSquad(Squad);
    Squad->ReturnUnitToPool(Pawn);

    TestTrue(TEXT("A closed or not yet generated exit keeps the slot waiting"),
        Squad->TrySpawnFactoryUnit(*Factory) == EPatrolSpawnResult::WaitingForNavigation);
    TestTrue(TEXT("The blocked deployment leaves the actor pooled"), Pawn->CanSpawnFromPool());

    if (!PatrolRecastTests::BuildNavigation(World, *Nav, *this)) return false;
    FVector Exit;
    if (!TestTrue(TEXT("The factory finds a walkable capsule position"), Factory->FindEmergenceExit(*Pawn, Exit))) return false;
    TestTrue(TEXT("The candidate is outside the mouth and in the near range"),
        FVector::DotProduct(Exit - Start, Factory->GetEmergenceDirection()) > 0.
        && FVector::Dist2D(Exit, Start) < 180.);
    TestTrue(TEXT("The candidate puts the capsule above its real floor"),
        FMath::IsNearlyEqual(Exit.Z, static_cast<double>(Pawn->GetCapsuleComponent()->GetScaledCapsuleHalfHeight()) + 2., 5.));
    TestTrue(TEXT("The same slot deploys once navigation is ready"),
        Squad->TrySpawnFactoryUnit(*Factory) == EPatrolSpawnResult::Spawned);
    TestTrue(TEXT("The no-montage fallback safely places the pawn at the exit"),
        Pawn->GetActorLocation().Equals(Exit, .1));
    TestFalse(TEXT("The deployed pawn is visible and active"), Pawn->IsInEnemyPool());
    return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFactoryEmergenceTest, "SGA.AI.Factory.MontageEmergence",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFactoryEmergenceTest::RunTest(const FString& Parameters)
{
    UWorld::InitializationValues Init;
    Init.CreatePhysicsScene(true).CreateNavigation(false).CreateAISystem(false).SetTransactional(false);
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false,
        MakeUniqueObjectName(GetTransientPackage(), UWorld::StaticClass(), TEXT("FactoryEmergence")),
        nullptr, true, ERHIFeatureLevel::Num, &Init);
    if (!TestNotNull(TEXT("Factory test world"), World))
    {
        return false;
    }
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
    ON_SCOPE_EXIT { GEngine->DestroyWorldContext(World); World->DestroyWorld(false); };

    UClass* WarriorClass = LoadClass<AEnemy>(nullptr,
        TEXT("/Game/Blueprints/Enemy/Units/Warrior_Base/BP_Warrior.BP_Warrior_C"));
    if (!TestNotNull(TEXT("Authored Warrior"), WarriorClass))
    {
        return false;
    }
    AFactorySquadSpawner* Factory = World->SpawnActor<AFactorySquadSpawner>();
    USphereComponent* Outer = NewObject<USphereComponent>(Factory, TEXT("Outer"));
    Factory->AddInstanceComponent(Outer);
    Outer->SetupAttachment(Factory->GetRootComponent());
    Outer->SetCollisionProfileName(TEXT("HitBox"));
    Outer->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
    Outer->RegisterComponent();
    const ECollisionResponse OriginalDamage = Outer->GetCollisionResponseToChannel(ECC_GameDamage);
    Factory->DispatchBeginPlay();
    TestEqual(TEXT("Factory does not block visibility with Outer"), Outer->GetCollisionResponseToChannel(ECC_Visibility), ECR_Ignore);
    TestEqual(TEXT("Outer keeps its damage response"), Outer->GetCollisionResponseToChannel(ECC_GameDamage), OriginalDamage);

    FActorSpawnParameters Spawn;
    Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    const FVector Start(100., 0., 110.);
    const FVector Exit(410., 50., 105.);
    AEnemy* Warrior = World->SpawnActor<AEnemy>(WarriorClass, Start, FRotator::ZeroRotator, Spawn);
    if (!TestNotNull(TEXT("Warrior spawns"), Warrior))
    {
        return false;
    }
    Warrior->DispatchBeginPlay();
    UAnimInstance* Anim = Warrior->GetMesh()->GetAnimInstance();
    if (!TestNotNull(TEXT("Warrior animation instance"), Anim))
    {
        return false;
    }
    const ERootMotionMode::Type AuthoredRootMode = Anim->RootMotionMode.GetValue();
    const ECollisionEnabled::Type AuthoredCollision = Warrior->GetCapsuleComponent()->GetCollisionEnabled();
    Warrior->SpawnFromFactory(*Factory, Exit);
    UAnimMontage* Montage = Anim->GetCurrentActiveMontage();
    if (!TestNotNull(TEXT("Factory plays the original spawn montage"), Montage))
    {
        return false;
    }

    TestTrue(TEXT("Emergence starts at the authored point"), Warrior->GetActorLocation().Equals(Start, .1));
    TestEqual(TEXT("Only movement capsule is disabled through the rock"), Warrior->GetCapsuleComponent()->GetCollisionEnabled(),
        ECollisionEnabled::NoCollision);
    TestTrue(TEXT("Actor collision remains on for part hit boxes"), Warrior->GetActorEnableCollision());

    Anim->Montage_SetPosition(Montage, Montage->GetPlayLength() * .55f);
    Warrior->Tick(0.f);
    const double MidOffset = FVector::DotProduct(Warrior->GetActorLocation() - Start, (Exit - Start).GetSafeNormal());
    TestTrue(TEXT("The actor moves before the montage ends"), MidOffset > 1. && MidOffset < FVector::Dist(Start, Exit));

    Warrior->EndActionFromNotify();
    TestTrue(TEXT("Completion reaches the verified exit"), Warrior->GetActorLocation().Equals(Exit, .1));
    TestEqual(TEXT("Movement collision is restored"), Warrior->GetCapsuleComponent()->GetCollisionEnabled(), AuthoredCollision);
    TestEqual(TEXT("Root motion handling is restored"), Anim->RootMotionMode.GetValue(), AuthoredRootMode);
    TestTrue(TEXT("The movement component resumes"), Warrior->GetCharacterMovement()->MovementMode != MOVE_None);

    Warrior->SetActorLocation(Start, false, nullptr, ETeleportType::TeleportPhysics);
    Warrior->SpawnFromFactory(*Factory, Exit);
    AActor* Blocker = World->SpawnActor<AActor>();
    UBoxComponent* Shape = NewObject<UBoxComponent>(Blocker);
    Blocker->SetRootComponent(Shape);
    Blocker->AddInstanceComponent(Shape);
    Shape->SetCollisionProfileName(TEXT("BlockAll"));
    Shape->SetBoxExtent(FVector(95.));
    Shape->RegisterComponent();
    Shape->SetWorldLocation(Exit);
    TestFalse(TEXT("Exit occupancy is detected while emergence collision is off"), Warrior->IsFactoryExitClear(Exit));
    Warrior->CancelMontageAction(Warrior->GetActiveMontageActionId());
    TestTrue(TEXT("A blocked exit without nearby nav returns the unit to pool"), Warrior->IsInEnemyPool());
    TestFalse(TEXT("A pooled pawn has no active collision"), Warrior->GetActorEnableCollision());
    Warrior->UnitActivate();
    TestEqual(TEXT("Cancellation restores the capsule for reuse"), Warrior->GetCapsuleComponent()->GetCollisionEnabled(), AuthoredCollision);
    TestEqual(TEXT("Cancellation restores animation root motion settings"), Anim->RootMotionMode.GetValue(), AuthoredRootMode);
    return true;
}

#endif
