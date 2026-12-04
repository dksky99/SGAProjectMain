// Fill out your copyright notice in the Description page of Project Settings.


#include "Enemy_Pouncer.h"

#include "../../../Controller/EnemyController.h"
#include "../../../Helper/AIActingHelperLibrary.h"
#include "../../../Gun/GunBulletBase.h"
#include "Animation/AnimInstance.h"             // UAnimInstance, Montage_Play(), GetActiveInstanceForMontage()
#include "Animation/AnimMontage.h"              // UAnimMontage

#include "../../CharacterAnimInstance.h"
#include "../../CharacterStateComponent.h"
#include "../../StatComponent.h"
#include "../../../Data/UnitAttackDataAsset.h"

#include "GameFramework/CharacterMovementComponent.h"
#include "Components/CapsuleComponent.h"
#include "NavigationSystem.h"

#include "Kismet/BlueprintFunctionLibrary.h"

AEnemy_Pouncer::AEnemy_Pouncer(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer)
{

}

bool AEnemy_Pouncer::CheckAbleTryNear(AActor* target)
{
    if (target == nullptr)
        return false;
    return true;
}

bool AEnemy_Pouncer::CheckAbleTryMiddle(AActor* target)
{
    if (target == nullptr)
        return false;
    if (_isJumpReady == false)
        return false;
    if (UAIActingHelperLibrary::IsFacingTarget(GetActorForwardVector(), GetActorLocation(), target->GetActorLocation()))
        return true;
    return false;
}

bool AEnemy_Pouncer::TryNear(AActor* target)
{
    if (CheckAbleTryNear(target) == false)
        return false;
    if (AttackMelee())
        return true;


    return false;
}

bool AEnemy_Pouncer::TryMiddle(AActor* target)
{

    if (CheckAbleTryMiddle(target) == false)
        return false;
    if(JumpAttack(target))
       return true;
    return false;
}

bool AEnemy_Pouncer::TryFar(AActor* target)
{
    return false;
}


bool AEnemy_Pouncer::JumpAttack(AActor* target)
{
    if (!IsValid(target) || !_isJumpReady || !IsValid(_jumpAttackData))
        return false;

    const FVector Start = GetActorLocation();
    FVector Direction;
    if (!UAIActingHelperLibrary::CalculateLaunchDirection(Direction, Start, target->GetActorLocation(), _jumpPower))
        return false;

    if (!StartMontageAction(_jumpAttackData->Motion))
        return false;

    UE_LOG(LogTemp, Display, TEXT("JumpDirection: %f %f %f"), Direction.X, Direction.Y, Direction.Z);
    DrawDebugLine(GetWorld(), Start, Start + Direction * 500.f, FColor::Yellow, false, 1.f, 0, 2.f);

    _isJumpReady = false;
    _curAttackData = _jumpAttackData;
    SetMeleeColisions(_jumpAttackData);
    GetCharacterMovement()->StopMovementImmediately();
    LaunchCharacter(Direction * _jumpPower, true, true);
    GetWorldTimerManager().SetTimer(_jumpTimer, this, &AEnemy_Pouncer::JumpReady, _jumpCooldown, false);
    return true;
}

bool AEnemy_Pouncer::JumpAttack(FVector target)
{
    if (!IsValid(_jumpAttackData) || !IsValid(_jumpAttackData->Motion))
        return false;

    FVector LaunchVelocity;
    float FlightTime;
    if (!CalculateLaunchDirectionWithTime(GetActorLocation(), target, _jumpPower, LaunchVelocity, FlightTime))
        return false;

    const float PlayRate = _jumpAttackData->Motion->GetPlayLength() / (FlightTime > 0.f ? FlightTime : 1.f);
    if (!StartMontageAction(_jumpAttackData->Motion, {}, PlayRate))
        return false;

    LaunchCharacter(LaunchVelocity, true, true);
    return true;
}


