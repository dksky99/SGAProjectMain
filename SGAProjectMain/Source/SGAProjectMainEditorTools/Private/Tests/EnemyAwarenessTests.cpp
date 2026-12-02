#include "CoreMinimal.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "AITypes.h"
#include "BehaviorTree/BehaviorTreeComponent.h"
#include "BehaviorTree/BlackboardComponent.h"
#include "BehaviorTree/BlackboardData.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Perception/AIPerceptionComponent.h"
#include "Perception/AIPerceptionSystem.h"
#include "Perception/AISense_Damage.h"
#include "Perception/AISense_Hearing.h"
#include "Perception/AISense_Sight.h"
#include "Perception/AISenseConfig_Hearing.h"
#include "Perception/AISenseConfig_Sight.h"
#include "TimerManager.h"
#include "UObject/Package.h"
#include "UObject/Script.h"
#include "../../../SGAProjectMain/CGameInstance.h"
#include "../../../SGAProjectMain/Character/Enemy/AI/BT_Service_Enemy.h"
#include "../../../SGAProjectMain/Character/Enemy/Enemy.h"
#include "../../../SGAProjectMain/Controller/EnemyController.h"

namespace EnemyAwarenessTests
{
    struct FFixture
    {
        UWorld* World = nullptr;
        UAIPerceptionSystem* PerceptionSystem = nullptr;
        UAIPerceptionComponent* Perception = nullptr;
        AEnemyController* Controller = nullptr;
        AEnemy* Enemy = nullptr;
        ACharacterBase* Target = nullptr;

        ~FFixture()
        {
            if (World)
            {
                World->DestroyWorld(false);
                GEngine->DestroyWorldContext(World);
            }
        }

        bool Initialize(FAutomationTestBase& Test, bool bPossess = true)
        {
            if (!Test.TestNotNull(TEXT("An engine is available for the preview world"), GEngine)) return false;
            UWorld::InitializationValues Values;
            Values.AllowAudioPlayback(false).RequiresHitProxies(false)
                .CreatePhysicsScene(true).CreateNavigation(false).CreateAISystem(true)
                .ShouldSimulatePhysics(false).SetTransactional(false).CreateFXSystem(false);
            World = UWorld::CreateWorld(EWorldType::EditorPreview, false,
                MakeUniqueObjectName(GetTransientPackage(), UWorld::StaticClass(), TEXT("EnemyAwarenessTest")),
                nullptr, true, ERHIFeatureLevel::Num, &Values);
            if (!Test.TestNotNull(TEXT("The preview world exists"), World)) return false;
            // UWorld::Tick looks up its context even for a time-only preview step.
            GEngine->CreateNewWorldContext(EWorldType::EditorPreview).SetCurrentWorld(World);

            FActorSpawnParameters Spawn;
            Spawn.ObjectFlags |= RF_Transient;
            Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
            Controller = World->SpawnActor<AEnemyController>(FVector::ZeroVector, FRotator::ZeroRotator, Spawn);
            Enemy = World->SpawnActor<AEnemy>(FVector(0, 0, 100), FRotator::ZeroRotator, Spawn);
            // Keep the source outside natural sight when the engine processes hearing.
            Target = World->SpawnActor<ACharacterBase>(FVector(-5000, 0, 100), FRotator::ZeroRotator, Spawn);
            AAIController* TargetController = World->SpawnActor<AAIController>(FVector::ZeroVector, FRotator::ZeroRotator, Spawn);
            PerceptionSystem = UAIPerceptionSystem::GetCurrent(*World);
            Perception = Controller ? Controller->GetAIPerceptionComponent() : nullptr;
            if (!Test.TestNotNull(TEXT("The native controller has a registered perception component"), Perception)
                || !Test.TestNotNull(TEXT("The world has a real AI Perception system"), PerceptionSystem)
                || !Test.TestNotNull(TEXT("The native enemy exists"), Enemy)
                || !Test.TestNotNull(TEXT("The target pawn exists"), Target)
                || !Test.TestNotNull(TEXT("The target has a controller"), TargetController))
            {
                return false;
            }

            FProcessedUnitData LivingTargetData;
            LivingTargetData._partDatas.FindOrAdd(EBodyPart::Core).PartStats.AddDefaulted();
            Target->GetStatComponent()->InitData(&LivingTargetData);
            TargetController->Possess(Target);
            const FGenericTeamId TargetTeam(0);
            Target->SetGenericTeamId(TargetTeam);
            TargetController->SetGenericTeamId(TargetTeam);
            if (bPossess)
            {
                Controller->Possess(Enemy);
                if (!CheckListener(Test)) return false;
            }
            // The isolated world never begins gameplay. Prime its timer manager so
            // timers registered now use the current frame instead of a pending frame.
            World->GetTimerManager().Tick(0.f);
            return Test.TestTrue(TEXT("The source is a living hostile pawn"),
                Target->IsTargetable() && Controller->GetTeamAttitudeTowards(*Target) == ETeamAttitude::Hostile);
        }

