#include "CoreMinimal.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Engine/WorldInitializationValues.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "InputActionValue.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "TimerManager.h"
#include "UObject/UnrealType.h"
#include "../Character/PlayerCharacter.h"
#include "../Character/Animation/RigUnit_ProneGroundRoll.h"
#include "../Character/HellDiver/HellDiverAnimInstance.h"
#include "../Character/HellDiver/HellDiverStateComponent.h"
#include "../Character/HellDiver/HellDiverStatComponent.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDodgeTraversalTest, "SGA.Character.Actions.Dodge.DirectionalLanding",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// 회피 방향과 공중 프론 캡슐에서 실제 착지 상태로 이어지는 경계를 회귀 검사한다.
bool FDodgeTraversalTest::RunTest(const FString& Parameters)
{
    const auto Values = UWorld::InitializationValues().AllowAudioPlayback(false).RequiresHitProxies(false)
        .CreatePhysicsScene(true).CreateNavigation(false).CreateAISystem(false)
        .ShouldSimulatePhysics(false).SetTransactional(false).CreateFXSystem(false);
    UWorld* World = UWorld::CreateWorld(EWorldType::EditorPreview, false,
        MakeUniqueObjectName(GetTransientPackage(), UWorld::StaticClass(), TEXT("DodgeTraversal")),
        nullptr, true, ERHIFeatureLevel::Num, &Values);
    if (!TestNotNull(TEXT("Preview world exists"), World))
    {
        return false;
    }
    GEngine->CreateNewWorldContext(EWorldType::EditorPreview).SetCurrentWorld(World);
    ON_SCOPE_EXIT { World->DestroyWorld(false); GEngine->DestroyWorldContext(World); };

    UClass* PawnClass = LoadClass<APlayerCharacter>(nullptr,
        TEXT("/Game/Blueprints/HellDiver/BP_HellDiver_MK2.BP_HellDiver_MK2_C"));
    FActorSpawnParameters Spawn;
    Spawn.ObjectFlags = RF_Transient;
    Spawn.bDeferConstruction = true;
    Spawn.bTemporaryEditorActor = true;
    Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    const FVector Start(0, 0, 100);
    auto* Pawn = PawnClass ? World->SpawnActor<APlayerCharacter>(PawnClass, Start, FRotator::ZeroRotator, Spawn) : nullptr;
    auto* Controller = World->SpawnActor<APlayerController>();
    const auto* ControllerProperty = FindFProperty<FObjectPropertyBase>(APawn::StaticClass(), TEXT("Controller"));
    if (!TestNotNull(TEXT("Actual player Blueprint exists"), Pawn)
        || !TestNotNull(TEXT("Preview controller exists"), Controller)
        || !TestNotNull(TEXT("Pawn controller property exists"), ControllerProperty))
    {
        return false;
    }

    // Set the control rotation without running the player possession, HUD, or mission setup.
    ControllerProperty->SetObjectPropertyValue_InContainer(Pawn, Controller);
    auto* Stats = static_cast<UActorComponent*>(Pawn->GetStatComponent());
    Pawn->RegisterAllComponents();
    Pawn->RegisterAllActorTickFunctions(true, true);
    Stats->BeginPlay();
    ON_SCOPE_EXIT { Stats->EndPlay(EEndPlayReason::RemovedFromWorld); };

    auto* State = Pawn->GetStateComponent();
    auto* StateLifecycle = static_cast<UActorComponent*>(State);
    StateLifecycle->BeginPlay(); // Initialize the state owner's live movement queries.
    ON_SCOPE_EXIT { StateLifecycle->EndPlay(EEndPlayReason::RemovedFromWorld); };
    auto* Movement = Pawn->GetCharacterMovement();
    auto* Capsule = Pawn->GetCapsuleComponent();
    Movement->SetUpdatedComponent(Capsule);
    Pawn->GetMesh()->InitAnim(true);
    auto* Anim = Cast<UHellDiverAnimInstance>(Pawn->GetMesh()->GetAnimInstance());
    if (!TestNotNull(TEXT("The real Helldiver animation instance initializes"), Anim))
    {
        return false;
    }
    FTimerManager& Timers = World->GetTimerManager();
    const FRotator CameraRotation(0, 63, 0);
    const FRotationMatrix CameraBasis(CameraRotation);

    struct FCase
    {
        const TCHAR* Name;
        FVector2D Input;
        FVector LocalDirection;
        ELocomotionDirections PoseDirection;
    };
    const FCase Cases[] = {
        {TEXT("Forward"), FVector2D(0, 1), FVector::ForwardVector, ELocomotionDirections::Forward},
        {TEXT("Right"), FVector2D(1, 0), FVector::RightVector, ELocomotionDirections::Right},
        {TEXT("Backward"), FVector2D(0, -1), -FVector::ForwardVector, ELocomotionDirections::Backward},
        {TEXT("Left"), FVector2D(-1, 0), -FVector::RightVector, ELocomotionDirections::Left},
        {TEXT("No input"), FVector2D::ZeroVector, FVector::ForwardVector, ELocomotionDirections::Forward},
    };

    for (const FCase& Case : Cases)
    {
        State->SetLifeState(ELifeState::Alive);
        State->Reset();
        State->SetCharacterState(ECharacterState::Standing);
        State->SetWeaponState(EWeaponType::None);
        Pawn->Standing();
        Pawn->SetActorLocationAndRotation(Start, FRotator(0, -20, 0));
        Controller->SetControlRotation(CameraRotation);
        Movement->StopMovementImmediately();
        Movement->SetMovementMode(MOVE_Walking);
        const float StandingHalfHeight = Capsule->GetScaledCapsuleHalfHeight();
        const double StandingBottom = Capsule->GetComponentLocation().Z - StandingHalfHeight;
        const double MeshTakeoffZ = Pawn->GetMesh()->GetComponentLocation().Z;
        const FVector Expected = CameraBasis.TransformVector(Case.LocalDirection);

        Pawn->Move(FInputActionValue(Case.Input));
        Pawn->TryRolling(FInputActionValue(true));
        if (!TestTrue(FString::Printf(TEXT("%s input starts a dodge (grounded=%d, actions allowed=%d, jump speed=%.1f)"),
            Case.Name, Movement->IsMovingOnGround(), State->CanStartExclusiveAction(), Movement->JumpZVelocity), State->IsRolling()))
        {
            return false;
        }
        TestTrue(TEXT("Movement enters falling"), Movement->IsFalling());
        TestEqual(TEXT("Airborne dodge keeps the source posture"), State->GetCharacterState(), ECharacterState::Standing);
        const float DiveHalfHeight = Capsule->GetScaledCapsuleHalfHeight();
        const float DiveRadius = Capsule->GetScaledCapsuleRadius();
        TestTrue(TEXT("The capsule is shorter while the dodge is airborne"), DiveHalfHeight < StandingHalfHeight);
        TestTrue(TEXT("The shorter capsule gains clearance below the character"),
            Capsule->GetComponentLocation().Z - DiveHalfHeight > StandingBottom);
        TestTrue(TEXT("Resizing does not raise the rendered character at takeoff"),
            FMath::IsNearlyEqual(Pawn->GetMesh()->GetComponentLocation().Z, MeshTakeoffZ, 0.5));
        TestTrue(TEXT("The dodge direction is camera relative"), Pawn->GetDodgeDirection().Equals(Expected, 0.01));
        TestTrue(TEXT("Character facing starts along the camera"), Pawn->GetActorForwardVector().Equals(CameraBasis.GetUnitAxis(EAxis::X), 0.01));
        if (!TestTrue(TEXT("Dodge queues a launch"), Movement->HandlePendingLaunch()))
        {
            return false;
        }
        TestTrue(TEXT("Launch velocity follows the dodge direction"), Movement->Velocity.GetSafeNormal2D().Equals(Expected, 0.01));
        TestTrue(TEXT("Launch gives the dodge an airborne arc"), Movement->Velocity.Z > 0.0);
        TestFalse(TEXT("The dodge action rejects a duplicate request during flight"), State->StartRolling());
        Anim->NativeUpdateAnimation(1.0f / 60.0f);
        TestEqual(TEXT("Airborne dodge has no ground contact correction"), Anim->GetProneGroundContactAlpha(), 0.f);
        TestEqual(TEXT("The animation instance selects the corresponding directional pose"),
            Anim->GetDodgePoseDirection(), Case.PoseDirection);

        const float InitialTravelAngle = Anim->GetDodgeTravelAngle();
        const FVector LaunchVelocity = Movement->Velocity;
        Controller->SetControlRotation(CameraRotation + FRotator(0, 90, 0));
        Anim->NativeUpdateAnimation(.1f);
        TestTrue(TEXT("A 90 degree camera turn changes the air pose by only 48 degrees in 0.1 seconds"),
            FMath::IsNearlyEqual(Anim->GetDodgeTravelAngle(), FRotator::NormalizeAxis(InitialTravelAngle - 48.f), .1f));
        TestTrue(TEXT("Mesh-only rotation turns toward the view without changing capsule yaw"),
            FMath::IsNearlyEqual(Anim->GetDodgeVisualYaw(), 48.f, .1f)
            && Pawn->GetActorForwardVector().Equals(CameraBasis.GetUnitAxis(EAxis::X), .01));
        TestTrue(TEXT("Camera turn does not steer the physical dive"), Movement->Velocity.Equals(LaunchVelocity, .01));
        Anim->NativeUpdateAnimation(.1f);
        TestTrue(TEXT("The air pose catches the stationary camera on the next step"),
            FMath::IsNearlyEqual(Anim->GetDodgeVisualYaw(), 90.f, .1f));
        Movement->Velocity.Z = LaunchVelocity.Z * .5;
        Anim->NativeUpdateAnimation(1.f / 60.f);
        TestTrue(TEXT("The ascent samples a common midpoint after half the launch speed is lost"),
            FMath::IsNearlyEqual(Anim->GetDodgeAscentPhase(), .5f, .01f));

        Controller->SetControlRotation(CameraRotation + FRotator(0, 179, 0));
        Anim->NativeUpdateAnimation(.2f);
        const float BeforeYawWrap = Anim->GetDodgeTravelAngle();
        Controller->SetControlRotation(CameraRotation + FRotator(0, -179, 0));
        Anim->NativeUpdateAnimation(1.f / 60.f);
        TestTrue(TEXT("Dodge aim crosses the rear seam by two degrees"),
            FMath::IsNearlyEqual(FRotator::NormalizeAxis(Anim->GetDodgeTravelAngle() - BeforeYawWrap), -2.f, .1f));
        Controller->SetControlRotation(CameraRotation);
        Anim->NativeUpdateAnimation(.4f);

        Pawn->Move(FInputActionValue(-Case.Input));
        Pawn->TryRolling(FInputActionValue(true));
        TestTrue(TEXT("Repeated Alt and opposite move input keep the original flight direction"),
            Pawn->GetDodgeDirection().Equals(Expected, 0.01));
        TestFalse(TEXT("Repeated Alt does not queue another launch"), Movement->HandlePendingLaunch());

        ++GFrameCounter;
        Timers.Tick(0.0f);
        FHitResult Floor;
        Floor.bBlockingHit = true;
        Floor.ImpactNormal = FVector::UpVector;
        Floor.Normal = FVector::UpVector;
        const double LandingFootHeight = Capsule->GetComponentLocation().Z - DiveHalfHeight;
        Floor.ImpactPoint = FVector(Start.X, Start.Y, LandingFootHeight);
        Movement->Velocity.Z = -300.0;
        Pawn->Landed(Floor);
        Movement->SetMovementMode(MOVE_Walking);
        TestEqual(TEXT("Floor impact enters prone"), State->GetCharacterState(), ECharacterState::Proning);
        TestEqual(TEXT("Airborne and grounded prone use the same capsule height"), Capsule->GetScaledCapsuleHalfHeight(), DiveHalfHeight);
        TestEqual(TEXT("Airborne and grounded prone use the same capsule radius"), Capsule->GetScaledCapsuleRadius(), DiveRadius);
        TestTrue(TEXT("Prone handoff does not raise or lower the capsule bottom"),
            FMath::IsNearlyEqual(Capsule->GetComponentLocation().Z - Capsule->GetScaledCapsuleHalfHeight(),
                LandingFootHeight, 0.5));
        TestTrue(TEXT("Landing retains the dodge recovery phase"), State->IsRolling());
        TestFalse(TEXT("Landing does not start a second posture transition"), State->IsMotionChanging());
        TestTrue(TEXT("The landing clears the launch's horizontal velocity"), Movement->Velocity.SizeSquared2D() < 0.0001);
        // Provide the walkable floor sample normally populated by CharacterMovement after impact.
        Movement->CurrentFloor.SetFromSweep(Floor, 0.f, true);
        Anim->NativeUpdateAnimation(.04f);
        const float EarlyContact = Anim->GetProneGroundContactAlpha();
        TestTrue(TEXT("Confirmed landing eases in contact during the dodge clip"), EarlyContact > 0.f && EarlyContact < .3f);
        for (int32 Frame = 0; Frame < 4; ++Frame)
        {
            Anim->NativeUpdateAnimation(.04f);
        }
        TestTrue(TEXT("Contact reaches its landing weight before the dodge handoff"),
            State->IsRolling() && FMath::IsNearlyEqual(Anim->GetProneGroundContactAlpha(), .8f, .001f));

        ++GFrameCounter;
        Timers.Tick(0.3f);
        TestFalse(TEXT("The recovery timer clears rolling"), State->IsRolling());
        TestEqual(TEXT("Recovery remains prone"), State->GetCharacterState(), ECharacterState::Proning);
        TestTrue(TEXT("The prone body axis inherits the dive heading"), Pawn->GetActorForwardVector().Equals(Expected, 0.01));
        TestTrue(TEXT("Exclusive actions unlock after recovery"), State->CanStartExclusiveAction());
        Anim->NativeUpdateAnimation(.1f);
        TestEqual(TEXT("Stationary prone restores the original contact weight"), Anim->GetProneGroundContactAlpha(), 1.f);
        Movement->Velocity = Expected * 50.0;
        Anim->NativeUpdateAnimation(.1f);
        TestTrue(TEXT("Crawl keeps a light contact weight"), FMath::IsNearlyEqual(Anim->GetProneGroundContactAlpha(), .3f, .001f));
        Movement->CurrentFloor.Clear();
        Anim->NativeUpdateAnimation(1.f / 60.f);
        TestEqual(TEXT("A missing floor immediately clears the last contact sample"), Anim->GetProneGroundContactAlpha(), 0.f);
    }

    FRigUnit_ProneGroundRoll CrossSlope;
    CrossSlope.bHasPelvisGround = CrossSlope.bHasChestGround = true;
    for (const double Direction : {-1.0, 1.0})
    {
        CrossSlope.PelvisNormal = CrossSlope.ChestNormal = FVector(0.0, Direction, 2.0).GetSafeNormal();
        CrossSlope.Execute();
        const FVector CorrectedUp = CrossSlope.Result.RotateVector(FVector::UpVector);
        TestTrue(TEXT("Lateral ground alignment tilts up toward the slope normal"),
            FMath::Sign(CorrectedUp.Y) == Direction);
        TestTrue(TEXT("Lateral ground alignment preserves the prone longitudinal heading"),
            CrossSlope.Result.RotateVector(FVector::ForwardVector).Equals(FVector::ForwardVector, .001));
        TestTrue(TEXT("Lateral ground alignment clamps to six degrees"),
            FMath::IsNearlyEqual(FMath::RadiansToDegrees(FQuat::Identity.AngularDistance(CrossSlope.Result)), 6.0, .001));
    }
    CrossSlope.bHasChestGround = false;
    CrossSlope.Execute();
    TestTrue(TEXT("With one floor sample the existing rotation is kept"), CrossSlope.Result.Equals(FQuat::Identity));

    State->SetCharacterState(ECharacterState::Standing);
    Movement->SetMovementMode(MOVE_Falling);
    Pawn->TryRolling(FInputActionValue(true));
    TestFalse(TEXT("An ordinary fall cannot start an airborne dodge"), State->IsRolling());

    UClass* RifleLayer = LoadClass<UAnimInstance>(nullptr,
        TEXT("/Game/Blueprints/HellDiver/Animation_Locomotion/ABP_Helldiver_Rifle.ABP_Helldiver_Rifle_C"));
    if (!TestNotNull(TEXT("The rifle animation layer loads"), RifleLayer))
    {
        return false;
    }
    Anim->LinkAnimClassLayers(RifleLayer);
    const int32 Locomotion = Anim->GetStateMachineIndex(TEXT("Locomotion"));
    if (!TestTrue(TEXT("The actual Locomotion state machine is present"), Locomotion != INDEX_NONE))
    {
        return false;
    }

    const auto WaitForState = [&](const FName& Expected)
    {
        TArray<FString> States;
        for (int32 Frame = 0; Frame < 60; ++Frame)
        {
            ++GFrameCounter;
            Pawn->GetMesh()->TickAnimation(1.f / 60.f, false);
            Pawn->GetMesh()->RefreshBoneTransforms();
            const FName Current = Anim->GetCurrentStateName(Locomotion);
            if (Current == Expected)
            {
                return true;
            }
            States.AddUnique(Current.ToString());
        }
        AddError(FString::Printf(TEXT("Locomotion never entered %s. Evaluated states: %s"),
            *Expected.ToString(), *FString::Join(States, TEXT(", "))));
        return false;
    };

    // Drive the real graph with the three movement phases so a generic jump
    // cannot satisfy the directional launch and landing checks above.
    State->Reset();
    State->SetCharacterState(ECharacterState::Standing);
    Pawn->Standing();
    Movement->StopMovementImmediately();
    Movement->SetMovementMode(MOVE_Walking);
    Pawn->MoveFinish(FInputActionValue(FVector2D::ZeroVector));
    if (!WaitForState(TEXT("Idle")))
    {
        return false;
    }
    Pawn->Move(FInputActionValue(FVector2D(1, 0)));
    Pawn->TryRolling(FInputActionValue(true));
    if (!TestTrue(TEXT("The graph fixture consumes the rightward launch"), Movement->HandlePendingLaunch())
        || !WaitForState(TEXT("DodgeStart")))
    {
        return false;
    }
    Movement->Velocity.Z = -300.0;
    if (!WaitForState(TEXT("DodgeLoop")))
    {
        return false;
    }
    FHitResult GraphFloor;
    GraphFloor.bBlockingHit = true;
    GraphFloor.Normal = GraphFloor.ImpactNormal = FVector::UpVector;
    Pawn->Landed(GraphFloor);
    Movement->SetMovementMode(MOVE_Walking);
    if (!WaitForState(TEXT("DodgeEnd")))
    {
        return false;
    }
    return true;
}

#endif
