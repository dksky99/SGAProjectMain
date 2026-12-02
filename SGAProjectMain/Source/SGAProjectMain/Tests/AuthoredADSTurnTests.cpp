#include "CoreMinimal.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Camera/PlayerCameraManager.h"
#include "Components/CapsuleComponent.h"
#include "Components/ChildActorComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Engine/WorldInitializationValues.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "InputActionValue.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "UObject/UnrealType.h"
#include "../Character/PlayerCharacter.h"
#include "../Character/HellDiver/HellDiverAnimInstance.h"
#include "../Character/HellDiver/HellDiverInvenComponent.h"
#include "../Character/HellDiver/HellDiverStateComponent.h"
#include "../Character/HellDiver/HellDiverStatComponent.h"
#include "../Gun/GunBase.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAuthoredADSTurnTest, "SGA.Character.UpperBodyAim.AuthoredADSTurn",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAuthoredADSTurnTest::RunTest(const FString& Parameters)
{
    const auto Values = UWorld::InitializationValues().AllowAudioPlayback(false).RequiresHitProxies(false)
        .CreatePhysicsScene(true).CreateNavigation(false).CreateAISystem(false)
        .ShouldSimulatePhysics(false).SetTransactional(false).CreateFXSystem(false);
    UWorld* World = UWorld::CreateWorld(EWorldType::EditorPreview, false,
        MakeUniqueObjectName(GetTransientPackage(), UWorld::StaticClass(), TEXT("AuthoredADSTurn")),
        nullptr, true, ERHIFeatureLevel::Num, &Values);
    if (!TestNotNull(TEXT("Preview world"), World))
        return false;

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

    struct FCase
    {
        const TCHAR* Layer;
        const TCHAR* GunClass;
        ECharacterState Stance;
        float TargetYaw;
    };
    const FCase Cases[] = {
        { TEXT("Rifle"), TEXT("/Game/Blueprints/Gun/Assault_Rifle/BP_AR_P_Liberator.BP_AR_P_Liberator_C"), ECharacterState::Standing, -60.f },
        { TEXT("Rifle"), TEXT("/Game/Blueprints/Gun/Assault_Rifle/BP_AR_P_Liberator.BP_AR_P_Liberator_C"), ECharacterState::Standing, 60.f },
        { TEXT("Rifle"), TEXT("/Game/Blueprints/Gun/Assault_Rifle/BP_AR_P_Liberator.BP_AR_P_Liberator_C"), ECharacterState::Crouching, 60.f },
        { TEXT("Pistol"), TEXT("/Game/Blueprints/Gun/Pistol/BP_Pt_Peacemaker.BP_Pt_Peacemaker_C"), ECharacterState::Standing, 60.f },
        { TEXT("Rifle"), TEXT("/Game/Blueprints/Gun/Assault_Rifle/BP_AR_P_Liberator.BP_AR_P_Liberator_C"), ECharacterState::Proning, 90.f },
        { TEXT("Pistol"), TEXT("/Game/Blueprints/Gun/Pistol/BP_Pt_Peacemaker.BP_Pt_Peacemaker_C"), ECharacterState::Proning, 90.f }
    };
    for (const FCase& Case : Cases)
    {
        const FString Name = FString::Printf(TEXT("%s/%s/%+.0f"), Case.Layer,
            *UEnum::GetValueAsString(Case.Stance), Case.TargetYaw);
        auto* Pawn = PawnClass ? World->SpawnActor<APlayerCharacter>(PawnClass, Start, FRotator::ZeroRotator, Spawn) : nullptr;
        auto* Controller = World->SpawnActor<APlayerController>();
        UClass* GunClass = LoadClass<AGunBase>(nullptr, Case.GunClass);
        auto* Gun = GunClass ? World->SpawnActor<AGunBase>(GunClass, Start, FRotator::ZeroRotator, Spawn) : nullptr;
        const auto* ControllerField = FindFProperty<FObjectPropertyBase>(APawn::StaticClass(), TEXT("Controller"));
        const auto* GunField = FindFProperty<FObjectPropertyBase>(UHellDiverInvenComponent::StaticClass(), TEXT("_equippedGun"));
        if (Controller && !Controller->PlayerCameraManager)
        {
            Controller->PlayerCameraManager = World->SpawnActor<APlayerCameraManager>();
        }
        if (!TestTrue(Name + TEXT(" preview character, weapon and controller"), Pawn && Gun && Controller
            && Controller->PlayerCameraManager && ControllerField && GunField))
            return false;

        // Exercise the real mesh, gun sockets, animation graph and rotation code without starting missions or HUD.
        ControllerField->SetObjectPropertyValue_InContainer(Pawn, Controller);
        Pawn->RegisterAllComponents();
        Gun->RegisterAllComponents();
        GunField->SetObjectPropertyValue_InContainer(Pawn->GetInvenComponent(), Gun);
        auto* Stats = static_cast<UActorComponent*>(Pawn->GetStatComponent());
        auto* State = Pawn->GetStateComponent();
        auto* StateLifecycle = static_cast<UActorComponent*>(State);
        Stats->BeginPlay();
        StateLifecycle->BeginPlay();
        ON_SCOPE_EXIT
        {
            StateLifecycle->EndPlay(EEndPlayReason::RemovedFromWorld);
            Stats->EndPlay(EEndPlayReason::RemovedFromWorld);
            Gun->Destroy();
            Pawn->Destroy();
            Controller->PlayerCameraManager->Destroy();
            Controller->Destroy();
        };
        auto* Mesh = Pawn->GetMesh();
        auto* Movement = Pawn->GetCharacterMovement();
        Movement->SetUpdatedComponent(Pawn->GetCapsuleComponent());
        Movement->SetMovementMode(MOVE_Walking);
        Pawn->GetCapsuleComponent()->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Gun->SetActorEnableCollision(false);
        Mesh->InitAnim(true);
        auto* Anim = Cast<UHellDiverAnimInstance>(Mesh->GetAnimInstance());
        auto* GunMesh = Gun->GetMesh();
        auto* Camera = Pawn->GetCurCamera();
        const FName WeaponSocket(TEXT("cc_weaponbone_r_socket"));
        const FName RightHand(TEXT("hand_r"));
        if (!TestTrue(Name + TEXT(" MK5, camera and actual attachment sockets"), Anim && Camera && GunMesh
            && Mesh->DoesSocketExist(WeaponSocket) && GunMesh->DoesSocketExist(TEXT("Muzzle"))))
            return false;

        const FString LayerPath = FString::Printf(
            TEXT("/Game/Blueprints/HellDiver/Animation_Locomotion/ABP_Helldiver_%s.ABP_Helldiver_%s_C"),
            Case.Layer, Case.Layer);
        UClass* LayerClass = LoadClass<UAnimInstance>(nullptr, *LayerPath);
        if (!TestNotNull(Name + TEXT(" weapon layer class"), LayerClass))
            return false;
        Anim->LinkAnimClassLayers(LayerClass);
        auto* Layer = Anim->GetLinkedAnimLayerInstanceByClass(LayerClass);
        const int32 IdleMachine = Layer ? Layer->GetStateMachineIndex(TEXT("IdleSM")) : INDEX_NONE;
        const auto* SelectedTurn = FindFProperty<FObjectPropertyBase>(LayerClass, TEXT("_finalTurnAnim"));
        if (!TestTrue(Name + TEXT(" authored turn state machine"), IdleMachine != INDEX_NONE && SelectedTurn))
            return false;

        GunMesh->AttachToComponent(Mesh, FAttachmentTransformRules::SnapToTargetNotIncludingScale, WeaponSocket);
        State->SetCharacterState(Case.Stance);
        State->SetWeaponState(EWeaponType::Gun);
        Camera->SetAbsolute(true, true, true);
        constexpr float Step = 1.f / 60.f;
        const auto Tick = [&](float Yaw, float Pitch = 8.f)
        {
            const FRotator Look(Pitch, Yaw, 0.f);
            const FVector CameraOrigin = Start + FVector(0.f, 0.f, 54.f);
            Controller->SetControlRotation(Look);
            FMinimalViewInfo CameraView;
            CameraView.Location = CameraOrigin;
            CameraView.Rotation = Look;
            Controller->PlayerCameraManager->SetCameraCachePOV(CameraView);
            Camera->SetWorldLocationAndRotation(CameraOrigin, Look);
            Pawn->FaceRotation(Look, Step);
            Movement->PhysicsRotation(Step);
            Pawn->CalcFocusingLoc();
            ++GFrameCounter;
            Mesh->TickAnimation(Step, false);
            Mesh->RefreshBoneTransforms();
            GunMesh->UpdateComponentToWorld();
        };

        Tick(0.f);
        const FTransform SocketToHand = Mesh->GetSocketTransform(WeaponSocket, RTS_Component)
            .GetRelativeTransform(Mesh->GetSocketTransform(RightHand, RTS_Component));
        FTransform MuzzleToHand = Gun->GetMuzzleRelate() * SocketToHand;
        MuzzleToHand.SetScale3D(FVector::OneVector);
        Anim->SetWeaponOffset(MuzzleToHand, true);
        const auto Warm = [&](int32 Frames)
        {
            for (int32 Frame = 0; Frame < Frames; ++Frame)
                Tick(0.f);
        };
        Warm(120);

        const auto* LayerAimWeight = FindFProperty<FFloatProperty>(LayerClass, TEXT("_actionAimAlpha"));
        if (!TestNotNull(Name + TEXT(" linked Aim Offset weight"), LayerAimWeight))
            return false;
        const auto Angle = [](const FVector& A, const FVector& B)
        {
            return FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(A, B), -1.0, 1.0)));
        };
        const auto Error = [&]()
        {
            const FTransform Muzzle = Gun->GetMuzzleTrans();
            return Angle(Muzzle.GetUnitAxis(EAxis::X), (Pawn->GetFocusingLoc() - Muzzle.GetLocation()).GetSafeNormal());
        };
        const bool bProne = Case.Stance == ECharacterState::Proning;
        for (bool bADS : {false, true})
        {
            State->SetAiming(bADS);
            double MaxError = 0.;
            const TArray<float> Yaws = bProne ? TArray<float>{0.f, 90.f, -90.f, 179.f}
                : TArray<float>{0.f, -45.f, 45.f};
            for (float Yaw : Yaws)
            {
                for (int32 Frame = 0; Frame < 95; ++Frame)
                    Tick(Yaw);
                MaxError = FMath::Max(MaxError, Error());
                if (!bADS || bProne)
                    TestTrue(Name + TEXT(" authored Hip or Prone Aim Offset contributes"),
                        LayerAimWeight->GetPropertyValue_InContainer(Layer) >= .99f);
            }
            AddInfo(FString::Printf(TEXT("%s mode=%s worst settled error=%.3f"), *Name, bADS ? TEXT("ADS") : TEXT("Hip"), MaxError));
            TestTrue(Name + (bADS ? TEXT(" ADS aligns on either side") : TEXT(" stationary hip aligns on either side")), MaxError <= 2.);
        }
        if (bProne)
            continue;

        Warm(110);
        FTransform Muzzle = Gun->GetMuzzleTrans();
        const double InitialError = Angle(Muzzle.GetUnitAxis(EAxis::X),
            (Pawn->GetFocusingLoc() - Muzzle.GetLocation()).GetSafeNormal());
        FVector Previous = Muzzle.GetUnitAxis(EAxis::X);
        double PeakStep = 0.;
        int32 PeakFrame = INDEX_NONE;
        double PeakTurnStep = 0.;
        double TailError = 0.;
        float MinADSWeight = 1.f;
        int32 TurnFrames = 0;
        bool bReachedRecovery = false;
        FString Clip;
        TArray<FString> States;
        double SideSweepError = 0.;
        int32 FirstTurnFrame = INDEX_NONE;
        const int32 ThresholdFrame = FMath::RoundToInt(FMath::Abs(Case.TargetYaw));
        for (int32 Frame = 0; Frame < ThresholdFrame + 150; ++Frame)
        {
            Tick(FMath::Sign(Case.TargetYaw) * static_cast<float>(FMath::Min(Frame, ThresholdFrame)));
            Muzzle = Gun->GetMuzzleTrans();
            const FVector Current = Muzzle.GetUnitAxis(EAxis::X);
            const double FrameAngle = Angle(Current, Previous);
            if (FrameAngle > PeakStep)
            {
                PeakStep = FrameAngle;
                PeakFrame = Frame;
            }
            Previous = Current;
            MinADSWeight = FMath::Min(MinADSWeight, Anim->GetStableADSUpperBodyWeight());
            const FName IdleState = Layer->GetCurrentStateName(IdleMachine);
            States.AddUnique(IdleState.ToString());
            if (IdleState == TEXT("TurnInPlaceEntry") || IdleState == TEXT("TurnInPlaceRecovery"))
            {
                if (FirstTurnFrame == INDEX_NONE)
                    FirstTurnFrame = Frame;
                ++TurnFrames;
                bReachedRecovery |= IdleState == TEXT("TurnInPlaceRecovery");
                PeakTurnStep = FMath::Max(PeakTurnStep, FrameAngle);
                if (const UObject* Sequence = SelectedTurn->GetObjectPropertyValue_InContainer(Layer))
                    Clip = Sequence->GetName();
            }
            if (Frame >= ThresholdFrame - 30 && Frame < ThresholdFrame)
                SideSweepError = FMath::Max(SideSweepError, Error());
            if (Frame >= ThresholdFrame + 130)
                TailError = FMath::Max(TailError, Angle(Current, (Pawn->GetFocusingLoc() - Muzzle.GetLocation()).GetSafeNormal()));
        }
        const double CapsuleError = FMath::Abs(FMath::FindDeltaAngleDegrees(Pawn->GetActorRotation().Yaw, Case.TargetYaw));
        AddInfo(FString::Printf(
            TEXT("%s clip=%s states=[%s] frames=%d start=%.2f settled=%.2f maxStep=%.2f inTurn=%.2f ADS=%.2f capsule=%.2f peakFrame=%d firstTurnFrame=%d sideSweepError=%.2f"),
            *Name, *Clip, *FString::Join(States, TEXT(",")), TurnFrames, InitialError, TailError,
            PeakStep, PeakTurnStep, MinADSWeight, CapsuleError, PeakFrame, FirstTurnFrame, SideSweepError));
        TestTrue(Name + TEXT(" plays the authored 90-degree clip through recovery"), TurnFrames > 10 && bReachedRecovery && Clip.Contains(TEXT("90")));
        TestTrue(Name + TEXT(" enters at the configured angle without waiting for the root offset"),
            FirstTurnFrame >= ThresholdFrame && FirstTurnFrame <= ThresholdFrame + 2);
        TestTrue(Name + TEXT(" keeps aiming during the gradual approach to the turn"), SideSweepError <= 5.);
        TestTrue(Name + TEXT(" ADS overlay remains at full weight during the turn"), MinADSWeight >= .99f);
        TestTrue(Name + TEXT(" actual muzzle reaches the target to within 2 degrees"), InitialError <= 2.0 && TailError <= 2.0 && CapsuleError <= 2.0);
        TestTrue(Name + TEXT(" muzzle never exceeds a 6-degree change between 60 Hz frames"), PeakStep <= 6.0);
        for (bool bADS : {false, true})
        {
            State->SetAiming(bADS);
            const float From = Pawn->GetActorRotation().Yaw;
            const float To = FRotator::NormalizeAxis(From + Case.TargetYaw);
            for (int32 Frame = 0; Frame < 35; ++Frame)
                Tick(From);
            if (!bADS)
            {
                // The hip case also starts with the automatic move-stop facing callback active.
                Movement->bOrientRotationToMovement = true;
                Pawn->MoveFinish(FInputActionValue(FVector2D::ZeroVector));
                Controller->SetControlRotation(FRotator(8.f, From + 25.f, 0.f));
                Pawn->OnCharacterMovementUpdated.Broadcast(Step, Pawn->GetActorLocation(), FVector::ZeroVector);
                TestTrue(Name + TEXT(" hip starts beside a pending movement-stop turn"), Pawn->HasPendingStopTurn());
            }
            const FName UpperBones[] = { TEXT("spine_03"), TEXT("clavicle_r"), TEXT("upperarm_r"),
                TEXT("clavicle_l"), TEXT("upperarm_l") };
            FQuat PreviousWorld[UE_ARRAY_COUNT(UpperBones)];
            FQuat PreviousRelative[UE_ARRAY_COUNT(UpperBones)];
            double PeakWorld[UE_ARRAY_COUNT(UpperBones)] = {};
            double PeakRelative[UE_ARRAY_COUNT(UpperBones)] = {};
            double PeakUpperBodyStep = 0.;
            const auto MeasureUpperBody = [&](bool bCompare)
            {
                const FQuat InversePelvis = Mesh->GetSocketQuaternion(TEXT("pelvis")).Inverse();
                for (int32 Index = 0; Index < UE_ARRAY_COUNT(UpperBones); ++Index)
                {
                    const FQuat WorldRotation = Mesh->GetSocketQuaternion(UpperBones[Index]);
                    const FQuat PelvisRelative = (InversePelvis * WorldRotation).GetNormalized();
                    if (bCompare)
                    {
                        PeakWorld[Index] = FMath::Max(PeakWorld[Index], FMath::RadiansToDegrees(
                            PreviousWorld[Index].AngularDistance(WorldRotation)));
                        PeakRelative[Index] = FMath::Max(PeakRelative[Index], FMath::RadiansToDegrees(
                            PreviousRelative[Index].AngularDistance(PelvisRelative)));
                        PeakUpperBodyStep = FMath::Max3(PeakUpperBodyStep, PeakWorld[Index], PeakRelative[Index]);
                    }
                    PreviousWorld[Index] = WorldRotation;
                    PreviousRelative[Index] = PelvisRelative;
                }
            };
            MeasureUpperBody(false);
            FVector LastMuzzleDirection = Gun->GetMuzzleTrans().GetUnitAxis(EAxis::X);
            double AbruptPeak = 0.;
            float MinStableUpperBodyWeight = 1.f;
            int32 AbruptFirst = INDEX_NONE;
            for (int32 Frame = 0; Frame < 150; ++Frame)
            {
                Tick(To);
                MeasureUpperBody(true);
                MinStableUpperBodyWeight = FMath::Min(MinStableUpperBodyWeight, Anim->GetStableADSUpperBodyWeight());
                const FVector Current = Gun->GetMuzzleTrans().GetUnitAxis(EAxis::X);
                AbruptPeak = FMath::Max(AbruptPeak, Angle(Current, LastMuzzleDirection));
                LastMuzzleDirection = Current;
                if (AbruptFirst == INDEX_NONE && Layer->GetCurrentStateName(IdleMachine) == TEXT("TurnInPlaceEntry"))
                    AbruptFirst = Frame;
            }
            const double SettledError = Error();
            AddInfo(FString::Printf(TEXT("%s abruptMode=%s first=%d peak=%.2f settled=%.3f"),
                *Name, bADS ? TEXT("ADS") : TEXT("Hip"), AbruptFirst, AbruptPeak, SettledError));
            AddInfo(FString::Printf(TEXT("%s mode=%s stable=%.2f worldBoneSteps=[%.2f,%.2f,%.2f,%.2f,%.2f] pelvisRelative=[%.2f,%.2f,%.2f,%.2f,%.2f]"),
                *Name, bADS ? TEXT("ADS") : TEXT("Hip"), MinStableUpperBodyWeight,
                PeakWorld[0], PeakWorld[1], PeakWorld[2], PeakWorld[3], PeakWorld[4],
                PeakRelative[0], PeakRelative[1], PeakRelative[2], PeakRelative[3], PeakRelative[4]));
            TestTrue(Name + TEXT(" upper body pose stays selected across the entire turn"), MinStableUpperBodyWeight >= .99f);
            if (!bADS)
            {
                TestTrue(Name + TEXT(" hip Aim Offset is still enabled after the turn"),
                    LayerAimWeight->GetPropertyValue_InContainer(Layer) >= .99f);
                TestTrue(Name + TEXT(" hip turn keeps the chest and arms continuous at 60 Hz"), PeakUpperBodyStep <= 8.);
            }
            TestTrue(Name + TEXT(" abrupt turn enters immediately"), AbruptFirst >= 0 && AbruptFirst <= 2);
            TestTrue(Name + TEXT(" abrupt turn follows without a muzzle jump"), AbruptPeak <= 4.25);
            TestTrue(Name + TEXT(" abrupt turn reacquires the target"), SettledError <= 2.);
        }

        // Reuse the standing rifle and pistol fixtures for both directions of the real linked stance clip.
        if (Case.Stance != ECharacterState::Standing || Case.TargetYaw < 0.f)
            continue;

        const FName GripSocket = GunMesh->DoesSocketExist(TEXT("LeftGrip")) ? TEXT("LeftGrip") : TEXT("IK_left");
        const auto GripError = [&]()
        {
            return FVector::Distance(Mesh->GetSocketLocation(TEXT("hand_l")), GunMesh->GetSocketLocation(GripSocket));
        };
        const float Facing = Pawn->GetActorRotation().Yaw;
        for (bool bADS : {false, true})
        {
            State->SetAiming(bADS);
            for (bool bCrouch : {true, false})
            {
                for (int32 Frame = 0; Frame < 40; ++Frame)
                    Tick(Facing);
                const FString Transition = FString::Printf(TEXT("%s %s %s"), Case.Layer,
                    bADS ? TEXT("ADS") : TEXT("Hip"), bCrouch ? TEXT("StandToCrouch") : TEXT("CrouchToStand"));
                const double InitialGripError = GripError();
                Pawn->TryCrouch(FInputActionValue(true));
                TestTrue(Transition + TEXT(" acquires the posture lock"), State->IsMotionChanging());
                float MinAim = 1.f, MinUpperBody = 1.f, MinGrip = 1.f;
                double PeakMuzzleError = 0., PeakGripError = 0.;
                int32 Frames = 0;
                while (State->IsMotionChanging() && Frames < 120)
                {
                    Tick(Facing + FMath::Min(12.f, static_cast<float>(Frames)) * .5f);
                    MinAim = FMath::Min(MinAim, Anim->GetUpperBodyAimAlpha());
                    MinUpperBody = FMath::Min(MinUpperBody, Anim->GetStableADSUpperBodyWeight());
                    MinGrip = FMath::Min(MinGrip, Anim->_upperBodyLeftHandAlpha);
                    PeakMuzzleError = FMath::Max(PeakMuzzleError, Error());
                    PeakGripError = FMath::Max(PeakGripError, GripError());
                    ++Frames;
                }
                for (int32 Frame = 0; Frame < 40; ++Frame)
                    Tick(Facing + 6.f);
                const double SettledGripError = GripError();
                AddInfo(FString::Printf(TEXT("%s frames=%d aim=%.3f upper=%.3f grip=%.3f muzzleError=%.3f gripError=%.3f initialGrip=%.3f settledGrip=%.3f"),
                    *Transition, Frames, MinAim, MinUpperBody, MinGrip, PeakMuzzleError, PeakGripError, InitialGripError, SettledGripError));
                TestTrue(Transition + TEXT(" plays and completes"), Frames >= 3 && !State->IsMotionChanging());
                TestEqual(Transition + TEXT(" reaches the requested stance"), State->GetCharacterState(),
                    bCrouch ? ECharacterState::Crouching : ECharacterState::Standing);
                TestTrue(Transition + TEXT(" keeps muzzle, upper body and grip enabled across the clip"),
                    MinAim >= .99f && MinUpperBody >= .99f && MinGrip >= .99f);
                TestTrue(Transition + TEXT(" tracks the aim point within 2 degrees"), PeakMuzzleError <= 2.);
                // Non-stretch IK can already fall short in one endpoint pose. Catch any extra release during the blend.
                TestTrue(Transition + TEXT(" grip error stays near the settled poses on both sides"),
                    PeakGripError <= FMath::Max(InitialGripError, SettledGripError) + 1.);
            }
        }
    }
    return !HasAnyErrors();
}

#endif  // WITH_DEV_AUTOMATION_TESTS

