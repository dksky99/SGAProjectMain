#include "CoreMinimal.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "AITypes.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Misc/AutomationTest.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "TimerManager.h"
#include "UObject/Package.h"
#include "UObject/Script.h"
#include "UObject/UnrealType.h"
#include "../../../SGAProjectMain/CGameInstance.h"
#include "../../../SGAProjectMain/Character/CharacterAnimInstance.h"
#include "../../../SGAProjectMain/Character/CharacterStateComponent.h"
#include "../../../SGAProjectMain/Character/Enemy/EnemySquad.h"
#include "../../../SGAProjectMain/Character/Enemy/Units/Enemy_Warrior.h"
#include "../../../SGAProjectMain/Controller/EnemyController.h"
#include "../../../SGAProjectMain/Data/UnitAttackDataAsset.h"

namespace EnemyPoolLifecycleTests
{
    struct FFixture
    {
        UWorld* World = nullptr;
        AEnemySquad* Squad = nullptr;
        AEnemy_Warrior* Warrior = nullptr;
        AEnemy* Corpse = nullptr;
        AEnemyController* WarriorController = nullptr;

        ~FFixture()
        {
            if (IsValid(Warrior))
            {
                Warrior->CancelMontageAction(Warrior->GetActiveMontageActionId());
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
                .CreatePhysicsScene(true).CreateNavigation(false).CreateAISystem(true)
                .ShouldSimulatePhysics(false).SetTransactional(false).CreateFXSystem(false);
            World = UWorld::CreateWorld(EWorldType::EditorPreview, false,
                MakeUniqueObjectName(GetTransientPackage(), UWorld::StaticClass(), TEXT("EnemyPoolLifecycle")),
                nullptr, true, ERHIFeatureLevel::Num, &Values);
            if (!Test.TestNotNull(TEXT("A preview world exists"), World)) return false;

            FActorSpawnParameters Spawn;
            Spawn.ObjectFlags |= RF_Transient;
            Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
            Squad = World->SpawnActor<AEnemySquad>(FVector::ZeroVector, FRotator::ZeroRotator, Spawn);
            Warrior = World->SpawnActor<AEnemy_Warrior>(FVector::ZeroVector, FRotator::ZeroRotator, Spawn);
            Corpse = World->SpawnActor<AEnemy>(FVector::ZeroVector, FRotator::ZeroRotator, Spawn);
            WarriorController = World->SpawnActor<AEnemyController>(FVector::ZeroVector, FRotator::ZeroRotator, Spawn);
            auto* CorpseController = World->SpawnActor<AEnemyController>(FVector::ZeroVector, FRotator::ZeroRotator, Spawn);
            if (!Test.TestNotNull(TEXT("A squad exists"), Squad) || !Test.TestNotNull(TEXT("A warrior exists"), Warrior)
                || !Test.TestNotNull(TEXT("A second enemy exists"), Corpse)
                || !Test.TestNotNull(TEXT("A warrior controller exists"), WarriorController)
                || !Test.TestNotNull(TEXT("A second enemy controller exists"), CorpseController)) return false;

            FProcessedUnitData UnitData;
            UnitData._partDatas.FindOrAdd(EBodyPart::Core).PartStats.AddDefaulted();
            UnitData._partDatas.FindOrAdd(EBodyPart::Head).PartStats.AddDefaulted();
            for (AEnemy* Unit : { static_cast<AEnemy*>(Warrior), Corpse })
            {
                Unit->AddToSquad(Squad);
                Unit->GetStatComponent()->InitData(&UnitData);
                // Bind component owners without starting unrelated map gameplay.
                for (UActorComponent* Component : { static_cast<UActorComponent*>(Unit->GetStateComponent()),
                    static_cast<UActorComponent*>(Unit->GetStatComponent()) })
                {
                    if (!Component->IsRegistered()) Component->RegisterComponent();
                    if (!Component->HasBegunPlay())
                    {
                        Component->RegisterAllComponentTickFunctions(true);
                        Component->BeginPlay();
                    }
                }
            }
            Warrior->SetOwnController(WarriorController);
            Corpse->SetOwnController(CorpseController);

            const UClass* WarriorClass = LoadClass<AEnemy>(nullptr,
                TEXT("/Game/Blueprints/Enemy/Units/Warrior_Base/BP_Warrior.BP_Warrior_C"));
            const AEnemy* DefaultWarrior = WarriorClass ? Cast<AEnemy>(WarriorClass->GetDefaultObject()) : nullptr;
            USkeletalMeshComponent* DefaultMesh = DefaultWarrior ? DefaultWarrior->GetMesh() : nullptr;
            auto* Physics = DefaultMesh ? DefaultMesh->GetPhysicsAsset() : nullptr;
            auto* Mesh = DefaultMesh ? DefaultMesh->GetSkeletalMeshAsset() : nullptr;
            if (!Physics)
            {
                Physics = LoadObject<UPhysicsAsset>(nullptr,
                    TEXT("/Game/PROJECTS/HELLDIVERS_2/CHARACTERS/TERMINIDS/WARRIOR/WARRIOR_PHYS1.WARRIOR_PHYS1"));
            }
            auto* AttackData = LoadObject<UUnitAttackDataAsset>(nullptr,
                TEXT("/Game/Blueprints/Enemy/Units/Warrior_Base/AttackData/DA_Warrior_Attack1.DA_Warrior_Attack1"));
            if (!Test.TestNotNull(TEXT("The saved Warrior skeletal mesh exists"), Mesh)
                || !Test.TestNotNull(TEXT("The saved Warrior physics asset exists"), Physics)
                || !Test.TestNotNull(TEXT("The saved Warrior montage exists"), AttackData ? AttackData->Motion : nullptr)) return false;

            Warrior->GetMesh()->SetSkeletalMeshAsset(Mesh);
            Warrior->GetMesh()->SetAnimInstanceClass(UCharacterAnimInstance::StaticClass());
            Corpse->GetMesh()->SetSkeletalMeshAsset(Mesh);
            // Ragdoll changes constraint settings. Isolate that mutable fixture data from the saved asset.
            Corpse->GetMesh()->SetPhysicsAsset(DuplicateObject<UPhysicsAsset>(Physics, Corpse->GetMesh()));
            Corpse->GetMesh()->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);

            const auto* AttackProperty = FindFProperty<FArrayProperty>(ACharacterBase::StaticClass(), TEXT("_meleeAttackDatas"));
            const auto* AttackElement = AttackProperty ? CastField<FObjectPropertyBase>(AttackProperty->Inner) : nullptr;
            if (!Test.TestNotNull(TEXT("The reflected attack data array exists"), AttackElement)) return false;
            FScriptArrayHelper Attacks(AttackProperty, AttackProperty->ContainerPtrToValuePtr<void>(Warrior));
            AttackElement->SetObjectPropertyValue(Attacks.GetRawPtr(Attacks.AddValue()), AttackData);
            World->GetTimerManager().Tick(0.f);
            return true;
        }
    };
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEnemyPoolLifecycleTest, "SGA.AI.Pool.ReuseClearsOldLifeAndPreservesCorpseDelay",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// 같은 적을 다시 꺼냈을 때 이전 상태와 타이머가 남지 않고 부위 파괴 연결이 유지되는지 확인한다.
bool FEnemyPoolLifecycleTest::RunTest(const FString& Parameters)
{
    const auto Fixture = MakeShared<EnemyPoolLifecycleTests::FFixture>();
    if (!Fixture->Initialize(*this)) return false;
    AEnemySquad* Squad = Fixture->Squad;
    AEnemy_Warrior* Warrior = Fixture->Warrior;
    AEnemy* Corpse = Fixture->Corpse;

    Squad->_unitPool.Add(Warrior);
    Squad->_unitPool.Add(Corpse);
    Squad->DeactivateAllUnits();
    TestEqual(TEXT("Only pooled pawns with available controllers are ready"), Squad->GetReadyUnitCount(), 2);
    TestEqual(TEXT("No pawn is deployed before the batch"), Squad->CheckActivateUnitCount(), 0);

    const FVector SpawnPoint(100, 200, 100);
    const FVector FirstOrder(1800, 200, 100);
    Squad->Command_Search(FirstOrder);
    Squad->BeginSpawnBatch();
    TestFalse(TEXT("A scheduled batch cannot be reserved a second time"), Squad->IsCallableSquad());
    TestFalse(TEXT("A squad cannot return during the delay before its first spawn"), Squad->CheckSquadReturn());
    if (!TestTrue(TEXT("The squad deploys the first pooled pawn"), Squad->TrySpawnPooledUnit(SpawnPoint))) return false;
    TestFalse(TEXT("The deployed pawn leaves the pool"), Warrior->IsInEnemyPool());
    TestTrue(TEXT("The pawn appears at the supplied spawn point"), Warrior->GetActorLocation().Equals(SpawnPoint));
    TestEqual(TEXT("The cached controller now possesses the deployed pawn"), Warrior->GetController(),
        static_cast<AController*>(Fixture->WarriorController));
    TestEqual(TEXT("The active count reports the deployed pawn"), Squad->CheckActivateUnitCount(), 1);
    TestFalse(TEXT("A squad cannot return between spawns in the same batch"), Squad->CheckSquadReturn());

    FUnitPartStat* Core = Warrior->GetStatComponent()->GetCoreStat();
    FUnitPartStatArrayWrapper* HeadData = Warrior->GetStatComponent()->GetPartData(EBodyPart::Head);
    if (!TestNotNull(TEXT("The pawn has core health"), Core)
        || !TestTrue(TEXT("The pawn has an authored head layer"), HeadData && HeadData->PartStats.IsValidIndex(0))) return false;
    FUnitPartStat* Head = &HeadData->PartStats[0];
    Core->_curHP = 20;
    Head->_curHP = 0;
    Fixture->WarriorController->RecieveTargetLoc(FVector(-1000, 200, 100));
    if (!TestTrue(TEXT("The first life starts a real attack montage"), Warrior->AttackMelee())) return false;
    const uint32 OldAction = Warrior->GetActiveMontageActionId();
    Warrior->_reservedFunction.BindLambda([] {});
    Warrior->AddHitted(Corpse);
    Warrior->GetCharacterMovement()->Launch(FVector(1000, 0, 500));

    Squad->ReturnUnitToPool(Warrior);
    TestTrue(TEXT("A living returned pawn becomes available"), Warrior->CanSpawnFromPool());
    TestTrue(TEXT("The pooled pawn is hidden"), Warrior->IsHidden());
    TestFalse(TEXT("The pooled pawn disables actor collision"), Warrior->GetActorEnableCollision());
    TestNull(TEXT("The pooled pawn drops its controller"), Warrior->GetController());
    TestTrue(TEXT("The owned attack was interrupted"), Warrior->GetMontageActionResult(OldAction) == EEnemyMontageActionResult::Interrupted);
    TestFalse(TEXT("Return removes the reserved animation effect"), Warrior->_reservedFunction.IsBound());
    TestFalse(TEXT("Return removes the attack overlap history"), Warrior->CheckHitted(Corpse));
    TestEqual(TEXT("The old controller's alert stack is cleared"), Fixture->WarriorController->GetAlertStack(), 0.f);
    TestFalse(TEXT("The old controller's location memory is cleared"),
        FAISystem::IsValidLocation(Fixture->WarriorController->GetTargetLoc()));

    const FVector NextOrder(2600, 500, 100);
    Squad->Command_Search(NextOrder);
    if (!TestTrue(TEXT("The same pawn can be reused"), Squad->TrySpawnPooledUnit(SpawnPoint))) return false;
    TestEqual(TEXT("The existing core health slot is restored in place"), Core->_curHP, static_cast<float>(Core->_partHP));
    TestEqual(TEXT("The existing part health slot is restored in place"), Head->_curHP, static_cast<float>(Head->_partHP));
    TestFalse(TEXT("A pending launch from the prior life cannot fire"), Warrior->GetCharacterMovement()->HandlePendingLaunch());
    TestTrue(TEXT("The new squad order is applied after the pawn resets"),
        Fixture->WarriorController->GetTargetLoc().Equals(NextOrder));

    // Trigger the native Warrior effect using the same delegate a part uses in gameplay.
    FScriptDelegate Bleeding;
    Bleeding.BindUFunction(Warrior, TEXT("Warrior_Bleeding"));
    Head->_onPartDestroyed.AddUnique(Bleeding);
    Core->_partHP = 400;
    Core->_curHP = 350.f;
    Head->_curHP = 0;
    {
        FEditorScriptExecutionGuard ScriptExecution;
        Head->_onPartDestroyed.Broadcast();
    }
    TestEqual(TEXT("Part destruction starts the real bleeding effect"), Core->_curHP, 200.f);
    Warrior->PlayHitReaction(.5f);
    TestTrue(TEXT("The legacy hit reaction has no montage action ID"), Warrior->GetActiveMontageActionId() == 0u);
    TestTrue(TEXT("The legacy hit reaction holds the action lock"), Warrior->GetStateComponent()->IsActing());
    Squad->ReturnUnitToPool(Warrior);
    TestFalse(TEXT("Pooling releases the legacy action lock"), Warrior->GetStateComponent()->IsActing());
    if (!TestTrue(TEXT("The pawn reuses the same slot after bleeding"), Squad->TrySpawnPooledUnit(SpawnPoint))
        || !TestTrue(TEXT("The new life starts another attack"), Warrior->AttackMelee())) return false;
    const uint32 NewAction = Warrior->GetActiveMontageActionId();
    TestTrue(TEXT("The new attack has a new action ID"), NewAction != OldAction);
    TestTrue(TEXT("Healing preserves the existing part delegate"), Head->_onPartDestroyed.IsBound());

    if (!TestTrue(TEXT("The second pawn deploys"), Squad->TrySpawnPooledUnit(SpawnPoint + FVector(400, 0, 0)))) return false;
    Corpse->GetStatComponent()->GetCoreStat()->_curHP = 0;
    Corpse->Dead();
    Squad->ReturnUnitToPool(Corpse);
    TestFalse(TEXT("A corpse is not prematurely returned by the squad"), Corpse->IsInEnemyPool());
    TestFalse(TEXT("A corpse slot is not ready during its recovery delay"), Corpse->CanSpawnFromPool());
    TestFalse(TEXT("A corpse stays visible during its recovery delay"), Corpse->IsHidden());
    Squad->EndSpawnBatch();

    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Fixture, NewAction, NextOrder]
    {
        FTimerManager& Timers = Fixture->World->GetTimerManager();
        if (Timers.HasBeenTickedThisFrame()) return false;
        Timers.Tick(1.1f);
        AEnemy_Warrior* ActiveWarrior = Fixture->Warrior;
        TestEqual(TEXT("A bleeding tick from the previous life cannot damage the reused pawn"),
            ActiveWarrior->GetStatComponent()->GetCoreStat()->_curHP, 400.f);
        TestEqual(TEXT("A legacy hit-recovery timer cannot cancel the new attack"),
            ActiveWarrior->GetActiveMontageActionId(), NewAction);
        ActiveWarrior->CancelMontageAction(NewAction);
        TestFalse(TEXT("An unresolved search order keeps a deployed squad in the field"), Fixture->Squad->CheckSquadReturn());
        ActiveWarrior->SetActorLocation(NextOrder);
        TestTrue(TEXT("A finished squad returns its living pawn"), Fixture->Squad->CheckSquadReturn());
        TestTrue(TEXT("The deployed living pawn becomes available"), ActiveWarrior->CanSpawnFromPool());
        TestFalse(TEXT("The finished squad leaves the corpse waiting"), Fixture->Corpse->CanSpawnFromPool());
        return true;
    }));

    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Fixture, SpawnPoint, NextOrder]
    {
        FTimerManager& Timers = Fixture->World->GetTimerManager();
        if (Timers.HasBeenTickedThisFrame()) return false;
        Timers.Tick(59.f);
        TestTrue(TEXT("The corpse enters the pool after its normal recovery delay"), Fixture->Corpse->CanSpawnFromPool());
        TestTrue(TEXT("The corpse restores its capsule as root before pooling"),
            Fixture->Corpse->GetRootComponent() == Fixture->Corpse->GetCapsuleComponent());
        TestEqual(TEXT("Both recovered slots are available"), Fixture->Squad->GetReadyUnitCount(), 2);
        Fixture->Squad->Command_Search(NextOrder);
        TestTrue(TEXT("The living slot deploys again"), Fixture->Squad->TrySpawnPooledUnit(SpawnPoint));
        TestTrue(TEXT("The former corpse slot deploys again"), Fixture->Squad->TrySpawnPooledUnit(SpawnPoint + FVector(400, 0, 0)));
        TestFalse(TEXT("The reused corpse has live core health"), Fixture->Corpse->GetStatComponent()->IsDead());
        return true;
    }));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBodyPartHitRegression, "SGA.Damage.BodyParts.CoreAndMissingTags",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FBodyPartHitRegression::RunTest(const FString& Parameters)
{
    EnemyPoolLifecycleTests::FFixture Fixture;
    if (!Fixture.Initialize(*this))
        return false;

    auto* Stat = Fixture.Warrior->GetStatComponent();
    auto* Core = Stat->GetCoreStat();
    if (!TestNotNull(TEXT("Core is initialized"), Core))
        return false;
    Core->_partHP = 100;
    Core->_curHP = 100.f;
    Core->_partInfluence = 1.f;

    auto* HitBox = NewObject<UCapsuleComponent>(Fixture.Warrior);
    HitBox->ComponentTags.Add(FName(TEXT("LeftArm")));
    FCDamageEvent Event;
    Event.ColComp = HitBox;
    Event.BaseDamage = 20;
    Event.DurabilityDamage = 20;
    Event.PenetrationLevel = 1;
    TestTrue(TEXT("A known tag with no part row falls back to Core"), Fixture.Warrior->ResolveHitPartStat(Event) == Core);

    float DisplayedRatio = -1.f;
    const FDelegateHandle Handle = Stat->_coreHpChanged.AddLambda([&DisplayedRatio](float Ratio) { DisplayedRatio = Ratio; });
    Stat->ProcessDamage(Core, &Event, EDamageType::Default);
    TestEqual(TEXT("A direct Core hit is applied once"), Core->_curHP, 80.f);
    TestTrue(TEXT("The UI receives normalized Core health"), FMath::IsNearlyEqual(DisplayedRatio, 0.8f));
    Stat->ChangeCoreHp(-0.25f);
    TestEqual(TEXT("Fractional damage is preserved"), Core->_curHP, 79.75f);
    Stat->_coreHpChanged.Remove(Handle);
    return true;
}
#endif
