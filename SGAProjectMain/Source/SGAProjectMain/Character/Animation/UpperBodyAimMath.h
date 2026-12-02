#pragma once
#include "CoreMinimal.h"

namespace UpperBodyAimMath
{
    // 자세의 전방과 목표 방향을 같은 수평면에 투영해 Pitch가 정지 후 조준 복귀에 영향을 주지 않게 한다.
    inline float GetPostMoveAimWeight(const FVector& PoseForward, const FVector& AimDirection, const FVector& Up,
        double FullWeightAngle = 25.0, double ZeroWeightAngle = 90.0)
    {
        //각 변수가 유효한지 확인.
        if (PoseForward.ContainsNaN() || AimDirection.ContainsNaN() || Up.ContainsNaN() || Up.IsNearlyZero())
        {
            return 1.f;
        }

        //캐릭터의 머리방향. 
        const FVector PlaneNormal = Up.GetSafeNormal();
        //캐릭터의 정면을 캐릭터의 머리방향을 법선으로하는 평면에 투영
        const FVector Forward = FVector::VectorPlaneProject(PoseForward, PlaneNormal).GetSafeNormal();
        //조준선을 캐릭터의 머리 방향을 법선으로 하는 평면에 투영
        const FVector Aim = FVector::VectorPlaneProject(AimDirection, PlaneNormal).GetSafeNormal();
        if (Forward.IsNearlyZero() || Aim.IsNearlyZero())
        {
            return 1.f;
        }

        //
        const double YawError = FMath::RadiansToDegrees(FMath::Atan2(
            FVector::CrossProduct(Forward, Aim).Size(), FVector::DotProduct(Forward, Aim)));
        return static_cast<float>(1.0 - FMath::SmoothStep(FullWeightAngle, ZeroWeightAngle, YawError));
    }

    // 복귀 중에는 척추에서 해결하지 못한 오차가 오른쪽 어깨에 한꺼번에 들어가지 않게 한다.
    inline FQuat GuardPostMoveShoulder(const FQuat& Correction, float Guard)
    {
        constexpr double MaxGuardedAngle = UE_PI * 24.0 / 180.0;
        const double Angle = FQuat::Identity.AngularDistance(Correction);
        if (Guard <= 0.f || Angle <= MaxGuardedAngle)
        {
            return Correction;
        }
        const double Fraction = FMath::Lerp(1.0, MaxGuardedAngle / Angle, static_cast<double>(Guard));
        return FQuat::Slerp(FQuat::Identity, Correction, Fraction).GetNormalized();
    }

    // 어깨 Pivot을 중심으로 위팔을 돌리면 총구의 위치와 전방이 같이 회전한다.
    // P는 Pivot→총구, F는 총구 전방 단위 벡터, T는 Pivot→목표다.
    // 회전은 길이를 보존하므로 |P + tF|² = |T|²를 먼저 풀어 총구 전방 광선 위의 점을 찾는다.
    // 손 위치에서 목표를 바로 보는 방식은 총구가 손과 떨어져 있는 근거리에서 오차가 커진다.
    inline bool SolveRayRotation(const FVector& Pivot, const FVector& Muzzle, const FVector& Forward, const FVector& Target, FQuat& Rotation)
    {
        Rotation = FQuat::Identity;
        if (Pivot.ContainsNaN() || Muzzle.ContainsNaN() || Forward.ContainsNaN() || Target.ContainsNaN()) return false;
        const FVector F = Forward.GetSafeNormal();
        const FVector P = Muzzle - Pivot, T = Target - Pivot;
        if (F.IsNearlyZero() || T.IsNearlyZero()) return false;
        const double Along = FVector::DotProduct(P, F);
        const double Discriminant = Along * Along + T.SizeSquared() - P.SizeSquared();
        // 판별식이 음수면 어깨에서 목표까지의 거리와 같은 광선 위 점을 만들 수 없다.
        if (Discriminant < 0.) return false;
        // 두 해 중 큰 값을 선택한다. 큰 해도 음수라면 교점이 모두 총구 뒤에 있다.
        const double Distance = -Along + FMath::Sqrt(Discriminant);
        if (Distance < 0.) return false;
        const FVector Ray = P + Distance * F;
        if (Ray.IsNearlyZero()) return false;
        // 광선 위에서 고른 점을 어깨 기준 목표 벡터로 보내는 최단 회전을 구한다.
        // 이 회전을 오른 위팔 체인에 적용하면 이동한 총구에서 목표까지 광선이 이어진다.
        Rotation = FQuat::FindBetweenNormals(Ray.GetSafeNormal(), T.GetSafeNormal());
        Rotation.Normalize();
        return !Rotation.ContainsNaN();
    }

    // 원본 손 위치를 우선 유지하고, 손목만으로 힘든 각도부터 어깨 회전을 더한다.
    // 두 피벗 모두 손과 총구 사이의 실제 오프셋을 사용한다.
    inline void DistributeArmAim(const FVector& Shoulder, const FVector& Wrist, const FVector& Muzzle,
        const FVector& Forward, const FVector& Target, FQuat& ShoulderRotation, FQuat& WristRotation,
        const FVector& DirectionOverride = FVector::ZeroVector)
    {
        WristRotation = FQuat::Identity;
        const FQuat FullShoulder = ShoulderRotation;
        constexpr double MaxWristAngle = UE_PI * 16.0 / 180.0;
        const auto SolveWrist = [&](const FQuat& ShoulderTurn, FQuat& WristTurn)
        {
            const FVector MovedWrist = Shoulder + ShoulderTurn.RotateVector(Wrist - Shoulder);
            const FVector MovedMuzzle = Shoulder + ShoulderTurn.RotateVector(Muzzle - Shoulder);
            const FVector MovedForward = ShoulderTurn.RotateVector(Forward);
            if (!DirectionOverride.IsNearlyZero())
            {
                WristTurn = FQuat::FindBetweenNormals(MovedForward, DirectionOverride);
                return FQuat::Identity.AngularDistance(WristTurn) <= MaxWristAngle;
            }
            return SolveRayRotation(MovedWrist, MovedMuzzle, MovedForward, Target, WristTurn)
                && FQuat::Identity.AngularDistance(WristTurn) <= MaxWristAngle;
        };

        if (SolveWrist(FQuat::Identity, WristRotation))
        {
            ShoulderRotation = FQuat::Identity;
            return;
        }

        // 한쪽 끝은 가능한 기존 어깨 해다. 손목 한계를 만족하는 만큼만 그 해에 가까워진다.
        WristRotation = FQuat::Identity;
        double Low = 0.0;
        double High = 1.0;
        for (int32 Iteration = 0; Iteration < 8; ++Iteration)
        {
            const double Fraction = (Low + High) * 0.5;
            const FQuat CandidateShoulder = FQuat::Slerp(FQuat::Identity, FullShoulder, Fraction).GetNormalized();
            FQuat CandidateWrist;
            if (SolveWrist(CandidateShoulder, CandidateWrist))
            {
                High = Fraction;
                ShoulderRotation = CandidateShoulder;
                WristRotation = CandidateWrist;
            }
            else
            {
                Low = Fraction;
            }
        }
    }
}
