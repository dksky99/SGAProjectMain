#pragma once

#include "Units/RigUnit.h"
#include "RigUnit_ProneGroundRoll.generated.h"

// 골반·가슴의 유효한 지면 법선을 이용해, 기존 전후 기울기에 작은 좌우 기울기를 더한다.
USTRUCT(meta = (DisplayName = "Prone Ground Roll", Category = "SGA|Ground Contact"))
struct FRigUnit_ProneGroundRoll : public FRigUnit
{
    GENERATED_BODY()

    RIGVM_METHOD()
    virtual void Execute() override;

    UPROPERTY(meta = (Input))
    FQuat Rotation = FQuat::Identity;

    UPROPERTY(meta = (Input))
    FVector BodyLongAxis = FVector::ForwardVector;

    UPROPERTY(meta = (Input))
    FVector GroundUp = FVector::UpVector;

    UPROPERTY(meta = (Input))
    FVector PelvisNormal = FVector::UpVector;

    UPROPERTY(meta = (Input))
    FVector ChestNormal = FVector::UpVector;

    UPROPERTY(meta = (Input))
    bool bHasPelvisGround = false;

    UPROPERTY(meta = (Input))
    bool bHasChestGround = false;

    UPROPERTY(meta = (Output))
    FQuat Result = FQuat::Identity;
};
