#include "CoreMinimal.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Animation/ActiveMontageInstanceScope.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimNotifyQueue.h"
#include "Components/BoxComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Misc/AutomationTest.h"
#include "TimerManager.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"
#include "../../../SGAProjectMain/AnimNotify/AN_AttackEnd.h"
#include "../../../SGAProjectMain/AnimNotify/AN_CallFunction.h"
#include "../../../SGAProjectMain/Character/CharacterAnimInstance.h"
#include "../../../SGAProjectMain/Character/CharacterStateComponent.h"
#include "../../../SGAProjectMain/Character/Enemy/Units/Enemy_Standard.h"
#include "../../../SGAProjectMain/Data/UnitAttackDataAsset.h"

namespace EnemyMontageActionTests
{
    struct FFixture
    {
        UWorld* World = nullptr;
        AEnemy_Standard* Enemy = nullptr;
        USkeletalMeshComponent* Mesh = nullptr;
        UCharacterAnimInstance* Anim = nullptr;
        UUnitAttackDataAsset* AttackData = nullptr;
        UAnimMontage* Montage = nullptr;
        UBoxComponent* HitBox = nullptr;

        ~FFixture()
        {
            if (IsValid(Enemy))
            {
                Enemy->CancelMontageAction(Enemy->GetActiveMontageActionId());
            }
            if (World)
            {
                World->DestroyWorld(false);
            }
        }

        bool Initialize(FAutomationTestBase& Test)
        {
            UWorld::InitializationValues Values;
            Values.AllowAudioPlayback(false).RequiresHitProxies(false)
                .CreatePhysicsScene(true).CreateNavigation(false).CreateAISystem(false)
                .ShouldSimulatePhysics(false).SetTransactional(false).CreateFXSystem(false);
            World = UWorld::CreateWorld(EWorldType::EditorPreview, false,
                MakeUniqueObjectName(GetTransientPackage(), UWorld::StaticClass(), TEXT("EnemyMontageActionTest")),
                nullptr, true, ERHIFeatureLevel::Num, &Values);
            if (!Test.TestNotNull(TEXT("The isolated preview world exists"), World)) return false;

            FActorSpawnParameters Spawn;
            Spawn.ObjectFlags |= RF_Transient;
            Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
            Enemy = World->SpawnActor<AEnemy_Standard>(FVector(0, 0, 200), FRotator::ZeroRotator, Spawn);
            if (!Test.TestNotNull(TEXT("A native enemy exists"), Enemy)) return false;

            // Initialize the action lock's owner through the real component lifecycle.
            // The native pawn and preview world do not run gameplay BeginPlay.
            UActorComponent* State = Enemy->GetStateComponent();
            if (!Test.TestNotNull(TEXT("The enemy has a state component"), State)) return false;
            if (!State->IsRegistered()) State->RegisterComponent();
            if (!State->HasBegunPlay())
            {
                State->RegisterAllComponentTickFunctions(true);
                State->BeginPlay();
            }

            const UClass* WarriorClass = LoadClass<AEnemy>(nullptr,
                TEXT("/Game/Blueprints/Enemy/Units/Warrior_Base/BP_Warrior.BP_Warrior_C"));
            const AEnemy* Warrior = WarriorClass ? Cast<AEnemy>(WarriorClass->GetDefaultObject()) : nullptr;
            USkeletalMesh* WarriorMesh = Warrior && Warrior->GetMesh() ? Warrior->GetMesh()->GetSkeletalMeshAsset() : nullptr;
            const auto* WarriorAttack = LoadObject<UUnitAttackDataAsset>(nullptr,
                TEXT("/Game/Blueprints/Enemy/Units/Warrior_Base/AttackData/DA_Warrior_Attack1.DA_Warrior_Attack1"));
            Montage = WarriorAttack ? WarriorAttack->Motion : nullptr;
            if (!Test.TestNotNull(TEXT("The saved Warrior skeletal mesh is available"), WarriorMesh)
                || !Test.TestNotNull(TEXT("The saved Warrior attack montage is available"), Montage)) return false;

            Mesh = Enemy->GetMesh();
            Mesh->SetSkeletalMeshAsset(WarriorMesh);
            Mesh->SetAnimInstanceClass(UCharacterAnimInstance::StaticClass());
            Anim = Cast<UCharacterAnimInstance>(Mesh->GetAnimInstance());
            if (!Test.TestNotNull(TEXT("The skeletal mesh initializes a real native AnimInstance"), Anim)) return false;

            const FName HitBoxName(TEXT("FixtureMelee"));
            HitBox = NewObject<UBoxComponent>(Enemy, HitBoxName, RF_Transient);
            Enemy->AddInstanceComponent(HitBox);
            HitBox->SetupAttachment(Mesh);
            HitBox->SetGenerateOverlapEvents(false);
            HitBox->RegisterComponent();

            // Configure the existing reflected enemy data as a Blueprint would.
            const auto* ColliderProperty = FindFProperty<FMapProperty>(ACharacterBase::StaticClass(), TEXT("_meleeColliders"));
            const auto* AttackProperty = FindFProperty<FArrayProperty>(ACharacterBase::StaticClass(), TEXT("_meleeAttackDatas"));
            const auto* AttackElement = AttackProperty ? CastField<FObjectPropertyBase>(AttackProperty->Inner) : nullptr;
            if (!Test.TestNotNull(TEXT("The melee collider map is reflected"), ColliderProperty)
                || !Test.TestNotNull(TEXT("The attack array has object elements"), AttackElement)) return false;
            UShapeComponent* Collider = HitBox;
            FScriptMapHelper Colliders(ColliderProperty, ColliderProperty->ContainerPtrToValuePtr<void>(Enemy));
            Colliders.AddPair(&HitBoxName, &Collider);
            Enemy->InitMeleeColliders();

            AttackData = NewObject<UUnitAttackDataAsset>(Enemy, NAME_None, RF_Transient);
            AttackData->Motion = Montage;
            AttackData->ActiveColliders.Add(HitBoxName);
            FScriptArrayHelper Attacks(AttackProperty, AttackProperty->ContainerPtrToValuePtr<void>(Enemy));
            Attacks.EmptyValues();
            AttackElement->SetObjectPropertyValue(Attacks.GetRawPtr(Attacks.AddValue()), AttackData);
            return true;
        }

