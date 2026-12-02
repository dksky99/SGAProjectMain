// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "../CharacterAnimLayerInstance.h"
#include "HelldiverAnimLayerInstance.generated.h"

UCLASS()
// Hip과 Aim 포즈 선택은 헬다이버 레이어에 두고 조준 여부는 본체 인스턴스에서 읽는다.
class SGAPROJECTMAIN_API UHelldiverAnimLayerInstance : public UCharacterAnimLayerInstance
{
	GENERATED_BODY()
public:

	UFUNCTION(BlueprintCallable, Category = "Game/Animation/UpperBody", meta = (BlueprintThreadSafe))
	void UpperBodyOnUpdate(const struct FAnimUpdateContext& Context, const struct FAnimNodeReference& Node);
	
    // Keep the Blueprint name used by the existing Aim Offset bindings.
    UPROPERTY(BlueprintReadOnly, Category = "Game/Animation/Actions")
    float _actionAimAlpha = 1.f;

    UPROPERTY(Transient, BlueprintReadOnly, Category = "Game/Animation/Dodge")
    float DodgeTravelAngle = 0.f;
    UPROPERTY(Transient, BlueprintReadOnly, Category = "Game/Animation/Dodge")
    float DodgeVisualYaw = 0.f;
    UPROPERTY(Transient, BlueprintReadOnly, Category = "Game/Animation/Dodge")
    float DodgeAscentPhase = 0.f;
    UPROPERTY(Transient, BlueprintReadOnly, Category = "Game/Animation/Dodge")
    float DodgeDescentPhase = 0.f;
    UPROPERTY(Transient, BlueprintReadOnly, Category = "Game/Animation/Dodge")
    float DodgeContactPhase = 0.f;

protected:

	virtual void NativeInitializeAnimation() override;
    virtual void NativeUpdateAnimation(float DeltaSeconds) override;

    UFUNCTION(BlueprintPure, Category="Animation|Aim", meta=(BlueprintThreadSafe))
    bool ShouldStartIdleTurn() const;

    UFUNCTION(BlueprintPure, Category="Animation|Aim", meta=(BlueprintThreadSafe))
    bool ShouldUseStanceAimOffset() const;

	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "Game/Animation/UpperBody", meta = (AllowPrivateAccess = "true"))
	UAnimSequenceBase* _hipStandDefault = nullptr;
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "Game/Animation/UpperBody", meta = (AllowPrivateAccess = "true"))
	UAnimSequenceBase* _aimStandDefault = nullptr;


	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "Game/Animation/UpperBody", meta = (AllowPrivateAccess = "true"))
	UAnimSequenceBase* _hipCrouchDefault = nullptr;
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "Game/Animation/UpperBody", meta = (AllowPrivateAccess = "true"))
	UAnimSequenceBase* _aimCrouchDefault = nullptr;

	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "Game/Animation/UpperBody", meta = (AllowPrivateAccess = "true"))
	UAnimSequenceBase* _stratagemDefault = nullptr;
private:


	UPROPERTY(Transient, BlueprintReadOnly, Category = "Cache" , meta = (AllowPrivateAccess = "true"))
	class UHellDiverAnimInstance* _helldiverBaseAnimInst = nullptr;

    // Captured on the game thread for the sequence player update.
    bool bIsAiming = false;
};
