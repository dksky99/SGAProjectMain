#include "CoreMinimal.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "BehaviorTree/BehaviorTreeComponent.h"
#include "BehaviorTree/BlackboardComponent.h"
#include "BehaviorTree/BlackboardData.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_Vector.h"
#include "../../../SGAProjectMain/Character/Enemy/AI/Patrol/BT_Task_Patrol.h"
#include "../../../SGAProjectMain/Character/Enemy/AI/Patrol/CPatrolPath.h"
#include "../../../SGAProjectMain/Character/Enemy/BehaviorControlComponent.h"
#include "../../../SGAProjectMain/Character/Enemy/Enemy.h"
#include "../../../SGAProjectMain/Character/Enemy/PatrolComponent.h"
#include "Components/SplineComponent.h"
#include "../../../SGAProjectMain/Controller/EnemyController.h"
#include "Engine/World.h"
#include "NavigationSystem.h"
#include "UObject/Package.h"

namespace PatrolNavigationTests
{
    // An isolated world deliberately has no NavSystem, gameplay, or map assets.
    // This fixture exercises the actual task's readiness/retry policy; it does
    // not claim to test Recast tile generation or a live streamed landscape.
    struct FScopedPreviewWorld
    {
        UWorld* World = nullptr;
        FScopedPreviewWorld()
        {
            UWorld::InitializationValues Values;
            Values.AllowAudioPlayback(false).RequiresHitProxies(false)
                .CreatePhysicsScene(true).CreateNavigation(false).CreateAISystem(true)
                .ShouldSimulatePhysics(false).SetTransactional(false).CreateFXSystem(false);
            World = UWorld::CreateWorld(EWorldType::EditorPreview, false,
                MakeUniqueObjectName(GetTransientPackage(), UWorld::StaticClass(), TEXT("PatrolRetryTest")),
                nullptr, true, ERHIFeatureLevel::Num, &Values);
        }
        ~FScopedPreviewWorld() { if (World) World->DestroyWorld(false); }
    };
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPatrolNavigationRetryTest, "SGA.AI.Patrol.NavigationReadinessRetry",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// 로컬 내비가 없는 시점에 원본 좌표를 게시하지 않고 기존 순찰 지점을 유지하는지 확인한다.
bool FPatrolNavigationRetryTest::RunTest(const FString& Parameters)
{
    PatrolNavigationTests::FScopedPreviewWorld Fixture;
    if (!TestNotNull(TEXT("An isolated preview world exists"), Fixture.World)) return false;
    TestFalse(TEXT("The fixture never runs gameplay BeginPlay"), Fixture.World->HasBegunPlay());
    TestNull(TEXT("Navigation is deliberately unavailable"),
        FNavigationSystem::GetCurrent<UNavigationSystemV1>(Fixture.World));

    FActorSpawnParameters Spawn;
    Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    AEnemy* Enemy = Fixture.World->SpawnActor<AEnemy>(FVector(0, 0, 100), FRotator::ZeroRotator, Spawn);
    AEnemyController* Controller = Fixture.World->SpawnActor<AEnemyController>(FVector::ZeroVector, FRotator::ZeroRotator, Spawn);
    ACPatrolPath* Route = Fixture.World->SpawnActor<ACPatrolPath>(FVector::ZeroVector, FRotator::ZeroRotator, Spawn);
    if (!TestNotNull(TEXT("A native enemy exists without BeginPlay"), Enemy)
        || !TestNotNull(TEXT("An AI controller exists"), Controller)
        || !TestNotNull(TEXT("A patrol route exists"), Route)) return false;

    UPatrolComponent* Patrol = Enemy->GetPatrol();
    UBehaviorControlComponent* Behavior = Enemy->GetBehaviorControl();
    if (!TestNotNull(TEXT("The actual patrol component exists"), Patrol)
        || !TestNotNull(TEXT("The actual behavior component exists"), Behavior)) return false;
    Behavior->targetLocKey = TEXT("TargetLoc");
    if (!TestNotNull(TEXT("Blackboard initialization has its required AI system"), Fixture.World->GetAISystem())) return false;

    // Avoid AEnemyController::OnPossess, which starts the project's configured
    // behavior tree. Connect only the public pawn/brain/blackboard contracts.
    Controller->SetPawn(Enemy);
    Controller->_behaviorControlComponent = Behavior;
    UBlackboardData* BlackboardAsset = NewObject<UBlackboardData>(Controller);
    FBlackboardEntry TargetEntry;
    TargetEntry.EntryName = Behavior->targetLocKey;
    TargetEntry.KeyType = NewObject<UBlackboardKeyType_Vector>(BlackboardAsset);
    BlackboardAsset->Keys.Add(TargetEntry);
    UBlackboardComponent* Blackboard = NewObject<UBlackboardComponent>(Controller);
    Blackboard->RegisterComponent();
    if (!TestTrue(TEXT("The fixture's target vector key initializes"), Blackboard->InitializeBlackboard(*BlackboardAsset))) return false;
    Behavior->SetBlackBoard(Blackboard);
    UBehaviorTreeComponent* Brain = NewObject<UBehaviorTreeComponent>(Controller);
    Brain->RegisterComponent();
    Brain->CacheBlackboardComponent(Blackboard);
    TestEqual(TEXT("Brain registration resolves the intended AI owner"), Brain->GetAIOwner(), static_cast<AAIController*>(Controller));

    UBT_Task_Patrol* Task = NewObject<UBT_Task_Patrol>(Brain);
    UBT_Task_Patrol* OtherAITask = NewObject<UBT_Task_Patrol>(Brain);
    TestTrue(TEXT("The task requests per-AI node instances for mutable retry state"), Task->HasInstance());

    const FVector OldGoal(123, 456, 789);
    Blackboard->SetValueAsVector(Behavior->targetLocKey, OldGoal);
    Patrol->SetPatrolPath(nullptr);
    TestEqual(TEXT("A missing route fails immediately instead of waiting for navigation"),
        Task->ExecuteTask(*Brain, nullptr), EBTNodeResult::Failed);
    TestFalse(TEXT("A missing route clears the previous movement target"), Blackboard->IsVectorValueSet(Behavior->targetLocKey));

    USplineComponent* Spline = Route->GetSpline();
    if (!TestNotNull(TEXT("The route has its actual spline"), Spline)) return false;
    Spline->ClearSplinePoints(false);
    Spline->AddSplinePoint(FVector(10000, 0, 0), ESplineCoordinateSpace::World, false);
    Spline->AddSplinePoint(FVector(20000, 0, 0), ESplineCoordinateSpace::World, true);
    Spline->SetClosedLoop(false);
    Patrol->SetPatrolPath(Route);
    Task->LocalGoalDistance = 2000.f;
    Task->RetryInterval = .5f;

    Blackboard->SetValueAsVector(Behavior->targetLocKey, OldGoal);
    TestEqual(TEXT("A valid distant route waits while navigation is absent"),
        Task->ExecuteTask(*Brain, nullptr), EBTNodeResult::InProgress);
    TestEqual(TEXT("The readiness reason identifies the missing navigation system"),
        Task->WaitReason, FString(TEXT("NavigationSystemUnavailable")));
    TestFalse(TEXT("An unavailable tile/system never publishes the raw spline location"),
        Blackboard->IsVectorValueSet(Behavior->targetLocKey));
    const FVector FirstCandidate = Task->LastCandidate;
    TestTrue(TEXT("The actual component limits a distant waypoint to a local candidate"),
        FVector::Dist(Enemy->GetNavAgentLocation(), FirstCandidate) <= 2000.1f);
    FVector WaypointBefore; float Acceptance = 0;
    TestTrue(TEXT("The pending first waypoint remains readable"), Patrol->GetMoveTo(WaypointBefore, Acceptance));
    TestTrue(TEXT("The route still targets its first distant waypoint"), WaypointBefore.Equals(FVector(10000, 0, 0), .1f));

    Task->TickTask(*Brain, nullptr, .25f);
    TestEqual(TEXT("The task accumulates time before the next retry"), Task->RetryElapsed, .25f);
    TestEqual(TEXT("Another AI's task does not inherit elapsed retry time"), OtherAITask->WaitElapsed, 0.f);
    Task->TickTask(*Brain, nullptr, .25f);
    TestEqual(TEXT("The interval triggers a retry and resets its elapsed timer"), Task->RetryElapsed, 0.f);
    TestTrue(TEXT("A readiness retry retains the same local route candidate"), Task->LastCandidate.Equals(FirstCandidate));
    TestFalse(TEXT("A retry still publishes no raw target"), Blackboard->IsVectorValueSet(Behavior->targetLocKey));
    FVector WaypointAfter;
    Patrol->GetMoveTo(WaypointAfter, Acceptance);
    TestTrue(TEXT("Readiness retries do not skip the pending waypoint"), WaypointAfter.Equals(WaypointBefore));

    UNavigationSystemV1* EmptyNav = NewObject<UNavigationSystemV1>(Fixture.World);
    Fixture.World->SetNavigationSystem(EmptyNav);
    TestEqual(TEXT("A navigation system without matching agent data still waits"),
        Task->TryResolveGoal(*Brain), EBTNodeResult::InProgress);
    TestEqual(TEXT("The reason distinguishes missing agent NavData"),
        Task->WaitReason, FString(TEXT("AgentNavDataUnavailable")));
    TestFalse(TEXT("Missing agent NavData also publishes no target"), Blackboard->IsVectorValueSet(Behavior->targetLocKey));

    Blackboard->SetValueAsVector(Behavior->targetLocKey, OldGoal);
    TestEqual(TEXT("Aborting an unresolved patrol returns Aborted"), Task->AbortTask(*Brain, nullptr), EBTNodeResult::Aborted);
    TestFalse(TEXT("Abort clears any previous target"), Blackboard->IsVectorValueSet(Behavior->targetLocKey));
    TestEqual(TEXT("Abort resets accumulated wait time"), Task->WaitElapsed, 0.f);
    TestEqual(TEXT("Abort resets the retry clock"), Task->RetryElapsed, 0.f);
    TestEqual(TEXT("The other AI's task remains independent"), OtherAITask->RetryElapsed, 0.f);
    Controller->SetPawn(nullptr);
    return true;
}
#endif
