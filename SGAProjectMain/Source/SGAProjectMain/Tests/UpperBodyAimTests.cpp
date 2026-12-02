#include "CoreMinimal.h"
#include <limits>
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Animation/AnimInstanceProxy.h"
#include "Animation/AnimationPoseData.h"
#include "Animation/AnimSequence.h"
#include "AnimationRuntime.h"
#include "BoneControllers/AnimNode_TwoBoneIK.h"
#include "../Gun/GunBase.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Engine/WorldInitializationValues.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "UObject/UnrealType.h"
#include "../Character/PlayerCharacter.h"
#include "../Character/HellDiver/HellDiverAnimInstance.h"
#include "../Character/HellDiver/HellDiverInvenComponent.h"
#include "../Character/HellDiver/HellDiverStateComponent.h"
#include "../Character/Animation/AnimNode_UpperBodyAim.h"
#include "../Character/Animation/UpperBodyAimMath.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUpperBodyAimRayTest, "SGA.Character.UpperBodyAim.TranslatedMuzzleRay",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FUpperBodyAimRayTest::RunTest(const FString& Parameters)
{
    for (double WorldYaw : {0., 37., 179., -179.})
    for (double Distance : {100., 500., 10000.})
    for (double Heading : {-130., -45., 0., 45., 130.})
    {
        const FQuat WorldRotation(FVector::UpVector, FMath::DegreesToRadians(WorldYaw));
        const FVector Origin(125., -70., 30.);
        const FVector Pivot = Origin + WorldRotation.RotateVector(FVector(15., -20., 125.));
        const FVector Muzzle = Pivot + WorldRotation.RotateVector(FVector(45., 12., 7.));
        const FVector Forward = WorldRotation.RotateVector(FVector::ForwardVector);
        const FVector Target = Pivot + WorldRotation.RotateVector(FRotator(20., Heading, 0.).Vector() * Distance);
        FQuat Q;
        TestTrue(TEXT("A reachable translated muzzle ray has a solution"), UpperBodyAimMath::SolveRayRotation(Pivot, Muzzle, Forward, Target, Q));
        const FVector SolvedMuzzle = Pivot + Q.RotateVector(Muzzle - Pivot);
        const FVector SolvedForward = Q.RotateVector(Forward).GetSafeNormal();
        const FVector Direction = (Target - SolvedMuzzle).GetSafeNormal();
        TestTrue(TEXT("The muzzle ray, rather than a ray from the hand, hits the target"), FVector::DotProduct(SolvedForward, Direction) > .999999);
        TestTrue(TEXT("Shoulder to muzzle distance is preserved"), FMath::IsNearlyEqual((SolvedMuzzle - Pivot).Size(), (Muzzle - Pivot).Size(), .00001));
    }
    const FQuat LargeShoulderTurn(FVector::UpVector, FMath::DegreesToRadians(120.0));
    const auto ShoulderDegrees = [&](float Guard)
    {
        return FMath::RadiansToDegrees(FQuat::Identity.AngularDistance(
            UpperBodyAimMath::GuardPostMoveShoulder(LargeShoulderTurn, Guard)));
    };
    TestTrue(TEXT("Post-move recovery limits the residual shoulder correction to 24 degrees"),
        FMath::IsNearlyEqual(ShoulderDegrees(1.f), 24.0, .001));
    TestTrue(TEXT("The shoulder limit eases away without jumping straight to the full correction"),
        FMath::IsNearlyEqual(ShoulderDegrees(.5f), 72.0, .001));
    TestTrue(TEXT("Ordinary aim keeps the original shoulder solve"),
        FMath::IsNearlyEqual(ShoulderDegrees(0.f), 120.0, .001));

    FQuat Q;
    TestFalse(TEXT("A target inside the rigid arm's unreachable sphere is rejected"),
        UpperBodyAimMath::SolveRayRotation(FVector::ZeroVector, FVector(100., 0., 0.), FVector::YAxisVector, FVector(1.,0.,0.), Q));
    TestFalse(TEXT("A zero forward vector is rejected"),
        UpperBodyAimMath::SolveRayRotation(FVector::ZeroVector, FVector(1.,0.,0.), FVector::ZeroVector, FVector(100.,0.,0.), Q));
    TestFalse(TEXT("Non-finite target coordinates are rejected"),
        UpperBodyAimMath::SolveRayRotation(FVector::ZeroVector, FVector(1.,0.,0.), FVector::XAxisVector,
            FVector(std::numeric_limits<double>::quiet_NaN(),0.,0.), Q));
    return true;
}

