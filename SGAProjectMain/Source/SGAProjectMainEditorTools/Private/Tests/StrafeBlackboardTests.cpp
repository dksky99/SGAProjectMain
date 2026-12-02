#include "CoreMinimal.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "AIController.h"
#include "BehaviorTree/BehaviorTree.h"
#include "BehaviorTree/BehaviorTreeComponent.h"
#include "BehaviorTree/BlackboardComponent.h"
#include "BehaviorTree/BlackboardData.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_Bool.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_Object.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_Int.h"
#include "BehaviorTree/Composites/BTComposite_Sequence.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "UObject/Package.h"
#include "../../../SGAProjectMain/Character/CharacterBase.h"
#include "../../../SGAProjectMain/Character/Enemy/AI/InBattle/BT_Task_SurroudingMove.h"

namespace StrafeBlackboardTests
{
    const FName TargetName(TEXT("Target"));
    const FName DirectionName(TEXT("StrafeRight"));

    struct FAI
    {
        AAIController* Controller = nullptr;
        ACharacter* Pawn = nullptr;
        UBlackboardComponent* Blackboard = nullptr;
        UBehaviorTreeComponent* Brain = nullptr;
        bool bHadMovementPawnOwnerBeforeSetup = false;
        bool bHadMovementUpdatedComponentBeforeSetup = false;
        bool IsValid() const { return Controller && Pawn && Blackboard && Brain && Blackboard->GetBlackboardAsset(); }
    };

    struct FScopedWorld
    {
        UWorld* World = nullptr;
        TArray<UBehaviorTreeComponent*> Brains;
        FScopedWorld()
        {
            UWorld::InitializationValues Values;
            Values.AllowAudioPlayback(false).RequiresHitProxies(false)
                .CreatePhysicsScene(true).CreateNavigation(false).CreateAISystem(true)
                .ShouldSimulatePhysics(false).SetTransactional(false).CreateFXSystem(false);
            World = UWorld::CreateWorld(EWorldType::EditorPreview, false,
                MakeUniqueObjectName(GetTransientPackage(), UWorld::StaticClass(), TEXT("StrafeBlackboardTest")),
                nullptr, true, ERHIFeatureLevel::Num, &Values);
        }
        ~FScopedWorld()
        {
            for (UBehaviorTreeComponent* Brain : Brains) if (Brain) Brain->StopTree(EBTStopMode::Forced);
            if (World) World->DestroyWorld(false);
        }

        FAI MakeAI(UBlackboardData* Data, bool bOriginalOrient)
        {
            FAI AI;
            if (!World || !Data) return AI;
            FActorSpawnParameters Spawn;
            Spawn.ObjectFlags |= RF_Transient;
            Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
            AI.Pawn = World->SpawnActor<ACharacter>(FVector(-1000, 0, 200), FRotator::ZeroRotator, Spawn);
            AI.Controller = World->SpawnActor<AAIController>(FVector::ZeroVector, FRotator::ZeroRotator, Spawn);
            if (!AI.Pawn || !AI.Controller) return AI;
            AI.Controller->Possess(AI.Pawn);
            UCharacterMovementComponent* Movement = AI.Pawn->GetCharacterMovement();
            AI.bHadMovementPawnOwnerBeforeSetup = Movement->GetPawnOwner() != nullptr;
            AI.bHadMovementUpdatedComponentBeforeSetup = Movement->UpdatedComponent != nullptr;
            // ACharacter's constructor only assigns UpdatedComponent. This
            // preview world does not run normal game component initialization,
            // so bind through the setter to initialize PawnOwner/CharacterOwner.
            // Otherwise AddMovementInput silently discards all fixture input.
            if (Movement->GetPawnOwner() != AI.Pawn || Movement->UpdatedComponent != AI.Pawn->GetCapsuleComponent())
                Movement->SetUpdatedComponent(AI.Pawn->GetCapsuleComponent());
            Movement->bOrientRotationToMovement = bOriginalOrient;
            AI.Brain = NewObject<UBehaviorTreeComponent>(AI.Controller);
            AI.Controller->BrainComponent = AI.Brain;
            AI.Brain->RegisterComponent();
            AI.Controller->UseBlackboard(Data, AI.Blackboard);
            if (AI.Blackboard) AI.Brain->CacheBlackboardComponent(AI.Blackboard);
            Brains.Add(AI.Brain);
            return AI;
        }

