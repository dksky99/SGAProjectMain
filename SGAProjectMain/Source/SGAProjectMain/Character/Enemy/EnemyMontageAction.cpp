#include "Enemy.h"

#include "../CharacterAnimInstance.h"
#include "../CharacterStateComponent.h"
#include "../../Data/UnitAttackDataAsset.h"
#include "Animation/ActiveMontageInstanceScope.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimNotifyQueue.h"
#include "Components/SkeletalMeshComponent.h"

// 재생 성공 여부와 재생 인스턴스를 확인해야 실패한 공격이 행동 잠금을 남기지 않는다.
bool AEnemy::StartMontageAction(UAnimMontage* Montage, FReservedFunctionDelegate NotifyEffect, float PlayRate)
{
    if (bInEnemyPool || bAwaitingDeathRecovery || !IsValid(Montage) || !_stateComp || _stateComp->IsUnable() || !_stateComp->ActionBegin())
    {
        return false;
    }

    // Reserve the lock before Montage_Play, which can synchronously notify listeners.
    if (++MontageActionSequence == 0)
    {
        ++MontageActionSequence;
    }
    const uint32 ActionId = MontageActionSequence;
    ActiveMontageActionId = ActionId;
    if (!PlayActionMontage(Montage, MoveTemp(NotifyEffect), PlayRate))
    {
        CancelMontageAction(ActionId);
        return false;
    }
    return true;
}

bool AEnemy::PlayActionMontage(UAnimMontage* Montage, FReservedFunctionDelegate NotifyEffect, float PlayRate)
{
    UCharacterAnimInstance* Anim = Cast<UCharacterAnimInstance>(GetMesh()->GetAnimInstance());
    const uint32 ActionId = ActiveMontageActionId;
    if (!Anim || !IsValid(Montage) || !FMath::IsFinite(PlayRate) || PlayRate <= 0.f
        || Anim->PlayAnimMontage(Montage, PlayRate) <= 0.f)
    {
        return false;
    }
    FAnimMontageInstance* Instance = Anim->GetActiveInstanceForMontage(Montage);
    if (!Instance)
    {
        return false;
    }
    if (ActiveMontageActionId != ActionId)
    {
        // A montage-start listener can cancel this action before Play returns.
        if (MontageActionSequence == ActionId)
        {
            FAlphaBlendArgs BlendOut;
            BlendOut.BlendTime = 0.f;
            Instance->Stop(FAlphaBlend(BlendOut));
        }
        return false;
    }

    ActionAnimInstance = Anim;
    ActionMontageInstanceId = Instance->GetInstanceID();
    bWaitingForMontageContinuation = false;
    // The asset can be replayed. A queued callback must match this particular play.
    Instance->OnMontageEnded.BindUObject(this, &AEnemy::OnActionMontageEnded, ActionId, ActionMontageInstanceId);
    Instance->OnMontageBlendingOutStarted.BindUObject(this, &AEnemy::OnActionMontageBlendingOut, ActionId, ActionMontageInstanceId);
    _reservedFunction = MoveTemp(NotifyEffect);
    return true;
}

bool AEnemy::WaitForMontageContinuation()
{
    if (!ActiveMontageActionId || bWaitingForMontageContinuation)
    {
        return false;
    }
    // The burrow timer now owns progress. Keep the old instance ID so cancellation can stop it.
    bWaitingForMontageContinuation = true;
    _reservedFunction.Unbind();
    return true;
}

bool AEnemy::ResumeMontageAction(UAnimMontage* Montage)
{
    if (!ActiveMontageActionId || !bWaitingForMontageContinuation)
    {
        return false;
    }
    const uint32 ActionId = ActiveMontageActionId;
    if (!PlayActionMontage(Montage, {}, 1.f))
    {
        CancelMontageAction(ActionId);
        return false;
    }
    return true;
}

EEnemyMontageActionResult AEnemy::GetMontageActionResult(uint32 ActionId) const
{
    if (ActionId && ActionId == ActiveMontageActionId)
    {
        return EEnemyMontageActionResult::Running;
    }
    return ActionId && ActionId == LastFinishedMontageActionId
        ? LastMontageActionResult : EEnemyMontageActionResult::None;
}

void AEnemy::FinishMontageAction(uint32 ActionId, EEnemyMontageActionResult Result, bool bStopMontage)
{
    if (!ActionId || ActionId != ActiveMontageActionId)
    {
        return;
    }

    UAnimInstance* Anim = ActionAnimInstance.Get();
    const int32 InstanceId = ActionMontageInstanceId;
    // Invalidate ownership before cleanup or Stop can dispatch another callback.
    ActiveMontageActionId = 0;
    ActionMontageInstanceId = INDEX_NONE;
    ActionAnimInstance.Reset();
    bWaitingForMontageContinuation = false;
    LastFinishedMontageActionId = ActionId;
    LastMontageActionResult = Result;
    _reservedFunction.Unbind();
    ReleaseMeleeColision();
    _curAttackData = nullptr;
    _stateComp->ActionEnd();

    if (FAnimMontageInstance* Instance = Anim ? Anim->GetMontageInstanceForID(InstanceId) : nullptr)
    {
        if (Instance->OnMontageEnded.IsBoundToObject(this))
        {
            Instance->OnMontageEnded.Unbind();
        }
        if (Instance->OnMontageBlendingOutStarted.IsBoundToObject(this))
        {
            Instance->OnMontageBlendingOutStarted.Unbind();
        }
        if (bStopMontage && Instance->IsActive())
        {
            // Stop the owned instance only. Another slot or a replacement montage may be playing.
            FAlphaBlendArgs BlendOut;
            BlendOut.BlendTime = .25f;
            Instance->Stop(FAlphaBlend(BlendOut), Result == EEnemyMontageActionResult::Interrupted);
        }
    }
    FinishFactoryEmergence();
    if (Result == EEnemyMontageActionResult::Interrupted)
    {
        OnMontageActionCancelled();
    }
}

