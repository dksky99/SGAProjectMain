#include "CoreMinimal.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "TimerManager.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"
#include "../../../SGAProjectMain/CGameInstance.h"
#include "../../../SGAProjectMain/Character/Enemy/Enemy.h"
#include "../../../SGAProjectMain/Character/Enemy/EnemySquad.h"
#include "../../../SGAProjectMain/Character/Enemy/Squad/FactorySquadSpawner.h"
#include "../../../SGAProjectMain/Character/Enemy/Squad/ReinforceSquadSpawner.h"
#include "../../../SGAProjectMain/Controller/EnemyController.h"
#include "../../../SGAProjectMain/Game/EnemyReinforceManager.h"
#include "../../../SGAProjectMain/Game/EnemyGarrisonManager.h"
#include "../../../SGAProjectMain/Object/CDamageType.h"
#include "AITypes.h"

namespace EnemySpawnLimitTests
{
    bool AddPoolEntry(UObject& Owner, const FName PropertyName, AActor& Entry)
    {
        const auto* Array = FindFProperty<FArrayProperty>(Owner.GetClass(), PropertyName);
        const auto* Element = Array ? CastField<FObjectPropertyBase>(Array->Inner) : nullptr;
        if (!Element)
        {
            return false;
        }

        FScriptArrayHelper Entries(Array, Array->ContainerPtrToValuePtr<void>(&Owner));
        Element->SetObjectPropertyValue(Entries.GetRawPtr(Entries.AddValue()), &Entry);
        return true;
    }

    template<class TProperty>
    bool SetSetting(UObject& Owner, const FName PropertyName, typename TProperty::TCppType Value)
    {
        const auto* Property = FindFProperty<TProperty>(Owner.GetClass(), PropertyName);
        if (!Property)
        {
            return false;
        }
        Property->SetPropertyValue_InContainer(&Owner, Value);
        return true;
    }

    struct FFixture
    {
        UWorld* World = nullptr;
        AEnemySquad* Squad = nullptr;
        TArray<AEnemy*> Pawns;

        ~FFixture()
        {
            if (World)
            {
                World->DestroyWorld(false);
                GEngine->DestroyWorldContext(World);
            }
        }

        template<class TActor>
        TActor* Spawn(const FVector& Location = FVector::ZeroVector)
        {
            FActorSpawnParameters Params;
            Params.ObjectFlags |= RF_Transient;
            Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
            return World->SpawnActor<TActor>(Location, FRotator::ZeroRotator, Params);
        }

        bool Initialize(FAutomationTestBase& Test, int32 UnitCount)
        {
            if (!Test.TestNotNull(TEXT("An engine is available"), GEngine))
            {
                return false;
            }
            UWorld::InitializationValues Values;
            Values.AllowAudioPlayback(false).RequiresHitProxies(false)
                .CreatePhysicsScene(true).CreateNavigation(false).CreateAISystem(true)
                .ShouldSimulatePhysics(false).SetTransactional(false).CreateFXSystem(false);
            World = UWorld::CreateWorld(EWorldType::EditorPreview, false,
                MakeUniqueObjectName(GetTransientPackage(), UWorld::StaticClass(), TEXT("EnemySpawnLimitTest")),
                nullptr, true, ERHIFeatureLevel::Num, &Values);
            if (!Test.TestNotNull(TEXT("The preview world exists"), World))
            {
                return false;
            }

            GEngine->CreateNewWorldContext(EWorldType::EditorPreview).SetCurrentWorld(World);
            Squad = Spawn<AEnemySquad>();
            if (!Test.TestNotNull(TEXT("The native squad exists"), Squad))
            {
                return false;
            }

            for (int32 Index = 0; Index < UnitCount; ++Index)
            {
                AEnemy* Pawn = Spawn<AEnemy>();
                AEnemyController* Controller = Spawn<AEnemyController>();
                if (!Test.TestNotNull(TEXT("The pooled pawn exists"), Pawn)
                    || !Test.TestNotNull(TEXT("The pooled controller exists"), Controller)
                    || !Test.TestTrue(TEXT("The pawn has a cached controller"), Pawn->SetOwnController(Controller)))
                {
                    return false;
                }

                FProcessedUnitData UnitData;
                auto& Core = UnitData._partDatas.FindOrAdd(EBodyPart::Core).PartStats.AddDefaulted_GetRef();
                Core._partHP = 100;
                Core._curHP = 100;
                Pawn->GetStatComponent()->InitData(&UnitData);
                if (!Test.TestTrue(TEXT("The real squad pool contains the pawn"),
                    Pawn->AddToSquad(Squad) && AddPoolEntry(*Squad, TEXT("_unitPool"), *Pawn)))
                {
                    return false;
                }
                Squad->ReturnUnitToPool(Pawn);
                Pawns.Add(Pawn);
            }

            // Prime the timer manager before scheduling the first real timer.
            World->GetTimerManager().Tick(0.f);
            return Test.TestEqual(TEXT("The starting pool contains only ready pawns"), Squad->GetReadyUnitCount(), UnitCount);
        }
    };

