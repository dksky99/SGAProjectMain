#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "../Character/PlayerCharacter.h"
#include "../Object/CDamageType.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Misc/ScopeExit.h"
#include "PhysicsEngine/BodyInstance.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHelldiverRagdollTest, "SGA.Character.Ragdoll.PhysicsOwnsMovement",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHelldiverRagdollTest::RunTest(const FString& Parameters)
{
    const auto Init = UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(true)
        .CreateNavigation(false).CreateAISystem(true).ShouldSimulatePhysics(true)
        .SetTransactional(false).CreateFXSystem(false);
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false,
        MakeUniqueObjectName(GetTransientPackage(), UWorld::StaticClass(), TEXT("RagdollTest")),
        nullptr, true, ERHIFeatureLevel::Num, &Init);
    if (!TestNotNull(TEXT("Chaos simulation world"), World))
        return false;
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
    ON_SCOPE_EXIT
    {
        World->DestroyWorld(false);
        GEngine->DestroyWorldContext(World);
    };
    World->InitializeActorsForPlay(FURL());
    World->SetBegunPlay(true);

    auto AddFloor = [World](const FVector& Location, const FVector& Extent, const FRotator& Rotation)
    {
        AActor* Floor = World->SpawnActor<AActor>();
        auto* Box = NewObject<UBoxComponent>(Floor);
        Floor->SetRootComponent(Box);
        Box->SetBoxExtent(Extent);
        Box->SetCollisionProfileName(TEXT("BlockAll"));
        Box->SetMobility(EComponentMobility::Static);
        Box->SetWorldLocationAndRotation(Location, Rotation);
        Box->RegisterComponent();
    };
    auto AdvancePhysics = [World](int32 Frames)
    {
        for (int32 Frame = 0; Frame < Frames; ++Frame)
        {
            ++GFrameCounter;
            World->Tick(LEVELTICK_All, 1.f / 60.f);
        }
    };

    UClass* PawnClass = LoadClass<APlayerCharacter>(nullptr,
        TEXT("/Game/Blueprints/HellDiver/BP_HellDiver_MK2.BP_HellDiver_MK2_C"));
    if (!TestNotNull(TEXT("Production player character class"), PawnClass))
        return false;

    FActorSpawnParameters Spawn;
    Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    const FRotator Facing(0.f, 32.f, 0.f);
    const FName PelvisBone(TEXT("pelvis"));
    auto NewPlayer = [&](const FVector& Location)
    {
        // Keep the actual character class and physics asset, and isolate them from mission startup.
        World->SetBegunPlay(false);
        APlayerCharacter* Player = World->SpawnActor<APlayerCharacter>(PawnClass, Location, Facing, Spawn);
        World->SetBegunPlay(true);
        if (Player)
        {
            static_cast<UActorComponent*>(Player->GetStateComponent())->BeginPlay();
            FUnitAbnormalResistData Resist{};
            Resist._strongStaggerWeight = 30;
            Resist._strongStaggerTime = 3.f;
            Player->GetStateComponent()->InitData(Resist);
            Player->GetMesh()->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
            Player->GetMesh()->RefreshBoneTransforms();
        }
        return Player;
    };

    const FVector HighStart(5600., 4600., 1550.);
    AddFloor(FVector(HighStart.X, HighStart.Y, -20.), FVector(1000., 1000., 20.), FRotator::ZeroRotator);
    APlayerCharacter* Falling = NewPlayer(HighStart);
    if (!TestNotNull(TEXT("Falling Helldiver"), Falling))
        return false;
    const auto* Pelvis = Falling->GetMesh()->GetBodyInstance(PelvisBone);
    if (!TestNotNull(TEXT("Physical pelvis"), Pelvis))
        return false;
    const FVector InitialPelvis = Pelvis->GetUnrealWorldTransform().GetLocation();
    Falling->GetCharacterMovement()->SetMovementMode(MOVE_Falling);
    Falling->GetCharacterMovement()->Velocity = FVector(0., 0., -850.);
    Falling->KnockDown(2.5f);

    TestTrue(TEXT("Knockdown preserves the capsule as the movement root"),
        Falling->GetRootComponent() == Falling->GetCapsuleComponent()
        && Falling->GetCharacterMovement()->UpdatedComponent == Falling->GetCapsuleComponent());
    TestTrue(TEXT("Entry preserves the capsule and pelvis world positions"),
        Falling->GetActorLocation().Equals(HighStart, .1)
        && Pelvis->GetUnrealWorldTransform().GetLocation().Equals(InitialPelvis, 2.));
    TestTrue(TEXT("Physics owns the body and the capsule has no collision"),
        Falling->GetMesh()->IsSimulatingPhysics(PelvisBone) && !Falling->GetMesh()->GetAttachParent()
        && Falling->GetCapsuleComponent()->GetCollisionEnabled() == ECollisionEnabled::NoCollision
        && Falling->GetCharacterMovement()->MovementMode == MOVE_None);
    TestTrue(TEXT("The mesh inherits airborne momentum"),
        Falling->GetMesh()->GetPhysicsLinearVelocity(PelvisBone).Z < -700.);

    Falling->RecoverFromKnockDown();
    TestTrue(TEXT("Recovery while airborne is deferred"), Falling->IsRagdollActive());
    double LowestPelvis = InitialPelvis.Z;
    for (int32 Frame = 0; Frame < 220 && Falling->IsRagdollActive(); ++Frame)
    {
        Falling->FaceRotation(FRotator(0.f, 125.f, 0.f), 1.f / 60.f);
        Falling->AddMovementInput(FVector::RightVector, 1.f, true);
        Falling->Standing();
        AdvancePhysics(1);
        if (Falling->IsRagdollActive())
        {
            LowestPelvis = FMath::Min(LowestPelvis, Pelvis->GetUnrealWorldTransform().GetLocation().Z);
            if (!Falling->GetActorLocation().Equals(HighStart, .1) || !Falling->GetActorRotation().Equals(Facing, .1))
            {
                AddError(TEXT("A non-physical transform changed the capsule during simulation"));
                break;
            }
        }
    }
    AddInfo(FString::Printf(TEXT("High fall: initial pelvis Z=%.1f, lowest simulated pelvis Z=%.1f"), InitialPelvis.Z, LowestPelvis));
    TestTrue(TEXT("A high fall reaches the floor without passing through it"), LowestPelvis > -5. && LowestPelvis < 140.);
    TestTrue(TEXT("Clear ground restores a prone capsule and mesh attachment"),
        !Falling->IsRagdollActive() && Falling->GetStateComponent()->GetCharacterState() == ECharacterState::Proning
        && Falling->GetMesh()->GetAttachParent() == Falling->GetCapsuleComponent()
        && Falling->GetCapsuleComponent()->GetCollisionEnabled() != ECollisionEnabled::NoCollision);

    const FVector SlopeStart(9200., 4600., 380.);
    AddFloor(FVector(SlopeStart.X, SlopeStart.Y, -55.), FVector(900., 700., 55.), FRotator(38.f, 0.f, 0.f));
    APlayerCharacter* OnSlope = NewPlayer(SlopeStart);
    if (!TestNotNull(TEXT("Helldiver on slope"), OnSlope))
        return false;
    OnSlope->KnockDown(12.f);
    AdvancePhysics(72);
    const FVector SlopeShift = OnSlope->GetRagdollDisplacement();
    AddInfo(FString::Printf(TEXT("Slope motion: %s"), *SlopeShift.ToCompactString()));
    TestTrue(TEXT("Slope contact can move the body downhill while the capsule stays still"),
        OnSlope->IsRagdollActive() && SlopeShift.X < -15. && OnSlope->GetActorLocation().Equals(SlopeStart, .1));

    for (const bool bExplosion : {false, true})
    {
        const FVector Start(bExplosion ? 15200. : 12200., 4600., 250.);
        AddFloor(FVector(Start.X, Start.Y, -20.), FVector(1000., 1000., 20.), FRotator::ZeroRotator);
        APlayerCharacter* Struck = NewPlayer(Start);
        if (!TestNotNull(TEXT("Impact target"), Struck))
            continue;
        FCDamageEvent Damage;
        Damage.Stagger = 10000;
        Damage.PushForce = 65;
        Damage.IsExplosionDamage = bExplosion;
        Damage.ShotDirection = FVector::ForwardVector;
        Struck->GetStateComponent()->CheckStagger(&Damage);
        TestTrue(TEXT("A strong hit enters ragdoll"), Struck->IsRagdollActive());
        AdvancePhysics(1);
        const FVector ImpactVelocity = Struck->GetMesh()->GetPhysicsLinearVelocity(PelvisBone);
        AddInfo(FString::Printf(TEXT("%s impact: pelvis velocity %s"),
            bExplosion ? TEXT("Explosion event") : TEXT("Hit event"), *ImpactVelocity.ToCompactString()));
        TestTrue(TEXT("Impact pushes the pelvis away from the source"), ImpactVelocity.X > 100.);
        AdvancePhysics(17);
        const FVector ImpactDisplacement = Struck->GetRagdollDisplacement();
        AddInfo(FString::Printf(TEXT("Impact displacement: %s"), *ImpactDisplacement.ToCompactString()));
        TestTrue(TEXT("Impact moves the body in the expected direction"), ImpactDisplacement.X > 2.);
        TestTrue(TEXT("The impact leaves the capsule fixed and CharacterMovement disabled"),
            Struck->GetActorLocation().Equals(Start, .1) && Struck->GetCharacterMovement()->MovementMode == MOVE_None);

        Struck->GetStateComponent()->SetLifeState(ELifeState::Dead);
        Struck->RecoverFromDead();
        TestFalse(TEXT("Recycling turns off collision while the actor is in the pool"), Struck->GetActorEnableCollision());
        Struck->UnitActivate();
        TestTrue(TEXT("Reactivation has the original capsule collision and mesh attachment"),
            !Struck->IsRagdollActive() && Struck->GetRootComponent() == Struck->GetCapsuleComponent()
            && Struck->GetMesh()->GetAttachParent() == Struck->GetCapsuleComponent()
            && Struck->GetCapsuleComponent()->GetCollisionEnabled() != ECollisionEnabled::NoCollision
            && Struck->GetCharacterMovement()->MovementMode != MOVE_None);
    }

    return true;
}

#endif

