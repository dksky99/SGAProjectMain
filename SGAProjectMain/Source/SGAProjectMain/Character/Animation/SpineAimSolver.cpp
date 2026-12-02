#include "SpineAimSolver.h"

namespace SpineAimSolver
{
    FVector LimitMuzzleTurn(const FVector& Previous, const FVector& Desired, double MaxDegrees)
    {
        const FVector From = Previous.GetSafeNormal();
        const FVector To = Desired.GetSafeNormal();
        if (From.IsNearlyZero() || To.IsNearlyZero())
        {
            return To;
        }

        const double Angle = FMath::Acos(FMath::Clamp(FVector::DotProduct(From, To), -1., 1.));
        const double Limit = FMath::DegreesToRadians(FMath::Max(0., MaxDegrees));
        if (Angle <= Limit || Angle < UE_DOUBLE_SMALL_NUMBER)
        {
            return To;
        }

        const FQuat Rotation = FQuat::FindBetweenNormals(From, To);
        return FQuat::Slerp(FQuat::Identity, Rotation, Limit / Angle).RotateVector(From).GetSafeNormal();
    }

    FSolution Solve(const FVector (&SpinePivots)[SpineCount], const FTransform& Muzzle, const FVector& Target,
        const FVector& BodyForward, const FVector& BodyUp, double MaxYawDegrees, double MaxPitchDegrees,
        const FVector& DirectionOverride)
    {
        const FVector Up = BodyUp.GetSafeNormal();
        const FVector Forward = FVector::VectorPlaneProject(BodyForward, Up).GetSafeNormal();
        const FVector Right = FVector::CrossProduct(Up, Forward);
        const FVector FixedDirection = DirectionOverride.GetSafeNormal();
        if (Muzzle.ContainsNaN() || Target.ContainsNaN() || Right.ContainsNaN() || Right.IsNearlyZero()
            || SpinePivots[0].ContainsNaN() || SpinePivots[1].ContainsNaN() || SpinePivots[2].ContainsNaN())
        {
            return {};
        }

        struct FSample
        {
            FSolution Solution;
            FVector2D Error = FVector2D::ZeroVector;
            double RayErrorSquared = TNumericLimits<double>::Max();
        };

        const auto AnglesInBodySpace = [&](const FVector& Direction)
        {
            const double Along = FVector::DotProduct(Direction, Forward);
            const double Across = FVector::DotProduct(Direction, Right);
            return FVector2D(FMath::Atan2(Across, Along),
                FMath::Atan2(FVector::DotProduct(Direction, Up), FMath::Sqrt(Along * Along + Across * Across)));
        };

        const auto Evaluate = [&](const FVector2D& Angles)
        {
            constexpr double Weights[SpineCount] = {.20, .35, .45};
            FSample Sample;
            FVector MuzzleLocation = Muzzle.GetLocation();
            FVector MuzzleDirection = Muzzle.GetUnitAxis(EAxis::X);
            FVector Pivots[SpineCount] = {SpinePivots[0], SpinePivots[1], SpinePivots[2]};
            // 각 관절의 회전은 그 위의 척추와 총구 위치·방향을 함께 옮긴다.
            for (int32 I = 0; I < SpineCount; ++I)
            {
                const FQuat Delta = FQuat(Up, Angles.X * Weights[I]) * FQuat(Right, -Angles.Y * Weights[I]);
                Sample.Solution.JointRotations[I] = Delta;
                MuzzleLocation = Pivots[I] + Delta.RotateVector(MuzzleLocation - Pivots[I]);
                MuzzleDirection = Delta.RotateVector(MuzzleDirection);
                for (int32 J = I + 1; J < SpineCount; ++J)
                {
                    Pivots[J] = Pivots[I] + Delta.RotateVector(Pivots[J] - Pivots[I]);
                }
            }

            Sample.Solution.MuzzleDirection = MuzzleDirection;
            const FVector DesiredDirection = FixedDirection.IsNearlyZero()
                ? (Target - MuzzleLocation).GetSafeNormal() : FixedDirection;
            if (!DesiredDirection.IsNearlyZero())
            {
                Sample.Error = AnglesInBodySpace(DesiredDirection) - AnglesInBodySpace(MuzzleDirection);
                Sample.Error.X = FMath::UnwindRadians(Sample.Error.X);
                Sample.RayErrorSquared = (DesiredDirection - MuzzleDirection).SizeSquared();
            }
            return Sample;
        };

        const double MaxYaw = FMath::DegreesToRadians(FMath::Clamp(MaxYawDegrees, 0., 60.));
        const double MaxPitch = FMath::DegreesToRadians(FMath::Clamp(MaxPitchDegrees, 0., 45.));
        const auto ClampAngles = [&](const FVector2D& Value)
        {
            return FVector2D(FMath::Clamp(Value.X, -MaxYaw, MaxYaw), FMath::Clamp(Value.Y, -MaxPitch, MaxPitch));
        };

        FVector2D Angles = FVector2D::ZeroVector;
        FSample Best = Evaluate(Angles);
        // 총구 위치도 바뀌므로 현재 해 주변의 두 축을 소량 돌려, 다음 보정으로 오차가 얼마나 줄어드는지 구한다.
        for (int32 Iteration = 0; Iteration < 6 && Best.RayErrorSquared > 1.e-9; ++Iteration)
        {
            constexpr double Probe = .004;
            FVector2D DY = Evaluate(Angles + FVector2D(Probe, 0.)).Error - Best.Error;
            FVector2D DP = Evaluate(Angles + FVector2D(0., Probe)).Error - Best.Error;
            DY.X = FMath::UnwindRadians(DY.X);
            DP.X = FMath::UnwindRadians(DP.X);
            const double Determinant = DY.X * DP.Y - DP.X * DY.Y;
            FVector2D Step = Best.Error;
            if (FMath::Abs(Determinant) > 1.e-9)
            {
                Step = FVector2D(DP.X * Best.Error.Y - DP.Y * Best.Error.X,
                    DY.Y * Best.Error.X - DY.X * Best.Error.Y) * (Probe / Determinant);
            }

            // 큰 오차에서도 한 번에 과도하게 움직이지 않고, 허용각 안에서 가장 작은 광선 오차를 남긴다.
            if (Step.SizeSquared() > .6 * .6)
            {
                Step = Step.GetSafeNormal() * .6;
            }
            FVector2D Candidate = ClampAngles(Angles + Step);
            FSample Trial = Evaluate(Candidate);
            if (Trial.RayErrorSquared >= Best.RayErrorSquared)
            {
                Candidate = ClampAngles(Angles + Step * .5);
                Trial = Evaluate(Candidate);
            }
            if (Trial.RayErrorSquared >= Best.RayErrorSquared)
            {
                break;
            }
            Angles = Candidate;
            Best = Trial;
        }
        return Best.Solution;
    }
}
