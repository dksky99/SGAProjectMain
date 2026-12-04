#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "../Character/HellDiver/HellDiverStateComponent.h"
#include "../Character/HellDiver/HellDiverStatComponent.h"
#include "../Character/PlayerCharacter.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHelldiverLandingDamageTest, "SGA.Character.Landing.DamageAndRagdoll",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHelldiverLandingDamageTest::RunTest(const FString& Parameters)
{
    const auto Init = UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(true)
        .CreateNavigation(false).CreateAISystem(true).SetTransactional(false).CreateFXSystem(false);
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false,
        MakeUniqueObjectName(GetTransientPackage(), UWorld::StaticClass(), TEXT("LandingDamageTest")),
        nullptr, true, ERHIFeatureLevel::Num, &Init);
    if (!TestNotNull(TEXT("Landing world"), World))
        return false;

    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
    ON_SCOPE_EXIT
    {
        World->DestroyWorld(false);
        GEngine->DestroyWorldContext(World);
    };
    World->InitializeActorsForPlay(FURL());

    UClass* PawnClass = LoadClass<APlayerCharacter>(nullptr,
        TEXT("/Game/Blueprints/HellDiver/BP_HellDiver_MK2.BP_HellDiver_MK2_C"));
    if (!TestNotNull(TEXT("Production Helldiver Blueprint"), PawnClass))
        return false;

    struct FLandingCase
    {
        const TCHAR* Name;
        ECharacterState Stance;
        float Speed;
        bool bDive;
        float ExpectedHealth;
        bool bRagdoll;
    };
    const FLandingCase Cases[] = {
        { TEXT("Step down"), ECharacterState::Standing, 450.f, false, 100.f, false },
        { TEXT("Safe crouch boundary"), ECharacterState::Crouching, 900.f, false, 100.f, false },
        { TEXT("Regular dive"), ECharacterState::Standing, 650.f, true, 100.f, false },
        { TEXT("Crouched fall"), ECharacterState::Crouching, 1200.f, false, 88.9f, false },
        { TEXT("Prone fall"), ECharacterState::Proning, 1200.f, false, 88.9f, false },
        { TEXT("Dive off a ledge"), ECharacterState::Standing, 1200.f, true, 88.9f, false },
        { TEXT("Just below ragdoll speed"), ECharacterState::Standing, 1599.f, false, 60.6f, false },
        { TEXT("Ragdoll speed"), ECharacterState::Standing, 1600.f, false, 60.5f, true },
        { TEXT("Lethal fall"), ECharacterState::Standing, 2200.f, false, 0.f, true },
    };

    FActorSpawnParameters Spawn;
    Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    FVector SpawnLocation(0., 0., 500.);
    FHitResult Floor;
    Floor.bBlockingHit = true;
    Floor.ImpactNormal = FVector::UpVector;

    for (const FLandingCase& Case : Cases)
    {
        SpawnLocation.X += 400.;
        // Isolate the real pawn and physics asset from mission startup.
        APlayerCharacter* Pawn = World->SpawnActor<APlayerCharacter>(
            PawnClass, SpawnLocation, FRotator::ZeroRotator, Spawn);
        if (!TestNotNull(Case.Name, Pawn))
            return false;

        auto* State = Pawn->GetStateComponent();
        static_cast<UActorComponent*>(State)->BeginPlay();
        State->SetLifeState(ELifeState::Alive);
        State->SetCharacterState(Case.Stance);
        auto& Core = Pawn->GetStatComponent()->GetPartDatas()->FindOrAdd(EBodyPart::Core).PartStats;
        Core = { FUnitPartStat{} };
        if (Case.bDive && !TestTrue(Case.Name, State->StartRolling()))
            return false;

        auto* Movement = Pawn->GetCharacterMovement();
        Movement->SetMovementMode(MOVE_Falling);
        Movement->Velocity = FVector(250., 0., -Case.Speed);
        Pawn->Landed(Floor);

        const FString Label(Case.Name);
        TestTrue(Label + TEXT(" health"), FMath::IsNearlyEqual(Core[0]._curHP, Case.ExpectedHealth, .15f));
        TestEqual(Label + TEXT(" ragdoll"), Pawn->IsRagdollActive(), Case.bRagdoll);
        if (Case.bDive)
            TestEqual(Label + TEXT(" dive enters prone"), State->GetCharacterState(), ECharacterState::Proning);
        else if (!Case.bRagdoll)
            TestEqual(Label + TEXT(" forward momentum"), Movement->Velocity.X, 250.0);
    }
    return true;
}

#endif
