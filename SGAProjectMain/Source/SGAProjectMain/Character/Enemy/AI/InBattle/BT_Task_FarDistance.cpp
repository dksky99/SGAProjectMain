// Fill out your copyright notice in the Description page of Project Settings.

#include "BT_Task_FarDistance.h"
#include "../../Enemy.h"

UBT_Task_FarDistance::UBT_Task_FarDistance()
{
    NodeName = TEXT("FarActing");
}

// 원거리 행동의 선택만 여기서 맡고 실행 결과와 중단은 공통 몽타주 태스크가 추적한다.
bool UBT_Task_FarDistance::TryAction(AEnemy& Enemy, AActor* Target) const
{
    return Enemy.TryFar(Target);
}
