#include "CoreMinimal.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Engine/WorldInitializationValues.h"
#include "Components/SplineComponent.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/Character.h"
#include "UObject/UObjectGlobals.h"
#include "../Character/Enemy/PatrolComponent.h"
#include "../Character/Enemy/PatrolRouteMath.h"
#include "../Character/Enemy/AI/Patrol/CPatrolPath.h"

namespace
{
    struct FPatrolRouteFixture
    {
        UWorld* World = nullptr;
        ACPatrolPath* Path = nullptr;
        UPatrolComponent* Patrol = nullptr;
        ACharacter* CharacterOwner = nullptr;

        explicit FPatrolRouteFixture(bool bUseCharacterOwner = false)
        {
            const UWorld::InitializationValues IVS = UWorld::InitializationValues()
                .AllowAudioPlayback(false).RequiresHitProxies(false).CreatePhysicsScene(false)
                .CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false)
                .EnableTraceCollision(false).SetTransactional(false).CreateFXSystem(false);
            World = UWorld::CreateWorld(EWorldType::EditorPreview, false,
                MakeUniqueObjectName(GetTransientPackage(), UWorld::StaticClass(), TEXT("PatrolRouteTest")),
                nullptr, true, ERHIFeatureLevel::Num, &IVS);
            if (!World || !GEngine)
            {
                return;
            }
            GEngine->CreateNewWorldContext(EWorldType::EditorPreview).SetCurrentWorld(World);
            FActorSpawnParameters Spawn;
            Spawn.ObjectFlags = RF_Transient;
            Spawn.bTemporaryEditorActor = true;
            Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
            Path = World->SpawnActor<ACPatrolPath>(ACPatrolPath::StaticClass(), FVector::ZeroVector,
                FRotator::ZeroRotator, Spawn);
            AActor* Owner = nullptr;
            if (bUseCharacterOwner)
            {
                CharacterOwner = World->SpawnActor<ACharacter>(ACharacter::StaticClass(), FVector::ZeroVector,
                    FRotator::ZeroRotator, Spawn);
                Owner = CharacterOwner;
            }
            else
            {
                Owner = World->SpawnActor<AActor>(AActor::StaticClass(), FVector::ZeroVector,
                    FRotator::ZeroRotator, Spawn);
            }
            Patrol = Owner ? NewObject<UPatrolComponent>(Owner) : nullptr;
        }

        ~FPatrolRouteFixture()
        {
            if (World)
            {
                World->DestroyWorld(false);
                if (GEngine)
                {
                    GEngine->DestroyWorldContext(World);
                }
            }
        }

        bool IsValid() const { return World && Path && Patrol && Path->GetSpline(); }

        void SetPoints(const TArray<FVector>& Points, bool bClosed = false, bool bCurved = false)
        {
            USplineComponent* Spline = Path->GetSpline();
            Spline->ClearSplinePoints(false);
            for (const FVector& Point : Points)
            {
                Spline->AddSplinePoint(Point, ESplineCoordinateSpace::Local, false);
            }
            for (int32 Index = 0; Index < Points.Num(); ++Index)
            {
                Spline->SetSplinePointType(Index, bCurved ? ESplinePointType::Curve : ESplinePointType::Linear, false);
            }
            Spline->SetClosedLoop(bClosed, false);
            Spline->UpdateSpline();
            Patrol->SetPatrolPath(Path);
        }
    };
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPatrolWaypointProgressionTest,
    "SGA.AI.Patrol.WaypointProgression",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// 열린 경로의 왕복과 도착 전 인덱스 유지 등 순찰 진행 조건을 검사한다.