        ACharacterBase* MakeTarget()
        {
            FActorSpawnParameters Spawn;
            Spawn.ObjectFlags |= RF_Transient;
            Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
            // This concrete native target implements ITargetable using its transform,
            // without depending on the project's BeginPlay caches or animations.
            return World ? World->SpawnActor<ACharacterBase>(FVector(0, 0, 200), FRotator(0, 180, 0), Spawn) : nullptr;
        }
    };

    UBlackboardData* MakeBlackboard(bool bAddDirection = true, bool bSynced = false, bool bWrongType = false)
    {
        UBlackboardData* Data = NewObject<UBlackboardData>(GetTransientPackage());
        FBlackboardEntry Target;
        Target.EntryName = TargetName;
        UBlackboardKeyType_Object* ObjectType = NewObject<UBlackboardKeyType_Object>(Data);
        ObjectType->BaseClass = AActor::StaticClass();
        Target.KeyType = ObjectType;
        Data->Keys.Add(Target);
        if (bAddDirection)
        {
            FBlackboardEntry Direction;
            Direction.EntryName = DirectionName;
            Direction.KeyType = bWrongType ? static_cast<UBlackboardKeyType*>(NewObject<UBlackboardKeyType_Int>(Data))
                : static_cast<UBlackboardKeyType*>(NewObject<UBlackboardKeyType_Bool>(Data));
            Direction.bInstanceSynced = bSynced;
            Data->Keys.Add(Direction);
        }
        Data->UpdateKeyIDs();
        Data->UpdateIfHasSynchronizedKeys();
        return Data;
    }

    UBehaviorTree* MakeTree(UBlackboardData* Data)
    {
        UBehaviorTree* Tree = NewObject<UBehaviorTree>(GetTransientPackage());
        Tree->BlackboardAsset = Data;
        UBTComposite_Sequence* Root = NewObject<UBTComposite_Sequence>(Tree);
        Root->Children.AddDefaulted();
        Root->Children.Last().ChildTask = NewObject<UBT_Task_SurroudingMove>(Tree);
        Tree->RootNode = Root;
        return Tree;
    }

    void Pump(UBehaviorTreeComponent* Brain, int32 Count = 8)
    {
        // Only the real BT component ticks. No world, controller, movement,
        // navigation, gameplay BeginPlay, or project map is simulated here.
        for (int32 Index = 0; Brain && Index < Count; ++Index)
            Brain->TickComponent(.05f, LEVELTICK_All, nullptr);
    }

