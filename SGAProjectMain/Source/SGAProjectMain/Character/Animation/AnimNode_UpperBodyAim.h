#pragma once
#include "CoreMinimal.h"
#include "BoneControllers/AnimNode_SkeletalControlBase.h"
#include "AnimNode_UpperBodyAim.generated.h"

// 루트 회전, Control Rig, 발 배치가 끝난 포즈를 받아 컴포넌트 공간에서 마지막 조준 오차를 보정한다.
// Alpha로 원본과 보정 결과를 섞는다. 정지 직후에는 평가된 루트 방향에 따라 추가 배율을 적용한다.
USTRUCT(BlueprintInternalUseOnly)
struct SGAPROJECTMAIN_API FAnimNode_UpperBodyAim : public FAnimNode_SkeletalControlBase
{
    GENERATED_BODY()
    FAnimNode_UpperBodyAim();
    void SetPostMoveAimGuard(float Weight) { PostMoveAimGuard = Weight; }
    void SetUseSpineAim(bool bEnabled) { bUseSpineAim = bEnabled; }
    void SetAllowResidualArmAim(bool bEnabled) { bAllowResidualArmAim = bEnabled; }
    void SetUseExternalLeftHandIK(bool bEnabled) { bUseExternalLeftHandIK = bEnabled; }
    void SetAimTurnStabilization(bool bStationaryAim, bool bInTurn);

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category=Inputs, meta=(PinShownByDefault))
    // 월드 목표를 Mesh 변환으로 역변환한 좌표. 월드 좌표를 그대로 연결하면 본 좌표와 일치하지 않는다.
    FVector TargetPosition = FVector::ZeroVector;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category=Inputs, meta=(PinShownByDefault))
    // hand_r를 기준으로 한 총구 위치와 방향. 총구 전방은 총구 변환의 X축을 사용한다.
    FTransform MuzzleInHand = FTransform::Identity;
    // hand_r를 기준으로 한 왼손 그립 위치. 손목 방향은 입력 포즈를 바탕으로 별도 보정한다.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category=Inputs, meta=(PinShownByDefault))
    FTransform LeftGripInHand = FTransform::Identity;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category=Inputs, meta=(PinShownByDefault, ClampMin="0", ClampMax="1"))
    // 왼손 그립 보정만 제어한다. 0이면 왼팔 IK를 적용하지 않고 오른팔 조준은 계속 처리한다.
    float LeftHandAlpha = 0.f;
    // 두 기준축은 메시 컴포넌트 공간이다. 실제 평가에서는 앞단의 루트 회전까지 반영해 사용한다.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category=Inputs, meta=(PinShownByDefault))
    FVector BodyForward = FVector(0,1,0);
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category=Inputs, meta=(PinShownByDefault))
    // 0 벡터를 주면 몸통 조준을 건너뛴다. 닷지처럼 클립에서 만든 몸통의 기울기를 유지할 때 사용한다.
    FVector BodyUp = FVector::UpVector;
    // 단위는 도이며 척추에 나눠 주는 목표 각도의 한계다. 오른팔의 최종 총구 보정은 그 뒤에 계산한다.
    UPROPERTY(EditAnywhere, Category=Torso, meta=(ClampMin="0",ClampMax="60"))
    float MaxTorsoYaw = 45.f;
    UPROPERTY(EditAnywhere, Category=Torso, meta=(ClampMin="0",ClampMax="45"))
    float MaxTorsoPitch = 30.f;
    UPROPERTY(EditAnywhere, Category=Bones) FBoneReference Root;
    UPROPERTY(EditAnywhere, Category=Bones) FBoneReference Spine1;
    UPROPERTY(EditAnywhere, Category=Bones) FBoneReference Spine2;
    UPROPERTY(EditAnywhere, Category=Bones) FBoneReference Spine3;
    UPROPERTY(EditAnywhere, Category=Bones) FBoneReference UpperArm;
    UPROPERTY(EditAnywhere, Category=Bones) FBoneReference Hand;
    UPROPERTY(EditAnywhere, Category=Bones) FBoneReference LeftUpperArm;
    UPROPERTY(EditAnywhere, Category=Bones) FBoneReference LeftLowerArm;
    UPROPERTY(EditAnywhere, Category=Bones) FBoneReference LeftHand;
protected:
    virtual void UpdateInternal(const FAnimationUpdateContext& Context) override;
    virtual void EvaluateSkeletalControl_AnyThread(FComponentSpacePoseContext& Output, TArray<FBoneTransform>& OutBoneTransforms) override;
    virtual bool IsValidToEvaluate(const USkeleton* Skeleton, const FBoneContainer& RequiredBones) override;
    virtual void InitializeBoneReferences(const FBoneContainer& RequiredBones) override;

private:
    float PostMoveAimGuard = 0.f;
    bool bUseSpineAim = false;
    bool bAllowResidualArmAim = false;
    bool bUseExternalLeftHandIK = false;
    bool bStabilizeAimTurn = false;
    bool bAimTurnRequested = false;
    bool bFinishingAimTurn = false;
    float AimTurnDeltaSeconds = 0.f;
    FVector PreviousMuzzleWorldDirection = FVector::ZeroVector;
};