bool FPatrolWaypointProgressionTest::RunTest(const FString& Parameters)
{
    int32 Index = 99;
    bool bReverse = true;
    PatrolRouteMath::AdvanceWaypoint(0, false, Index, bReverse);
    TestEqual(TEXT("An empty route keeps a safe zero index"), Index, 0);
    TestFalse(TEXT("An empty route resets direction"), bReverse);
    PatrolRouteMath::AdvanceWaypoint(1, false, Index, bReverse);
    TestEqual(TEXT("A one-point route stays at its only point"), Index, 0);

    const int32 OpenExpected[] = {1, 2, 1, 0, 1};
    for (int32 Expected : OpenExpected)
    {
        PatrolRouteMath::AdvanceWaypoint(3, false, Index, bReverse);
        TestEqual(TEXT("An open route turns around at each end"), Index, Expected);
    }
    Index = 0;
    bReverse = false;
    const int32 ClosedExpected[] = {1, 2, 0, 1};
    for (int32 Expected : ClosedExpected)
    {
        PatrolRouteMath::AdvanceWaypoint(3, true, Index, bReverse);
        TestEqual(TEXT("A closed route wraps through point zero"), Index, Expected);
    }
    Index = 0;
    bReverse = true;
    PatrolRouteMath::AdvanceWaypoint(3, true, Index, bReverse);
    TestEqual(TEXT("A reverse closed route wraps to the last point"), Index, 2);
    TestEqual(TEXT("The closing forward segment includes the loop seam"),
        PatrolRouteMath::SegmentLength(8000.f, 0.f, 10000.f, true, false), 2000.f);
    TestEqual(TEXT("The closing reverse segment includes the loop seam"),
        PatrolRouteMath::SegmentLength(0.f, 8000.f, 10000.f, true, true), 2000.f);
    TestEqual(TEXT("Forward sampling wraps across the seam"),
        PatrolRouteMath::SplineDistance(9000.f, 2000.f, 10000.f, false), 1000.f);
    TestEqual(TEXT("Reverse sampling wraps across the seam"),
        PatrolRouteMath::SplineDistance(1000.f, 2000.f, 10000.f, true), 9000.f);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPatrolInvalidRouteTest,
    "SGA.AI.Patrol.EmptySingleAndUnloadedRoute",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPatrolInvalidRouteTest::RunTest(const FString& Parameters)
{
    FPatrolRouteFixture Fixture;
    if (!TestTrue(TEXT("An isolated route fixture exists"), Fixture.IsValid())) return false;
    FVector Goal;
    float Radius = 0.f;
    bool bFinal = false;
    TestFalse(TEXT("A missing route has no goal"), Fixture.Patrol->GetMoveTo(Goal, Radius));
    Fixture.SetPoints({});
    TestFalse(TEXT("An empty spline is not an available route"), Fixture.Patrol->HasPath());
    TestFalse(TEXT("An empty spline cannot publish a navigation goal"),
        Fixture.Patrol->GetNavigationGoal(FVector::ZeroVector, 2000.f, Goal, bFinal));
    const FVector OnlyPoint(100.f, 200.f, 30.f);
    Fixture.SetPoints({OnlyPoint});
    Fixture.Patrol->UpdateReachedNavigationGoal(OnlyPoint + FVector(0.f, 0.f, 88.f));
    TestTrue(TEXT("A one-point route remains usable"), Fixture.Patrol->GetMoveTo(Goal, Radius));
    TestTrue(TEXT("A one-point route retains its only point"), Goal.Equals(OnlyPoint, 0.01f));
    TestEqual(TEXT("Existing patrol arrival radius remains 500 cm"), Radius, 500.f);
    Fixture.Path->Destroy();
    TestFalse(TEXT("A destroyed streamed route is no longer available"), Fixture.Patrol->HasPath());
    TestFalse(TEXT("A destroyed route cannot be dereferenced for movement"), Fixture.Patrol->GetMoveTo(Goal, Radius));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPatrolGoalLifecycleTest,
    "SGA.AI.Patrol.NavigationGoalLifecycle",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPatrolGoalLifecycleTest::RunTest(const FString& Parameters)
{
    FPatrolRouteFixture Fixture;
    if (!TestTrue(TEXT("An isolated route fixture exists"), Fixture.IsValid())) return false;
    Fixture.SetPoints({FVector::ZeroVector, FVector(10000.f, 0.f, 0.f)});
    FVector Agent(0.f, 0.f, 88.f);
    Fixture.Patrol->UpdateReachedNavigationGoal(Agent);
    FVector Waypoint;
    float Radius;
    TestTrue(TEXT("The spawned first point advances to the next waypoint"), Fixture.Patrol->GetMoveTo(Waypoint, Radius));
    TestTrue(TEXT("The active final waypoint is 100 meters away"), Waypoint.Equals(FVector(10000.f, 0.f, 0.f)));

    FVector Goal;
    bool bFinal;
    TestTrue(TEXT("A long segment provides a local navigation goal"),
        Fixture.Patrol->GetNavigationGoal(Agent, 2000.f, Goal, bFinal));
    TestFalse(TEXT("The first local goal is intermediate"), bFinal);
    TestTrue(TEXT("The local goal is within the 20 meter look-ahead"), FVector::Dist2D(Agent, Goal) <= 2000.1f);
    const FVector FailedGoal = Goal;
    // A failed projection/path does not call RememberNavigationGoal.
    Fixture.Patrol->UpdateReachedNavigationGoal(Goal + FVector(0.f, 0.f, 88.f));
    Fixture.Patrol->GetMoveTo(Waypoint, Radius);
    TestTrue(TEXT("A failed navigation query does not advance the waypoint"), Waypoint.Equals(FVector(10000.f, 0.f, 0.f)));
    Fixture.Patrol->GetNavigationGoal(Agent, 2000.f, Goal, bFinal);
    TestTrue(TEXT("Retrying without a successful query retains the local goal"), Goal.Equals(FailedGoal, 0.1f));

    bool bReachedFinal = false;
    for (int32 Step = 0; Step < 10 && !bReachedFinal; ++Step)
    {
        Fixture.Patrol->GetNavigationGoal(Agent, 2000.f, Goal, bFinal);
        Fixture.Patrol->RememberNavigationGoal(Goal, bFinal);
        Fixture.Patrol->RememberNavigationGoal(Goal, bFinal);
        Fixture.Patrol->GetMoveTo(Waypoint, Radius);
        TestTrue(TEXT("Remembering a goal repeatedly never advances the waypoint"),
            Waypoint.Equals(FVector(10000.f, 0.f, 0.f)));
        Fixture.Patrol->UpdateReachedNavigationGoal(Goal + FVector(0.f, 0.f, 1000.f));
        Fixture.Patrol->GetMoveTo(Waypoint, Radius);
        TestTrue(TEXT("Another elevation does not count as arrival"), Waypoint.Equals(FVector(10000.f, 0.f, 0.f)));
        Agent = Goal + FVector(0.f, 0.f, 88.f);
        Fixture.Patrol->UpdateReachedNavigationGoal(Agent);
        Fixture.Patrol->GetMoveTo(Waypoint, Radius);
        if (bFinal)
        {
            bReachedFinal = true;
            TestTrue(TEXT("Only final physical arrival turns the open route back toward point zero"),
                Waypoint.Equals(FVector::ZeroVector, 0.1f));
        }
        else
        {
            TestTrue(TEXT("Intermediate arrival keeps the same final waypoint"),
                Waypoint.Equals(FVector(10000.f, 0.f, 0.f)));
        }
    }
    TestTrue(TEXT("Local goals eventually reach the final waypoint"), bReachedFinal);
    Fixture.Patrol->SetPatrolPath(Fixture.Path);
    Fixture.Patrol->GetMoveTo(Waypoint, Radius);
    TestTrue(TEXT("Assigning a reused path resets its index and direction"), Waypoint.Equals(FVector::ZeroVector));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPatrolSplineWorldSpaceTest,
    "SGA.AI.Patrol.CurvedSplineWorldSpaceLookAhead",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPatrolSplineWorldSpaceTest::RunTest(const FString& Parameters)
{
    FPatrolRouteFixture Fixture;
    if (!TestTrue(TEXT("An isolated route fixture exists"), Fixture.IsValid())) return false;
    Fixture.SetPoints({FVector::ZeroVector, FVector(6000.f, 6000.f, 0.f), FVector(12000.f, 0.f, 0.f)}, false, true);
    Fixture.Path->SetActorTransform(FTransform(FRotator(0.f, 90.f, 0.f), FVector(50000.f, -27000.f, 300.f)));
    USplineComponent* Spline = Fixture.Path->GetSpline();
    const FVector Start = Spline->GetLocationAtSplinePoint(0, ESplineCoordinateSpace::World);
    const FVector Agent = Start + FVector(0.f, 0.f, 88.f);
    Fixture.Patrol->UpdateReachedNavigationGoal(Agent);
    FVector Goal;
    bool bFinal;
    TestTrue(TEXT("A transformed curved route supplies a goal"),
        Fixture.Patrol->GetNavigationGoal(Agent, 2000.f, Goal, bFinal));
    const FVector Expected = Spline->GetLocationAtDistanceAlongSpline(2000.f, ESplineCoordinateSpace::World);
    TestTrue(TEXT("Look-ahead follows spline arc distance in world coordinates"), Goal.Equals(Expected, 1.f));
    TestFalse(TEXT("A partial curved segment is not its final waypoint"), bFinal);

    Fixture.Patrol->SetPatrolPath(Fixture.Path);
    const FVector OffPathAgent = Start + FVector(-10000.f, 0.f, 88.f);
    Fixture.Patrol->GetNavigationGoal(OffPathAgent, 2000.f, Goal, bFinal);
    TestTrue(TEXT("A distant spawn first approaches the start within its look-ahead radius"),
        FMath::IsNearlyEqual(FVector::Dist2D(OffPathAgent, Goal), 2000.0, 0.1));
    TestFalse(TEXT("A distant approach has not reached the first waypoint"), bFinal);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPatrolMoveToAcceptanceTest,
    "SGA.AI.Patrol.MoveToAcceptanceBoundary",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPatrolMoveToAcceptanceTest::RunTest(const FString& Parameters)
{
    FPatrolRouteFixture Fixture(true);
    if (!TestTrue(TEXT("A real character route fixture exists"), Fixture.IsValid() && Fixture.CharacterOwner)) return false;
    // Deliberately large dimensions also exercise the vertical reach multiplier used by builtin MoveTo.
    Fixture.CharacterOwner->GetCapsuleComponent()->InitCapsuleSize(100.f, 1200.f);
    Fixture.SetPoints({FVector::ZeroVector, FVector(10000.f, 0.f, 0.f)});
    Fixture.Patrol->UpdateReachedNavigationGoal(FVector::ZeroVector);
    FVector Goal;
    bool bFinal;
    Fixture.Patrol->GetNavigationGoal(FVector::ZeroVector, 2000.f, Goal, bFinal);
    Fixture.Patrol->RememberNavigationGoal(Goal, false);
    const FVector FirstGoal = Goal;
    // 500 base + 100 collision radius * 1.1 = 610 cm, rather than 500 or 600.
    const FVector OutsideIntermediate = FirstGoal - FVector(611.f, 0.f, 0.f);
    Fixture.Patrol->UpdateReachedNavigationGoal(OutsideIntermediate);
    Fixture.Patrol->GetNavigationGoal(OutsideIntermediate, 2000.f, Goal, bFinal);
    TestTrue(TEXT("Outside the builtin overlap boundary keeps the remembered intermediate goal"), Goal.Equals(FirstGoal, 0.1f));
    const FVector InsideIntermediate = FirstGoal - FVector(609.f, 0.f, 0.f);
    Fixture.Patrol->UpdateReachedNavigationGoal(InsideIntermediate);
    Fixture.Patrol->GetNavigationGoal(InsideIntermediate, 2000.f, Goal, bFinal);
    TestTrue(TEXT("A builtin-completed intermediate goal advances even beyond the base radius"), Goal.X > FirstGoal.X + 1000.f);

    const FVector FinalPoint(10000.f, 0.f, 0.f);
    Fixture.Patrol->RememberNavigationGoal(FinalPoint, true);
    Fixture.Patrol->UpdateReachedNavigationGoal(FinalPoint - FVector(611.f, 0.f, 0.f));
    FVector Waypoint;
    float Radius;
    Fixture.Patrol->GetMoveTo(Waypoint, Radius);
    TestTrue(TEXT("Outside the final horizontal overlap boundary retains the waypoint"), Waypoint.Equals(FinalPoint));
    Fixture.Patrol->UpdateReachedNavigationGoal(FinalPoint + FVector(-609.f, 0.f, 1261.f));
    Fixture.Patrol->GetMoveTo(Waypoint, Radius);
    TestTrue(TEXT("Beyond 1.05 capsule half-height retains the final waypoint"), Waypoint.Equals(FinalPoint));
    Fixture.Patrol->UpdateReachedNavigationGoal(FinalPoint + FVector(-609.f, 0.f, 1259.f));
    Fixture.Patrol->GetMoveTo(Waypoint, Radius);
    TestTrue(TEXT("A final goal inside builtin horizontal and vertical thresholds advances"), Waypoint.Equals(FVector::ZeroVector));
    TestEqual(TEXT("The configured base radius remains unchanged"), Radius, 500.f);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPatrolDistantResumeTest,
    "SGA.AI.Patrol.ResumesAfterDistantInterruption",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPatrolDistantResumeTest::RunTest(const FString& Parameters)
{
    FPatrolRouteFixture Fixture;
    if (!TestTrue(TEXT("An isolated route fixture exists"), Fixture.IsValid())) return false;
    Fixture.SetPoints({FVector::ZeroVector, FVector(10000.f, 0.f, 0.f), FVector(20000.f, 0.f, 0.f)});
    Fixture.Patrol->UpdateReachedNavigationGoal(FVector::ZeroVector);
    FVector InitialGoal;
    bool bFinal;
    Fixture.Patrol->GetNavigationGoal(FVector::ZeroVector, 2000.f, InitialGoal, bFinal);
    Fixture.Patrol->RememberNavigationGoal(InitialGoal, bFinal);

    // Simulate a combat pursuit beyond both the original local goal and the 5000 cm invoker radius.
    const FVector DistantAgent(25000.f, 10000.f, 0.f);
    FVector ResumeGoal;
    TestTrue(TEXT("A distant interruption can select a new local goal"),
        Fixture.Patrol->GetNavigationGoal(DistantAgent, 2000.f, ResumeGoal, bFinal));
    TestFalse(TEXT("The new local goal does not retain the unloaded distant goal"), ResumeGoal.Equals(InitialGoal, 1.f));
    TestTrue(TEXT("The resume goal stays within the current look-ahead horizon"),
        FVector::Dist2D(DistantAgent, ResumeGoal) <= 2000.1f);
    TestFalse(TEXT("Rejoining from far away does not count as reaching the final waypoint"), bFinal);
    FVector Waypoint;
    float Radius;
    Fixture.Patrol->GetMoveTo(Waypoint, Radius);
    TestTrue(TEXT("Discarding a distant cached goal preserves the raw waypoint index"),
        Waypoint.Equals(FVector(10000.f, 0.f, 0.f)));

    // Navigation failure leaves this newly computed goal unremembered and cannot advance the route.
    Fixture.Patrol->UpdateReachedNavigationGoal(DistantAgent);
    FVector RetryGoal;
    Fixture.Patrol->GetNavigationGoal(DistantAgent, 2000.f, RetryGoal, bFinal);
    TestTrue(TEXT("A failed resume query retries the same local approach"), RetryGoal.Equals(ResumeGoal, 0.1f));
    Fixture.Patrol->RememberNavigationGoal(RetryGoal, bFinal);
    Fixture.Patrol->UpdateReachedNavigationGoal(RetryGoal);
    Fixture.Patrol->GetMoveTo(Waypoint, Radius);
    TestTrue(TEXT("Reaching a local rejoin goal still preserves the original final waypoint"),
        Waypoint.Equals(FVector(10000.f, 0.f, 0.f)));
    return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPatrolFormationGoalsTest,
    "SGA.AI.Patrol.FormationGoals",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPatrolFormationGoalsTest::RunTest(const FString& Parameters)
{
    FPatrolRouteFixture Fixture;
    if (!TestTrue(TEXT("The route fixture is available"), Fixture.IsValid()))
    {
        return false;
    }
    const FVector Start = FVector::ZeroVector;
    const FVector End(2200, 0, 0);
    Fixture.SetPoints({Start, End});
    UPatrolComponent* Left = Fixture.Patrol;
    auto* Right = NewObject<UPatrolComponent>(Left->GetOwner());
    Left->SetPatrolPath(Fixture.Path, -320.f);
    Right->SetPatrolPath(Fixture.Path, 320.f);
    Left->UpdateReachedNavigationGoal(Start);
    Right->UpdateReachedNavigationGoal(Start);

    FVector Center, LeftGoal, RightGoal;
    bool bFinal = false;
    TestTrue(TEXT("Left lane has a goal"), Left->GetNavigationGoal(Start, 3000.f, Center, bFinal, &LeftGoal));
    TestTrue(TEXT("End of the outward leg is still the final waypoint"), bFinal);
    TestTrue(TEXT("Right lane has a goal"), Right->GetNavigationGoal(Start, 3000.f, Center, bFinal, &RightGoal));
    TestTrue(TEXT("The geometry-independent center fallback stays on the spline"), Center.Equals(End, 0.1));
    TestTrue(TEXT("Squadmates receive separate lateral goals at the same waypoint"),
        LeftGoal.Equals(End + FVector(0, -320, 0), 0.1) && RightGoal.Equals(End + FVector(0, 320, 0), 0.1));

    Left->RememberNavigationGoal(Center, bFinal);
    Left->GetNavigationGoal(Start, 3000.f, Center, bFinal, &LeftGoal);
    TestTrue(TEXT("A committed center fallback is retained without applying another offset"), LeftGoal.Equals(Center, 0.1));
    Left->UpdateReachedNavigationGoal(End);
    Left->GetNavigationGoal(End, 3000.f, Center, bFinal, &LeftGoal);
    TestTrue(TEXT("The unit keeps its physical side when the open path reverses"),
        Center.Equals(Start, 0.1) && LeftGoal.Equals(Start + FVector(0, -320, 0), 0.1));

    Left->SetPatrolPath(nullptr);
    Left->SetPatrolPath(Fixture.Path);
    Left->UpdateReachedNavigationGoal(Start);
    Left->GetNavigationGoal(Start, 3000.f, Center, bFinal, &LeftGoal);
    TestTrue(TEXT("Replacing the order clears the previous patrol lane"), LeftGoal.Equals(Center, 0.1));
    return true;
}
#endif
