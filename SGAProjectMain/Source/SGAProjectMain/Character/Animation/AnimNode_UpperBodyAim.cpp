#include "AnimNode_UpperBodyAim.h"
#include "UpperBodyAimMath.h"
#include "SpineAimSolver.h"
#include "../CharacterAimMath.h"
#include "Animation/AnimTypes.h"
#include "Animation/AnimInstanceProxy.h"
#include "AnimationRuntime.h"
#include "TwoBoneIK.h"

FAnimNode_UpperBodyAim::FAnimNode_UpperBodyAim()
{
    Root.BoneName = TEXT("root");
    Spine1.BoneName = TEXT("spine_01"); Spine2.BoneName = TEXT("spine_02"); Spine3.BoneName = TEXT("spine_03");
    UpperArm.BoneName = TEXT("upperarm_r"); Hand.BoneName = TEXT("hand_r");
    LeftUpperArm.BoneName = TEXT("upperarm_l");
    LeftLowerArm.BoneName = TEXT("lowerarm_l");
    LeftHand.BoneName = TEXT("hand_l");
}

void FAnimNode_UpperBodyAim::SetAimTurnStabilization(bool bStationaryAim, bool bInTurn)
{
    bStabilizeAimTurn = bStationaryAim;
    bAimTurnRequested = bInTurn;
    if (!bStationaryAim)
    {
        bFinishingAimTurn = false;
        PreviousMuzzleWorldDirection = FVector::ZeroVector;
    }
}

void FAnimNode_UpperBodyAim::UpdateInternal(const FAnimationUpdateContext& Context)
{
    FAnimNode_SkeletalControlBase::UpdateInternal(Context);
    AimTurnDeltaSeconds = Context.GetDeltaTime();
}

void FAnimNode_UpperBodyAim::InitializeBoneReferences(const FBoneContainer& Bones)
{
    for (FBoneReference* Bone : {&Root,&Spine1,&Spine2,&Spine3,&UpperArm,&Hand,&LeftUpperArm,&LeftLowerArm,&LeftHand}) Bone->Initialize(Bones);
}

bool FAnimNode_UpperBodyAim::IsValidToEvaluate(const USkeleton* Skeleton, const FBoneContainer& Bones)
{
    for (const FBoneReference* Bone : {&Root,&Spine1,&Spine2,&Spine3,&UpperArm,&Hand})
        if (!Bone->IsValidToEvaluate(Bones)) return false;
    return true;
}

