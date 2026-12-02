#pragma once

#include "CoreMinimal.h"

// 열린 경로의 왕복과 닫힌 경로의 순환 계산을 분리해 스플라인과 내비 경계 사례를 같은 규칙으로 검증한다.
namespace PatrolRouteMath
{
    inline bool HasArrived(const FVector& AgentLocation, const FVector& GoalLocation,
        float AcceptanceRadius, float VerticalTolerance)
    {
        return !AgentLocation.ContainsNaN() && !GoalLocation.ContainsNaN()
            && FVector::DistSquared2D(AgentLocation, GoalLocation) <= FMath::Square(FMath::Max(0.f, AcceptanceRadius))
            && FMath::Abs(AgentLocation.Z - GoalLocation.Z) <= FMath::Max(0.f, VerticalTolerance);
    }

    inline void AdvanceWaypoint(int32 PointCount, bool bClosedLoop, int32& Index, bool& bReverse)
    {
        if (PointCount <= 1)
        {
            Index = 0;
            bReverse = false;
            return;
        }
        Index = FMath::Clamp(Index, 0, PointCount - 1);
        if (bClosedLoop)
        {
            Index = (Index + (bReverse ? PointCount - 1 : 1)) % PointCount;
            return;
        }
        if (!bReverse && Index == PointCount - 1)
        {
            bReverse = true;
        }
        else if (bReverse && Index == 0)
        {
            bReverse = false;
        }
        Index += bReverse ? -1 : 1;
    }

    inline float SegmentLength(float StartDistance, float EndDistance, float SplineLength,
        bool bClosedLoop, bool bReverse)
    {
        float Distance = bReverse ? StartDistance - EndDistance : EndDistance - StartDistance;
        if (bClosedLoop && Distance < 0.f)
        {
            Distance += SplineLength;
        }
        return FMath::Max(0.f, Distance);
    }

    inline float SplineDistance(float StartDistance, float SegmentOffset, float Length, bool bReverse)
    {
        if (Length <= UE_SMALL_NUMBER)
        {
            return 0.f;
        }
        const float Distance = StartDistance + (bReverse ? -SegmentOffset : SegmentOffset);
        const float WrappedDistance = FMath::Fmod(Distance, Length);
        return WrappedDistance < 0.f ? WrappedDistance + Length : WrappedDistance;
    }

    template <typename SamplePosition>
    float ClosestSegmentOffset(const FVector& AgentLocation, float MinOffset, float MaxOffset,
        const SamplePosition& Sample)
    {
        float BestOffset = MinOffset;
        float BestDistanceSq = TNumericLimits<float>::Max();
        float Low = MinOffset;
        float High = FMath::Max(MinOffset, MaxOffset);
        for (int32 Refinement = 0; Refinement < 4; ++Refinement)
        {
            const float Step = (High - Low) / 16.f;
            for (int32 SampleIndex = 0; SampleIndex <= 16; ++SampleIndex)
            {
                const float Offset = Low + Step * SampleIndex;
                const float DistanceSq = FVector::DistSquared(AgentLocation, Sample(Offset));
                if (DistanceSq < BestDistanceSq)
                {
                    BestDistanceSq = DistanceSq;
                    BestOffset = Offset;
                }
            }
            Low = FMath::Max(MinOffset, BestOffset - Step);
            High = FMath::Min(MaxOffset, BestOffset + Step);
        }
        return BestOffset;
    }

    struct FLocalGoal
    {
        FVector Location = FVector::ZeroVector;
        float SegmentOffset = 0.f;
        bool bFinalWaypoint = false;
    };

    inline FLocalGoal ApproachPoint(const FVector& AgentLocation, const FVector& Point, float LookAheadDistance)
    {
        FLocalGoal Result;
        const float SafeLookAhead = FMath::Max(1.f, LookAheadDistance);
        const float Distance = FVector::Dist2D(AgentLocation, Point);
        Result.bFinalWaypoint = Distance <= SafeLookAhead;
        Result.Location = Result.bFinalWaypoint ? Point
            : FMath::Lerp(AgentLocation, Point, SafeLookAhead / Distance);
        return Result;
    }

    template <typename SamplePosition>
    FLocalGoal SplineLookAhead(const FVector& AgentLocation, float Progress, float Length,
        float LookAheadDistance, const SamplePosition& Sample)
    {
        const float SafeLookAhead = FMath::Max(1.f, LookAheadDistance);
        const float Closest = ClosestSegmentOffset(AgentLocation, FMath::Clamp(Progress, 0.f, Length),
            FMath::Min(Length, Progress + SafeLookAhead), Sample);
        const float GoalOffset = FMath::Min(Length, Closest + SafeLookAhead);
        FLocalGoal Result = ApproachPoint(AgentLocation, Sample(GoalOffset), SafeLookAhead);
        Result.SegmentOffset = Result.bFinalWaypoint ? GoalOffset : Closest;
        Result.bFinalWaypoint = Result.bFinalWaypoint && GoalOffset >= Length - UE_KINDA_SMALL_NUMBER;
        return Result;
    }

    enum class EGoalArrival : uint8
    {
        None,
        Intermediate,
        FinalWaypoint
    };

    struct FNavigationGoalState
    {
        FVector Location = FVector::ZeroVector;
        float SegmentOffset = 0.f;
        bool bHasGoal = false;
        bool bFinalWaypoint = false;

        void Reset()
        {
            *this = FNavigationGoalState();
        }

        void Remember(const FVector& ProjectedGoal, bool bFinal, float Offset)
        {
            Location = ProjectedGoal;
            SegmentOffset = Offset;
            bHasGoal = true;
            bFinalWaypoint = bFinal;
        }

        EGoalArrival ConsumeArrival(const FVector& AgentLocation, float AcceptanceRadius, float VerticalTolerance)
        {
            if (!bHasGoal || !HasArrived(AgentLocation, Location, AcceptanceRadius, VerticalTolerance))
            {
                return EGoalArrival::None;
            }
            bHasGoal = false;
            return bFinalWaypoint ? EGoalArrival::FinalWaypoint : EGoalArrival::Intermediate;
        }
    };
}