    void QueueTimerStep(const TSharedRef<FFixture>& Fixture, float Seconds, TFunction<void()> Verify)
    {
        ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Fixture, Seconds, Verify = MoveTemp(Verify)]
        {
            FTimerManager& Timers = Fixture->World->GetTimerManager();
            if (Timers.HasBeenTickedThisFrame())
            {
                return false;
            }

            // Advance timers on separate engine frames without simulating level movement.
            Timers.Tick(Seconds);
            Verify();
            return true;
        }));
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEnemyFactorySpawnLimitTest, "SGA.AI.Pool.FactorySpawnLimit",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// 공장과 증원 배치의 생성 상한 및 실제 생성 결과에 따른 횟수 처리를 검증한다.
bool FEnemyFactorySpawnLimitTest::RunTest(const FString& Parameters)
{
    using namespace EnemySpawnLimitTests;
    const TSharedRef<FFixture> Fixture = MakeShared<FFixture>();
    if (!Fixture->Initialize(*this, 6)) return false;

    const FVector SpawnPoint(100, 200, 300);
    auto* Factory = Fixture->Spawn<AFactorySquadSpawner>(SpawnPoint);
    if (!TestNotNull(TEXT("The native factory exists"), Factory)
        || !TestTrue(TEXT("The test uses a fixed interval and short cooldown"),
            SetSetting<FDoubleProperty>(*Factory, TEXT("_minSpawnInterval"), 1.0)
            && SetSetting<FDoubleProperty>(*Factory, TEXT("_maxSpawnInterval"), 1.0)
            && SetSetting<FFloatProperty>(*Factory, TEXT("_spawnerCoolTime"), 5.f)))
    {
        return false;
    }
    Factory->ActivateSpawner(Fixture->Squad);
    Factory->SpawnUnits();
    Factory->SpawnUnits();
    TestEqual(TEXT("A second request cannot overlap the active wave"), Fixture->Squad->CheckActivateUnitCount(), 1);
    TestEqual(TEXT("A radius-zero factory uses its authored position without a NavMesh"),
        Fixture->Pawns[0]->GetActorLocation(), SpawnPoint);

    QueueTimerStep(Fixture, 1.1f, [this, Fixture]
    {
        TestEqual(TEXT("The next timer spawns a second unit"), Fixture->Squad->CheckActivateUnitCount(), 2);
    });
    QueueTimerStep(Fixture, 1.1f, [this, Fixture]
    {
        TestEqual(TEXT("The following timer spawns a third unit"), Fixture->Squad->CheckActivateUnitCount(), 3);
    });
    QueueTimerStep(Fixture, 1.1f, [this, Fixture, Factory]
    {
        TestEqual(TEXT("The default factory wave stops at four units"), Fixture->Squad->CheckActivateUnitCount(), 4);
        TestEqual(TEXT("Two unused units remain in the pool"), Fixture->Squad->GetReadyUnitCount(), 2);
        TestFalse(TEXT("A successful wave starts the factory cooldown"), Factory->IsSpawnerReady());
        Factory->SpawnUnits();
        TestEqual(TEXT("The cooldown rejects another wave"), Fixture->Squad->CheckActivateUnitCount(), 4);
    });
    QueueTimerStep(Fixture, 5.1f, [this, Fixture, Factory]
    {
        TestTrue(TEXT("Cooldown expiry makes the factory ready"), Factory->IsSpawnerReady());
        Factory->SpawnUnits();
        TestEqual(TEXT("A new wave starts with a fresh budget"), Fixture->Squad->CheckActivateUnitCount(), 5);
    });
    QueueTimerStep(Fixture, 1.1f, [this, Fixture]
    {
        TestEqual(TEXT("A small remaining pool bounds the second wave"), Fixture->Squad->CheckActivateUnitCount(), 6);
    });
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEnemyReinforceSpawnReservationTest, "SGA.AI.Pool.ReinforceSpawnReservation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEnemyReinforceSpawnReservationTest::RunTest(const FString& Parameters)
{
    using namespace EnemySpawnLimitTests;
    const TSharedRef<FFixture> Fixture = MakeShared<FFixture>();
    if (!Fixture->Initialize(*this, 2)) return false;

    auto* Spawner = Fixture->Spawn<AReinforceSquadSpawner>();
    auto* CompetingSpawner = Fixture->Spawn<AReinforceSquadSpawner>();
    if (!TestNotNull(TEXT("The native reinforcement spawner exists"), Spawner)
        || !TestNotNull(TEXT("A second reinforcement spawner exists"), CompetingSpawner)
        || !TestTrue(TEXT("The test uses a fixed between-unit interval"),
            SetSetting<FDoubleProperty>(*Spawner, TEXT("_minSpawnInterval"), 1.0)
            && SetSetting<FDoubleProperty>(*Spawner, TEXT("_maxSpawnInterval"), 1.0)))
    {
        return false;
    }

    const FVector Deployment(100, 200, 300);
    TestTrue(TEXT("The initial batch is accepted"), Spawner->TryActivateDeployment(Fixture->Squad, Deployment));
    TestFalse(TEXT("The warm-up reserves the squad"), Fixture->Squad->IsCallableSquad());
    TestFalse(TEXT("An empty warm-up squad cannot return early"), Fixture->Squad->CheckSquadReturn());
    TestFalse(TEXT("A second spawner cannot reserve the same squad"),
        CompetingSpawner->TryActivateDeployment(Fixture->Squad, Deployment * 2.f));
    TestFalse(TEXT("An active spawner cannot move its pending batch"),
        Spawner->TryActivateDeployment(Fixture->Squad, Deployment * 2.f));
    TestEqual(TEXT("The rejected activation kept the origin"), Spawner->GetActorLocation(), Deployment);

    QueueTimerStep(Fixture, 3.1f, [this, Fixture, Spawner]
    {
        TestTrue(TEXT("Missing navigation keeps a bounded reservation"), Spawner->IsActivatedSpawner());
        TestEqual(TEXT("No units activate at a raw off-nav location"), Fixture->Squad->CheckActivateUnitCount(), 0);
    });
    QueueTimerStep(Fixture, 12.f, [this, Fixture, Spawner, CompetingSpawner, Deployment]
    {
        TestFalse(TEXT("The timeout releases the spawner"), Spawner->IsActivatedSpawner());
        TestTrue(TEXT("The timeout releases the squad"), Fixture->Squad->IsCallableSquad());
        TestTrue(TEXT("The same squad can be reserved again"), CompetingSpawner->TryActivateDeployment(Fixture->Squad, Deployment));
        CompetingSpawner->Destroy();
        TestTrue(TEXT("Destroying a pending spawner releases its assignment"), Fixture->Squad->IsCallableSquad());
    });

    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEnemyReinforceChargeTest, "SGA.AI.Pool.ReinforceChargeRecovery",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEnemyReinforceChargeTest::RunTest(const FString& Parameters)
{
    using namespace EnemySpawnLimitTests;
    const TSharedRef<FFixture> Fixture = MakeShared<FFixture>();
    if (!Fixture->Initialize(*this, 1)) return false;

    auto* Manager = Fixture->Spawn<AEnemyReinforceManager>();
    auto* Spawner = Fixture->Spawn<AReinforceSquadSpawner>();
    if (!TestNotNull(TEXT("The native reinforcement manager exists"), Manager)
        || !TestNotNull(TEXT("The native reinforcement spawner exists"), Spawner)
        || !TestTrue(TEXT("The test sets up a dispatchable squad with short timers"),
            AddPoolEntry(*Manager, TEXT("_squadPool"), *Fixture->Squad)
            && AddPoolEntry(*Manager, TEXT("_spawnerPool"), *Spawner)
            && SetSetting<FFloatProperty>(*Manager, TEXT("_nextReinforceCallTime"), 1.f)
            && SetSetting<FFloatProperty>(*Manager, TEXT("_countAddTime"), 6.f)))
    {
        return false;
    }

    const FVector Origin(100, 0, 100);
    const FVector Goal(1000, 0, 100);
    if (!TestTrue(TEXT("Configure one charge and a long recharge to distinguish a refund"),
        SetSetting<FIntProperty>(*Manager, TEXT("_maxCallAbleCount"), 1)
        && SetSetting<FFloatProperty>(*Manager, TEXT("_countAddTime"), 180.f)))
    {
        return false;
    }
    TestFalse(TEXT("An invalid position is rejected"), Manager->TryReinforceCall(FAISystem::InvalidLocation, Goal));
    TestTrue(TEXT("A rejected request leaves the charge usable"), Manager->IsCallable());
    TestTrue(TEXT("The accepted deployment spends a charge"), Manager->TryReinforceCall(Origin, Goal));
    TestFalse(TEXT("The same outstanding request holds the reservation"), Manager->TryReinforceCall(Origin, Goal));
    QueueTimerStep(Fixture, 1.1f, [this, Manager]
    {
        TestFalse(TEXT("The finished inter-call delay does not refund an outstanding request"), Manager->IsCallable());
    });
    QueueTimerStep(Fixture, 14.f, [this, Manager, Spawner, Origin, Goal]
    {
        TestTrue(TEXT("A zero-unit timeout refunds the charge before its normal recharge"), Manager->IsCallable());
        TestTrue(TEXT("A mission call can use the released squad"), Manager->TryMissionCall(Origin, Goal));
        Spawner->DeactivateSpawner();
        TestTrue(TEXT("A mission deployment never spends a normal charge"), Manager->IsCallable());
        TestTrue(TEXT("The refunded normal charge can be spent again"), Manager->TryReinforceCall(Origin, Goal));
        Spawner->DeactivateSpawner();
        Spawner->DeactivateSpawner();
    });
    QueueTimerStep(Fixture, 1.1f, [this, Manager]
    {
        TestTrue(TEXT("Explicit cancellation before the first spawn also refunds the charge"), Manager->IsCallable());
    });

    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEnemyGarrisonFactoriesTest, "SGA.AI.Pool.GarrisonFactories",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEnemyGarrisonFactoriesTest::RunTest(const FString& Parameters)
{
    using namespace EnemySpawnLimitTests;
    const TSharedRef<FFixture> Fixture = MakeShared<FFixture>();
    if (!Fixture->Initialize(*this, 1)) return false;

    auto* Manager = Fixture->Spawn<AEnemyGarrisonManager>();
    auto* FactoryA = Fixture->Spawn<AFactorySquadSpawner>();
    auto* FactoryB = Fixture->Spawn<AFactorySquadSpawner>();
    auto* Rally = Fixture->Spawn<AActor>();
    if (!Manager || !FactoryA || !FactoryB || !Rally)
    {
        AddError(TEXT("Could not create garrison fixtures"));
        return false;
    }

    Manager->_garrisonDatas.AddDefaulted();
    auto& Row = Manager->_garrisonDatas.AddDefaulted_GetRef();
    Row.Squad = Fixture->Squad;
    Row.RellyPoint = Rally;
    Row.Spawners = {FactoryA, nullptr, FactoryA, FactoryB};
    Manager->InitGarrison();
    TestEqual(TEXT("Missing references and duplicate factories do not count"), Manager->RemainingFactories[1], 2);
    TestEqual(TEXT("A row without a squad stays unregistered"), Manager->RemainingFactories[0], 0);
    Manager->CheckFactoryDestroyed(nullptr);
    TestEqual(TEXT("An unknown event does not count"), Manager->RemainingFactories[1], 2);

    FCDamageEvent Damage;
    Damage.DemolitionDamage = 39;
    static_cast<AActor*>(FactoryA)->TakeDamage(1.f, Damage, nullptr, nullptr);
    TestFalse(TEXT("Damage without a component uses the outside threshold"), FactoryA->IsFactoryDestroyed());
    Damage.DemolitionDamage = 40;
    static_cast<AActor*>(FactoryA)->TakeDamage(1.f, Damage, nullptr, nullptr);
    TestTrue(TEXT("The first factory is destroyed"), FactoryA->IsFactoryDestroyed());
    TestEqual(TEXT("The other factory still prevents completion"), Manager->RemainingFactories[1], 1);
    static_cast<AActor*>(FactoryA)->TakeDamage(1.f, Damage, nullptr, nullptr);
    Manager->CheckFactoryDestroyed(FactoryA);
    TestEqual(TEXT("A repeated event cannot count twice"), Manager->RemainingFactories[1], 1);
    static_cast<AActor*>(FactoryB)->TakeDamage(1.f, Damage, nullptr, nullptr);
    TestEqual(TEXT("Destroying the last registered factory clears the row"), Manager->RemainingFactories[1], 0);
    return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