        FAnimMontageInstance* StartAttack(FAutomationTestBase& Test)
        {
            if (!Test.TestTrue(TEXT("The public melee entry point starts playback"), Enemy->AttackMelee())) return nullptr;
            FAnimMontageInstance* Instance = Anim->GetActiveInstanceForMontage(Montage);
            if (!Test.TestNotNull(TEXT("UE created an active montage instance"), Instance)) return nullptr;
            Test.TestTrue(TEXT("The action owns a lock"), Enemy->GetStateComponent()->IsActing());
            Test.TestTrue(TEXT("The playback has an action ID"), Enemy->GetActiveMontageActionId() != 0);
            return Instance;
        }
    };
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEnemyMontageFailedPlaybackTest, "SGA.AI.ActionMontage.FailedPlaybackReleasesLock",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// 실패한 재생과 뒤늦은 종료 콜백이 다음 공격을 막거나 중단시키지 않는지 검사한다.
bool FEnemyMontageFailedPlaybackTest::RunTest(const FString& Parameters)
{
    EnemyMontageActionTests::FFixture Fixture;
    if (!Fixture.Initialize(*this)) return false;

    Fixture.Mesh->SetAnimInstanceClass(nullptr);
    TestFalse(TEXT("Melee fails without the required AnimInstance"), Fixture.Enemy->AttackMelee());
    TestFalse(TEXT("Missing AnimInstance rolls back the lock"), Fixture.Enemy->GetStateComponent()->IsActing());
    TestEqual(TEXT("Missing AnimInstance rolls back the action ID"), Fixture.Enemy->GetActiveMontageActionId(), 0u);

    Fixture.Mesh->SetAnimInstanceClass(UCharacterAnimInstance::StaticClass());
    Fixture.Anim = Cast<UCharacterAnimInstance>(Fixture.Mesh->GetAnimInstance());
    if (!TestNotNull(TEXT("The native AnimInstance is restored"), Fixture.Anim)
        || !TestTrue(TEXT("An unrelated montage starts through UE playback"), Fixture.Anim->Montage_Play(Fixture.Montage) > 0.f)) return false;

    UAnimMontage* InvalidMontage = NewObject<UAnimMontage>(Fixture.Enemy, NAME_None, RF_Transient);
    InvalidMontage->SetSkeleton(Fixture.Montage->GetSkeleton());
    TestEqual(TEXT("The invalid montage has zero playback length"), InvalidMontage->GetPlayLength(), 0.f);
    Fixture.AttackData->Motion = InvalidMontage;
    TestFalse(TEXT("Melee reports the real UE montage play failure"), Fixture.Enemy->AttackMelee());
    TestFalse(TEXT("Playback failure releases the action lock"), Fixture.Enemy->GetStateComponent()->IsActing());
    TestEqual(TEXT("Playback failure leaves no active action"), Fixture.Enemy->GetActiveMontageActionId(), 0u);
    TestNull(TEXT("Failed playback does not commit attack data"), Fixture.Enemy->GetCurAttackData());
    Fixture.Enemy->ActivateMeleeColision();
    TestTrue(TEXT("Failed playback does not arm the hitbox"), Fixture.HitBox->GetCollisionEnabled() == ECollisionEnabled::NoCollision);
    TestTrue(TEXT("Rollback preserves unrelated active playback"), Fixture.Anim->Montage_IsPlaying(Fixture.Montage));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEnemyMontageCompletionTest, "SGA.AI.ActionMontage.CompletionInterruptionAndRestart",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEnemyMontageCompletionTest::RunTest(const FString& Parameters)
{
    EnemyMontageActionTests::FFixture Fixture;
    if (!Fixture.Initialize(*this)) return false;
    FAnimMontageInstance* First = Fixture.StartAttack(*this);
    if (!First) return false;
    const uint32 FirstAction = Fixture.Enemy->GetActiveMontageActionId();
    Fixture.Enemy->ActivateMeleeColision();
    TestTrue(TEXT("The successful attack arms its selected hitbox"), Fixture.HitBox->GetCollisionEnabled() == ECollisionEnabled::QueryOnly);

    FAlphaBlendArgs NormalBlend;
    NormalBlend.BlendTime = .25f;
    First->Stop(FAlphaBlend(NormalBlend), false);
    Fixture.Anim->DispatchQueuedAnimEvents();
    TestTrue(TEXT("Normal blending-out keeps the lock until completion"), Fixture.Enemy->GetStateComponent()->IsActing());
    // UE can invalidate the montage during animation update and defer its end delegate until after the actor tick.
    Fixture.Anim->UpdateAnimation(.001f, false);
    First->Terminate();
    TestFalse(TEXT("The terminated instance is invalid before event dispatch"), First->IsValid());
    TestTrue(TEXT("The engine end event is still queued"), Fixture.Enemy->GetStateComponent()->IsActing());
    Fixture.Enemy->Tick(0.f);
    TestTrue(TEXT("Actor tick waits for the queued end event"), Fixture.Enemy->GetStateComponent()->IsActing());
    Fixture.Anim->DispatchQueuedAnimEvents();
    TestFalse(TEXT("The actual montage end delegate releases the lock"), Fixture.Enemy->GetStateComponent()->IsActing());
    TestTrue(TEXT("The finished action reports success"), Fixture.Enemy->GetMontageActionResult(FirstAction) == EEnemyMontageActionResult::Succeeded);
    TestTrue(TEXT("The finished action disables its hitbox"), Fixture.HitBox->GetCollisionEnabled() == ECollisionEnabled::NoCollision);

    if (!Fixture.StartAttack(*this)) return false;
    const uint32 SecondAction = Fixture.Enemy->GetActiveMontageActionId();
    TestTrue(TEXT("Restarting the same montage creates a new action ID"), SecondAction != FirstAction);
    Fixture.Enemy->ActivateMeleeColision();
    Fixture.Anim->Montage_Stop(0.f, Fixture.Montage);
    Fixture.Anim->DispatchQueuedAnimEvents();
    TestFalse(TEXT("Engine interruption releases the action lock"), Fixture.Enemy->GetStateComponent()->IsActing());
    TestTrue(TEXT("The interrupted action reports interruption"), Fixture.Enemy->GetMontageActionResult(SecondAction) == EEnemyMontageActionResult::Interrupted);
    TestTrue(TEXT("Engine interruption disables its hitbox"), Fixture.HitBox->GetCollisionEnabled() == ECollisionEnabled::NoCollision);
    return Fixture.StartAttack(*this) != nullptr;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEnemyMontageStaleCallbackTest, "SGA.AI.ActionMontage.StalePlaybackCannotFinishNewAction",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEnemyMontageStaleCallbackTest::RunTest(const FString& Parameters)
{
    EnemyMontageActionTests::FFixture Fixture;
    if (!Fixture.Initialize(*this)) return false;
    FAnimMontageInstance* First = Fixture.StartAttack(*this);
    if (!First) return false;
    const uint32 FirstAction = Fixture.Enemy->GetActiveMontageActionId();
    const int32 FirstInstance = First->GetInstanceID();
    const FOnMontageEnded LateEnd = First->OnMontageEnded;
    if (!TestTrue(TEXT("The engine instance holds the action end delegate"), LateEnd.IsBound())) return false;
    Fixture.Enemy->CancelMontageAction(FirstAction);

    FAnimMontageInstance* Second = Fixture.StartAttack(*this);
    if (!Second) return false;
    const uint32 SecondAction = Fixture.Enemy->GetActiveMontageActionId();
    const int32 SecondInstance = Second->GetInstanceID();
    TestTrue(TEXT("Replaying the asset creates a distinct instance ID"), SecondInstance != FirstInstance);
    int32 EffectCalls = 0;
    Fixture.Enemy->_reservedFunction.BindLambda([&EffectCalls] { ++EffectCalls; });
    Fixture.Enemy->ActivateMeleeColision();

    LateEnd.ExecuteIfBound(Fixture.Montage, false);
    UAN_AttackEnd* End = NewObject<UAN_AttackEnd>(Fixture.Enemy);
    UAN_CallFunction* Call = NewObject<UAN_CallFunction>(Fixture.Enemy);
    FAnimNotifyEventReference OldEvent;
    OldEvent.AddContextData<UE::Anim::FAnimNotifyMontageInstanceContext>(FirstInstance);
    Call->Notify(Fixture.Mesh, Fixture.Montage, OldEvent);
    End->Notify(Fixture.Mesh, Fixture.Montage, OldEvent);
    FBranchingPointNotifyPayload OldBranch(Fixture.Mesh, Fixture.Montage, nullptr, FirstInstance);
    End->BranchingPointNotify(OldBranch);
    TestEqual(TEXT("Old effects cannot execute the current reserved effect"), EffectCalls, 0);
    TestEqual(TEXT("Old callbacks cannot change the current action ID"), Fixture.Enemy->GetActiveMontageActionId(), SecondAction);
    TestTrue(TEXT("Old callbacks leave the current action locked"), Fixture.Enemy->GetStateComponent()->IsActing());
    TestTrue(TEXT("Old callbacks leave the current hitbox enabled"), Fixture.HitBox->GetCollisionEnabled() == ECollisionEnabled::QueryOnly);
    TestTrue(TEXT("Old callbacks leave the current reserved effect bound"), Fixture.Enemy->_reservedFunction.IsBound());

    FAnimNotifyEventReference CurrentEvent;
    CurrentEvent.AddContextData<UE::Anim::FAnimNotifyMontageInstanceContext>(SecondInstance);
    Call->Notify(Fixture.Mesh, Fixture.Montage, CurrentEvent);
    End->Notify(Fixture.Mesh, Fixture.Montage, CurrentEvent);
    TestEqual(TEXT("The current authored effect still executes"), EffectCalls, 1);
    TestFalse(TEXT("The current authored end notify releases the lock"), Fixture.Enemy->GetStateComponent()->IsActing());
    TestTrue(TEXT("The current authored end notify reports success"), Fixture.Enemy->GetMontageActionResult(SecondAction) == EEnemyMontageActionResult::Succeeded);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEnemyMontageBurrowTest, "SGA.AI.ActionMontage.BurrowHandoffAndPoolCleanup",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEnemyMontageBurrowTest::RunTest(const FString& Parameters)
{
    EnemyMontageActionTests::FFixture Fixture;
    if (!Fixture.Initialize(*this)) return false;
    UCharacterMovementComponent* Movement = Fixture.Enemy->GetCharacterMovement();
    Movement->SetMovementMode(MOVE_Walking);
    const float OriginalGravity = Movement->GravityScale;
    FAnimMontageInstance* Entry = Fixture.StartAttack(*this);
    if (!Entry) return false;
    const uint32 FirstAction = Fixture.Enemy->GetActiveMontageActionId();

    // Exercise the actual handoff without the unrelated navmesh selection step.
    Fixture.Enemy->BurrowIn();
    TestTrue(TEXT("Burrow entry hides the enemy"), Fixture.Enemy->IsHidden());
    TestFalse(TEXT("Burrow entry disables collision"), Fixture.Enemy->GetActorEnableCollision());
    Entry->Terminate();
    Fixture.Anim->DispatchQueuedAnimEvents();
    TestTrue(TEXT("The entry montage ending does not finish the underground action"),
        Fixture.Enemy->GetMontageActionResult(FirstAction) == EEnemyMontageActionResult::Running);

    Fixture.Enemy->UnitDeactivate();
    TestTrue(TEXT("Pooling interrupts the underground action"),
        Fixture.Enemy->GetMontageActionResult(FirstAction) == EEnemyMontageActionResult::Interrupted);
    TestFalse(TEXT("Pooling releases the lock during the timer wait"), Fixture.Enemy->GetStateComponent()->IsActing());
    const FVector PooledLocation(123, 456, 789);
    Fixture.Enemy->SetActorLocation(PooledLocation);
    Fixture.Enemy->BurrowOut(); // Simulate a delayed timer callback after deactivation.
    TestTrue(TEXT("The delayed exit cannot move the pooled pawn"), Fixture.Enemy->GetActorLocation().Equals(PooledLocation));
    TestTrue(TEXT("The delayed exit cannot show the pooled pawn"), Fixture.Enemy->IsHidden());
    TestFalse(TEXT("The delayed exit cannot re-enable pooled collision"), Fixture.Enemy->GetActorEnableCollision());

    Fixture.Enemy->UnitActivate();
    if (!Fixture.StartAttack(*this)) return false;
    const uint32 SecondAction = Fixture.Enemy->GetActiveMontageActionId();
    const FVector BeforeFailedExit = Fixture.Enemy->GetActorLocation();
    const EMovementMode ModeBeforeFailedExit = Movement->MovementMode;
    Fixture.Enemy->BurrowIn();
    Fixture.Enemy->BurrowOut(); // The native fixture has no exit montage assigned.
    TestFalse(TEXT("A missing exit montage releases the action lock"), Fixture.Enemy->GetStateComponent()->IsActing());
    TestTrue(TEXT("A missing exit montage reports interruption"),
        Fixture.Enemy->GetMontageActionResult(SecondAction) == EEnemyMontageActionResult::Interrupted);
    TestFalse(TEXT("The exit attempt restores visibility"), Fixture.Enemy->IsHidden());
    TestTrue(TEXT("The exit attempt restores collision"), Fixture.Enemy->GetActorEnableCollision());
    TestEqual(TEXT("The exit attempt restores gravity"), Movement->GravityScale, OriginalGravity);
    TestTrue(TEXT("The exit attempt restores the previous movement mode"), Movement->MovementMode == ModeBeforeFailedExit);
    TestTrue(TEXT("A failed exit does not move the pawn"), Fixture.Enemy->GetActorLocation().Equals(BeforeFailedExit));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEnemyBurrowCooldownTest, "SGA.AI.ActionMontage.BurrowCooldownExpiryAndReuse",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEnemyBurrowCooldownTest::RunTest(const FString& Parameters)
{
    const TSharedRef<EnemyMontageActionTests::FFixture> Fixture = MakeShared<EnemyMontageActionTests::FFixture>();
    if (!Fixture->Initialize(*this)) return false;

    AActor* Target = Fixture->World->SpawnActor<AActor>();
    const auto* ExitMontage = FindFProperty<FObjectPropertyBase>(AEnemy_Standard::StaticClass(), TEXT("_burrowOut_Animation"));
    const auto* Cooldown = FindFProperty<FFloatProperty>(AEnemy_Standard::StaticClass(), TEXT("_burrowCoolDown"));
    if (!TestNotNull(TEXT("A target exists for the readiness checks"), Target)
        || !TestNotNull(TEXT("The exit montage property is reflected"), ExitMontage)
        || !TestNotNull(TEXT("The cooldown property is reflected"), Cooldown)) return false;
    ExitMontage->SetObjectPropertyValue_InContainer(Fixture->Enemy, Fixture->Montage);
    Cooldown->SetPropertyValue_InContainer(Fixture->Enemy, 1.f);
    Fixture->World->GetTimerManager().Tick(0.f);

    const auto CompleteBurrow = [this, Fixture, Target]()
    {
        FAnimMontageInstance* Entry = Fixture->StartAttack(*this);
        if (!Entry) return false;
        const uint32 ActionId = Fixture->Enemy->GetActiveMontageActionId();
        Fixture->Enemy->BurrowIn();
        TestFalse(TEXT("The underground phase is unavailable for another burrow"), Fixture->Enemy->CheckAbleTryFar(Target));
        // Use the saved montage for both phases and drive the handoff without a navmesh query.
        Entry->Terminate();
        Fixture->Anim->DispatchQueuedAnimEvents();
        Fixture->Enemy->BurrowOut();
        FAnimMontageInstance* Exit = Fixture->Anim->GetActiveInstanceForMontage(Fixture->Montage);
        if (!TestNotNull(TEXT("A real exit montage starts"), Exit)) return false;
        TestFalse(TEXT("A successful exit restores visibility"), Fixture->Enemy->IsHidden());
        Exit->Terminate();
        Fixture->Anim->DispatchQueuedAnimEvents();
        return TestTrue(TEXT("The burrow action completes successfully"),
            Fixture->Enemy->GetMontageActionResult(ActionId) == EEnemyMontageActionResult::Succeeded);
    };

    TestTrue(TEXT("A new pawn has no burrow cooldown"), Fixture->Enemy->CheckAbleTryFar(Target));
    if (!CompleteBurrow()) return false;
    TestFalse(TEXT("Successful emergence starts a cooldown"), Fixture->Enemy->CheckAbleTryFar(Target));

    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Fixture, Target, CompleteBurrow, Cooldown]
    {
        FTimerManager& Timers = Fixture->World->GetTimerManager();
        if (Timers.HasBeenTickedThisFrame()) return false;
        Timers.Tick(1.01f);
        TestTrue(TEXT("The ability is available after its timer expires"), Fixture->Enemy->CheckAbleTryFar(Target));
        if (!CompleteBurrow()) return true;
        TestFalse(TEXT("Another successful exit starts its own cooldown"), Fixture->Enemy->CheckAbleTryFar(Target));

        Fixture->Enemy->UnitDeactivate();
        TestFalse(TEXT("A pooled pawn cannot burrow"), Fixture->Enemy->CheckAbleTryFar(Target));
        Fixture->Enemy->UnitActivate();
        TestTrue(TEXT("A reused pawn starts without its previous cooldown"), Fixture->Enemy->CheckAbleTryFar(Target));

        Cooldown->SetPropertyValue_InContainer(Fixture->Enemy, 0.f);
        if (!CompleteBurrow()) return true;
        TestTrue(TEXT("A zero cooldown leaves the completed ability available"), Fixture->Enemy->CheckAbleTryFar(Target));
        return true;
    }));
    return true;
}
#endif