namespace
{
    struct FTestableUpperBodyAim : FAnimNode_UpperBodyAim
    {
        using FAnimNode_UpperBodyAim::InitializeBoneReferences;
        using FAnimNode_UpperBodyAim::EvaluateSkeletalControl_AnyThread;
        using FAnimNode_UpperBodyAim::IsValidToEvaluate;
        using FAnimNode_UpperBodyAim::UpdateInternal;
    };
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUpperBodyAimPoseTest, "SGA.Character.UpperBodyAim.ActualSkeletonPose",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
// 척추와 팔의 포즈 보정이 자세별로 계산되며 몸통 입력을 쓸 수 없을 때도 팔 경로를 평가하는지 검사한다.
bool FUpperBodyAimPoseTest::RunTest(const FString& Parameters)
{
    const UWorld::InitializationValues IVS = UWorld::InitializationValues()
        .AllowAudioPlayback(false).RequiresHitProxies(false).CreatePhysicsScene(false)
        .CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false)
        .EnableTraceCollision(false).SetTransactional(false).CreateFXSystem(false);
    UWorld* World = UWorld::CreateWorld(EWorldType::EditorPreview, false,
        MakeUniqueObjectName(GetTransientPackage(), UWorld::StaticClass(), TEXT("UpperBodyAimPose")),
        nullptr, true, ERHIFeatureLevel::Num, &IVS);
    if (!TestNotNull(TEXT("Preview world exists"), World) || !TestNotNull(TEXT("Engine exists"), GEngine)) return false;
    GEngine->CreateNewWorldContext(EWorldType::EditorPreview).SetCurrentWorld(World);
    ON_SCOPE_EXIT { World->DestroyWorld(false); GEngine->DestroyWorldContext(World); };
    UClass* PawnClass = LoadClass<APlayerCharacter>(nullptr, TEXT("/Game/Blueprints/HellDiver/BP_HellDiver_MK2.BP_HellDiver_MK2_C"));
    if (!TestNotNull(TEXT("Actual player Blueprint loads"), PawnClass)) return false;
    FActorSpawnParameters Spawn;
    Spawn.ObjectFlags = RF_Transient; Spawn.bDeferConstruction = true; Spawn.bTemporaryEditorActor = true;
    Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    APlayerCharacter* Pawn = World->SpawnActor<APlayerCharacter>(PawnClass, FVector::ZeroVector, FRotator::ZeroRotator, Spawn);
    if (!TestNotNull(TEXT("Actual player exists"), Pawn)) return false;
    auto* Mesh = Pawn->GetMesh(); Mesh->InitAnim(true);
    UAnimInstance* Anim = Mesh->GetAnimInstance();
    if (!TestNotNull(TEXT("Main animation instance initializes"), Anim)) return false;
    ++GFrameCounter; Mesh->TickAnimation(1.f/60.f, false); Mesh->RefreshBoneTransforms();
    // This isolated solve owns its pose; it does not reach into protected live proxy state.
    FAnimInstanceProxy Proxy(Anim);
    TArray<FBoneIndexType> Required;
    for (int32 I=0; I<Mesh->GetSkeletalMeshAsset()->GetRefSkeleton().GetNum(); ++I) Required.Add(I);
    FBoneContainer Bones(Required, UE::Anim::FCurveFilterSettings(), *Mesh->GetSkeletalMeshAsset());
    if (!TestTrue(TEXT("Required bones are initialized"), Bones.GetCompactPoseNumBones() > 0)) return false;
    const auto Compact = [&](const TCHAR* Name)
    { return Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(Mesh->GetBoneIndex(Name))); };
    const FCompactPoseBoneIndex Chest = Compact(TEXT("spine_03"));
    const FCompactPoseBoneIndex Hand = Compact(TEXT("hand_r"));
    const FCompactPoseBoneIndex Upper = Compact(TEXT("upperarm_r"));
    const FCompactPoseBoneIndex Lower = Compact(TEXT("lowerarm_r"));
    const FCompactPoseBoneIndex LeftUpper=Compact(TEXT("upperarm_l")), LeftLower=Compact(TEXT("lowerarm_l")), LeftHand=Compact(TEXT("hand_l"));
    if (!TestTrue(TEXT("All required aim bones exist"), Chest != INDEX_NONE && Hand != INDEX_NONE && Upper != INDEX_NONE && Lower != INDEX_NONE
        && LeftUpper != INDEX_NONE && LeftLower != INDEX_NONE && LeftHand != INDEX_NONE)) return false;
    const FVector Forward(0.,1.,0.), Up(0.,0.,1.);
    FMemMark Mark(FMemStack::Get());
    FComponentSpacePoseContext Reference(&Proxy); Reference.Pose.InitPose(&Bones);
    // Use the actual ARP reference pose to identify the model's forward direction per bone.
    const FQuat ChestReference = Reference.Pose.GetComponentSpaceTransform(Chest).GetRotation();
    for (double RootYaw : {-130., -90., 0., 90., 130.})
    for (double Heading : {-80., 35., 80.})
    for (double Pitch : {-40., 20., 40.})
    for (double ExistingChestYaw : {0.,25.})
    {
        FMemMark FrameMark(FMemStack::Get());
        FComponentSpacePoseContext Output(&Proxy); Output.Pose.InitPose(&Bones);
        const FQuat RootRotation(Up, FMath::DegreesToRadians(RootYaw));
        const int32 Count = Bones.GetCompactPoseNumBones();
        TArray<FTransform> Before;
        for (int32 I=0; I<Count; ++I)
        {
            const FCompactPoseBoneIndex Index(I);
            FTransform T = Reference.Pose.GetComponentSpaceTransform(Index);
            T.SetLocation(RootRotation.RotateVector(T.GetLocation()));
            T.SetRotation((RootRotation * T.GetRotation()).GetNormalized());
            Before.Add(T);
            Output.Pose.SetComponentSpaceTransform(Index, T);
        }
        // A preceding authored AO may already have turned the chest. The node must
        // correct its residual instead of adding the entire target rotation twice.
        const FQuat ExistingChestRotation(Up,FMath::DegreesToRadians(ExistingChestYaw));
        const FVector ChestPivot = Before[Chest.GetInt()].GetLocation();
        for (int32 I=Chest.GetInt(); I<Count; ++I)
        {
            bool Descendant = false;
            for (FCompactPoseBoneIndex Index(I); Index != INDEX_NONE; Index = Bones.GetParentBoneIndex(Index))
                if (Index == Chest) { Descendant = true; break; }
            if (!Descendant) continue;
            FTransform& T = Before[I];
            T.SetLocation(ChestPivot + ExistingChestRotation.RotateVector(T.GetLocation() - ChestPivot));
            T.SetRotation((ExistingChestRotation * T.GetRotation()).GetNormalized());
            Output.Pose.SetComponentSpaceTransform(FCompactPoseBoneIndex(I),T);
        }
        FTestableUpperBodyAim Node;
        Node.InitializeBoneReferences(Bones);
        if (!TestTrue(TEXT("The custom node validates the actual skeleton"), Node.IsValidToEvaluate(Mesh->GetSkeletalMeshAsset()->GetSkeleton(), Bones))) return false;
        Node.BodyForward = Forward; Node.BodyUp = Up;
        const FVector RelativeForward = RootRotation.RotateVector(Forward);
        const FVector RelativeRight = FVector::CrossProduct(Up, RelativeForward);
        const FVector Horizontal = FQuat(Up,FMath::DegreesToRadians(Heading)).RotateVector(RelativeForward);
        const FVector AimDirection = Horizontal * FMath::Cos(FMath::DegreesToRadians(Pitch)) + Up * FMath::Sin(FMath::DegreesToRadians(Pitch));
        Node.TargetPosition = Before[Chest.GetInt()].GetLocation() + AimDirection * 1000.;
        const FQuat MuzzleRotation = FRotationMatrix::MakeFromXZ(RelativeForward, Up).ToQuat();
        const FQuat OffsetRotation = Before[Hand.GetInt()].GetRotation().Inverse() * MuzzleRotation;
        const FVector OffsetLocation = Before[Hand.GetInt()].GetRotation().UnrotateVector(RelativeForward * 45. + Up * 7. + RelativeRight * 12.);
        Node.MuzzleInHand = FTransform(OffsetRotation, OffsetLocation);
        TArray<FBoneTransform> Changes;
        Node.EvaluateSkeletalControl_AnyThread(Output, Changes);
        TestTrue(TEXT("The node supplies bone transforms"), Changes.Num() > 3);
        Output.Pose.LocalBlendCSBoneTransforms(Changes, 1.f);
        const FTransform Muzzle = Node.MuzzleInHand * Output.Pose.GetComponentSpaceTransform(Hand);
        const FVector ToTarget = (Node.TargetPosition - Muzzle.GetLocation()).GetSafeNormal();
        TestTrue(TEXT("Same-frame muzzle direction remains on target at every root/turn angle"), FVector::DotProduct(Muzzle.GetUnitAxis(EAxis::X), ToTarget) > .99999);
        const FVector TorsoForward = (Output.Pose.GetComponentSpaceTransform(Chest).GetRotation() * ChestReference.Inverse()).RotateVector(Forward).GetSafeNormal();
        const double Yaw = FMath::RadiansToDegrees(FMath::Atan2(FVector::DotProduct(TorsoForward, RelativeRight), FVector::DotProduct(TorsoForward, RelativeForward)));
        const double Elevation = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(FVector::DotProduct(TorsoForward, Up), -1., 1.)));
        TestTrue(TEXT("Torso yaw stays within the configured natural limit"), FMath::Abs(Yaw) <= Node.MaxTorsoYaw + .01);
        TestTrue(TEXT("Torso pitch stays within the configured natural limit"), FMath::Abs(Elevation) <= Node.MaxTorsoPitch + .01);
        TestTrue(TEXT("Existing authored chest yaw is accounted for exactly"),
            FMath::IsNearlyEqual(Yaw,FMath::Clamp(Heading,-double(Node.MaxTorsoYaw),double(Node.MaxTorsoYaw)),.01));
        for (const TCHAR* Name : {TEXT("root"),TEXT("pelvis"),TEXT("thigh_l"),TEXT("thigh_r"),TEXT("foot_l"),TEXT("foot_r")})
        {
            const FCompactPoseBoneIndex Index = Compact(Name);
            if (Index != INDEX_NONE) TestTrue(FString::Printf(TEXT("%s is unchanged"),Name), Output.Pose.GetComponentSpaceTransform(Index).Equals(Before[Index.GetInt()], .0001));
        }
        const double UpperBefore = FVector::Distance(Before[Upper.GetInt()].GetLocation(), Before[Lower.GetInt()].GetLocation());
        const double LowerBefore = FVector::Distance(Before[Lower.GetInt()].GetLocation(), Before[Hand.GetInt()].GetLocation());
        const double UpperAfter = FVector::Distance(Output.Pose.GetComponentSpaceTransform(Upper).GetLocation(), Output.Pose.GetComponentSpaceTransform(Lower).GetLocation());
        const double LowerAfter = FVector::Distance(Output.Pose.GetComponentSpaceTransform(Lower).GetLocation(), Output.Pose.GetComponentSpaceTransform(Hand).GetLocation());
        TestTrue(TEXT("Upper-arm length is preserved"), FMath::IsNearlyEqual(UpperBefore, UpperAfter, .0001));
        TestTrue(TEXT("Forearm length is preserved"), FMath::IsNearlyEqual(LowerBefore, LowerAfter, .0001));
        for (const TCHAR* Name : {TEXT("spine_01"),TEXT("spine_02"),TEXT("spine_03")})
        {
            const FCompactPoseBoneIndex Index=Compact(Name), Parent=Bones.GetParentBoneIndex(Index);
            const FQuat LocalBefore = Before[Parent.GetInt()].GetRotation().Inverse() * Before[Index.GetInt()].GetRotation();
            const FQuat LocalAfter = Output.Pose.GetComponentSpaceTransform(Parent).GetRotation().Inverse() * Output.Pose.GetComponentSpaceTransform(Index).GetRotation();
            TestTrue(FString::Printf(TEXT("%s contributes to torso rotation"),Name), LocalBefore.AngularDistance(LocalAfter) > .0001);
        }
        // The left grip is relative to the newly solved right hand, never last frame's
        // world socket position. Put it inside the left arm's reachable workspace.
        const FTransform RightSolved=Output.Pose.GetComponentSpaceTransform(Hand);
        const FTransform LeftWithoutGrip=Output.Pose.GetComponentSpaceTransform(LeftHand);
        const FVector LeftShoulder=Output.Pose.GetComponentSpaceTransform(LeftUpper).GetLocation();
        const FVector GripPosition=LeftShoulder + (LeftWithoutGrip.GetLocation()-LeftShoulder)*.8 + Up*2.;
        const FTransform DesiredGrip(LeftWithoutGrip.GetRotation(),GripPosition);
        Node.LeftGripInHand=DesiredGrip.GetRelativeTransform(RightSolved);
        const double LeftUpperLength=FVector::Distance(Output.Pose.GetComponentSpaceTransform(LeftUpper).GetLocation(),Output.Pose.GetComponentSpaceTransform(LeftLower).GetLocation());
        const double LeftLowerLength=FVector::Distance(Output.Pose.GetComponentSpaceTransform(LeftLower).GetLocation(),LeftWithoutGrip.GetLocation());
        for (float GripAlpha : {0.f,.5f,1.f})
        {
            FComponentSpacePoseContext BothHands(&Proxy); BothHands.Pose.InitPose(&Bones);
            for (int32 I=0; I<Count; ++I) BothHands.Pose.SetComponentSpaceTransform(FCompactPoseBoneIndex(I),Before[I]);
            Node.LeftHandAlpha=GripAlpha;
            TArray<FBoneTransform> BothChanges;
            Node.EvaluateSkeletalControl_AnyThread(BothHands,BothChanges);
            BothHands.Pose.LocalBlendCSBoneTransforms(BothChanges,1.f);
            const FTransform SolvedLeft=BothHands.Pose.GetComponentSpaceTransform(LeftHand);
            TestTrue(TEXT("Same-frame left grip solve preserves the corrected right hand"),BothHands.Pose.GetComponentSpaceTransform(Hand).Equals(RightSolved,.0001));
            if (GripAlpha==0.f)
                TestTrue(TEXT("Released left hand retains its authored torso-relative pose"),SolvedLeft.Equals(LeftWithoutGrip,.0001));
            if (GripAlpha==1.f)
            {
                TestTrue(TEXT("Full left grip weight reaches the current corrected weapon grip"),SolvedLeft.GetLocation().Equals(GripPosition,.001));
                // IK_left is a positional socket. Its authoring rotation must not flip
                // the wrist, so two different socket orientations at the same point
                // must produce the same evaluated left-hand pose.
                const FTransform SavedGrip=Node.LeftGripInHand;
                Node.LeftGripInHand.SetRotation((FQuat(FVector::UpVector,2.3)*SavedGrip.GetRotation()).GetNormalized());
                FComponentSpacePoseContext DifferentSocketRotation(&Proxy); DifferentSocketRotation.Pose.InitPose(&Bones);
                for (int32 I=0; I<Count; ++I) DifferentSocketRotation.Pose.SetComponentSpaceTransform(FCompactPoseBoneIndex(I),Before[I]);
                TArray<FBoneTransform> RotationChanges;
                Node.EvaluateSkeletalControl_AnyThread(DifferentSocketRotation,RotationChanges);
                DifferentSocketRotation.Pose.LocalBlendCSBoneTransforms(RotationChanges,1.f);
                TestTrue(TEXT("Arbitrary positional socket rotation cannot flip the left wrist"),
                    DifferentSocketRotation.Pose.GetComponentSpaceTransform(LeftHand).Equals(SolvedLeft,.0001));
                Node.LeftGripInHand=SavedGrip;
            }
            const double SolvedUpperLength=FVector::Distance(BothHands.Pose.GetComponentSpaceTransform(LeftUpper).GetLocation(),BothHands.Pose.GetComponentSpaceTransform(LeftLower).GetLocation());
            const double SolvedLowerLength=FVector::Distance(BothHands.Pose.GetComponentSpaceTransform(LeftLower).GetLocation(),SolvedLeft.GetLocation());
            TestTrue(TEXT("Left upper arm never stretches at zero, partial or full grip weight"),FMath::IsNearlyEqual(SolvedUpperLength,LeftUpperLength,.0001));
            TestTrue(TEXT("Left forearm never stretches at zero, partial or full grip weight"),FMath::IsNearlyEqual(SolvedLowerLength,LeftLowerLength,.0001));
            for (const TCHAR* Name : {TEXT("root"),TEXT("pelvis"),TEXT("thigh_l"),TEXT("thigh_r"),TEXT("foot_l"),TEXT("foot_r")})
            {
                const FCompactPoseBoneIndex Index=Compact(Name);
                if (Index != INDEX_NONE) TestTrue(FString::Printf(TEXT("Left grip leaves %s unchanged"),Name),BothHands.Pose.GetComponentSpaceTransform(Index).Equals(Before[Index.GetInt()],.0001));
            }
        }

        // Dodge keeps the authored torso and lets the arm align the muzzle.
        FComponentSpacePoseContext DodgePose(&Proxy);
        DodgePose.Pose.InitPose(&Bones);
        for (int32 I = 0; I < Count; ++I)
        {
            DodgePose.Pose.SetComponentSpaceTransform(FCompactPoseBoneIndex(I), Before[I]);
        }

        Node.BodyUp = FVector::ZeroVector;
        Node.LeftHandAlpha = 0.f;
        TArray<FBoneTransform> DodgeChanges;
        Node.EvaluateSkeletalControl_AnyThread(DodgePose, DodgeChanges);
        DodgePose.Pose.LocalBlendCSBoneTransforms(DodgeChanges, 1.f);
        const FTransform DodgeMuzzle = Node.MuzzleInHand * DodgePose.Pose.GetComponentSpaceTransform(Hand);
        const FVector DodgeTarget = (Node.TargetPosition - DodgeMuzzle.GetLocation()).GetSafeNormal();
        TestTrue(TEXT("Dodge arm-only aim still puts the muzzle ray on target"),
            FVector::DotProduct(DodgeMuzzle.GetUnitAxis(EAxis::X), DodgeTarget) > .99999);
        for (const TCHAR* Name : {TEXT("pelvis"), TEXT("spine_01"), TEXT("spine_02"), TEXT("spine_03")})
        {
            const FCompactPoseBoneIndex Index = Compact(Name);
            TestTrue(FString::Printf(TEXT("Dodge arm-only aim preserves %s"), Name),
                DodgePose.Pose.GetComponentSpaceTransform(Index).Equals(Before[Index.GetInt()], .0001));
        }
    }
    UHellDiverAnimInstance* HellDiverAnim = Cast<UHellDiverAnimInstance>(Anim);
    if (!TestNotNull(TEXT("The live Blueprint derives from the Helldiver animation instance"), HellDiverAnim)) return false;
    TestFalse(TEXT("Ordinary standing aim has no post-move restriction"), HellDiverAnim->ShouldLimitPostMoveAim());

    // Reflect the same delegate MoveFinish queues, without needing a possessed PIE character.
    FScriptDelegate StopTurn;
    StopTurn.BindUFunction(Pawn, TEXT("OnStopTurnMovementUpdated"));
    Pawn->OnCharacterMovementUpdated.AddUnique(StopTurn);
    Pawn->GetStateComponent()->SetCharacterState(ECharacterState::Crouching);
    TestTrue(TEXT("Crouch stop-turn uses the post-move restriction"), HellDiverAnim->ShouldLimitPostMoveAim());
    Pawn->GetStateComponent()->SetCharacterState(ECharacterState::Proning);
    TestFalse(TEXT("Prone never uses the standing stop-turn restriction"), HellDiverAnim->ShouldLimitPostMoveAim());
    Pawn->GetStateComponent()->SetCharacterState(ECharacterState::Standing);
    TestTrue(TEXT("Standing stop-turn uses the post-move restriction"), HellDiverAnim->ShouldLimitPostMoveAim());

    HellDiverAnim->NativeUpdateAnimation(1.f / 60.f);
    if (!TestEqual(TEXT("The saved Blueprint locates the runtime upper-body aim node"), HellDiverAnim->UpperBodyAimNodes.Num(), 1))
    {
        return false;
    }
    FTestableUpperBodyAim ReturningNode;
    static_cast<FAnimNode_UpperBodyAim&>(ReturningNode) = *HellDiverAnim->UpperBodyAimNodes[0];
    ReturningNode.InitializeBoneReferences(Bones);
    ReturningNode.SetUseSpineAim(false); // Keep the previous solver's recovery test as an A/B baseline.
    ReturningNode.SetAllowResidualArmAim(false);
    ReturningNode.BodyForward = Forward;
    ReturningNode.BodyUp = Up;
    ReturningNode.SetAlpha(0.8f);
    const FCompactPoseBoneIndex Root = Compact(TEXT("root"));

    // Capsule and target face forward in every case. Only the evaluated root still points away.
    for (const double RootYaw : {180.0, -90.0, -57.5, 57.5, 25.0, 0.0})
    {
        FMemMark FrameMark(FMemStack::Get());
        FComponentSpacePoseContext Guarded(&Proxy);
        FComponentSpacePoseContext Expected(&Proxy);
        Guarded.Pose.InitPose(&Bones);
        Expected.Pose.InitPose(&Bones);
        const FQuat RootRotation(Up, FMath::DegreesToRadians(RootYaw));
        for (int32 I = 0; I < Bones.GetCompactPoseNumBones(); ++I)
        {
            const FCompactPoseBoneIndex Index(I);
            FTransform Bone = Reference.Pose.GetComponentSpaceTransform(Index);
            Bone.SetLocation(RootRotation.RotateVector(Bone.GetLocation()));
            Bone.SetRotation((RootRotation * Bone.GetRotation()).GetNormalized());
            Guarded.Pose.SetComponentSpaceTransform(Index, Bone);
            Expected.Pose.SetComponentSpaceTransform(Index, Bone);
        }

        const FTransform BeforeHand = Guarded.Pose.GetComponentSpaceTransform(Hand);
        const FTransform BeforeRoot = Guarded.Pose.GetComponentSpaceTransform(Root);
        const FVector BodyDirection = RootRotation.RotateVector(Forward);
        const FQuat MuzzleRotation = FRotationMatrix::MakeFromXZ(BodyDirection, Up).ToQuat();
        ReturningNode.MuzzleInHand = FTransform(BeforeHand.GetRotation().Inverse() * MuzzleRotation,
            BeforeHand.GetRotation().UnrotateVector(BodyDirection * 45. + Up * 7.));
        ReturningNode.TargetPosition = Guarded.Pose.GetComponentSpaceTransform(Chest).GetLocation() + Forward * 1000. + Up * 140.;

        FTestableUpperBodyAim UnrestrictedNode = ReturningNode;
        UnrestrictedNode.SetPostMoveAimGuard(0.f);
        TArray<FBoneTransform> FullChanges;
        UnrestrictedNode.EvaluateSkeletalControl_AnyThread(Expected, FullChanges);
        TestTrue(TEXT("Normal aim still returns the full solve"), !FullChanges.IsEmpty());

        TArray<FBoneTransform> GuardedChanges;
        ReturningNode.EvaluateSkeletalControl_AnyThread(Guarded, GuardedChanges);
        const double Error = FMath::Abs(RootYaw);
        const float ExpectedAlpha = Error >= 90. ? 0.f : Error <= 25. ? 0.8f : 0.4f;
        if (ExpectedAlpha > 0.f)
        {
            Expected.Pose.LocalBlendCSBoneTransforms(FullChanges, ExpectedAlpha);
        }
        if (ExpectedAlpha == 0.8f)
        {
            TestTrue(TEXT("Fully recovered aim leaves blending to the original path"), !GuardedChanges.IsEmpty());
            Guarded.Pose.LocalBlendCSBoneTransforms(GuardedChanges, ReturningNode.GetAlpha());
        }
        else
        {
            TestTrue(TEXT("Suppressed or partially blended aim sends no second blend to the base node"), GuardedChanges.IsEmpty());
        }
        TestTrue(FString::Printf(TEXT("Hand uses exactly the combined weight at root yaw %.1f"), RootYaw),
            Guarded.Pose.GetComponentSpaceTransform(Hand).Equals(Expected.Pose.GetComponentSpaceTransform(Hand), .001));
        TestTrue(TEXT("The stop-turn gate does not change the input root"),
            Guarded.Pose.GetComponentSpaceTransform(Root).Equals(BeforeRoot, .001));
    }
    Pawn->OnCharacterMovementUpdated.Remove(StopTurn);
    TestFalse(TEXT("The callback no longer requests the post-move restriction"), HellDiverAnim->ShouldLimitPostMoveAim());
    HellDiverAnim->NativeUpdateAnimation(.06f);
    TestTrue(TEXT("Releasing the stop request does not restore full shoulder correction in one frame"),
        FMath::IsNearlyEqual(HellDiverAnim->PostMoveAimGuard, .75f, .001f));
    HellDiverAnim->NativeUpdateAnimation(.18f);
    TestTrue(TEXT("The additional shoulder guard clears once the release blend completes"),
        FMath::IsNearlyZero(HellDiverAnim->PostMoveAimGuard));

    // Copy the node selected by the real animation instance, leaving the solver mode untouched.
    FTestableUpperBodyAim SpineNode;
    static_cast<FAnimNode_UpperBodyAim&>(SpineNode) = *HellDiverAnim->UpperBodyAimNodes[0];
    SpineNode.InitializeBoneReferences(Bones);
    SpineNode.SetUseSpineAim(true);
    SpineNode.SetAllowResidualArmAim(false);
    SpineNode.SetUseExternalLeftHandIK(false); // This first section still verifies the bundled solver.
    SpineNode.BodyForward = Forward;
    SpineNode.BodyUp = Up;
    SpineNode.SetAlpha(1.f);
    const FTransform OriginalHand = Reference.Pose.GetComponentSpaceTransform(Hand);
    const FTransform OriginalMuzzle(FRotationMatrix::MakeFromXZ(Forward, Up).ToQuat(),
        OriginalHand.GetLocation() + Forward * 45. + Up * 8.);
    SpineNode.MuzzleInHand = OriginalMuzzle.GetRelativeTransform(OriginalHand);
    SpineNode.LeftHandAlpha = 0.f;
    const auto VerifyLocalRightArm = [&](FComponentSpacePoseContext& Pose)
    {
        for (const FCompactPoseBoneIndex Index : {Upper, Lower, Hand})
        {
            const FCompactPoseBoneIndex Parent = Bones.GetParentBoneIndex(Index);
            const FTransform Before = Reference.Pose.GetComponentSpaceTransform(Index).GetRelativeTransform(
                Reference.Pose.GetComponentSpaceTransform(Parent));
            const FTransform After = Pose.Pose.GetComponentSpaceTransform(Index).GetRelativeTransform(
                Pose.Pose.GetComponentSpaceTransform(Parent));
            TestTrue(TEXT("Spine aiming preserves the authored right arm local transform"), Before.Equals(After, .001));
        }
    };

    for (const double Yaw : {-29., 32., 115.})
    for (const double Distance : {180., 1600.})
    {
        FMemMark FrameMark(FMemStack::Get());
        FComponentSpacePoseContext Output(&Proxy);
        Output.Pose.InitPose(&Bones);
        const FVector Horizontal = FQuat(Up, FMath::DegreesToRadians(Yaw)).RotateVector(Forward);
        const FVector Direction = (Horizontal + .20 * Up).GetSafeNormal();
        SpineNode.TargetPosition = OriginalMuzzle.GetLocation() + Direction * Distance;
        TArray<FBoneTransform> Changes;
        SpineNode.EvaluateSkeletalControl_AnyThread(Output, Changes);
        TestTrue(TEXT("The spine solver produces a pose update"), !Changes.IsEmpty());
        Output.Pose.LocalBlendCSBoneTransforms(Changes, 1.f);
        VerifyLocalRightArm(Output);
        const FTransform MuzzleAfter = SpineNode.MuzzleInHand * Output.Pose.GetComponentSpaceTransform(Hand);
        const double Alignment = FVector::DotProduct(MuzzleAfter.GetUnitAxis(EAxis::X),
            (SpineNode.TargetPosition - MuzzleAfter.GetLocation()).GetSafeNormal());
        if (FMath::Abs(Yaw) < 40.)
        {
            TestTrue(FString::Printf(TEXT("A reachable target aligns with the muzzle (yaw %.1f, distance %.1f, dot %.8f)"),
                Yaw, Distance, Alignment), Alignment > .99999);
        }
        else
        {
            TestTrue(TEXT("An out-of-range target still improves within the spine budget"),
                Alignment > FVector::DotProduct(Forward, Direction) && Alignment < .99);
        }
    }

    // Both arms move with the spine. A reachable left grip is still solved in the same frame.
    FComponentSpacePoseContext GripPose(&Proxy);
    GripPose.Pose.InitPose(&Bones);
    SpineNode.TargetPosition = OriginalMuzzle.GetLocation() + (Forward + .25 * Up) * 800.;
    TArray<FBoneTransform> SpineChanges;
    SpineNode.EvaluateSkeletalControl_AnyThread(GripPose, SpineChanges);
    GripPose.Pose.LocalBlendCSBoneTransforms(SpineChanges, 1.f);
    const FVector LeftShoulder = GripPose.Pose.GetComponentSpaceTransform(LeftUpper).GetLocation();
    const FVector LeftWrist = GripPose.Pose.GetComponentSpaceTransform(LeftHand).GetLocation();
    const FVector DesiredGrip = LeftShoulder + (LeftWrist - LeftShoulder) * .75 + Up * 2.;
    SpineNode.LeftGripInHand = FTransform(DesiredGrip).GetRelativeTransform(GripPose.Pose.GetComponentSpaceTransform(Hand));
    SpineNode.LeftHandAlpha = 1.f;
    FComponentSpacePoseContext GripResult(&Proxy);
    GripResult.Pose.InitPose(&Bones);
    TArray<FBoneTransform> GripChanges;
    SpineNode.EvaluateSkeletalControl_AnyThread(GripResult, GripChanges);
    GripResult.Pose.LocalBlendCSBoneTransforms(GripChanges, 1.f);
    TestTrue(TEXT("The left hand reaches the post-spine grip without moving the right arm"),
        GripResult.Pose.GetComponentSpaceTransform(LeftHand).GetLocation().Equals(DesiredGrip, .01));
    VerifyLocalRightArm(GripResult);

    // Downstream Two Bone IK resolves a bone-space offset using the already evaluated right hand.
    SpineNode.SetUseExternalLeftHandIK(true);
    for (float AimAlpha : {.45f, 1.f})
    {
        FMemMark FrameMark(FMemStack::Get());
        FComponentSpacePoseContext ExternalGrip(&Proxy);
        ExternalGrip.Pose.InitPose(&Bones);
        TArray<FBoneTransform> ExternalChanges;
        SpineNode.SetAlpha(AimAlpha);
        SpineNode.EvaluateSkeletalControl_AnyThread(ExternalGrip, ExternalChanges);
        ExternalGrip.Pose.LocalBlendCSBoneTransforms(ExternalChanges, AimAlpha);
        HellDiverAnim->_upperBodyLeftGripInHand = SpineNode.LeftGripInHand;
        FTransform Effector(HellDiverAnim->GetLeftHandEffectorInRightHandSpace());
        FAnimationRuntime::ConvertBoneSpaceTransformToCS(FTransform::Identity,
            ExternalGrip.Pose, Effector, Hand, BCS_BoneSpace);
        const FTransform EvaluatedRightHand = ExternalGrip.Pose.GetComponentSpaceTransform(Hand);
        const FVector ExpectedGrip = (SpineNode.LeftGripInHand * EvaluatedRightHand).GetLocation();
        TestTrue(TEXT("Bone-space effector resolves the current post-aim pose even during an alpha blend"),
            Effector.GetLocation().Equals(ExpectedGrip, .01));
        TestFalse(TEXT("External mode leaves the left hand for the downstream Two Bone IK"),
            ExternalGrip.Pose.GetComponentSpaceTransform(LeftHand).GetLocation().Equals(ExpectedGrip, .01));
        VerifyLocalRightArm(ExternalGrip);
    }
    // Exercise the downstream Unreal Two Bone IK after both actual aim algorithms.
    Proxy.GetRequiredBones().InitializeTo(Required, UE::Anim::FCurveFilterSettings(), *Mesh->GetSkeletalMeshAsset());
    FAnimNode_TwoBoneIK DownstreamIK;
    DownstreamIK.IKBone.BoneName = TEXT("hand_l");
    DownstreamIK.EffectorLocationSpace = BCS_BoneSpace;
    DownstreamIK.EffectorTarget.BoneReference.BoneName = TEXT("hand_r");
    DownstreamIK.JointTargetLocationSpace = BCS_BoneSpace;
    DownstreamIK.JointTarget.BoneReference.BoneName = TEXT("lowerarm_l");
    DownstreamIK.bAllowStretching = false;
    DownstreamIK.bMaintainEffectorRelRot = true;
    const FAnimationInitializeContext InitContext(&Proxy);
    DownstreamIK.Initialize_AnyThread(InitContext);
    const FAnimationCacheBonesContext CacheContext(&Proxy);
    DownstreamIK.CacheBones_AnyThread(CacheContext);
    for (const bool bSpine : {false, true})
    {
        FMemMark FrameMark(FMemStack::Get());
        FComponentSpacePoseContext Following(&Proxy);
        Following.Pose.InitPose(&Bones);
        SpineNode.SetUseSpineAim(bSpine);
        SpineNode.SetAlpha(1.f);
        TArray<FBoneTransform> AimBones;
        SpineNode.EvaluateSkeletalControl_AnyThread(Following, AimBones);
        Following.Pose.LocalBlendCSBoneTransforms(AimBones, 1.f);
        const FVector Shoulder = Following.Pose.GetComponentSpaceTransform(LeftUpper).GetLocation();
        const FVector Wrist = Following.Pose.GetComponentSpaceTransform(LeftHand).GetLocation();
        const FVector ReachableGrip = Shoulder + (Wrist - Shoulder) * .73 + Up * 3.;
        const FTransform RightHandAfter = Following.Pose.GetComponentSpaceTransform(Hand);
        HellDiverAnim->_upperBodyLeftGripInHand = FTransform(ReachableGrip).GetRelativeTransform(RightHandAfter);
        DownstreamIK.EffectorLocation = HellDiverAnim->GetLeftHandEffectorInRightHandSpace();
        TArray<FBoneTransform> LeftArmBones;
        DownstreamIK.EvaluateSkeletalControl_AnyThread(Following, LeftArmBones);
        Following.Pose.LocalBlendCSBoneTransforms(LeftArmBones, 1.f);
        const double GripError = FVector::Distance(Following.Pose.GetComponentSpaceTransform(LeftHand).GetLocation(), ReachableGrip);
        AddInfo(FString::Printf(TEXT("Post-aim %s grip error: %.6f cm"), bSpine ? TEXT("spine") : TEXT("legacy"), GripError));
        TestTrue(bSpine ? TEXT("Two Bone IK reaches LeftGrip after the spine solver") : TEXT("Two Bone IK reaches LeftGrip after the legacy solver"),
            GripError <= .05);
        TestTrue(TEXT("Downstream IK preserves the solved right hand"),
            Following.Pose.GetComponentSpaceTransform(Hand).Equals(RightHandAfter, .001));
    }

    // Evaluate successive poses from the real skeleton with a fast target change followed by a rotating root.
    // The unguarded branch uses precisely the previous stateless spine solve as the reference.
    for (const double RequestedYaw : {-100.0, 100.0})
    for (const float FrameTime : {1.f / 30.f, 1.f / 60.f, 1.f / 120.f})
    {
        for (const bool bStabilized : {false, true})
        {
            FTestableUpperBodyAim TurnNode = SpineNode;
            TurnNode.SetUseSpineAim(true);
            TurnNode.SetUseExternalLeftHandIK(true);
            TurnNode.SetPostMoveAimGuard(0.f);
            TurnNode.SetAlpha(1.f);
            FVector PreviousDirection = Forward;
            const double Sign = FMath::Sign(RequestedYaw);
            double PeakStep = 0.;
            double LastError = 0.;
            const int32 LastFrame = FMath::CeilToInt(.8f / FrameTime);
            const FVector DesiredAtRest = FQuat(Up, FMath::DegreesToRadians(RequestedYaw)).RotateVector(Forward);
            for (int32 Frame = 0; Frame <= LastFrame; ++Frame)
            {
                FMemMark FrameMark(FMemStack::Get());
                FComponentSpacePoseContext Turning(&Proxy);
                Turning.Pose.InitPose(&Bones);
                const double RootYaw = Sign * FMath::Min(FMath::Abs(RequestedYaw), double(Frame) * FrameTime * 240.0);
                const FQuat RootRotation(Up, FMath::DegreesToRadians(RootYaw));
                for (int32 I = 0; I < Bones.GetCompactPoseNumBones(); ++I)
                {
                    const FCompactPoseBoneIndex Index(I);
                    FTransform Bone = Reference.Pose.GetComponentSpaceTransform(Index);
                    Bone.SetLocation(RootRotation.RotateVector(Bone.GetLocation()));
                    Bone.SetRotation((RootRotation * Bone.GetRotation()).GetNormalized());
                    Turning.Pose.SetComponentSpaceTransform(Index, Bone);
                }
                TurnNode.TargetPosition = OriginalMuzzle.GetLocation() + (Frame == 0 ? Forward : DesiredAtRest) * 6000.0;
                TurnNode.SetAimTurnStabilization(bStabilized, Frame != 0 && FMath::Abs(RootYaw) < 99.0);
                const FAnimationUpdateContext Update(&Proxy, FrameTime);
                TurnNode.UpdateInternal(Update);
                TArray<FBoneTransform> AnimChanges;
                TurnNode.EvaluateSkeletalControl_AnyThread(Turning, AnimChanges);
                if (!AnimChanges.IsEmpty())
                {
                    Turning.Pose.LocalBlendCSBoneTransforms(AnimChanges, 1.f);
                }

                const FTransform Muzzle = TurnNode.MuzzleInHand * Turning.Pose.GetComponentSpaceTransform(Hand);
                const FVector Current = Muzzle.GetUnitAxis(EAxis::X);
                const double Step = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(Current, PreviousDirection), -1.0, 1.0)));
                PeakStep = FMath::Max(PeakStep, Step);
                PreviousDirection = Current;
                const FVector ToTarget = (TurnNode.TargetPosition - Muzzle.GetLocation()).GetSafeNormal();
                LastError = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(Current, ToTarget), -1.0, 1.0)));
            }
            AddInfo(FString::Printf(TEXT("Aim turn %+.0f at %.0f fps | stabilized=%d peak=%.3f deg final=%.3f deg"),
                RequestedYaw, 1.f / FrameTime, bStabilized, PeakStep, LastError));
            if (bStabilized)
            {
                TestTrue(TEXT("The aimed turn does not flip the muzzle between poses"), PeakStep <= 300.0 * FrameTime + .5);
                TestTrue(TEXT("The muzzle reacquires the target after the body turn"), LastError < .2);
            }
            else
            {
                TestTrue(TEXT("The baseline reproduces a jump on a fast target change"), PeakStep > 25.);
            }
        }
    }

    // Feed the arm solve real rifle hip and ADS poses, comparing the same input to the former shoulder-only solve.
    UClass* RifleClass = LoadClass<AGunBase>(nullptr,
        TEXT("/Game/Blueprints/Gun/Assault_Rifle/BP_AR_P_Liberator.BP_AR_P_Liberator_C"));
    auto* Rifle = RifleClass ? Cast<AGunBase>(RifleClass->GetDefaultObject()) : nullptr;
    if (!TestNotNull(TEXT("Actual rifle for arm preservation checks"), Rifle))
        return false;
    FTransform RifleMuzzleInHand = Rifle->GetMuzzleRelate()
        * Mesh->GetSocketTransform(TEXT("cc_weaponbone_r_socket"), RTS_Component)
            .GetRelativeTransform(Mesh->GetSocketTransform(TEXT("hand_r"), RTS_Component));
    RifleMuzzleInHand.SetScale3D(FVector::OneVector);
    const TCHAR* RiflePosePaths[] = {
        TEXT("/Game/Blueprints/HellDiver/Animation_Locomotion/Assets/Rifle/Hip/Idle_Rifle_Hip_Retargeted.Idle_Rifle_Hip_Retargeted"),
        TEXT("/Game/Blueprints/HellDiver/Animation_Locomotion/Assets/Rifle/Aim/Helldiver_MM_Rifle_Idle_ADS.Helldiver_MM_Rifle_Idle_ADS")
    };
    for (const TCHAR* Path : RiflePosePaths)
    {
        UAnimSequence* Sequence = LoadObject<UAnimSequence>(nullptr, Path);
        if (!TestNotNull(TEXT("Authored rifle idle sequence"), Sequence))
            continue;

        double OldMaxReach = 0.0, NewMaxReach = 0.0, OldMaxDrift = 0.0, NewMaxDrift = 0.0;
        for (double Time : {0.1, 0.5, 0.9})
        for (double Yaw : {-25.0, -12.0, 12.0, 25.0})
        for (double Pitch : {-12.0, 12.0})
        {
            FMemMark FrameMark(FMemStack::Get());
            FPoseContext Local(&Proxy);
            Local.Pose.SetBoneContainer(&Bones);
            Local.Curve.InitFrom(Bones);
            FAnimationPoseData PoseData(Local);
            Sequence->GetAnimationPose(PoseData, FAnimExtractContext(Sequence->GetPlayLength() * Time));
            FComponentSpacePoseContext Output(&Proxy);
            Output.Pose.InitPose(Local.Pose);
            const FTransform AuthoredHand = Output.Pose.GetComponentSpaceTransform(Hand);
            const FTransform AuthoredForearm = Output.Pose.GetComponentSpaceTransform(Lower);
            const FVector Shoulder = Output.Pose.GetComponentSpaceTransform(Upper).GetLocation();
            const FTransform AuthoredMuzzle = RifleMuzzleInHand * AuthoredHand;
            const FVector DesiredDirection = FRotator(Pitch, Yaw, 0.).RotateVector(AuthoredMuzzle.GetUnitAxis(EAxis::X));
            const FVector Target = AuthoredMuzzle.GetLocation() + DesiredDirection * 250.;

            FQuat OldShoulder;
            if (!TestTrue(TEXT("The old arm solve reaches the test point"),
                UpperBodyAimMath::SolveRayRotation(Shoulder, AuthoredMuzzle.GetLocation(),
                    AuthoredMuzzle.GetUnitAxis(EAxis::X), Target, OldShoulder)))
                continue;
            const FVector OldDelta = Shoulder + OldShoulder.RotateVector(AuthoredHand.GetLocation() - Shoulder)
                - AuthoredHand.GetLocation();
            FTestableUpperBodyAim Node;
            Node.InitializeBoneReferences(Bones);
            Node.BodyForward = FVector::ZeroVector; // Keep the authored torso fixed for this comparison.
            Node.BodyUp = Up;
            Node.TargetPosition = Target;
            Node.MuzzleInHand = RifleMuzzleInHand;
            TArray<FBoneTransform> Changes;
            Node.EvaluateSkeletalControl_AnyThread(Output, Changes);
            Output.Pose.LocalBlendCSBoneTransforms(Changes, 1.f);

            const FTransform AimedHand = Output.Pose.GetComponentSpaceTransform(Hand);
            const FTransform AimedMuzzle = RifleMuzzleInHand * AimedHand;
            const FVector NewDelta = AimedHand.GetLocation() - AuthoredHand.GetLocation();
            OldMaxReach = FMath::Max(OldMaxReach, FVector::DotProduct(OldDelta, Forward));
            NewMaxReach = FMath::Max(NewMaxReach, FVector::DotProduct(NewDelta, Forward));
            OldMaxDrift = FMath::Max(OldMaxDrift, OldDelta.Size());
            NewMaxDrift = FMath::Max(NewMaxDrift, NewDelta.Size());
            TestTrue(TEXT("Preserving wrist position keeps the actual muzzle ray on the target"),
                FVector::DotProduct(AimedMuzzle.GetUnitAxis(EAxis::X),
                    (Target - AimedMuzzle.GetLocation()).GetSafeNormal()) > .99999);
            TestTrue(TEXT("The arm retains the authored elbow bend and reach"),
                FMath::IsNearlyEqual(FVector::Distance(AimedHand.GetLocation(), Shoulder),
                    FVector::Distance(AuthoredHand.GetLocation(), Shoulder), .01)
                && FMath::IsNearlyEqual(
                    FVector::Distance(Output.Pose.GetComponentSpaceTransform(Lower).GetLocation(), AimedHand.GetLocation()),
                    FVector::Distance(AuthoredForearm.GetLocation(), AuthoredHand.GetLocation()), .01));
            const FQuat BeforeWrist = AuthoredForearm.GetRotation().Inverse() * AuthoredHand.GetRotation();
            const FQuat AfterWrist = Output.Pose.GetComponentSpaceTransform(Lower).GetRotation().Inverse() * AimedHand.GetRotation();
            TestTrue(TEXT("The local wrist correction stays within 16 degrees"), FMath::RadiansToDegrees(
                BeforeWrist.AngularDistance(AfterWrist)) <= 16.05);
        }
        AddInfo(FString::Printf(TEXT("Authored %s | max additional forward reach %.2f -> %.2f cm | max wrist displacement %.2f -> %.2f cm"),
            *Sequence->GetName(), OldMaxReach, NewMaxReach, OldMaxDrift, NewMaxDrift));
        TestTrue(TEXT("Redistributing aim reduces the maximum extra forward reach"), OldMaxReach - NewMaxReach > .01);
        TestTrue(TEXT("Redistributing aim keeps the authored wrist position closer"), NewMaxDrift < OldMaxDrift);
    }

    const TCHAR* GunClasses[] = {
        TEXT("/Game/Blueprints/Gun/Assault_Rifle/BP_AR_P_Liberator.BP_AR_P_Liberator_C"),
        TEXT("/Game/Blueprints/Gun/Pistol/BP_Pt_Peacemaker.BP_Pt_Peacemaker_C")};
    for (const TCHAR* GunPath : GunClasses)
    {
        const UClass* GunClass = LoadClass<AGunBase>(nullptr, GunPath);
        auto* GunDefaults = GunClass ? Cast<AGunBase>(GunClass->GetDefaultObject()) : nullptr;
        USkeletalMeshComponent* GunMesh = GunDefaults ? GunDefaults->GetMesh() : nullptr;
        if (!TestNotNull(TEXT("The shipped weapon mesh loads"), GunMesh)) continue;
        const bool bHasLeftGrip = GunMesh->DoesSocketExist(TEXT("LeftGrip"));
        const bool bHasIKLeft = GunMesh->DoesSocketExist(TEXT("IK_left"));
        AddInfo(FString::Printf(TEXT("%s | LeftGrip=%d IK_left=%d"), *GetNameSafe(GunDefaults), bHasLeftGrip, bHasIKLeft));
        if (!TestTrue(TEXT("The weapon has a supported grip socket"), bHasLeftGrip || bHasIKLeft)) continue;
        const FName SocketName = bHasLeftGrip ? FName(TEXT("LeftGrip")) : FName(TEXT("IK_left"));
        const FTransform SocketInGun = GunMesh->GetSocketTransform(SocketName, RTS_Component);
        const FTransform MuzzleInGun = GunMesh->GetSocketTransform(TEXT("Muzzle"), RTS_Component);
        const FTransform GunInHand = Mesh->GetSocketTransform(TEXT("cc_weaponbone_r_socket"), RTS_Component)
            .GetRelativeTransform(Mesh->GetSocketTransform(TEXT("hand_r"), RTS_Component));
        const FTransform MuzzleInHand = MuzzleInGun * GunInHand;
        HellDiverAnim->_upperBodyLeftGripInHand = SocketInGun.GetRelativeTransform(MuzzleInGun) * MuzzleInHand;
        const FTransform EvaluatedHand = GripResult.Pose.GetComponentSpaceTransform(Hand);
        const FVector FromEffector = EvaluatedHand.TransformPosition(HellDiverAnim->GetLeftHandEffectorInRightHandSpace());
        const FVector FromSocket = (SocketInGun * (GunInHand * EvaluatedHand)).GetLocation();
        TestTrue(TEXT("The native effector yields the actual weapon socket location after aim"), FromEffector.Equals(FromSocket, .05));
    }

    // Exercise the saved MK5 graph with an equipped weapon and motion, without starting a mission.
    AGunBase* EquippedRifle = World->SpawnActor<AGunBase>(RifleClass, FVector::ZeroVector, FRotator::ZeroRotator, Spawn);
    auto* State = Pawn->GetStateComponent();
    auto* Inventory = Pawn->GetInvenComponent();
    auto* Movement = Pawn->GetCharacterMovement();
    const auto* GunOwner = FindFProperty<FObjectPropertyBase>(AGunBase::StaticClass(), TEXT("_owner"));
    const auto* EquippedGun = FindFProperty<FObjectPropertyBase>(UHellDiverInvenComponent::StaticClass(), TEXT("_equippedGun"));
    if (!TestNotNull(TEXT("The hip test has a live Liberator"), EquippedRifle)
        || !TestNotNull(TEXT("The gun owner property exists"), GunOwner)
        || !TestNotNull(TEXT("The equipped gun property exists"), EquippedGun)) return false;

    Pawn->OnCharacterMovementUpdated.Remove(StopTurn);
    if (!State->HasBegunPlay()) static_cast<UActorComponent*>(State)->BeginPlay();
    State->Reset();
    State->SetLifeState(ELifeState::Alive);
    State->SetWeaponState(EWeaponType::Gun);
    State->SetEquipIndex(0);
    EquippedRifle->SetOwner(Pawn);
    GunOwner->SetObjectPropertyValue_InContainer(EquippedRifle, Pawn);
    EquippedGun->SetObjectPropertyValue_InContainer(Inventory, EquippedRifle);
    EquippedRifle->AttachToHand();
    Pawn->TryChangeLayer(0);
    Movement->SetMovementMode(MOVE_Walking);
    Movement->Velocity = FVector(155., 0., 0.);
    const auto AdvancePose = [&](int32 Frames)
    {
        for (int32 Frame = 0; Frame < Frames; ++Frame)
        {
            ++GFrameCounter;
            Mesh->TickAnimation(1.f / 60.f, false);
            Mesh->RefreshBoneTransforms();
        }
    };
    for (ECharacterState Stance : {ECharacterState::Standing, ECharacterState::Crouching})
    {
        State->SetCharacterState(Stance);
        for (const FVector Direction : {FVector::ForwardVector, FVector::RightVector,
            -FVector::ForwardVector, -FVector::RightVector})
        {
            Movement->Velocity = Direction * 155.;
            AdvancePose(24);
            TestTrue(TEXT("Moving hip keeps muzzle aim disabled"), FMath::IsNearlyZero(HellDiverAnim->GetUpperBodyAimAlpha()));
            TestTrue(TEXT("Moving hip enables the independent grip"), HellDiverAnim->GetPostAimLeftHandIKAlpha() > .99f);
            double MaxTargetGap = 0., MaxWristGap = 0.;
            for (int32 Frame = 0; Frame < 30; ++Frame)
            {
                AdvancePose(1);
                const FVector GripWorld = EquippedRifle->GetMesh()->GetSocketLocation(TEXT("LeftGrip"));
                const FVector GripFromHand = Mesh->GetSocketTransform(TEXT("hand_r"))
                    .TransformPosition(HellDiverAnim->GetLeftHandEffectorInRightHandSpace());
                MaxTargetGap = FMath::Max(MaxTargetGap, FVector::Distance(GripFromHand, GripWorld));
                MaxWristGap = FMath::Max(MaxWristGap, FVector::Distance(Mesh->GetSocketLocation(TEXT("hand_l")), GripWorld));
            }
            AddInfo(FString::Printf(TEXT("Moving hip stance %d, %s | peak wrist to Liberator grip %.2f cm"),
                int32(Stance), *Direction.ToCompactString(), MaxWristGap));
            TestTrue(TEXT("The moving effector follows the actual weapon socket"), MaxTargetGap < 1.);
            TestTrue(TEXT("The evaluated left wrist follows the moving rifle grip"), MaxWristGap < 2.);
        }
    }

    State->SetAiming(true);
    AdvancePose(1);
    TestTrue(TEXT("The moving hip grip remains partially active while aim blends in"),
        HellDiverAnim->GetPostAimLeftHandIKAlpha() > 0.f && HellDiverAnim->GetPostAimLeftHandIKAlpha() < 1.f);
    AdvancePose(24);
    TestTrue(TEXT("ADS restores the existing upright aim solver"), HellDiverAnim->GetUpperBodyAimAlpha() > .99f);
    TestTrue(TEXT("The hip grip hands off to the upright aim solver"), FMath::IsNearlyZero(HellDiverAnim->GetPostAimLeftHandIKAlpha()));

    State->SetAiming(false);
    AdvancePose(24);
    Movement->Velocity = FVector::ZeroVector;
    AdvancePose(24);
    TestTrue(TEXT("Stopping returns to the existing idle aim"), HellDiverAnim->GetUpperBodyAimAlpha() > .99f);
    TestTrue(TEXT("Hip move grip clears when stopped"), FMath::IsNearlyZero(HellDiverAnim->GetPostAimLeftHandIKAlpha()));

    Movement->Velocity = FVector(155., 0., 0.);
    AdvancePose(24);
    TestTrue(TEXT("The moving rifle can start reloading"), State->StartReload());
    AdvancePose(1);
    TestTrue(TEXT("Reloading releases the moving hip grip"), FMath::IsNearlyZero(HellDiverAnim->GetPostAimLeftHandIKAlpha()));
    State->FinishReload();
    AdvancePose(24);
    TestTrue(TEXT("The moving hip grip returns after reloading"), HellDiverAnim->GetPostAimLeftHandIKAlpha() > .99f);
    State->BeginWeaponChange();
    AdvancePose(1);
    TestTrue(TEXT("A weapon change releases the moving hip grip immediately"), FMath::IsNearlyZero(HellDiverAnim->GetPostAimLeftHandIKAlpha()));

    // Drive the real unarmed layer from control rotation without entering a mission.
    auto* LookController = World->SpawnActor<APlayerController>();
    const auto* ControllerProperty = FindFProperty<FObjectPropertyBase>(APawn::StaticClass(), TEXT("Controller"));
    if (!TestNotNull(TEXT("Unarmed look has a controller"), LookController)
        || !TestNotNull(TEXT("The pawn controller property exists"), ControllerProperty)) return false;
    ControllerProperty->SetObjectPropertyValue_InContainer(Pawn, LookController);
    Pawn->SetActorRotation(FRotator(0., 125., 0.));
    State->CancelAnimationChanges();
    Inventory->ClearEquippedGun();
    Pawn->TryChangeLayer(3);
    const FName HeadBone(TEXT("head"));
    if (!TestTrue(TEXT("The unarmed mesh has a head bone"), Mesh->GetBoneIndex(HeadBone) != INDEX_NONE)) return false;

    for (EWeaponType Weapon : {EWeaponType::None, EWeaponType::Grenade})
    {
        State->SetWeaponState(Weapon);
        State->SetCharacterState(Weapon == EWeaponType::None ? ECharacterState::Standing : ECharacterState::Sprinting);
        Movement->Velocity = Weapon == EWeaponType::None ? FVector::ZeroVector : Pawn->GetActorForwardVector() * 300.;
        LookController->SetControlRotation(FRotator(55., 150., 0.));
        AdvancePose(90);
        TestTrue(TEXT("Unarmed Aim Offset reaches full weight"), HellDiverAnim->_blendedActionAimAlpha > .99f);
        TestTrue(TEXT("Unarmed look uses controller pitch and actor-local yaw"),
            FMath::IsNearlyEqual(HellDiverAnim->_aimPitch, 55.f, .2f) && FMath::IsNearlyEqual(HellDiverAnim->_actorYaw, 25.f, .2f));
        TestTrue(TEXT("Unarmed look does not activate the gun solver"), FMath::IsNearlyZero(HellDiverAnim->GetUpperBodyAimAlpha()));
        const FQuat HeadLookingUp = Mesh->GetSocketTransform(HeadBone, RTS_Component).GetRotation();

        LookController->SetControlRotation(FRotator(-45., 150., 0.));
        AdvancePose(90);
        TestTrue(TEXT("Looking down updates the pitch with the opposite sign"), FMath::IsNearlyEqual(HellDiverAnim->_aimPitch, -45.f, .2f));
        const FQuat HeadLookingDown = Mesh->GetSocketTransform(HeadBone, RTS_Component).GetRotation();
        const double HeadChange = FMath::RadiansToDegrees(HeadLookingUp.AngularDistance(HeadLookingDown));
        AddInfo(FString::Printf(TEXT("Unarmed look weapon %d | head pose change %.2f degrees"), int32(Weapon), HeadChange));
        TestTrue(TEXT("The evaluated unarmed head responds to controller pitch"), HeadChange > 10.);
    }
    State->SetCookingGrenade(true);
    AdvancePose(24);
    TestTrue(TEXT("Cooking a grenade removes the unarmed look layer"), FMath::IsNearlyZero(HellDiverAnim->_blendedActionAimAlpha));
    State->SetCookingGrenade(false);
    AdvancePose(24);
    TestTrue(TEXT("Finishing grenade preparation restores unarmed look"), HellDiverAnim->_blendedActionAimAlpha > .99f);
    ControllerProperty->SetObjectPropertyValue_InContainer(Pawn, nullptr);
    return true;
}
#endif