        bool CheckListener(FAutomationTestBase& Test) const
        {
            return Test.TestTrue(TEXT("The enemy is possessed"), Controller->GetPawn() == Enemy)
                && Test.TestTrue(TEXT("The possessed listener is active"), Perception->IsActive())
                && Test.TestTrue(TEXT("The native stimulus delegate is bound on the live component"),
                    Perception->OnTargetPerceptionUpdated.IsAlreadyBound(Controller, &AEnemyController::OnTargetDetected));
        }

        template<typename TSense>
        void Stimulate(const FVector& Location, FAIStimulus::FResult Result = FAIStimulus::SensingSucceeded)
        {
            Perception->RegisterStimulus(Target, FAIStimulus(*GetDefault<TSense>(), 1.f, Location,
                Enemy->GetActorLocation(), Result));
            // Actors in a preview world have not entered gameplay. Allow the
            // perception multicast to call the actor's UFUNCTION for this dispatch.
            FEditorScriptExecutionGuard ScriptExecution;
            Perception->ProcessStimuli();
        }

        void AdvanceWorldTime(float Seconds)
        {
            // Small steps avoid world-settings delta clamping, without advancing
            // physics, actors, or timers in this preview world.
            while (Seconds > UE_SMALL_NUMBER)
            {
                const float Step = FMath::Min(Seconds, .1f);
                World->Tick(LEVELTICK_TimeOnly, Step);
                Seconds -= Step;
            }
        }

        void EmitNoise(const FVector& Location, float Loudness = 1.f, float MaxRange = 0.f, FName Tag = NAME_None)
        {
            UAISense_Hearing::ReportNoiseEvent(World, Location, Loudness, Target, MaxRange, Tag);
            PerceptionSystem->Tick(.01f);
            // Even zero-delay stimuli are delivered after their timestamp.
            AdvanceWorldTime(.05f);
            FEditorScriptExecutionGuard ScriptExecution;
            PerceptionSystem->Tick(.05f);
        }
    };

