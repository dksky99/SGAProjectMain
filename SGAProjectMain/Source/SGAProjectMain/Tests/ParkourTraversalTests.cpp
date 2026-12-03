#include "CoreMinimal.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Engine/WorldInitializationValues.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "InputActionValue.h"
#include "UObject/UnrealType.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "MotionWarpingComponent.h"
#include "../Character/PlayerCharacter.h"
#include "../Character/HellDiver/PakourComponent.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FParkourTraversalTest, "SGA.Character.Parkour.Traversal",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// 세 가지 파쿠르 분류와 실제 몽타주 재생 종료 및 중단 후 상태 복원을 검증한다.
bool FParkourTraversalTest::RunTest(const FString& Parameters)
{
    const auto Values = UWorld::InitializationValues().AllowAudioPlayback(false)
        .CreatePhysicsScene(true).CreateNavigation(false).CreateAISystem(false)
        .ShouldSimulatePhysics(false).SetTransactional(false).CreateFXSystem(false);
    UWorld* World = UWorld::CreateWorld(EWorldType::EditorPreview, false,
        MakeUniqueObjectName(GetTransientPackage(), UWorld::StaticClass(), TEXT("ParkourTraversal")),
        nullptr, true, ERHIFeatureLevel::Num, &Values);
    if (!TestNotNull(TEXT("Preview world"), World))
        return false;
    GEngine->CreateNewWorldContext(EWorldType::EditorPreview).SetCurrentWorld(World);
    ON_SCOPE_EXIT { World->DestroyWorld(false); GEngine->DestroyWorldContext(World); };

    auto AddBox = [World](const FVector& Center, const FVector& Extent)
    {
        AActor* Actor = World->SpawnActor<AActor>();
        auto* Box = NewObject<UBoxComponent>(Actor);
        Actor->SetRootComponent(Box);
        Box->SetBoxExtent(Extent);
        Box->SetCollisionProfileName(TEXT("BlockAll"));
        Box->RegisterComponent();
        Actor->SetActorLocation(Center);
        return Box;
    };
    AddBox(FVector(0,0,-10), FVector(700,700,10));
    UClass* PawnClass = LoadClass<APlayerCharacter>(nullptr, TEXT("/Game/Blueprints/HellDiver/BP_HellDiver_MK2.BP_HellDiver_MK2_C"));
    FActorSpawnParameters Spawn;
    Spawn.ObjectFlags = RF_Transient;
    Spawn.bTemporaryEditorActor = true;
    Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    APlayerCharacter* Pawn = PawnClass ? World->SpawnActor<APlayerCharacter>(PawnClass, FVector(0,0,100), FRotator::ZeroRotator, Spawn) : nullptr;
    if (!TestNotNull(TEXT("Actual player Blueprint"), Pawn))
        return false;
    auto* Controller = World->SpawnActor<APlayerController>();
    const auto* ControllerProperty = FindFProperty<FObjectPropertyBase>(APawn::StaticClass(), TEXT("Controller"));
    if (!TestNotNull(TEXT("The preview player controller exists"), Controller)
        || !TestNotNull(TEXT("The test can supply a controller without initializing the HUD"), ControllerProperty))
        return false;
    World->InitializeActorsForPlay(FURL());
    Pawn->GetMesh()->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
    Pawn->GetMesh()->InitAnim(true);
    auto* Parkour = Pawn->FindComponentByClass<UPakourComponent>();
    if (!TestNotNull(TEXT("Parkour component"), Parkour) || !TestNotNull(TEXT("Anim instance"), Pawn->GetMesh()->GetAnimInstance()))
        return false;
    Parkour->Initialize();
    auto* Movement = Pawn->GetCharacterMovement();
    Movement->SetUpdatedComponent(Pawn->GetCapsuleComponent());
    if (!TestTrue(TEXT("Motion warping is bound to CharacterMovement"),
        Movement->ProcessRootMotionPreConvertToWorld.IsBound()))
        return false;
    const FVector Start(0, 0, Pawn->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 2.);
    auto ResetPawn = [&]()
    {
        Pawn->SetActorLocation(Start, false, nullptr, ETeleportType::TeleportPhysics);
        Pawn->SetActorRotation(FRotator::ZeroRotator);
        Pawn->GetStateComponent()->SetLifeState(ELifeState::Alive);
        Pawn->GetStateComponent()->Reset();
        Pawn->GetStateComponent()->SetCharacterState(ECharacterState::Standing);
        Pawn->GetCharacterMovement()->StopMovementImmediately();
        Pawn->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
    };

    struct FTraversalCase
    {
        EVaultType_C Type;
        double Height;
        double Depth;
    };
    const FTraversalCase TraversableCases[] = {
        {EVaultType_C::Vault, 90., 25.},
        {EVaultType_C::Vault, 110., 25.},
        {EVaultType_C::LowMantle, 100., 150.},
        {EVaultType_C::LowMantle, 135., 90.3}, // 가까운 Proto3 배리어와 비슷한 높이 및 깊이.
        {EVaultType_C::LowMantle, 140., 90.3},
        {EVaultType_C::HighMantle, 155., 150.},
        {EVaultType_C::HighMantle, 200., 150.},
    };
    for (const auto& [Type, Height, Depth] : TraversableCases)
    {
        ResetPawn();
        auto* Wall = AddBox(FVector(80. + Depth / 2., 0, Height / 2.), FVector(Depth / 2., 130, Height / 2.));
        // An obstacle that blocks locomotion may use Ignore for visibility traces.
        Wall->SetCollisionResponseToChannel(ECC_Visibility, ECR_Ignore);
        UPakourComponent::FTraversal Found;
        if (!TestTrue(TEXT("The real collision queries find a traversable surface"), Parkour->FindTraversal(Found)))
            return false;
        TestTrue(FString::Printf(TEXT("A %.0f cm high, %.0f cm deep obstacle uses %s"), Height, Depth,
            *UEnum::GetValueAsString(Type)), Found.Type == Type);
        TestTrue(TEXT("Warp target Z is the surface, not capsule center"),
            FMath::IsNearlyEqual(Found.LandingFeet.Z, Type == EVaultType_C::Vault ? 0. : Height, 0.1));

        // Space should still work when movement has already brought the capsule up to the obstacle.
        const double Radius = Pawn->GetCapsuleComponent()->GetScaledCapsuleRadius();
        Pawn->SetActorLocation(FVector(80. - Radius - 1., 0., Start.Z), false, nullptr, ETeleportType::TeleportPhysics);
        UPakourComponent::FTraversal CloseUp;
        TestTrue(TEXT("The same obstacle is traversable from close to its face"),
            Parkour->FindTraversal(CloseUp) && CloseUp.Type == Type);
        ResetPawn();
        auto* Roof = AddBox(FVector(100,0,Height + 100.), FVector(25,180,12));
        UPakourComponent::FTraversal Blocked;
        TestFalse(TEXT("A ceiling blocks traversal"), Parkour->FindTraversal(Blocked));
        Roof->DestroyComponent();

        const auto OriginalCollision = Pawn->GetCapsuleComponent()->GetCollisionEnabled();
        // The player can press Space after turning the camera and before the capsule catches up.
        ControllerProperty->SetObjectPropertyValue_InContainer(Pawn, Controller);
        Controller->SetControlRotation(FRotator::ZeroRotator);
        Pawn->SetActorRotation(FRotator(0, 90, 0));
        Pawn->TryPakour(FInputActionValue(true));
        if (!TestNotNull(TEXT("The configured montage starts"), Parkour->ActiveMontage.Get()))
            return false;
        TestTrue(TEXT("The montage uses root motion"), Parkour->ActiveMontage->HasRootMotion());
        TestTrue(TEXT("The montage is routed to the character's full-body slot"),
            Parkour->ActiveMontage->IsValidSlot(FName(TEXT("FullBodyAdditivePreAim"))));
        TestTrue(TEXT("Action locks during traversal"), Pawn->GetStateComponent()->IsActing());
        for (int32 Frame = 0; Frame < 240 && Parkour->ActiveMontage; ++Frame)
        {
            ++GFrameCounter;
            constexpr float Delta = 1.f / 60.f;
            // The preview world does not tick CharacterMovement like PIE.
            // Feed extracted animation root motion through the same warp delegate.
            Pawn->GetMesh()->TickAnimation(Delta, true);
            const FRootMotionMovementParams RootMotion = Pawn->GetMesh()->ConsumeRootMotion();
            if (RootMotion.bHasRootMotion && Parkour->ActiveMontage)
            {
                const FTransform Motion = Movement->ConvertLocalRootMotionToWorld(RootMotion.GetRootMotionTransform(), Delta);
                Pawn->SetActorLocationAndRotation(Pawn->GetActorLocation() + Motion.GetTranslation(),
                    Motion.GetRotation() * Pawn->GetActorQuat(), false, nullptr, ETeleportType::TeleportPhysics);
            }
            Pawn->GetMesh()->RefreshBoneTransforms();
            Parkour->TickComponent(1.f / 60.f, LEVELTICK_All, nullptr);
        }
        TestNull(TEXT("Montage ends"), Parkour->ActiveMontage.Get());
        TestFalse(TEXT("Finishing unblocks another action"), Pawn->GetStateComponent()->IsActing());
        TestTrue(TEXT("Original collision mode is restored"), Pawn->GetCapsuleComponent()->GetCollisionEnabled() == OriginalCollision);
        TestNull(TEXT("Start warp target is cleared"), Pawn->GetMotionWarp()->FindWarpTarget(FName(TEXT("VaultStart"))));
        TestNull(TEXT("Warp target is cleared"), Pawn->GetMotionWarp()->FindWarpTarget(FName(TEXT("VaultEnd"))));
        const FVector ActualFeet = Pawn->GetActorLocation() - FVector(0,0,Pawn->GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
        TestTrue(FString::Printf(TEXT("Root motion reaches %s from the expected side, actual feet %s"),
            *Found.LandingFeet.ToCompactString(), *ActualFeet.ToCompactString()), FVector::Dist(Found.LandingFeet, ActualFeet) < 15.);

        ControllerProperty->SetObjectPropertyValue_InContainer(Pawn, nullptr);
        ResetPawn();
        Parkour->TriggerPakour();
        if (!TestNotNull(TEXT("Traversal restarts"), Parkour->ActiveMontage.Get()))
            return false;
        Pawn->GetMesh()->GetAnimInstance()->Montage_Stop(0.f, Parkour->ActiveMontage);
        for (int32 Frame = 0; Frame < 10 && Parkour->ActiveMontage; ++Frame)
        {
            ++GFrameCounter;
            Pawn->GetMesh()->TickAnimation(1.f / 60.f, false);
            Pawn->GetMesh()->RefreshBoneTransforms();
            Parkour->TickComponent(1.f / 60.f, LEVELTICK_All, nullptr);
        }
        TestFalse(TEXT("Interruption releases the action"), Pawn->GetStateComponent()->IsActing());
        TestTrue(TEXT("Interruption restores collision"), Pawn->GetCapsuleComponent()->GetCollisionEnabled() == OriginalCollision);
        Wall->DestroyComponent();
    }
    ResetPawn();
    UPakourComponent::FTraversal Found;
    TestFalse(TEXT("Removing the previous obstacle clears the result"), Parkour->FindTraversal(Found));

    // Each obstacle is otherwise in reach. These cases isolate the height rules and the landing surface.
    const FVector2D RejectedCases[] = {
        {45., 150.},   // Ordinary walking step.
        {111., 25.},   // Too high for a vault and too narrow to stand on.
        {201., 150.},
    };
    for (const FVector2D& Dimensions : RejectedCases)
    {
        const double Height = Dimensions.X;
        const double Depth = Dimensions.Y;
        auto* Wall = AddBox(FVector(80. + Depth / 2., 0, Height / 2.), FVector(Depth / 2., 130, Height / 2.));
        TestFalse(FString::Printf(TEXT("Rejects a %.0f cm high, %.0f cm deep obstacle"), Height, Depth),
            Parkour->FindTraversal(Found));
        Wall->DestroyComponent();
    }

    // The same 140 cm boundary must be measured from the ground even if the capsule floats 2 cm above it.
    auto* RaisedGround = AddBox(FVector(-95., 0., 20.), FVector(145., 180., 20.));
    auto* RaisedLedge = AddBox(FVector(155., 0., 90.5), FVector(75., 130., 90.5));
    Pawn->SetActorLocation(Start + FVector(0, 0, 40.), false, nullptr, ETeleportType::TeleportPhysics);
    TestTrue(TEXT("A 141 cm ledge above raised ground selects the high mantle despite the capsule gap"),
        Parkour->FindTraversal(Found) && Found.Type == EVaultType_C::HighMantle);
    RaisedLedge->DestroyComponent();
    RaisedGround->DestroyComponent();
    return true;
}
#endif
