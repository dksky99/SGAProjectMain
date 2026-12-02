#include "RigUnit_ProneGroundRoll.h"

FRigUnit_ProneGroundRoll_Execute()
{
    Result = Rotation;
    // 양쪽 표본이 유효할 때만 회전한다. 모서리에서는 기존 릭의 단일 높이 보정만 남는다.
    if (!bHasPelvisGround || !bHasChestGround)
    {
        return;
    }

    const FVector Up = GroundUp.GetSafeNormal();
    const FVector Forward = FVector::VectorPlaneProject(BodyLongAxis, Up).GetSafeNormal();
    const FVector Right = FVector::CrossProduct(Up, Forward);
    const FVector Normal = (PelvisNormal + ChestNormal).GetSafeNormal();
    if (Right.IsNearlyZero() || Normal.IsNearlyZero() || Normal.ContainsNaN())
    {
        return;
    }

    // 큰 단차에서 다른 면을 잡았을 때 좌우로 꺾이지 않게 두 표본이 비슷한 방향인지 확인한다.
    const double UpDot = FVector::DotProduct(Normal, Up);
    const double Agreement = FVector::DotProduct(PelvisNormal.GetSafeNormal(), ChestNormal.GetSafeNormal());
    if (UpDot <= UE_SMALL_NUMBER || Agreement < .90)
    {
        return;
    }

    constexpr double MaxRoll = UE_PI * 6.0 / 180.0;
    const double Roll = FMath::Clamp(-FMath::Atan2(FVector::DotProduct(Normal, Right), UpDot), -MaxRoll, MaxRoll);
    Result = (FQuat(Forward, Roll) * Rotation).GetNormalized();
}
