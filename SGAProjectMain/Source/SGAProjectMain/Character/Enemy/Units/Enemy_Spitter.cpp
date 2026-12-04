// Fill out your copyright notice in the Description page of Project Settings.


#include "Enemy_Spitter.h"
#include "../../../Controller/EnemyController.h"
#include "../../../Helper/AIActingHelperLibrary.h"
#include "../../../Gun/GunBulletBase.h"
#include "Animation/AnimInstance.h"             // UAnimInstance, Montage_Play(), GetActiveInstanceForMontage()
#include "Animation/AnimMontage.h"              // UAnimMontage

#include "../../CharacterAnimInstance.h"
#include "../../CharacterStateComponent.h"
#include "../../StatComponent.h"
#include "../../../Data/UnitAttackDataAsset.h"
#include "../../../Object/Explosive/ExplosionComponent.h"

AEnemy_Spitter::AEnemy_Spitter(const FObjectInitializer& ObjectInitializer):Super(ObjectInitializer)
{

    _explosionComponent = CreateDefaultSubobject<UExplosionComponent>(TEXT("ExplosionComponent"));
}

void AEnemy_Spitter::BeginPlay()
{
    Super::BeginPlay();
}

void AEnemy_Spitter::Init_Pooling()
{

}
bool AEnemy_Spitter::CheckAbleTryNear(AActor* target)
{
    if (target == nullptr)
        return false;
    if(UAIActingHelperLibrary::IsFacingTarget(GetActorForwardVector(),GetActorLocation(),target->GetActorLocation()))
        return true;
    return false;
}
bool AEnemy_Spitter::CheckAbleTryMiddle(AActor* target)
{

    if (target == nullptr)
        return false;
    if (_isSpitReady == false)
        return false;
    if (UAIActingHelperLibrary::IsFacingTarget(GetActorForwardVector(), GetActorLocation(), target->GetActorLocation()))
        return true;
    return false;
}
bool AEnemy_Spitter::TryNear(AActor* target)
{
    if (CheckAbleTryNear(target) == false)
        return false;
    if (Spit(target))
        return true;

    return false;
}

bool AEnemy_Spitter::TryMiddle(AActor* target)
{
    if (CheckAbleTryMiddle(target) == false)
        return false;
    if (Spit(target))
        return true;

    return false;
}

bool AEnemy_Spitter::TryFar(AActor* target)
{
    return false;
}

void AEnemy_Spitter::AcidbagDestroyed()
{
    if (_isExplode)
        return;
    _isExplode = true;
    _explosionComponent->Explode();
    
}


bool AEnemy_Spitter::Spit(AActor* target)
{
    if (!IsValid(target) || !_isSpitReady || !IsValid(_spitAttack_Animation))
        return false;

    const FVector MuzzleLocation = GetMesh()->GetSocketLocation(TEXT("attach_acid_spray")) + GetActorForwardVector() * 10.f;
    const FVector TargetLocation = target->GetActorLocation() + FVector::UpVector * 55.f;
    const float ProjectileSpeed = 3500.f;
    FVector Direction;
    if (!UAIActingHelperLibrary::CalculateLaunchDirection(Direction, MuzzleLocation, TargetLocation, ProjectileSpeed))
        return false;

    if (!StartMontageAction(_spitAttack_Animation->Motion,
        FReservedFunctionDelegate::CreateUObject(this, &AEnemy_Spitter::SpitProjectile)))
        return false;

    _spitDirection = Direction;
    UE_LOG(LogTemp, Display, TEXT("SpitDirection: %f %f %f"), Direction.X, Direction.Y, Direction.Z);
    DrawDebugLine(GetWorld(), MuzzleLocation, MuzzleLocation + Direction * 500.f, FColor::Yellow, false, 1.f, 0, 2.f);
    return true;
}


void AEnemy_Spitter::SpitProjectile()
{

    FVector muzzleLocation = GetMesh()->GetSocketLocation(_muzzleName);
    FVector fireDirection = UAIActingHelperLibrary::CalculateSpreadDirection(_spitDirection,_errorDegree);

    FRotator fireRotation = fireDirection.Rotation();

    FActorSpawnParameters spawnParams;
    spawnParams.Instigator = this;
    spawnParams.Owner = this; // 총
    spawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn; // 겹치면 움직여서, 아니면 억지로라도 생성

    AGunBulletBase* projectile = GetWorld()->SpawnActor<AGunBulletBase>(_projectileClass, muzzleLocation, _spitDirection.Rotation(), spawnParams);
    
    _isSpitReady = false;
    GetWorld()->GetTimerManager().SetTimer(_spitTimer, this, &AEnemy_Spitter::SpitReady, _spitCooldown, false);
}



// 산성 발사 타이머와 발사 방향을 지워 이전 공격이 다시 활성화된 유닛에서 이어지지 않게 한다.
void AEnemy_Spitter::ResetPooledUnitState()
{
    Super::ResetPooledUnitState();
    GetWorldTimerManager().ClearTimer(_spitTimer);
    _isSpitReady = true;
    _isExplode = false;
    _spitDirection = FVector::ZeroVector;
}

void AEnemy_Spitter::PartInit()
{
    ACharacterBase::PartInit();
    if (_statComponent == nullptr)
        return;
    auto partDatas = _statComponent->GetPartDatas();

    if (partDatas->IsEmpty())
        return;
    auto part = partDatas->Find(EBodyPart::Core);
    if (part)
    {
        //기본적인 사망효과.
        if (part->PartStats.IsEmpty() == false)
            part->PartStats[0]._onPartDestroyed.AddDynamic(this, &AEnemy_Spitter::AcidbagDestroyed);
    }
    part = partDatas->Find(EBodyPart::Head);
    if (part)
    {
        //기본적인 사망효과.
        if (part->PartStats.IsEmpty() == false)
            part->PartStats[0]._onPartDestroyed.AddDynamic(this, &AEnemy_Spitter::Critical);
    }
    part = partDatas->Find(EBodyPart::LeftArm);
    if (part)
    {
        //기본적인 사망효과.
        if (part->PartStats.IsEmpty() == false)
            part->PartStats[0]._onPartDestroyed.AddDynamic(this, &AEnemy_Spitter::Critical);
    }
    part = partDatas->Find(EBodyPart::LeftLeg);
    if (part)
    {
        //기본적인 사망효과.
        if (part->PartStats.IsEmpty() == false)
            part->PartStats[0]._onPartDestroyed.AddDynamic(this, &AEnemy_Spitter::Critical);
    }
    part = partDatas->Find(EBodyPart::RightArm);
    if (part)
    {
        //기본적인 사망효과.
        if (part->PartStats.IsEmpty() == false)
            part->PartStats[0]._onPartDestroyed.AddDynamic(this, &AEnemy_Spitter::Critical);
    }
    part = partDatas->Find(EBodyPart::RightLeg);
    if (part)
    {
        //기본적인 사망효과.
        if (part->PartStats.IsEmpty() == false)
            part->PartStats[0]._onPartDestroyed.AddDynamic(this, &AEnemy_Spitter::Critical);
    }
}
