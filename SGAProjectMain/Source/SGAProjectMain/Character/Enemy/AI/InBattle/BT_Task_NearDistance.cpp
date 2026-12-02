// Fill out your copyright notice in the Description page of Project Settings.

#include "BT_Task_NearDistance.h"
#include "../../Enemy.h"

UBT_Task_NearDistance::UBT_Task_NearDistance()
{
    NodeName = TEXT("NearActing");
}

// 근거리 공격을 요청하고 성공 여부를 반환하면 공통 태스크가 실제 재생 결과를 기다린다.
bool UBT_Task_NearDistance::TryAction(AEnemy& Enemy, AActor* Target) const
{
    return Enemy.TryNear(Target);
}
