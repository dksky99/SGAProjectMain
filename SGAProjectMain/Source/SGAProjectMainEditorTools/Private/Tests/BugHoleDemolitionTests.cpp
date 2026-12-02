#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "../../../SGAProjectMain/Character/Enemy/Squad/FactorySquadSpawner.h"
#include "../../../SGAProjectMain/Data/GunProjectileDataAsset.h"
#include "../../../SGAProjectMain/Gun/GunBulletBase.h"
#include "Components/SphereComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/ProjectileMovementComponent.h"
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBugHoleDemolitionTest, "SGA.Damage.BugHole.SurfaceAndBlast",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FBugHoleDemolitionTest::RunTest(const FString& Parameters)
{
    const auto* Round = LoadObject<UGunProjectileDataAsset>(nullptr,
        TEXT("/Game/Data/GunData/GunProjectileData/DA_RecoillessRifle.DA_RecoillessRifle"));
    UClass* HoleClass = LoadClass<AFactorySquadSpawner>(nullptr,
        TEXT("/Game/Blueprints/Enemy/EnemySquad/Garrison/BP_Factory_BugHole1.BP_Factory_BugHole1_C"));
    if (!Round || !Round->_projectileClass || !HoleClass || !GEngine)
    {
        AddError(TEXT("Could not load the recoilless round or production bug hole"));
        return false;
    }

    UWorld::InitializationValues Init;
    Init.AllowAudioPlayback(false).RequiresHitProxies(false).CreatePhysicsScene(true)
        .CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false)
        .SetTransactional(false).CreateFXSystem(false);
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false,
        MakeUniqueObjectName(GetTransientPackage(), UWorld::StaticClass(), TEXT("BugHoleDemolitionTest")),
        nullptr, true, ERHIFeatureLevel::Num, &Init);
    if (!TestNotNull(TEXT("Game world with physics queries"), World))
    {
        return false;
    }

    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
    ON_SCOPE_EXIT
    {
        GEngine->DestroyWorldContext(World);
        World->DestroyWorld(false);
    };
    World->InitializeActorsForPlay(FURL());
    World->SetBegunPlay(true);

    TestEqual(TEXT("The saved direct demolition setting"), Round->_projectileData._demolitionDamage, 40.f);
    TestEqual(TEXT("The saved explosion demolition setting"), Round->_projectileData._explosionDemolitionDamage, 30);

    FActorSpawnParameters Spawn;
    Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    for (int32 Case = 0; Case < 4; ++Case)
    {
        const FVector Site(10000 + Case * 4000, 0, 2000);
        auto* Hole = World->SpawnActor<AFactorySquadSpawner>(HoleClass, Site, FRotator::ZeroRotator, Spawn);
        if (!TestNotNull(TEXT("A production bug hole instance"), Hole))
        {
            continue;
        }

        USphereComponent* Outer = nullptr;
        USphereComponent* Core = nullptr;
        for (USphereComponent* Sphere : TInlineComponentArray<USphereComponent*>(Hole))
        {
            if (Sphere->GetFName() == TEXT("Outer"))
            {
                Outer = Sphere;
            }
            if (Sphere->ComponentHasTag(TEXT("Core")))
            {
                Core = Sphere;
            }
        }
        if (!Outer || !Core)
        {
            AddError(TEXT("The bug hole needs an outer collision volume and a tagged core"));
            continue;
        }

        const FVector OuterCenter = Outer->GetComponentLocation();
        const double OuterRadius = Outer->GetScaledSphereRadius();
        const FVector Start = OuterCenter + FVector::UpVector * (OuterRadius + 300.0);
        auto* Bullet = World->SpawnActor<AGunBulletBase>(Round->_projectileClass, Start, FRotator(-90, 0, 0), Spawn);
        if (!TestNotNull(TEXT("The production recoilless projectile"), Bullet))
        {
            continue;
        }

        auto* Movement = Bullet->FindComponentByClass<UProjectileMovementComponent>();
        FGunProjectileData Data = Round->_projectileData;
        if (Case == 0)
        {
            Data._demolitionDamage = 39.f;
        }
        Bullet->InitializeProjectile(Data);

        if (Case <= 1)
        {
            Movement->Velocity = -FVector::UpVector * Data._initialSpeed * 100.f;
            FHitResult Hit;
            Bullet->SetActorLocation(OuterCenter + FVector::UpVector * (OuterRadius - 35.0), true, &Hit);
            TestTrue(TEXT("The fired shell actually strikes the bug hole's blocking surface"),
                Hit.GetActor() == Hole && Hit.GetComponent() && Hit.GetComponent()->GetFName() == TEXT("Mesh"));
            TestEqual(Case == 0 ? TEXT("39 demolition on the surface leaves the hole intact")
                : TEXT("40 demolition on the surface destroys the hole"), Hole->IsFactoryDestroyed(), Case == 1);
        }
        else
        {
            const FVector BlastCenter = Case == 2 ? Core->GetComponentLocation()
                : OuterCenter + FVector::UpVector * (OuterRadius - 25.0);
            Bullet->SetActorEnableCollision(false);
            Bullet->SetActorLocation(BlastCenter, false, nullptr, ETeleportType::TeleportPhysics);
            Movement->StopMovementImmediately();
            Bullet->TickActor(0.f, LEVELTICK_All, Bullet->PrimaryActorTick);
            TestEqual(Case == 2 ? TEXT("30 explosion demolition reaching the core destroys the hole")
                : TEXT("30 explosion demolition reaching only the outer volume leaves the hole intact"),
                Hole->IsFactoryDestroyed(), Case == 2);
        }
    }
    return true;
}

#endif
