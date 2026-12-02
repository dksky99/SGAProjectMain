#pragma once

#include "CoreMinimal.h"

namespace SpineAimSolver
{
    constexpr int32 SpineCount = 3;

    struct FSolution
    {
        // 아래 척추부터 순서대로 적용하는 컴포넌트 공간 회전이다.
        FQuat JointRotations[SpineCount] = {FQuat::Identity, FQuat::Identity, FQuat::Identity};
        FVector MuzzleDirection = FVector::ZeroVector;
    };

    // 화면에 보이는 총구의 방향이 프레임 사이에 이동할 수 있는 각도를 제한한다.
    FVector LimitMuzzleTurn(const FVector& Previous, const FVector& Desired, double MaxDegrees);

    // 현재 총구 광선이 목표를 향하도록 허용 범위 내에서 세 척추의 회전을 구한다.
    FSolution Solve(const FVector (&SpinePivots)[SpineCount], const FTransform& Muzzle, const FVector& Target,
        const FVector& BodyForward, const FVector& BodyUp, double MaxYawDegrees, double MaxPitchDegrees,
        const FVector& DirectionOverride = FVector::ZeroVector);
}
