#pragma once

#include "CoreMinimal.h"

// 애님 갱신과 자동화 테스트가 공유하는 순수 계산이다. 액터·컴포넌트·본 조회는 호출부에서 끝낸다.
namespace CharacterAimMath
{
    // 엎드림과 닷지의 전 범위 Yaw를 보간한다. ±180도 경계에서는 회전 거리가 짧은 쪽으로 이어진다.
    inline float InterpolateFullAimYaw(float Current, float Target, float DeltaSeconds, float Speed = 5.f)
    {
        const float SafeCurrent = FMath::IsFinite(Current) ? FMath::UnwindDegrees(Current) : 0.f;
        if (!FMath::IsFinite(Target) || !FMath::IsFinite(DeltaSeconds) || DeltaSeconds <= 0.f)
        {
            return SafeCurrent;
        }
        const float Delta = FMath::FindDeltaAngleDegrees(SafeCurrent, FMath::UnwindDegrees(Target));
        return FMath::UnwindDegrees(SafeCurrent + Delta * FMath::Clamp(DeltaSeconds * Speed, 0.f, 1.f));
    }

    // 카메라가 입력을 먼저 따라가더라도 몸과 총구의 월드 조준 방향은 초당 허용 각도까지 따라간다.
    // 인체공학성 50에서 기존 Yaw 300도/초와 Pitch 240도/초를 유지한다.
    inline FRotator AdvanceAimDirection(const FRotator& Current, const FRotator& Target, float DeltaSeconds,
        float Ergonomics = 50.f)
    {
        if (!FMath::IsFinite(DeltaSeconds) || DeltaSeconds <= 0.f || Target.ContainsNaN())
        {
            return Current;
        }

        constexpr double YawSpeed = 300.0;
        constexpr double PitchSpeed = 240.0;
        const float SafeErgonomics = FMath::IsFinite(Ergonomics) ? FMath::Clamp(Ergonomics, 0.f, 100.f) : 50.f;
        const double ScaledDeltaSeconds = DeltaSeconds * (0.6 + 0.008 * SafeErgonomics);
        return FRotator(
            FMath::FixedTurn(Current.Pitch, Target.Pitch, PitchSpeed * ScaledDeltaSeconds),
            FMath::FixedTurn(Current.Yaw, Target.Yaw, YawSpeed * ScaledDeltaSeconds),
            0.0).GetNormalized();
    }

    // 시계 방향으로 전방·우측·후방·좌측을 고른다.
    // 이전 구간 중심에서 45도에 여유각을 더한 범위까지 유지해 경계에서 방향이 반복 전환되는 것을 줄인다.
    inline int32 SelectProneSector(float Yaw, int32 PreviousSector, float Hysteresis = 8.f)
    {
        if (!FMath::IsFinite(Yaw))
        {
            return FMath::Clamp(PreviousSector, 0, 3);
        }
        const float NormalizedYaw = FMath::UnwindDegrees(Yaw);
        const int32 SafePrevious = FMath::Clamp(PreviousSector, 0, 3);
        const float PreviousCenter = SafePrevious * 90.f;
        if (FMath::Abs(FMath::FindDeltaAngleDegrees(PreviousCenter, NormalizedYaw)) <=
            45.f + FMath::Clamp(Hysteresis, 0.f, 40.f))
        {
            return SafePrevious;
        }
        return (FMath::FloorToInt((NormalizedYaw + 45.f) / 90.f) + 4) % 4;
    }

    // 선택한 구간의 중심에서 얼마나 벗어났는지 확인하는 값이다. 절대 Yaw용 Aim Offset에는 전 범위 값을 쓴다.
    inline float CalculateProneResidualYaw(float FullYaw, int32 Sector)
    {
        return FMath::IsFinite(FullYaw)
            ? FMath::FindDeltaAngleDegrees(FMath::Clamp(Sector, 0, 3) * 90.f, FullYaw)
            : 0.f;
    }

