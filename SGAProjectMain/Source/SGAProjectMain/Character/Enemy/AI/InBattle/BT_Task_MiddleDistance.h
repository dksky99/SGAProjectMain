// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "BT_Task_EnemyAction.h"
#include "BT_Task_MiddleDistance.generated.h"

UCLASS()
// 기존 중거리 노드가 공통 태스크의 실행 결과 추적을 사용한다.
class SGAPROJECTMAIN_API UBT_Task_MiddleDistance : public UBT_Task_EnemyAction
{
    GENERATED_BODY()

public:
    UBT_Task_MiddleDistance();

protected:
    virtual bool TryAction(AEnemy& Enemy, AActor* Target) const override;
};