bool AEnemy_Pouncer::CalculateLaunchDirection(const FVector& Start, const FVector& Target, float Speed, FVector& OutLaunchVelocity)
{
    FVector ToTarget = Target - Start;
    float Gravity = GetWorld()->GetGravityZ(); // 일반적으로 -980.f

    // 수평 거리 및 높이 계산
    FVector ToTargetXY = FVector(ToTarget.X, ToTarget.Y, 0.0f);
    float HorizontalDistance = ToTargetXY.Size();
    float VerticalDistance = ToTarget.Z;

    // 중력은 음수이므로 -붙임
    float SpeedSquared = Speed * Speed;
    float GravityAbs = -Gravity;

    float UnderSqrt = FMath::Pow(SpeedSquared, 2) - GravityAbs * (GravityAbs * FMath::Square(HorizontalDistance) + 2 * VerticalDistance * SpeedSquared);

    if (UnderSqrt < 0)
    {
        // 도달 불가능한 경우
        return false;
    }

    // 두 가지 각도가 존재함 (높게/낮게)
    float SqrtPart = FMath::Sqrt(UnderSqrt);

    // 낮은 각도 (빠르게 도달)
    float Angle = FMath::Atan2(SpeedSquared - SqrtPart, GravityAbs * HorizontalDistance);

    // 방향 벡터 구함
    FVector DirectionXY = ToTargetXY.GetSafeNormal();
    FVector LaunchDirection = DirectionXY.RotateAngleAxis(FMath::RadiansToDegrees(Angle), FVector::CrossProduct(DirectionXY, FVector::UpVector));

    // 최종 속도 벡터
    OutLaunchVelocity = LaunchDirection * Speed;

    return true;
}
bool AEnemy_Pouncer::CalculateLaunchDirectionWithTime(const FVector& Start, const FVector& Target, float Speed,FVector& OutLaunchVelocity, float& OutFlightTime)
{
    FVector ToTarget = Target - Start;
    float Gravity = GetWorld()->GetGravityZ(); // 보통 -980.f

    FVector ToTargetXY = FVector(ToTarget.X, ToTarget.Y, 0.0f);
    float HorizontalDistance = ToTargetXY.Size();
    float VerticalDistance = ToTarget.Z;

    float SpeedSquared = Speed * Speed;
    float GravityAbs = -Gravity;

    float UnderSqrt = FMath::Pow(SpeedSquared, 2) - GravityAbs * (GravityAbs * FMath::Square(HorizontalDistance) + 2 * VerticalDistance * SpeedSquared);

    if (UnderSqrt < 0)
    {
        // 도달 불가능
        return false;
    }

    float SqrtPart = FMath::Sqrt(UnderSqrt);

    // 낮은 궤적 (원하면 높은 궤적으로 바꿀 수 있음)
    float Angle = FMath::Atan2(SpeedSquared - SqrtPart, GravityAbs * HorizontalDistance);

    // 방향 벡터 계산
    FVector DirectionXY = ToTargetXY.GetSafeNormal();
    FVector LaunchDirection = DirectionXY.RotateAngleAxis(FMath::RadiansToDegrees(Angle), FVector::CrossProduct(DirectionXY, FVector::UpVector));

    // 최종 속도 벡터
    OutLaunchVelocity = LaunchDirection * Speed;

    // 체공 시간 계산
    float Vy = OutLaunchVelocity.Z;
    float Discriminant = Vy * Vy + 2 * Gravity * VerticalDistance;

    if (Discriminant < 0)
    {
        OutFlightTime = 0.f;
        return false;
    }

    float Time1 = (Vy + FMath::Sqrt(Discriminant)) / -Gravity;
    float Time2 = (Vy - FMath::Sqrt(Discriminant)) / -Gravity;

    // 둘 중 양수인 시간 반환
    OutFlightTime = FMath::Max(Time1, Time2);

    return true;
}

// 풀에서 돌아온 적이 이전 도약을 실행하지 않도록 도약 예약과 준비 상태를 지운다.
void AEnemy_Pouncer::ResetPooledUnitState()
{
    Super::ResetPooledUnitState();
    GetWorldTimerManager().ClearTimer(_jumpTimer);
    _isJumpReady = true;
}

void AEnemy_Pouncer::PartInit()
{
    ACharacterBase::PartInit();
    if (_statComponent == nullptr)
        return;
    auto partDatas = _statComponent->GetPartDatas();

    if (partDatas->IsEmpty())
        return;
    auto part = partDatas->Find(EBodyPart::Head);
    if (part)
    {
        //기본적인 사망효과.
        if (part->PartStats.IsEmpty() == false)
            part->PartStats[0]._onPartDestroyed.AddDynamic(this, &AEnemy_Pouncer::Critical);
    }
    part = partDatas->Find(EBodyPart::LeftArm);
    if (part)
    {
        //기본적인 사망효과.
        if (part->PartStats.IsEmpty() == false)
            part->PartStats[0]._onPartDestroyed.AddDynamic(this, &AEnemy_Pouncer::Critical);
    }
    part = partDatas->Find(EBodyPart::LeftLeg);
    if (part)
    {
        //기본적인 사망효과.
        if (part->PartStats.IsEmpty() == false)
            part->PartStats[0]._onPartDestroyed.AddDynamic(this, &AEnemy_Pouncer::Critical);
    }
    part = partDatas->Find(EBodyPart::RightArm);
    if (part)
    {
        //기본적인 사망효과.
        if (part->PartStats.IsEmpty() == false)
            part->PartStats[0]._onPartDestroyed.AddDynamic(this, &AEnemy_Pouncer::Critical);
    }
    part = partDatas->Find(EBodyPart::RightLeg);
    if (part)
    {
        //기본적인 사망효과.
        if (part->PartStats.IsEmpty() == false)
            part->PartStats[0]._onPartDestroyed.AddDynamic(this, &AEnemy_Pouncer::Critical);
    }
}