    void QueueTimerAdvance(const TSharedRef<FFixture>& Fixture, float Seconds, TFunction<void()> Check)
    {
        ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Fixture, Seconds, Check = MoveTemp(Check)]
        {
            FTimerManager& Timers = Fixture->World->GetTimerManager();
            if (Timers.HasBeenTickedThisFrame())
            {
                return false;
            }
            // Advance on separate engine frames because FTimerManager ignores a
            // second tick in one frame. Simulated time keeps the test short.
            Fixture->AdvanceWorldTime(Seconds);
            Timers.Tick(Seconds);
            Check();
            return true;
        }));
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEnemyAwarenessRangeTest, "SGA.AI.Awareness.RegisteredStageRanges",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// 경계 범위 갱신과 시야 상실 후 기억 및 감쇠를 격리된 테스트 월드에서 검사한다.
bool FEnemyAwarenessRangeTest::RunTest(const FString& Parameters)
{
    EnemyAwarenessTests::FFixture Fixture;
    if (!Fixture.Initialize(*this, false)) return false;

    // A Blueprint can replace the sense entry with an inline object. Verify that
    // the controller updates the registered entry as well as the listener cache.
    auto* InlineHearing = NewObject<UAISenseConfig_Hearing>(Fixture.Perception);
    InlineHearing->HearingRange = 3000.f;
    InlineHearing->DetectionByAffiliation.bDetectEnemies = true;
    Fixture.Perception->ConfigureSense(*InlineHearing);
    Fixture.Controller->Possess(Fixture.Enemy);
    if (!Fixture.CheckListener(*this)) return false;

    const auto* Sight = Fixture.Perception->GetSenseConfig<UAISenseConfig_Sight>();
    if (!TestNotNull(TEXT("The actual sight config exists"), Sight)) return false;

    const auto CheckRanges = [this, &Fixture, Sight, InlineHearing](float Acquire, float Retain, float Hearing)
    {
        TestEqual(TEXT("Sight acquisition range follows the state"), Sight->SightRadius, Acquire);
        TestEqual(TEXT("Sight retention range follows the state"), Sight->LoseSightRadius, Retain);
        TestTrue(TEXT("The inline hearing config remains registered"),
            Fixture.Perception->GetSenseConfig<UAISenseConfig_Hearing>() == InlineHearing);
        TestEqual(TEXT("The registered hearing range follows the state"), InlineHearing->HearingRange, Hearing);
    };

    CheckRanges(1000.f, 1500.f, 500.f);
    const FVector NoiseLocation(620, 0, 100);
    Fixture.EmitNoise(NoiseLocation);
    TestEqual(TEXT("Low-alert listener rejects noise at 620 cm"), Fixture.Controller->GetAlertStack(), 0.f);

    Fixture.Controller->SetAlertStep(EUnitState::Weak_Alert);
    CheckRanges(1500.f, 2000.f, 700.f);
    Fixture.EmitNoise(NoiseLocation);
    TestEqual(TEXT("The same listener accepts noise at 620 cm after the live update"),
        Fixture.Controller->GetAlertStack(), 1.f);

    Fixture.Controller->SetAlertStep(EUnitState::Strong_Alert);
    CheckRanges(2000.f, 2500.f, 1000.f);
    Fixture.Controller->SetAlertStep(EUnitState::InBattle);
    CheckRanges(2000.f, 2500.f, 1000.f);
    Fixture.Controller->SetAlertStep(EUnitState::Patrol);
    CheckRanges(1000.f, 1500.f, 500.f);
    Fixture.AdvanceWorldTime(.6f);
    Fixture.EmitNoise(NoiseLocation);
    TestEqual(TEXT("The cached hearing range shrinks when the enemy returns to patrol"),
        Fixture.Controller->GetAlertStack(), 1.f);

    const FVector ShotLocation(1450, 0, 100);
    Fixture.EmitNoise(ShotLocation, 3.2f, 1000.f / 3.2f, TEXT("Gunshot"));
    TestEqual(TEXT("A gunshot outside the source cap adds no alert"), Fixture.Controller->GetAlertStack(), 1.f);

    Fixture.EmitNoise(ShotLocation, 3.2f, 3000.f / 3.2f, TEXT("Gunshot"));
    TestTrue(TEXT("One audible gunshot starts a strong investigation"),
        Fixture.Controller->GetAlertStack() >= AEnemyController::StrongAlertThreshold);
    TestTrue(TEXT("The investigation uses the shot position"), Fixture.Controller->GetTargetLoc().Equals(ShotLocation));
    TestNull(TEXT("The gunshot does not grant a live target"), Fixture.Controller->GetCurTargetActor());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEnemyAwarenessSightTest, "SGA.AI.Awareness.SightLossAndStimulusIsolation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEnemyAwarenessSightTest::RunTest(const FString& Parameters)
{
    EnemyAwarenessTests::FFixture Fixture;
    if (!Fixture.Initialize(*this)) return false;

    auto* BlackboardAsset = LoadObject<UBlackboardData>(nullptr, TEXT("/Game/Blueprints/Enemy/BB_Enemy.BB_Enemy"));
    UBlackboardComponent* Blackboard = nullptr;
    if (!TestNotNull(TEXT("The project enemy Blackboard asset loads"), BlackboardAsset)
        || !TestTrue(TEXT("The AI controller initializes the saved Blackboard"),
            Fixture.Controller->UseBlackboard(BlackboardAsset, Blackboard))
        || !TestNotNull(TEXT("The controller owns the initialized Blackboard"), Blackboard))
    {
        return false;
    }
    auto* Brain = NewObject<UBehaviorTreeComponent>(Fixture.Controller);
    Brain->RegisterComponent();
    Brain->CacheBlackboardComponent(Blackboard);
    auto* Service = NewObject<UBT_Service_Enemy>(Brain);
    // BT service interval memory precedes node memory in the engine's layout.
    const int32 SpecialMemorySize = Align(static_cast<int32>(Service->GetSpecialMemorySize()), 4);
    TArray<uint8> ServiceMemory;
    ServiceMemory.SetNumZeroed(SpecialMemorySize + Service->GetInstanceMemorySize() + 1);
    const auto TickAwarenessService = [&]
    {
        Service->TickNode(*Brain, ServiceMemory.GetData() + SpecialMemorySize, .1f);
    };

    const FVector Noise(500, 70, 100);
    Fixture.Stimulate<UAISense_Hearing>(Noise);
    Fixture.Stimulate<UAISense_Hearing>(Noise);
    TestEqual(TEXT("Repeated noise in the same frame only raises the stack once"), Fixture.Controller->GetAlertStack(), 1.f);
    TestNull(TEXT("Hearing does not grant a live combat target"), Fixture.Controller->GetCurTargetActor());
    Fixture.AdvanceWorldTime(.6f);

    const FVector FirstSeen(100, 200, 100);
    const FVector LastSeen(200, 300, 100);
    Fixture.Stimulate<UAISense_Sight>(FirstSeen);
    TestEqual(TEXT("Sight acquires a live combat target"), Fixture.Controller->GetCurTargetActor(),
        static_cast<AActor*>(Fixture.Target));
    TestEqual(TEXT("A sight update does not replay stored hearing"), Fixture.Controller->GetAlertStack(), 1.f);
    TickAwarenessService();
    TestEqual(TEXT("The service publishes the actor to the real Blackboard"), Blackboard->GetValueAsObject(TEXT("Target")),
        static_cast<UObject*>(Fixture.Target));
    TestEqual(TEXT("The Blackboard enters combat with a live target"), Blackboard->GetValueAsEnum(TEXT("UnitState")),
        static_cast<uint8>(EUnitState::InBattle));
    TestEqual(TEXT("Entering combat also expands the registered sight range"),
        Fixture.Perception->GetSenseConfig<UAISenseConfig_Sight>()->SightRadius, 2000.f);
    Blackboard->SetValueAsEnum(TEXT("BattleState"), static_cast<uint8>(EBattleState::Near));
    Blackboard->SetValueAsFloat(TEXT("Distance"), 300.f);
    Blackboard->SetValueAsBool(TEXT("IsAbleToAct"), true);
    Blackboard->SetValueAsBool(TEXT("IsTargetLookAtMe"), true);
    Blackboard->SetValueAsBool(TEXT("IsTargetAimingMe"), true);
    Fixture.Stimulate<UAISense_Sight>(LastSeen);

    // The engine retains the successful sight sample when a later query fails.
    // A hidden actor's current transform must not replace that sample.
    const FVector BeyondSight(-8000, 1000, 100);
    Fixture.Target->SetActorLocation(BeyondSight);
    Fixture.Stimulate<UAISense_Sight>(BeyondSight, FAIStimulus::SensingFailed);
    TestNull(TEXT("Sight loss drops the live actor immediately"), Fixture.Controller->GetCurTargetActor());
    TestTrue(TEXT("Sight loss publishes the last successful sample"), Fixture.Controller->GetTargetLoc().Equals(LastSeen));
    TestTrue(TEXT("Sight loss starts a strong investigation"), Fixture.Controller->GetAlertStack() >= 5.f);
    TickAwarenessService();
    TestNull(TEXT("The investigation branch has no actor target"), Blackboard->GetValueAsObject(TEXT("Target")));
    TestTrue(TEXT("The investigation branch receives the remembered position"),
        Blackboard->GetValueAsVector(TEXT("TargetLoc")).Equals(LastSeen));
    TestEqual(TEXT("The Blackboard changes from combat to strong alert"), Blackboard->GetValueAsEnum(TEXT("UnitState")),
        static_cast<uint8>(EUnitState::Strong_Alert));
    TestEqual(TEXT("Combat distance bands are cleared on exit"), Blackboard->GetValueAsEnum(TEXT("BattleState")),
        static_cast<uint8>(EBattleState::None));
    TestEqual(TEXT("Combat distance is cleared on exit"), Blackboard->GetValueAsFloat(TEXT("Distance")), 0.f);
    TestFalse(TEXT("The old attack readiness is cleared on exit"), Blackboard->GetValueAsBool(TEXT("IsAbleToAct")));
    TestFalse(TEXT("The old look flag is cleared on exit"), Blackboard->GetValueAsBool(TEXT("IsTargetLookAtMe")));
    TestFalse(TEXT("The old aim flag is cleared on exit"), Blackboard->GetValueAsBool(TEXT("IsTargetAimingMe")));

    const FVector DamageLocation(-400, 100, 100);
    Fixture.Stimulate<UAISense_Damage>(DamageLocation);
    TestNull(TEXT("Damage without sight does not grant a live target"), Fixture.Controller->GetCurTargetActor());
    TestTrue(TEXT("Damage publishes the event location"), Fixture.Controller->GetTargetLoc().Equals(DamageLocation));

    Fixture.Stimulate<UAISense_Sight>(FirstSeen);
    TestEqual(TEXT("A fresh sight stimulus can reacquire the same actor"), Fixture.Controller->GetCurTargetActor(),
        static_cast<AActor*>(Fixture.Target));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEnemyAwarenessSearchOrderTest, "SGA.AI.Awareness.SquadOrderUsesPosition",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEnemyAwarenessSearchOrderTest::RunTest(const FString& Parameters)
{
    EnemyAwarenessTests::FFixture Fixture;
    if (!Fixture.Initialize(*this)) return false;

    const FVector AssignedPosition = Fixture.Target->GetActorLocation();
    Fixture.Controller->RecieveTarget(Fixture.Target);
    Fixture.Target->SetActorLocation(AssignedPosition + FVector(0, 500, 0));
    TestNull(TEXT("An ordered actor does not bypass the sight requirement"), Fixture.Controller->GetCurTargetActor());
    TestTrue(TEXT("The order remembers the actor position at dispatch"), Fixture.Controller->GetTargetLoc().Equals(AssignedPosition));
    TestTrue(TEXT("The distant order keeps the investigation active"), Fixture.Controller->GetAlertStack() >= 5.f);

    const FVector FootOffset = Fixture.Enemy->GetActorLocation() - Fixture.Enemy->GetNavAgentLocation();
    Fixture.Enemy->SetActorLocation(AssignedPosition + FootOffset);
    TestEqual(TEXT("Arriving at the order ends its alert contribution"), Fixture.Controller->GetAlertStack(), 0.f);
    TestFalse(TEXT("A completed order does not leave a target location"), FAISystem::IsValidLocation(Fixture.Controller->GetTargetLoc()));

    Fixture.Controller->SetSearchOrder(AssignedPosition + FVector(5000, 0, 0));
    Fixture.AdvanceWorldTime(60.1f);
    TestEqual(TEXT("An unreachable order still expires"), Fixture.Controller->GetAlertStack(), 0.f);
    TestFalse(TEXT("An expired order does not leave a target location"), FAISystem::IsValidLocation(Fixture.Controller->GetTargetLoc()));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEnemyAwarenessDecayTest, "SGA.AI.Awareness.AlertDecayAndPossessionReset",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEnemyAwarenessDecayTest::RunTest(const FString& Parameters)
{
    using namespace EnemyAwarenessTests;
    const TSharedRef<FFixture> Fixture = MakeShared<FFixture>();
    if (!Fixture->Initialize(*this)) return false;

    Fixture->Controller->RecieveTargetLoc(FVector::ZeroVector);
    TestTrue(TEXT("A relayed location starts a strong alert"), Fixture->Controller->GetAlertStack() >= 5.f);
    TestTrue(TEXT("World origin is a valid investigation location"), Fixture->Controller->GetTargetLoc().IsZero());
    TestNull(TEXT("A relayed location is not a live target"), Fixture->Controller->GetCurTargetActor());

    QueueTimerAdvance(Fixture, 14.9f, [this, Fixture]
    {
        TestTrue(TEXT("A strong alert lasts through the quiet grace period"), Fixture->Controller->GetAlertStack() >= 5.f);
    });
    QueueTimerAdvance(Fixture, .2f, [this, Fixture]
    {
        TestEqual(TEXT("A strong alert decays to weak after 15 seconds"), Fixture->Controller->GetAlertStack(), 1.f);
        TestTrue(TEXT("The investigation location survives the weak phase"), Fixture->Controller->GetTargetLoc().IsZero());
    });
    QueueTimerAdvance(Fixture, 5.1f, [this, Fixture]
    {
        TestEqual(TEXT("The weak phase decays to calm"), Fixture->Controller->GetAlertStack(), 0.f);
        TestFalse(TEXT("Calm no longer has an investigation location"), FAISystem::IsValidLocation(Fixture->Controller->GetTargetLoc()));

        Fixture->Stimulate<UAISense_Hearing>(FVector(20, 30, 100));
        TestEqual(TEXT("A single new sound starts a weak alert"), Fixture->Controller->GetAlertStack(), 1.f);
    });
    QueueTimerAdvance(Fixture, 15.1f, [this, Fixture]
    {
        TestEqual(TEXT("A weak-only alert also expires"), Fixture->Controller->GetAlertStack(), 0.f);
        Fixture->Controller->RecieveTargetLoc(FVector(50, 60, 100));
        Fixture->Stimulate<UAISense_Sight>(FVector(20, 30, 100));
        Fixture->Controller->UnPossess();
        TestNull(TEXT("Unpossessing removes the target"), Fixture->Controller->GetCurTargetActor());
        TestEqual(TEXT("Unpossessing clears alert strength"), Fixture->Controller->GetAlertStack(), 0.f);
        TestFalse(TEXT("Unpossessing clears the clue"), FAISystem::IsValidLocation(Fixture->Controller->GetTargetLoc()));
        TestFalse(TEXT("An unpossessed listener does not use sight"), Fixture->Perception->IsSenseEnabled(UAISense_Sight::StaticClass()));
        TestFalse(TEXT("An unpossessed listener does not use hearing"), Fixture->Perception->IsSenseEnabled(UAISense_Hearing::StaticClass()));

        Fixture->Controller->Possess(Fixture->Enemy);
        TestTrue(TEXT("The new possession restores sight"), Fixture->Perception->IsSenseEnabled(UAISense_Sight::StaticClass()));
        TestTrue(TEXT("The new possession restores hearing"), Fixture->Perception->IsSenseEnabled(UAISense_Hearing::StaticClass()));
        TestNull(TEXT("The new possession does not regain an old target"), Fixture->Controller->GetCurTargetActor());
        TestEqual(TEXT("The new possession begins calm"), Fixture->Controller->GetAlertStack(), 0.f);
    });
    return true;
}
#endif