    // 제자리 회전 커브가 루트 오프셋과 같은 방향으로 진행할 때만 남은 각도를 줄이고, 0을 넘겨 반전시키지 않는다.
    inline float ConsumeTurnCurve(float RootYawOffset, float CurveDelta)
    {
        if (!FMath::IsFinite(RootYawOffset) || !FMath::IsFinite(CurveDelta))
        {
            return 0.f;
        }
        if (FMath::Sign(RootYawOffset) != FMath::Sign(CurveDelta))
        {
            return RootYawOffset;
        }
        const float Remaining = RootYawOffset - CurveDelta;
        return FMath::Sign(Remaining) == FMath::Sign(RootYawOffset) ? Remaining : 0.f;
    }

    constexpr float AimTurnRootYawRate = 240.f;

    // 블렌딩된 턴 커브의 첫 표본은 기준만 잡는다. 다음 프레임부터 진행량을 소비한다.
    inline float SampleAimTurnCurve(TOptional<float>& Previous, float Weight, float WeightedYaw, float DeltaSeconds)
    {
        if (!FMath::IsFinite(Weight) || Weight < .25f || !FMath::IsFinite(WeightedYaw))
        {
            Previous.Reset();
            return 0.f;
        }

        const float Sample = FMath::UnwindDegrees(WeightedYaw / Weight);
        const float Delta = Previous.IsSet() ? FMath::FindDeltaAngleDegrees(Previous.GetValue(), Sample) : 0.f;
        Previous = Sample;
        const float MaxStep = AimTurnRootYawRate * FMath::Max(0.f, DeltaSeconds);
        return FMath::Clamp(Delta, -MaxStep, MaxStep);
    }

    struct FAimAngles
    {
        float Yaw = 0.f;
        float Pitch = 0.f;
    };

    inline bool TryCalculateAimAngles(
        const FVector& OriginWorld,
        const FVector& TargetWorld,
        const FRotator& ActorWorldRotation,
        FAimAngles& OutAngles)
    {
        OutAngles = FAimAngles{};

        const FVector DirectionWorld = TargetWorld - OriginWorld;
        if (DirectionWorld.ContainsNaN() || ActorWorldRotation.ContainsNaN() || DirectionWorld.IsNearlyZero())
        {
            return false;
        }

        // 기존 Aim Offset 입력 규약에 맞춰 액터 기준 오일러 각을 구한다.
        // 옆누움이나 바로누움 포즈에서의 실제 본 방향은 뒤의 포즈 평가 단계가 다룬다.
        const FRotator RelativeRotation = (DirectionWorld.Rotation() - ActorWorldRotation).GetNormalized();
        if (RelativeRotation.ContainsNaN())
        {
            return false;
        }

        OutAngles.Yaw = static_cast<float>(RelativeRotation.Yaw);
        OutAngles.Pitch = static_cast<float>(RelativeRotation.Pitch);
        return true;
    }

    inline float CalculateActorYawDelta(float PreviousWorldYaw, float CurrentWorldYaw)
    {
        if (!FMath::IsFinite(PreviousWorldYaw) || !FMath::IsFinite(CurrentWorldYaw))
        {
            return 0.f;
        }

        return FMath::FindDeltaAngleDegrees(
            FMath::UnwindDegrees(PreviousWorldYaw),
            FMath::UnwindDegrees(CurrentWorldYaw));
    }

    // 서기·앉기 등의 제한 각 입력이다. 현재 각과 목표를 ±90도로 제한한 뒤 FInterpTo를 사용한다.
    inline float InterpolateLimitedAimAngle(
        float CurrentAngle,
        float TargetAngle,
        float DeltaSeconds,
        float InterpSpeed = 5.f)
    {
        const float SafeCurrent = FMath::IsFinite(CurrentAngle) ? FMath::Clamp(CurrentAngle, -90.f, 90.f) : 0.f;
        if (!FMath::IsFinite(TargetAngle) || !FMath::IsFinite(DeltaSeconds) || DeltaSeconds <= 0.f || !FMath::IsFinite(InterpSpeed))
        {
            return SafeCurrent;
        }

        return FMath::FInterpTo(SafeCurrent, FMath::Clamp(TargetAngle, -90.f, 90.f), DeltaSeconds, InterpSpeed);
    }
}