void AEnemy::CancelMontageAction(uint32 ActionId)
{
    FinishMontageAction(ActionId, EEnemyMontageActionResult::Interrupted, true);
}

void AEnemy::OnActionMontageEnded(UAnimMontage*, bool bInterrupted, uint32 ActionId, int32 InstanceId)
{
    if (!bWaitingForMontageContinuation && InstanceId == ActionMontageInstanceId)
    {
        FinishMontageAction(ActionId, bInterrupted ? EEnemyMontageActionResult::Interrupted
            : EEnemyMontageActionResult::Succeeded, false);
    }
}

void AEnemy::OnActionMontageBlendingOut(UAnimMontage*, bool bInterrupted, uint32 ActionId, int32 InstanceId)
{
    // A normal blend-out can still contain authored effect and completion notifies.
    if (bInterrupted && !bWaitingForMontageContinuation && InstanceId == ActionMontageInstanceId)
    {
        FinishMontageAction(ActionId, EEnemyMontageActionResult::Interrupted, false);
    }
}

// 이전 재생의 노티파이는 새 공격의 효과나 잠금 상태를 건드리지 못하도록 차단한다.
bool AEnemy::CanApplyActionNotify(USkeletalMeshComponent* MeshComp, const FAnimNotifyEventReference& EventReference) const
{
    if (bInEnemyPool || bAwaitingDeathRecovery || !MeshComp || MeshComp != GetMesh())
    {
        return false;
    }
    const auto* Context = EventReference.GetContextData<UE::Anim::FAnimNotifyMontageInstanceContext>();
    UAnimInstance* Anim = MeshComp->GetAnimInstance();
    if (ActiveMontageActionId)
    {
        return !bWaitingForMontageContinuation && Context && Anim && Anim == ActionAnimInstance.Get()
            && Context->MontageInstanceID == ActionMontageInstanceId;
    }
    // Legacy non-action notifies can run. Queued notifies from stopped instances are stale.
    const FAnimMontageInstance* Source = Context && Anim ? Anim->GetMontageInstanceForID(Context->MontageInstanceID) : nullptr;
    return !Context || (Source && Source->IsActive());
}

void AEnemy::EndActionFromNotify()
{
    if (ActiveMontageActionId)
    {
        FinishMontageAction(ActiveMontageActionId, EEnemyMontageActionResult::Succeeded, true);
    }
    else
    {
        Super::ActionEnd();
    }
}

void AEnemy::ActionEnd()
{
    if (ActiveMontageActionId)
    {
        CancelMontageAction(ActiveMontageActionId);
    }
    else
    {
        Super::ActionEnd();
    }
}

void AEnemy::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (!ActiveMontageActionId || bWaitingForMontageContinuation)
    {
        return;
    }
    // Mesh or AnimInstance replacement can remove the montage without an end callback.
    UAnimInstance* Anim = ActionAnimInstance.Get();
    const FAnimMontageInstance* Instance = Anim ? Anim->GetMontageInstanceForID(ActionMontageInstanceId) : nullptr;
    // A terminated instance can remain in the array while UE still has its end event queued.
    if (Anim != GetMesh()->GetAnimInstance() || !Instance)
    {
        CancelMontageAction(ActiveMontageActionId);
        return;
    }
    TickFactoryEmergence(*Instance);
}

bool AEnemy::CheckAbleTryNear(AActor* Target)
{
    return IsValid(Target) && !_meleeAttackDatas.IsEmpty();
}

bool AEnemy::TryNear(AActor* Target)
{
    // Allows units with existing melee data to use the common action even without a specialized override.
    return CheckAbleTryNear(Target) && AttackMelee();
}

bool AEnemy::AttackMelee()
{
    if (_meleeAttackDatas.IsEmpty())
    {
        return false;
    }
    UUnitAttackDataAsset* AttackData = _meleeAttackDatas[FMath::RandHelper(_meleeAttackDatas.Num())];
    if (!IsValid(AttackData) || !StartMontageAction(AttackData->Motion))
    {
        return false;
    }
    _curAttackData = AttackData;
    SetMeleeColisions(AttackData);
    return true;
}

void AEnemy::Spawn()
{
    if (bAwaitingDeathRecovery)
    {
        return;
    }
    _isReadyToSpawn = false;
    ResetUnit();
    // The spawn montage uses the same lock and can otherwise block the first attack.
    if (!StartMontageAction(_spawnMontage, FReservedFunctionDelegate::CreateUObject(
        static_cast<ACharacterBase*>(this), &ACharacterBase::SpawnProcessFinish)))
    {
        SpawnProcessFinish();
    }
}

void AEnemy::UnitUnable()
{
    CancelMontageAction(ActiveMontageActionId);
    Super::UnitUnable();
}

void AEnemy::KnockDown(float Time)
{
    if (bInEnemyPool || bAwaitingDeathRecovery)
    {
        return;
    }
    CancelMontageAction(ActiveMontageActionId);
    SaveRagdollSetup();
    Super::KnockDown(Time);
}
