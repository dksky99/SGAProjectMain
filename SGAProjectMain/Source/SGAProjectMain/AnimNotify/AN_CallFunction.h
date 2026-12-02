// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNotifies/AnimNotify.h"
#include "AN_CallFunction.generated.h"

/**
 * 
 */
UCLASS()
class SGAPROJECTMAIN_API UAN_CallFunction : public UAnimNotify
{
	GENERATED_BODY()

public:
	FString GetNotifyName_Implementation() const override;

	virtual void Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
		const FAnimNotifyEventReference& EventReference) override;
	// 예약 효과를 호출하기 전에 브랜칭 포인트가 현재 몽타주 인스턴스에서 왔는지 확인한다.
	virtual void BranchingPointNotify(FBranchingPointNotifyPayload& BranchingPointPayload) override;
};
