#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "../../../SGAProjectMain/Character/Enemy/Squad/FactorySquadSpawner.h"
#include "../../../SGAProjectMain/Data/GunProjectileDataAsset.h"
#include "../../../SGAProjectMain/Gun/GunBulletBase.h"
#include "../../../SGAProjectMain/Object/CDamageType.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/ProjectileMovementComponent.h"
#include "Misc/ScopeExit.h"
#include "PhysicsEngine/BodySetup.h"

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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBugHoleCollapseTest, "SGA.Damage.BugHole.RimCollapse",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FBugHoleCollapseTest::RunTest(const FString& Parameters)
{
    UWorld::InitializationValues Init;
    Init.AllowAudioPlayback(false).RequiresHitProxies(false).CreatePhysicsScene(true)
        .CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(true)
        .SetTransactional(false).CreateFXSystem(false);
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false,
        MakeUniqueObjectName(GetTransientPackage(), UWorld::StaticClass(), TEXT("BugHoleCollapseTest")),
        nullptr, true, ERHIFeatureLevel::Num, &Init);
    if (!TestNotNull(TEXT("Chaos test world"), World))
        return false;
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
    ON_SCOPE_EXIT
    {
        GEngine->DestroyWorldContext(World);
        World->DestroyWorld(false);
    };
    World->InitializeActorsForPlay(FURL());
    World->SetBegunPlay(true);

    FActorSpawnParameters Spawn;
    Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    TArray<AFactorySquadSpawner*> Holes;
    TMap<UStaticMeshComponent*, double> InitialRimHeights;
    for (int32 Variant = 1; Variant <= 4; ++Variant)
    {
        const FString Path = FString::Printf(TEXT("/Game/Blueprints/Enemy/EnemySquad/Garrison/BP_Factory_BugHole%d.BP_Factory_BugHole%d_C"), Variant, Variant);
        UClass* Class = LoadClass<AFactorySquadSpawner>(nullptr, *Path);
        auto* Hole = Class ? World->SpawnActor<AFactorySquadSpawner>(Class, FVector(Variant * 5000., 0., 2000.),
            FRotator(0, 23. * Variant, 0), Spawn) : nullptr;
        if (!TestNotNull(FString::Printf(TEXT("Bug hole variant %d"), Variant), Hole))
            continue;
        Holes.Add(Hole);

        UStaticMeshComponent* Entrance = nullptr;
        UStaticMeshComponent* Glow = nullptr;
        for (UStaticMeshComponent* Component : TInlineComponentArray<UStaticMeshComponent*>(Hole))
        {
            if (Component->GetFName() == TEXT("Mesh"))
                Entrance = Component;
            else if (Component->GetFName() == TEXT("Plane"))
                Glow = Component;
        }
        if (!TestNotNull(TEXT("Intact entrance"), Entrance) || !TestNotNull(TEXT("Glowing mouth quad"), Glow))
            continue;
        const FTransform IntactTransform = Entrance->GetComponentTransform();
        const auto IntactCollision = Entrance->GetCollisionEnabled();
        TestFalse(TEXT("The mouth glows before destruction"), Glow->bHiddenInGame);

        FCDamageEvent Demolition;
        Demolition.DemolitionDamage = 40.f;
        Demolition.ColComp = Entrance;
        int32 Completed = 0;
        const FDelegateHandle Completion = Hole->_onFactoryDestroyed.AddLambda([&Completed](AFactorySquadSpawner*) { ++Completed; });
        static_cast<AActor*>(Hole)->TakeDamage(0.f, Demolition, nullptr, nullptr);
        static_cast<AActor*>(Hole)->TakeDamage(0.f, Demolition, nullptr, nullptr);
        Hole->_onFactoryDestroyed.Remove(Completion);
        TestTrue(TEXT("The destroyed factory state is preserved"), Hole->IsFactoryDestroyed());
        TestEqual(TEXT("The objective is notified only once"), Completed, 1);
        TestTrue(TEXT("The emissive mouth is hidden"), Glow->bHiddenInGame);
        TestTrue(TEXT("The old intact model is hidden with collision disabled"),
            Entrance->bHiddenInGame && Entrance->GetCollisionEnabled() == ECollisionEnabled::NoCollision);

        UStaticMeshComponent* Base = nullptr;
        TArray<UStaticMeshComponent*> Rim;
        for (UStaticMeshComponent* Component : TInlineComponentArray<UStaticMeshComponent*>(Hole))
        {
            if (Component->GetFName() == TEXT("CollapsedBugHoleBase"))
                Base = Component;
            else if (Component->GetName().StartsWith(TEXT("BugHoleRimDebris")))
                Rim.Add(Component);
        }
        TestEqual(TEXT("Only four upper chunks are created, even after a second hit"), Rim.Num(), 4);
        if (!TestNotNull(TEXT("A visible fixed lower shell replaces the intact model"), Base))
            continue;
        TestTrue(TEXT("The lower shell keeps the original placement and collision"),
            Base->GetComponentTransform().Equals(IntactTransform, .05) && Base->GetCollisionEnabled() == IntactCollision
            && !Base->IsSimulatingPhysics());
        const FBox BaseBounds = Base->GetStaticMesh()->GetBoundingBox();
        for (auto* Fragment : Rim)
        {
            const FBox PieceBounds = Fragment->GetStaticMesh()->GetBoundingBox();
            TestTrue(TEXT("The collapsing mesh contains no buried lower-shell geometry"), PieceBounds.Min.Z >= BaseBounds.Max.Z - 1.);
            const UBodySetup* BodySetup = Fragment->GetBodySetup();
            TestTrue(FString::Printf(TEXT("%s has a simulating body (%d simple shapes)"),
                *Fragment->GetStaticMesh()->GetName(), BodySetup ? BodySetup->AggGeom.GetElementCount() : 0),
                Fragment->IsSimulatingPhysics());
            TestTrue(TEXT("The chunk does not block player capsules"),
                Fragment->GetCollisionResponseToChannel(ECC_Pawn) == ECR_Ignore);
            InitialRimHeights.Add(Fragment, Fragment->GetCenterOfMass().Z);
        }
    }
    if (!TestEqual(TEXT("Every production variant has four simulated rim chunks"), InitialRimHeights.Num(), 16))
        return false;

    for (int32 Frame = 0; Frame < 18; ++Frame)
    {
        ++GFrameCounter;
        World->Tick(LEVELTICK_All, 1.f / 60.f);
    }
    for (const auto& [Fragment, InitialHeight] : InitialRimHeights)
        TestTrue(FString::Printf(TEXT("%s falls under Chaos physics"), *Fragment->GetStaticMesh()->GetName()),
            Fragment->GetCenterOfMass().Z < InitialHeight - 5.);

    for (int32 Frame = 0; Frame < 420; ++Frame)
    {
        ++GFrameCounter;
        World->Tick(LEVELTICK_All, 1.f / 60.f);
    }
    for (const AFactorySquadSpawner* Hole : Holes)
    {
        for (UStaticMeshComponent* Component : TInlineComponentArray<UStaticMeshComponent*>(Hole))
            TestFalse(TEXT("Settled rim debris is cleaned up"), Component->GetName().StartsWith(TEXT("BugHoleRimDebris")));
    }
    return true;
}

#endif
