// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "BT_Task_EnemyAction.h"
#include "BT_Task_NearDistance.generated.h"

UCLASS()
// 기존 근거리 노드의 진입점을 유지하며 취소와 잠금 해제는 공통 태스크에 맡긴다.
class SGAPROJECTMAIN_API UBT_Task_NearDistance : public UBT_Task_EnemyAction
{
    GENERATED_BODY()

public:
    UBT_Task_NearDistance();

protected:
    virtual bool TryAction(AEnemy& Enemy, AActor* Target) const override;
};