    const UBT_Task_SurroudingMove* ActiveStrafe(UBehaviorTreeComponent* Brain)
    {
        return Brain ? Cast<UBT_Task_SurroudingMove>(Brain->GetActiveNode()) : nullptr;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStrafeSharedTemplateIsolationTest, "SGA.AI.Strafe.SharedTemplateIsolationAndLifecycle",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// 두 AI가 같은 BT 노드 템플릿을 사용해도 각 블랙보드에서 독립된 방향을 읽는지 검사한다.
bool FStrafeSharedTemplateIsolationTest::RunTest(const FString& Parameters)
{
    using namespace StrafeBlackboardTests;
    FScopedWorld Fixture;
    if (!TestNotNull(TEXT("A dedicated preview world exists"), Fixture.World)) return false;
    TestFalse(TEXT("The test does not start gameplay"), Fixture.World->HasBegunPlay());
    UBlackboardData* Data = MakeBlackboard();
    UBehaviorTree* Tree = MakeTree(Data);
    ACharacterBase* Target = Fixture.MakeTarget();
    FAI A = Fixture.MakeAI(Data, true);
    FAI B = Fixture.MakeAI(Data, false);
    if (!TestNotNull(TEXT("A native transform-based target exists"), Target)
        || !TestTrue(TEXT("AI A owns an initialized blackboard and possessed pawn"), A.IsValid())
        || !TestTrue(TEXT("AI B owns a distinct initialized blackboard and pawn"), B.IsValid())) return false;
    TestTrue(TEXT("Both controllers use the same blackboard schema"), A.Blackboard->GetBlackboardAsset() == B.Blackboard->GetBlackboardAsset());
    TestTrue(TEXT("The blackboard value storage is per AI"), A.Blackboard != B.Blackboard);
    TestEqual(TEXT("A's movement component has its actual possessed pawn owner"), A.Pawn->GetCharacterMovement()->GetPawnOwner(), static_cast<APawn*>(A.Pawn));
    TestEqual(TEXT("B's movement component has its actual possessed pawn owner"), B.Pawn->GetCharacterMovement()->GetPawnOwner(), static_cast<APawn*>(B.Pawn));
    TestTrue(TEXT("A's movement component updates its capsule"), A.Pawn->GetCharacterMovement()->UpdatedComponent == A.Pawn->GetCapsuleComponent());
    TestTrue(TEXT("B's movement component updates its capsule"), B.Pawn->GetCharacterMovement()->UpdatedComponent == B.Pawn->GetCapsuleComponent());
    A.Blackboard->SetValueAsObject(TargetName, Target);
    B.Blackboard->SetValueAsObject(TargetName, Target);
    A.Brain->StartTree(*Tree, EBTExecutionMode::SingleRun);
    B.Brain->StartTree(*Tree, EBTExecutionMode::SingleRun);
    Pump(A.Brain);
    Pump(B.Brain);
    const UBT_Task_SurroudingMove* SharedA = ActiveStrafe(A.Brain);
    const UBT_Task_SurroudingMove* SharedB = ActiveStrafe(B.Brain);
    if (!TestNotNull(TEXT("The engine activates A's actual strafe task"), SharedA)
        || !TestNotNull(TEXT("The engine activates B's actual strafe task"), SharedB)) return false;
    TestTrue(TEXT("Both AIs execute the same engine-loaded task template"), SharedA == SharedB);
    TestFalse(TEXT("The task does not hide shared state by instancing each node"), SharedA->HasInstance());
    TestFalse(TEXT("A's original true orientation flag is disabled during strafe"), A.Pawn->GetCharacterMovement()->bOrientRotationToMovement);
    TestFalse(TEXT("B's original false orientation flag stays disabled"), B.Pawn->GetCharacterMovement()->bOrientRotationToMovement);
    A.Pawn->ConsumeMovementInputVector();
    B.Pawn->ConsumeMovementInputVector();

    // Override the random entry choice deterministically, then exercise the
    // actual shared task's engine tick against two independent blackboards.
    A.Blackboard->SetValueAsBool(DirectionName, true);
    B.Blackboard->SetValueAsBool(DirectionName, false);
    Pump(A.Brain, 1);
    Pump(B.Brain, 1);
    const FVector RightInput = A.Pawn->ConsumeMovementInputVector();
    const FVector LeftInput = B.Pawn->ConsumeMovementInputVector();
    AddInfo(FString::Printf(TEXT("Preview movement owner-before A/B=%d/%d updated-before=%d/%d ignored=%d/%d; task inputs A=%s B=%s"),
        A.bHadMovementPawnOwnerBeforeSetup, B.bHadMovementPawnOwnerBeforeSetup,
        A.bHadMovementUpdatedComponentBeforeSetup, B.bHadMovementUpdatedComponentBeforeSetup,
        A.Controller->IsMoveInputIgnored(), B.Controller->IsMoveInputIgnored(), *RightInput.ToString(), *LeftInput.ToString()));
    TestTrue(TEXT("A's true value produces the right tangent"), RightInput.Y > .9f);
    TestTrue(TEXT("B's false value produces the opposite tangent"), LeftInput.Y < -.9f);
    TestTrue(TEXT("Simultaneous right and left inputs are opposite"), FVector::DotProduct(RightInput.GetSafeNormal(), LeftInput.GetSafeNormal()) < -.99f);
    B.Blackboard->SetValueAsBool(DirectionName, true);
    TestTrue(TEXT("Changing B's key does not alter A's key"), A.Blackboard->GetValueAsBool(DirectionName));
    Pump(A.Brain, 1);
    Pump(B.Brain, 1);
    TestTrue(TEXT("A keeps its original right input after B changes direction"), A.Pawn->ConsumeMovementInputVector().GetSafeNormal().Equals(RightInput.GetSafeNormal(), .001f));
    const FVector ChangedBInput = B.Pawn->ConsumeMovementInputVector();
    TestTrue(TEXT("B independently adopts the new right input"), ChangedBInput.Y > .9f);

    ACharacterBase* ReplacementTarget = Fixture.MakeTarget();
    if (!TestNotNull(TEXT("A second targetable actor exists"), ReplacementTarget)) return false;
    ReplacementTarget->SetActorLocation(FVector(250, 0, 200));
    A.Blackboard->SetValueAsObject(TargetName, ReplacementTarget);
    Pump(A.Brain, 1);
    TestEqual(TEXT("Changing the blackboard target updates gameplay focus on the next task tick"),
        A.Controller->GetFocusActorForPriority(EAIFocusPriority::Gameplay), static_cast<AActor*>(ReplacementTarget));
    TestTrue(TEXT("A target replacement preserves A's chosen direction key"), A.Blackboard->GetValueAsBool(DirectionName));
    TestTrue(TEXT("The replacement target keeps the existing right tangent input"),
        A.Pawn->ConsumeMovementInputVector().GetSafeNormal().Equals(RightInput.GetSafeNormal(), .001f));
    A.Blackboard->SetValueAsObject(TargetName, Target);
    Pump(A.Brain, 1);
    TestEqual(TEXT("Returning to the original target also updates focus"),
        A.Controller->GetFocusActorForPriority(EAIFocusPriority::Gameplay), static_cast<AActor*>(Target));
    A.Pawn->ConsumeMovementInputVector();

    B.Brain->StopTree(EBTStopMode::Forced);
    TestFalse(TEXT("Aborting B restores B's original false orientation flag"), B.Pawn->GetCharacterMovement()->bOrientRotationToMovement);
    TestNull(TEXT("Aborting B clears B's gameplay focus"), B.Controller->GetFocusActor());
    TestTrue(TEXT("Aborting B leaves A's task active"), A.Brain->GetTaskStatus(SharedA) == EBTTaskStatus::Active);

    // B originally prefers false, but a newer external state can choose true
    // while the strafe is running. Cleanup must not overwrite that new state.
    B.Brain->StartTree(*Tree, EBTExecutionMode::SingleRun);
    Pump(B.Brain);
    if (!TestNotNull(TEXT("B can begin another actual strafe execution"), ActiveStrafe(B.Brain))) return false;
    TestFalse(TEXT("B's original false flag is still false during re-entry"), B.Pawn->GetCharacterMovement()->bOrientRotationToMovement);
    B.Pawn->GetCharacterMovement()->bOrientRotationToMovement = true;
    B.Brain->StopTree(EBTStopMode::Forced);
    TestTrue(TEXT("Aborting B preserves a newer external true orientation setting"), B.Pawn->GetCharacterMovement()->bOrientRotationToMovement);
    TestTrue(TEXT("B's second execution and abort leave A active"), A.Brain->GetTaskStatus(SharedA) == EBTTaskStatus::Active);

    Target->SetActorRotation(FRotator::ZeroRotator); // Look away: normal task success.
    Pump(A.Brain);
    TestFalse(TEXT("Looking away completes the one-shot tree"), A.Brain->IsRunning());
    TestTrue(TEXT("OnTaskFinished automatically restores A's different original true flag"), A.Pawn->GetCharacterMovement()->bOrientRotationToMovement);
    TestNull(TEXT("Normal completion clears A's gameplay focus"), A.Controller->GetFocusActor());
    TestTrue(TEXT("Normal completion consumes pending strafe input"), A.Pawn->GetPendingMovementInputVector().IsNearlyZero());

    // Re-enter through the engine and remove the target while latent. A failed
    // tick must finish the task, rather than merely calling AbortTask directly.
    A.Brain->StopTree(EBTStopMode::Forced);
    Target->SetActorRotation(FRotator(0, 180, 0));
    A.Blackboard->SetValueAsObject(TargetName, Target);
    A.Brain->StartTree(*Tree, EBTExecutionMode::SingleRun);
    Pump(A.Brain);
    if (!TestNotNull(TEXT("The actual task can execute again after completion"), ActiveStrafe(A.Brain))) return false;
    A.Blackboard->ClearValue(TargetName);
    Pump(A.Brain);
    TestFalse(TEXT("Losing the target completes the task and single-run tree"), A.Brain->IsRunning());
    TestTrue(TEXT("Target loss restores rotation through the engine's finish notification"), A.Pawn->GetCharacterMovement()->bOrientRotationToMovement);
    TestNull(TEXT("Target loss clears focus"), A.Controller->GetFocusActor());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStrafeRejectsInvalidInputsTest, "SGA.AI.Strafe.RejectsInvalidInputs",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FStrafeRejectsInvalidInputsTest::RunTest(const FString& Parameters)
{
    using namespace StrafeBlackboardTests;
    FScopedWorld Fixture;
    if (!TestNotNull(TEXT("A dedicated preview world exists"), Fixture.World)) return false;
    ACharacterBase* Target = Fixture.MakeTarget();
    if (!TestNotNull(TEXT("The native target exists"), Target)) return false;
    UBT_Task_SurroudingMove* SharedTask = NewObject<UBT_Task_SurroudingMove>(GetTransientPackage());
    const auto CheckRejected = [this, &Fixture, SharedTask](const TCHAR* Label, UBlackboardData* Data, AActor* TargetActor)
    {
        FAI AI = Fixture.MakeAI(Data, true);
        if (!TestTrue(Label, AI.IsValid())) return;
        AI.Blackboard->SetValueAsObject(TargetName, TargetActor);
        // Invalid configurations are deliberately executed directly. This tests
        // the runtime guard without triggering an editor key-selector warning.
        // The other test exercises actual BT allocation and automatic cleanup.
        TArray<uint8> Memory;
        Memory.AddZeroed(SharedTask->GetInstanceMemorySize());
        SharedTask->InitializeMemory(*AI.Brain, Memory.GetData(), EBTMemoryInit::Initialize);
        TestEqual(Label, SharedTask->ExecuteTask(*AI.Brain, Memory.GetData()), EBTNodeResult::Failed);
        TestTrue(TEXT("Rejected execution preserves the pawn's rotation setting"), AI.Pawn->GetCharacterMovement()->bOrientRotationToMovement);
        TestNull(TEXT("Rejected execution does not take gameplay focus"), AI.Controller->GetFocusActor());
        SharedTask->CleanupMemory(*AI.Brain, Memory.GetData(), EBTMemoryClear::Destroy);
    };
    CheckRejected(TEXT("A missing direction key fails safely"), MakeBlackboard(false), Target);
    CheckRejected(TEXT("A direction key of the wrong type fails safely"), MakeBlackboard(true, false, true), Target);
    CheckRejected(TEXT("An Instance Synced direction is rejected to prevent cross-AI updates"), MakeBlackboard(true, true), Target);
    FActorSpawnParameters Spawn;
    Spawn.ObjectFlags |= RF_Transient;
    AActor* NonTargetable = Fixture.World->SpawnActor<AActor>(FVector(0, 0, 200), FRotator::ZeroRotator, Spawn);
    CheckRejected(TEXT("An actor without ITargetable fails safely"), MakeBlackboard(), NonTargetable);
    CheckRejected(TEXT("A missing target fails safely"), MakeBlackboard(), nullptr);
    return true;
}
#endif
