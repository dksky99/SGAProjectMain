// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "BT_Task_EnemyAction.h"
#include "BT_Task_FarDistance.generated.h"

UCLASS()
// 기존 원거리 BT 노드 타입을 유지하면서 행동 잠금과 종료 처리만 공통 태스크에 맡긴다.
class SGAPROJECTMAIN_API UBT_Task_FarDistance : public UBT_Task_EnemyAction
{
    GENERATED_BODY()

public:
    UBT_Task_FarDistance();

protected:
    virtual bool TryAction(AEnemy& Enemy, AActor* Target) const override;
};
