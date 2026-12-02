#include "Enemy.h"

#include "../CharacterStateComponent.h"
#include "../../Controller/EnemyController.h"
#include "PatrolComponent.h"
#include "Animation/AnimInstance.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "NavigationInvokerComponent.h"

bool AEnemy::CanSpawnFromPool() const
{
    return bInEnemyPool && _isReadyToSpawn && !GetController()
        && IsValid(_controller) && !_controller->GetPawn();
}

void AEnemy::ResetUnit()
{
    if (bAwaitingDeathRecovery)
    {
        return;
    }

    ResetPoolTransients();
    // The base restores stats and statuses, then dispatches UnitActivate.
    Super::ResetUnit();
}

// 새 배치에서 컨트롤러와 이동을 시작하기 전에 이전 생명주기의 상태를 초기화한다.
void AEnemy::UnitActivate()
{
    if (bAwaitingDeathRecovery)
    {
        return;
    }

    if (bInEnemyPool)
    {
        UCharacterMovementComponent* Movement = GetCharacterMovement();
        Movement->SetComponentTickEnabled(true);
        Movement->SetDefaultMovementMode();
    }
    bInEnemyPool = false;
    _isReadyToSpawn = false;
    Super::UnitActivate();
}

// 먼저 풀 상태로 표시해 정리 중 새 행동이 시작되는 것을 막고 기존 타이머와 이동 및 AI 상태를 회수한다.
void AEnemy::UnitDeactivate()
{
    if (bAwaitingDeathRecovery || bInEnemyPool)
    {
        return;
    }

    // Block new actions during cleanup. The slot becomes available only after unpossession.
    bInEnemyPool = true;
    _isReadyToSpawn = false;
    ResetPoolTransients();
    if (GetRootComponent() == GetMesh())
    {
        RecoverFromKnockDown();
    }
    _stateComp->Reset();
    _patrolComponent->SetPatrolPath(nullptr);
    SetStay();

    GetCharacterMovement()->DisableMovement();
    _navInvokerComponent->Deactivate();
    Super::UnitDeactivate();
    GetCharacterMovement()->SetComponentTickEnabled(false);
    _isReadyToSpawn = true;
}

void AEnemy::ResetPoolTransients()
{
    CancelMontageAction(ActiveMontageActionId);
    GetWorldTimerManager().ClearTimer(_knockDownTimerHandle);
    GetWorldTimerManager().ClearTimer(_respawnTimer);
    GetWorldTimerManager().ClearTimer(CorpseRecoveryTimer);
    ResetPooledUnitState();

    _reservedFunction.Unbind();
    ReleaseMeleeColision();
    _curAttackData = nullptr;
    _stateComp->ActionEnd();
    _stateComp->RecieveMotionFinish();

    // A hit reaction may use the legacy path and have no tracked montage action ID.
    if (UAnimInstance* Anim = GetMesh()->GetAnimInstance())
    {
        Anim->Montage_Stop(0.f);
    }
    UCharacterMovementComponent* Movement = GetCharacterMovement();
    Movement->StopMovementImmediately();
    Movement->ClearAccumulatedForces(); // Also discards a launch queued for the next movement tick.
    ConsumeMovementInputVector();
}

void AEnemy::SaveRagdollSetup()
{
    if (!bHasRagdollSetup)
    {
        RagdollMeshTransform = GetMesh()->GetRelativeTransform();
        RagdollMeshCollisionProfile = GetMesh()->GetCollisionProfileName();
        RagdollCapsuleCollision = GetCapsuleComponent()->GetCollisionEnabled();
        bRagdollCapsuleAbsoluteRotation = GetCapsuleComponent()->IsUsingAbsoluteRotation();
        bHasRagdollSetup = true;
    }
}

void AEnemy::RecoverFromKnockDown()
{
    if (GetRootComponent() != GetMesh())
    {
        return;
    }

    Super::RecoverFromKnockDown();
    if (bHasRagdollSetup)
    {
        // The shared recovery routine uses a fixed mesh rotation. Restore this unit's authored setup.
        GetMesh()->SetRelativeTransform(RagdollMeshTransform);
        GetMesh()->SetCollisionProfileName(RagdollMeshCollisionProfile);
        GetCapsuleComponent()->SetCollisionEnabled(RagdollCapsuleCollision);
        GetCapsuleComponent()->SetUsingAbsoluteRotation(bRagdollCapsuleAbsoluteRotation);
        bHasRagdollSetup = false;
    }
}

void AEnemy::RecoverFromDead()
{
    if (bAwaitingDeathRecovery)
    {
        bAwaitingDeathRecovery = false;
        UnitDeactivate();
    }
}
