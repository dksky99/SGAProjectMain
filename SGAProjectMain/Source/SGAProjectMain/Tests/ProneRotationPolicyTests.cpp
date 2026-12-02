#include "CoreMinimal.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Engine/WorldInitializationValues.h"
#include "UObject/UObjectGlobals.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "UObject/UnrealType.h"
#include "InputActionValue.h"
#include "../Character/PlayerCharacter.h"
#include "../Character/HellDiver/HellDiverStateComponent.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProneRotationPolicyTest,
    "SGA.Character.ProneRotation.Policy",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProneRotationPolicyTest::RunTest(const FString& Parameters)
{
    const UWorld::InitializationValues IVS = UWorld::InitializationValues()
        .AllowAudioPlayback(false).RequiresHitProxies(false).CreatePhysicsScene(false)
        .CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false)
        .EnableTraceCollision(false).SetTransactional(false).CreateFXSystem(false);
    UWorld* World = UWorld::CreateWorld(EWorldType::EditorPreview, false,
        MakeUniqueObjectName(GetTransientPackage(), UWorld::StaticClass(), TEXT("ProneRotationPolicy")),
        nullptr, true, ERHIFeatureLevel::Num, &IVS);
    if (!TestNotNull(TEXT("The isolated preview world exists"), World)) return false;
    if (!TestNotNull(TEXT("The engine exists for preview world ownership"), GEngine))
    {
        World->DestroyWorld(false);
        return false;
    }
    GEngine->CreateNewWorldContext(EWorldType::EditorPreview).SetCurrentWorld(World);
    ON_SCOPE_EXIT { World->DestroyWorld(false); GEngine->DestroyWorldContext(World); };

    FActorSpawnParameters Spawn;
    Spawn.ObjectFlags = RF_Transient;
    Spawn.bDeferConstruction = true;
    Spawn.bTemporaryEditorActor = true;
    Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    const FVector Location(500.f, 500.f, 100.f);
    const FRotator Rotation(0.f, 37.f, 0.f);
    UClass* ActualPlayerClass = LoadClass<APlayerCharacter>(nullptr,
        TEXT("/Game/Blueprints/HellDiver/BP_HellDiver_MK2.BP_HellDiver_MK2_C"));
    if (!TestNotNull(TEXT("The actual player Blueprint class exists"), ActualPlayerClass)) return false;
    APlayerCharacter* Pawn = World->SpawnActor<APlayerCharacter>(ActualPlayerClass, Location, Rotation, Spawn);
    if (!TestNotNull(TEXT("The actual native player pawn exists"), Pawn)) return false;
    Pawn->SetActorTickEnabled(false);
    Pawn->SetActorEnableCollision(false);
    UCharacterMovementComponent* Move = Pawn->GetCharacterMovement();
    UHellDiverStateComponent* State = Pawn->GetStateComponent();
    if (!TestNotNull(TEXT("Native movement exists"), Move) || !TestNotNull(TEXT("Native state exists"), State)) return false;
    State->SetCharacterState(ECharacterState::Proning);
    State->SetWeaponState(EWeaponType::None);
    const FRotator InitialRotation = Pawn->GetActorRotation();
    const FTransform MeshRelative = Pawn->GetMesh()->GetRelativeTransform();

    // Stale flags can come from a previous standing/aiming path.
    const auto DirtyCameraRotationFlags = [&]()
    {
        Pawn->bUseControllerRotationYaw = true;
        Move->bUseControllerDesiredRotation = true;
        Move->bOrientRotationToMovement = true;
    };
    const auto AssertPronePolicy = [&](const TCHAR* Context)
    {
        TestTrue(FString::Printf(TEXT("%s keeps capsule yaw"), Context), Pawn->GetActorRotation().Equals(InitialRotation, 0.001f));
        TestFalse(FString::Printf(TEXT("%s disables immediate controller yaw"), Context), Pawn->bUseControllerRotationYaw);
        TestFalse(FString::Printf(TEXT("%s disables movement-controller yaw"), Context), Move->bUseControllerDesiredRotation);
        TestTrue(FString::Printf(TEXT("%s preserves crawl-facing-movement policy"), Context), Move->bOrientRotationToMovement);
        TestTrue(FString::Printf(TEXT("%s does not counter-rotate the mesh component"), Context),
            Pawn->GetMesh()->GetRelativeTransform().Equals(MeshRelative, 0.001f));
    };

    DirtyCameraRotationFlags();
    Pawn->ViewTurnBack();
    AssertPronePolicy(TEXT("ViewTurnBack"));

    // This public input path reaches ViewTurnBack without waiting for another Look event.
    State->SetActionState(EActionState::Stratagem); // IsFocusing returns false, with no owner/BeginPlay dependency.
    DirtyCameraRotationFlags();
    Pawn->MoveFinish(FInputActionValue(FVector2D::ZeroVector));
    AssertPronePolicy(TEXT("MoveFinish"));

    State->SetActionState(EActionState::None);
    DirtyCameraRotationFlags();
    Pawn->StartFiring(FInputActionValue(true)); // Weapon None skips weapon logic after the real rotation path.
    AssertPronePolicy(TEXT("StartFiring"));

    DirtyCameraRotationFlags();
    Pawn->DefaultLook();
    // Pawn::FaceRotation is the direct controller-yaw route used by controller updates.
    Pawn->FaceRotation(FRotator(0.f, -145.f, 0.f), 1.f / 60.f);
    AssertPronePolicy(TEXT("Look and FaceRotation"));

    DirtyCameraRotationFlags();
    Pawn->SetFocusMove();
    AssertPronePolicy(TEXT("SetFocusMove"));

    // Positive controls ensure the repair did not globally disable standing focus/turn behavior.
    State->SetCharacterState(ECharacterState::Standing);
    Pawn->SetFocusMove();
    TestTrue(TEXT("Standing focus still enables desired controller rotation"), Move->bUseControllerDesiredRotation);
    TestFalse(TEXT("Standing focus still disables movement-facing rotation"), Move->bOrientRotationToMovement);
    Move->RotationRate.Yaw = 360.0;
    Pawn->ViewTurnBack();
    Pawn->FaceRotation(FRotator(0.f, -145.f, 0.f), 1.f / 60.f);
    TestTrue(TEXT("Standing ViewTurnBack leaves the first turn to CharacterMovement"),
        Pawn->GetActorRotation().Equals(InitialRotation, .001f));
    TestTrue(TEXT("Standing ViewTurnBack still enables desired rotation"), Move->bUseControllerDesiredRotation);
    TestTrue(TEXT("CharacterMovement can turn at most four degrees per frame at 60 Hz"),
        FMath::IsNearlyEqual(Move->GetDeltaRotation(1.f / 60.f).Yaw, 4.0, .001));
    auto* Controller = World->SpawnActor<APlayerController>();
    const auto* ControllerProperty = FindFProperty<FObjectPropertyBase>(APawn::StaticClass(), TEXT("Controller"));
    if (!TestNotNull(TEXT("A player controller exists"), Controller)
        || !TestNotNull(TEXT("The test can supply a controller without initializing the HUD"), ControllerProperty))
        return false;

    ControllerProperty->SetObjectPropertyValue_InContainer(Pawn, Controller);
    Move->SetUpdatedComponent(Pawn->GetCapsuleComponent());
    State->SetLifeState(ELifeState::Alive);
    State->Reset();
    for (const auto Stance : {ECharacterState::Standing, ECharacterState::Crouching})
    {
        State->SetCharacterState(Stance);
        Pawn->SetActorRotation(InitialRotation);
        Move->StopMovementImmediately();
        Move->SetMovementMode(MOVE_Walking);
        const FRotator BelowThreshold = InitialRotation + FRotator(0, 59, 0);
        Controller->SetControlRotation(InitialRotation);
        Pawn->FaceRotation(InitialRotation, 1.f / 60.f);
        Controller->SetControlRotation(BelowThreshold);
        Pawn->FaceRotation(BelowThreshold, 1.f / 60.f);
        TestFalse(TEXT("Idle waits until the view reaches 60 degrees"), Move->bUseControllerDesiredRotation);
        const FRotator Target = InitialRotation + FRotator(0, 60, 0);
        Controller->SetControlRotation(Target);
        Pawn->FaceRotation(Target, 1.f / 60.f);
        TestFalse(TEXT("Idle camera turning takes precedence over movement-facing"),
            Move->bOrientRotationToMovement);
        TestTrue(TEXT("An exact 60-degree camera change starts an idle turn"),
            Move->bUseControllerDesiredRotation);
        Move->PhysicsRotation(1.f / 60.f);
        TestTrue(TEXT("The capsule actually rotates in the first movement frame"),
            FMath::IsNearlyEqual(FMath::FindDeltaAngleDegrees(InitialRotation.Yaw, Pawn->GetActorRotation().Yaw), 4.0, .01));
        for (int32 Frame = 0; Frame < 60 && Move->bUseControllerDesiredRotation; ++Frame)
        {
            Pawn->FaceRotation(Target, 1.f / 60.f);
            Move->PhysicsRotation(1.f / 60.f);
        }
        TestTrue(TEXT("The idle turn reaches the steady camera heading without more look input"),
            Pawn->GetActorRotation().Equals(Target, 1.f));
        TestFalse(TEXT("Camera-facing rotation releases after alignment"), Move->bUseControllerDesiredRotation);
        TestTrue(TEXT("The configured movement turn rate is restored after the idle turn"),
            FMath::IsNearlyEqual(Move->RotationRate.Yaw, 360.0, .01));
    }

    TestFalse(TEXT("The test never began pawn gameplay"), Pawn->HasActorBegunPlay());
    TestFalse(TEXT("The test never began world gameplay"), World->HasBegunPlay());
    return true;
}

#endif