void FAnimNode_UpperBodyAim::EvaluateSkeletalControl_AnyThread(FComponentSpacePoseContext& Output, TArray<FBoneTransform>& Out)
{
    // 게임 스레드에서 준비한 목표와 무기 오프셋을 읽고, 여기서는 입력 포즈의 본 변환만 계산한다.
    // 조준 데이터가 유효하지 않으면 출력 본을 추가하지 않아 앞 단계 포즈가 그대로 전달된다.
    if (TargetPosition.ContainsNaN() || MuzzleInHand.ContainsNaN()) return;
    const FBoneContainer& Bones = Output.Pose.GetPose().GetBoneContainer();
    const int32 Count = Bones.GetCompactPoseNumBones();
    TArray<FTransform, TInlineAllocator<256>> Pose, Reference;
    TArray<bool, TInlineAllocator<256>> Changed;
    Pose.SetNum(Count); Reference.SetNum(Count); Changed.Init(false, Count);
    // 현재 evaluated pose와 레퍼런스 포즈를 같은 컴포넌트 공간에 둔다.
    // 레퍼런스 포즈는 부모 기준 로컬 변환을 누적한다. 두 회전의 차이로 축을 구하면 본 자체의 로컬 Z가 위쪽이라고 가정하지 않아도 된다.
    for (int32 I = 0; I < Count; ++I)
    {
        const FCompactPoseBoneIndex Index(I);
        Pose[I] = Output.Pose.GetComponentSpaceTransform(Index);
        Reference[I] = Bones.GetRefPoseTransform(Index);
        const int32 Parent = Bones.GetParentBoneIndex(Index).GetInt();
        if (Parent != INDEX_NONE) Reference[I] *= Reference[Parent];
    }
    const auto IsChild = [&Bones](int32 Index, int32 Parent)
    {
        for (int32 I = Index; I != INDEX_NONE; I = Bones.GetParentBoneIndex(FCompactPoseBoneIndex(I)).GetInt())
            if (I == Parent) return true;
        return false;
    };
    // 컴포넌트 공간에서 관절을 돌릴 때 자식의 회전과 위치도 피벗 기준으로 함께 돌린다.
    // 이 작업 포즈를 다음 단계에서도 읽으므로 오른팔 계산에는 이미 척추 보정이 반영되어 있다.
    const auto Rotate = [&](int32 Bone, const FQuat& Q)
    {
        const FVector Pivot = Pose[Bone].GetLocation();
        for (int32 I = Bone; I < Count; ++I)
        {
            if (!IsChild(I, Bone)) continue;
            Pose[I].SetLocation(Pivot + Q.RotateVector(Pose[I].GetLocation() - Pivot));
            Pose[I].SetRotation((Q * Pose[I].GetRotation()).GetNormalized());
            Changed[I] = true;
        }
    };
    // 닷지는 BodyUp을 0으로 전달한다. 이때 클립의 몸통 회전을 살리고 아래의 오른팔·그립 단계로 넘어간다.
    float PostMoveAimWeight = 1.f;
    float ShoulderGuard = 0.f;
    const int32 HandIndex = Hand.GetCompactPoseIndex(Bones).GetInt();
    if (!BodyForward.IsNearlyZero() && !BodyUp.IsNearlyZero())
    {
        const int32 RootIndex = Root.GetCompactPoseIndex(Bones).GetInt();
        const int32 Chest = Spine3.GetCompactPoseIndex(Bones).GetInt();
        // 레퍼런스 루트에서 현재 루트로의 회전을 전방·상방 축에 적용한다.
        // 제자리 회전 같은 앞단의 루트 보정이 있으면 조준 각도도 화면에 보이는 몸 방향을 기준으로 계산된다.
        const FQuat RootDelta = Pose[RootIndex].GetRotation() * Reference[RootIndex].GetRotation().Inverse();
        const FVector Forward = RootDelta.RotateVector(BodyForward).GetSafeNormal();
        const FVector Up = RootDelta.RotateVector(BodyUp).GetSafeNormal();
        const FVector Right = FVector::CrossProduct(Up, Forward).GetSafeNormal();
        const FVector Direction = (TargetPosition - Pose[Chest].GetLocation()).GetSafeNormal();
        const FVector ChestForward = (Pose[Chest].GetRotation() * Reference[Chest].GetRotation().Inverse())
            .RotateVector(BodyForward).GetSafeNormal();
        if (PostMoveAimGuard > 0.f && !bAllowResidualArmAim)
        {
            // 루트가 정면이어도 이동 클립이 섞이는 동안 가슴은 여전히 옆을 향할 수 있다.
            const float RootWeight = UpperBodyAimMath::GetPostMoveAimWeight(Forward, Direction, BodyUp);
            const float ChestWeight = UpperBodyAimMath::GetPostMoveAimWeight(ChestForward, Direction, BodyUp, 40.0, 105.0);
            PostMoveAimWeight = FMath::Lerp(1.f, FMath::Min(RootWeight, ChestWeight), PostMoveAimGuard);
            ShoulderGuard = PostMoveAimGuard;
            if (!FAnimWeight::IsRelevant(ActualAlpha * PostMoveAimWeight))
            {
                return;
            }
        }
        if (bUseSpineAim)
        {
            const int32 SpineIndices[SpineAimSolver::SpineCount] = {
                Spine1.GetCompactPoseIndex(Bones).GetInt(), Spine2.GetCompactPoseIndex(Bones).GetInt(), Chest};
            const FVector Pivots[SpineAimSolver::SpineCount] = {
                Pose[SpineIndices[0]].GetLocation(), Pose[SpineIndices[1]].GetLocation(), Pose[Chest].GetLocation()};
            const FTransform Muzzle = MuzzleInHand * Pose[HandIndex];
            auto Solution = SpineAimSolver::Solve(Pivots, Muzzle, TargetPosition, Forward, Up, MaxTorsoYaw, MaxTorsoPitch);
            if (!bAllowResidualArmAim && bStabilizeAimTurn && (bAimTurnRequested || bFinishingAimTurn) && AimTurnDeltaSeconds > 0.f
                && !PreviousMuzzleWorldDirection.IsNearlyZero() && !Solution.MuzzleDirection.IsNearlyZero())
            {
                const FTransform& MeshWorld = Output.AnimInstanceProxy->GetComponentTransform();
                const FVector DesiredWorld = MeshWorld.TransformVectorNoScale(Solution.MuzzleDirection);
                const FVector LimitedWorld = SpineAimSolver::LimitMuzzleTurn(
                    PreviousMuzzleWorldDirection, DesiredWorld, CharacterAimMath::AimTurnRootYawRate * AimTurnDeltaSeconds);
                bFinishingAimTurn = !LimitedWorld.Equals(DesiredWorld, 1.e-4);
                if (bFinishingAimTurn)
                {
                    // 몸과 포즈가 돌아도 직전 프레임의 월드 총구에서 이어지는 방향으로 다시 푼다.
                    const FVector Limited = MeshWorld.InverseTransformVectorNoScale(LimitedWorld);
                    // 이번 프레임의 회전 예산은 방향이다. 목표점을 임의로 만들면 총구 이동 때문에 각도가 다시 틀어진다.
                    Solution = SpineAimSolver::Solve(Pivots, Muzzle, TargetPosition, Forward, Up, MaxTorsoYaw, MaxTorsoPitch,
                        Limited);
                }
            }
            for (int32 I = 0; I < SpineAimSolver::SpineCount; ++I)
            {
                if (!Solution.JointRotations[I].Equals(FQuat::Identity, UE_DOUBLE_SMALL_NUMBER))
                {
                    Rotate(SpineIndices[I], Solution.JointRotations[I]);
                }
            }
        }
        else if (!Forward.IsNearlyZero() && !Up.IsNearlyZero() && !Right.IsNearlyZero() && !Direction.IsNearlyZero())
        {
            // 가슴에서 목표까지의 방향을 몸의 좌표축에 투영해 yaw와 pitch를 구하고 척추 회전 범위를 제한한다.
            const float Yaw = FMath::Clamp(FMath::RadiansToDegrees(FMath::Atan2(FVector::DotProduct(Direction,Right), FVector::DotProduct(Direction,Forward))), -MaxTorsoYaw, MaxTorsoYaw);
            const float Pitch = FMath::Clamp(FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(FVector::DotProduct(Direction,Up),-1.,1.))), -MaxTorsoPitch, MaxTorsoPitch);
            const FVector Flat = FQuat(Up, FMath::DegreesToRadians(Yaw)).RotateVector(Forward);
            const FVector Desired = (Flat * FMath::Cos(FMath::DegreesToRadians(Pitch)) + Up * FMath::Sin(FMath::DegreesToRadians(Pitch))).GetSafeNormal();
            const FQuat Torso = FQuat::FindBetweenNormals(ChestForward, Desired);
            // 같은 보정 회전을 각 척추에 20% / 35% / 45%씩 분배한다.
            // 위쪽 척추부터 효과가 강하게 보이고 각 단계에서 자식 본은 부모 회전을 이어받는다.
            Rotate(Spine1.GetCompactPoseIndex(Bones).GetInt(), FQuat::Slerp(FQuat::Identity,Torso,.2f).GetNormalized());
            Rotate(Spine2.GetCompactPoseIndex(Bones).GetInt(), FQuat::Slerp(FQuat::Identity,Torso,.35f).GetNormalized());
            Rotate(Chest, FQuat::Slerp(FQuat::Identity,Torso,.45f).GetNormalized());
        }
    }
    // 몸통 축으로 상체 회전을 계산할 수 없는 경우에도 팔의 최종 조준 보정을 계속 평가한다.
    FQuat RightHandCorrection = FQuat::Identity;
    if (!bUseSpineAim || bAllowResidualArmAim)
    {
        const int32 Arm = UpperArm.GetCompactPoseIndex(Bones).GetInt();
        const FQuat RightHandBeforeCorrection = Pose[HandIndex].GetRotation();
        // 기존 솔버는 척추가 돌고 난 뒤에도 오른팔에서 총구 광선의 남은 오차를 처리한다.
        const FTransform Muzzle = MuzzleInHand * Pose[HandIndex];
        FQuat Correction;
        if (UpperBodyAimMath::SolveRayRotation(Pose[Arm].GetLocation(), Muzzle.GetLocation(),
            Muzzle.GetUnitAxis(EAxis::X), TargetPosition, Correction))
        {
            const FVector& Shoulder = Pose[Arm].GetLocation();
            const FVector& Wrist = Pose[HandIndex].GetLocation();
            FQuat ShoulderTurn = UpperBodyAimMath::GuardPostMoveShoulder(Correction, ShoulderGuard);
            FQuat WristTurn = FQuat::Identity;
            FVector LimitedDirection = FVector::ZeroVector;
            if (bAllowResidualArmAim && bStabilizeAimTurn && AimTurnDeltaSeconds > 0.f
                && !PreviousMuzzleWorldDirection.IsNearlyZero())
            {
                // 척추와 팔을 합친 최종 총구가 따라갈 월드 방향에 프레임별 회전 한도를 적용한다.
                const FTransform& MeshWorld = Output.AnimInstanceProxy->GetComponentTransform();
                const FVector MuzzleForward = Muzzle.GetUnitAxis(EAxis::X);
                const FVector DesiredWorld = MeshWorld.TransformVectorNoScale(ShoulderTurn.RotateVector(MuzzleForward));
                const FVector LimitedWorld = SpineAimSolver::LimitMuzzleTurn(PreviousMuzzleWorldDirection, DesiredWorld,
                    CharacterAimMath::AimTurnRootYawRate * AimTurnDeltaSeconds);
                if (!LimitedWorld.Equals(DesiredWorld, 1.e-5))
                {
                    LimitedDirection = MeshWorld.InverseTransformVectorNoScale(LimitedWorld).GetSafeNormal();
                    ShoulderTurn = FQuat::FindBetweenNormals(MuzzleForward, LimitedDirection);
                }
            }
            if (!BodyUp.IsNearlyZero() || bAllowResidualArmAim)
            {
                // 정지 복귀 중에는 앞에서 제한한 총구 방향을 유지한다. 손목이 제한을 우회하지 않게 한다.
                FVector AimPoint = TargetPosition;
                if (LimitedDirection.IsNearlyZero() && !ShoulderTurn.Equals(Correction, UE_DOUBLE_SMALL_NUMBER))
                {
                    const FVector GuardedMuzzle = Shoulder + ShoulderTurn.RotateVector(Muzzle.GetLocation() - Shoulder);
                    AimPoint = GuardedMuzzle + ShoulderTurn.RotateVector(Muzzle.GetUnitAxis(EAxis::X))
                        * FVector::Distance(GuardedMuzzle, TargetPosition);
                }
                UpperBodyAimMath::DistributeArmAim(Shoulder, Wrist, Muzzle.GetLocation(),
                    Muzzle.GetUnitAxis(EAxis::X), AimPoint, ShoulderTurn, WristTurn, LimitedDirection);
            }
            if (!ShoulderTurn.Equals(FQuat::Identity, UE_DOUBLE_SMALL_NUMBER))
            {
                Rotate(Arm, ShoulderTurn);
            }
            if (!WristTurn.Equals(FQuat::Identity, UE_DOUBLE_SMALL_NUMBER))
            {
                Rotate(HandIndex, WristTurn);
            }
        }
        RightHandCorrection = (Pose[HandIndex].GetRotation() * RightHandBeforeCorrection.Inverse()).GetNormalized();
    }
    // 평가 전에 읽은 월드 그립은 방금 움직인 오른손의 이전 위치에 남는다.
    // 오른손 최종 변환에 손 기준 그립 오프셋을 합쳐 같은 평가에서 왼손 목표를 계산한다.
    const float GripAlpha = FMath::IsFinite(LeftHandAlpha) ? FMath::Clamp(LeftHandAlpha, 0.f, 1.f) : 0.f;
    if (!bUseExternalLeftHandIK && GripAlpha > 0.f && !LeftGripInHand.ContainsNaN()
        && LeftUpperArm.IsValidToEvaluate(Bones) && LeftLowerArm.IsValidToEvaluate(Bones) && LeftHand.IsValidToEvaluate(Bones))
    {
        const int32 LUpper = LeftUpperArm.GetCompactPoseIndex(Bones).GetInt();
        const int32 LLower = LeftLowerArm.GetCompactPoseIndex(Bones).GetInt();
        const int32 LHand = LeftHand.GetCompactPoseIndex(Bones).GetInt();
        const int32 UpperParent = Bones.GetParentBoneIndex(FCompactPoseBoneIndex(LUpper)).GetInt();
        const FTransform GripTarget = LeftGripInHand * Pose[HandIndex];
        const FVector Shoulder = Pose[LUpper].GetLocation();
        const FVector Elbow = Pose[LLower].GetLocation();
        const FVector Wrist = Pose[LHand].GetLocation();
        const double UpperLength = FVector::Distance(Shoulder, Elbow);
        const double LowerLength = FVector::Distance(Elbow, Wrist);
        // 이 IK는 위팔→아래팔→손의 바로 이어진 두 관절 체인을 전제로 한다.
        // LOD나 다른 스켈레톤에서 체인이 다르면 왼손 보정만 건너뛴다.
        if (UpperParent != INDEX_NONE && Bones.GetParentBoneIndex(FCompactPoseBoneIndex(LLower)).GetInt() == LUpper
            && Bones.GetParentBoneIndex(FCompactPoseBoneIndex(LHand)).GetInt() == LLower
            && UpperLength > UE_SMALL_NUMBER && LowerLength > UE_SMALL_NUMBER && !GripTarget.ContainsNaN())
        {
            // 새 솔버에서는 도달 거리의 끝에 가까워지면 그립 강도를 낮춰 팔꿈치가 잠기지 않게 한다.
            const double ReachRatio = FVector::Distance(Shoulder, GripTarget.GetLocation()) / (UpperLength + LowerLength);
            const float ReachWeight = bUseSpineAim ? static_cast<float>(1.0 - FMath::SmoothStep(.94, 1.0, ReachRatio)) : 1.f;
            const float FinalGripAlpha = GripAlpha * ReachWeight;
            FTransform SolvedUpper = Pose[LUpper], SolvedLower = Pose[LLower], SolvedHand = Pose[LHand];
            const FVector OldAxis = (Wrist - Shoulder).GetSafeNormal();
            const FVector NewAxis = (GripTarget.GetLocation() - Shoulder).GetSafeNormal();
            // 원본 팔꿈치가 굽던 쪽을 폴 방향으로 유지한다.
            // 팔이 일직선이면 위팔 본의 축을 사용하고, 그 축도 평행하면 수직인 축을 만들어 IK가 접힐 방향을 정한다.
            FVector Bend = FVector::VectorPlaneProject(Elbow - Shoulder, OldAxis).GetSafeNormal();
            if (Bend.IsNearlyZero())
                Bend = FVector::VectorPlaneProject(Pose[LUpper].GetUnitAxis(EAxis::Z), OldAxis).GetSafeNormal();
            if (Bend.IsNearlyZero())
            {
                FVector Other;
                (OldAxis.IsNearlyZero() ? FVector::ForwardVector : OldAxis).FindBestAxisVectors(Bend, Other);
            }
            FVector PoleDirection = FVector::VectorPlaneProject(Bend, NewAxis).GetSafeNormal();
            if (PoleDirection.IsNearlyZero() && !OldAxis.IsNearlyZero() && !NewAxis.IsNearlyZero())
                PoleDirection = FQuat::FindBetweenNormals(OldAxis, NewAxis).RotateVector(Bend).GetSafeNormal();
            if (PoleDirection.IsNearlyZero()) PoleDirection = Bend;
            const FVector Pole = Shoulder + PoleDirection * (UpperLength + LowerLength);
            // 늘이기를 끄고 원래 팔 길이로 닿을 수 있는 위치를 푼다. Pole은 팔꿈치가 꺾이는 쪽을 지정한다.
            AnimationCore::SolveTwoBoneIK(SolvedUpper, SolvedLower, SolvedHand, Pole, GripTarget.GetLocation(),
                UpperLength, LowerLength, false, 1.0, 1.0);
            // IK_left는 그립 위치를 제공한다. 왼손목에는 소켓 회전 대신 기존 손목 자세에 오른손 보정 회전을 적용한다.
            SolvedHand.SetRotation((RightHandCorrection * Pose[LHand].GetRotation()).GetNormalized());
            if (FinalGripAlpha > 0.f && !SolvedUpper.ContainsNaN() && !SolvedLower.ContainsNaN() && !SolvedHand.ContainsNaN())
            {
                TArray<FTransform, TInlineAllocator<256>> Local;
                Local.SetNum(Count);
                for (int32 I = LUpper; I < Count; ++I)
                {
                    if (!IsChild(I, LUpper)) continue;
                    const int32 Parent = Bones.GetParentBoneIndex(FCompactPoseBoneIndex(I)).GetInt();
                    Local[I] = Pose[I].GetRelativeTransform(Pose[Parent]);
                }
                const FQuat SolvedLocalRotations[] = {
                    SolvedUpper.GetRelativeTransform(Pose[UpperParent]).GetRotation(),
                    SolvedLower.GetRelativeTransform(SolvedUpper).GetRotation(),
                    SolvedHand.GetRelativeTransform(SolvedLower).GetRotation() };
                const int32 Chain[] = {LUpper, LLower, LHand};
                for (int32 I = 0; I < 3; ++I)
                    Local[Chain[I]].SetRotation(FQuat::Slerp(Local[Chain[I]].GetRotation(), SolvedLocalRotations[I], FinalGripAlpha).GetNormalized());
                // 관절은 로컬 회전만 보간하고 본 길이를 결정하는 로컬 위치와 스케일은 유지한다.
                // 부모부터 컴포넌트 변환을 다시 계산하면 손가락, 트위스트 본, 장착용 자식 본도 따라온다.
                for (int32 I = LUpper; I < Count; ++I)
                {
                    if (!IsChild(I, LUpper)) continue;
                    const int32 Parent = Bones.GetParentBoneIndex(FCompactPoseBoneIndex(I)).GetInt();
                    Pose[I] = Local[I] * Pose[Parent];
                    Pose[I].NormalizeRotation();
                    Changed[I] = true;
                }
            }
        }
    }
    // 변경된 본만 부모가 먼저 오도록 반환한다. 일반 조준은 스켈레탈 컨트롤 부모가 블렌딩한다.
    for (int32 I=0; I<Count; ++I)
        if (Changed[I]) Out.Emplace(FCompactPoseBoneIndex(I), Pose[I]);

    const bool bCaptureAimTurn = (bUseSpineAim || bAllowResidualArmAim) && bStabilizeAimTurn;
    if ((PostMoveAimWeight < 1.f || bCaptureAimTurn) && !Out.IsEmpty())
    {
        // 입력 포즈 평가 후에 얻은 배율이다. 기존 Alpha와 곱해 한 번만 섞고 부모가 다시 적용하지 않게 비운다.
        Output.Pose.LocalBlendCSBoneTransforms(Out, ActualAlpha * PostMoveAimWeight);
        Out.Reset();
    }

    if (bCaptureAimTurn)
    {
        // 후단 IK도 같은 최종 포즈를 받는다. 다음 프레임의 기준은 블렌딩을 마친 총구다.
        const FTransform FinalMuzzle = MuzzleInHand * Output.Pose.GetComponentSpaceTransform(FCompactPoseBoneIndex(HandIndex));
        PreviousMuzzleWorldDirection = Output.AnimInstanceProxy->GetComponentTransform()
            .TransformVectorNoScale(FinalMuzzle.GetUnitAxis(EAxis::X)).GetSafeNormal();
    }
}
