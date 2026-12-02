// Fill out your copyright notice in the Description page of Project Settings.

#include "BT_Task_MiddleDistance.h"
#include "../../Enemy.h"

UBT_Task_MiddleDistance::UBT_Task_MiddleDistance()
{
    NodeName = TEXT("MiddleActing");
}

// 중거리 행동의 선택만 여기서 맡고 행동 ID를 통한 완료 및 중단 판정은 공통 태스크가 처리한다.
bool UBT_Task_MiddleDistance::TryAction(AEnemy& Enemy, AActor* Target) const
{
    return Enemy.TryMiddle(Target);
}
