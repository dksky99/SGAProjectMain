#include "HellDiver.h"
#include "HellDiverInvenComponent.h"
#include "../CharacterAnimLayerInstance.h"
#include "../../Gun/GunBase.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequenceBase.h"
#include "Animation/Skeleton.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Engine/SkeletalMesh.h"

UAnimMontage* AHellDiver::PlayChangeAnimation(UAnimMontage* Sequence, FName Slot)
{
    UAnimInstance* Anim = GetMesh() ? GetMesh()->GetAnimInstance() : nullptr;
    USkeleton* Skeleton = GetMesh() && GetMesh()->GetSkeletalMeshAsset() ? GetMesh()->GetSkeletalMeshAsset()->GetSkeleton() : nullptr;
    if (!Anim || !Sequence || !Skeleton || !Sequence->GetSkeleton()
        || Skeleton != Sequence->GetSkeleton() || Sequence->GetPlayLength() <= 0.f
        || !Skeleton->ContainsSlotName(Slot))
    {
        UE_LOG(LogTemp, Warning, TEXT("Action transition rejected: clip=%s skeleton=%s clipSkeleton=%s length=%f slot=%s registered=%d"),
            *GetPathNameSafe(Sequence), *GetPathNameSafe(Skeleton), *GetPathNameSafe(Sequence ? Sequence->GetSkeleton() : nullptr),
            Sequence ? Sequence->GetPlayLength() : 0.f, *Slot.ToString(), Skeleton && Skeleton->ContainsSlotName(Slot));
        return nullptr;
    }
    _changeAnimationHost = Anim;
    // Existing sequence properties also accept authored montage assets.
    if (UAnimMontage* Montage =Sequence)
    {
        if (!Montage->IsValidSlot(Slot)) return nullptr;
        return Anim->Montage_Play(Montage) > 0.f ? Montage : nullptr;
    }
    return Anim->PlaySlotAnimationAsDynamicMontage(Sequence, Slot, .1f, .1f, 1.f, 1);
}

void AHellDiver::PrepareMotionChange()
{
    if (!_stateComponent->IsMotionChanging()) return;
    _playingMotionChangeId = _stateComponent->GetMotionChangeId();
    _changeAnimationHost = GetMesh() ? GetMesh()->GetAnimInstance() : nullptr;
    GetCharacterMovement()->StopMovementImmediately();
    if (!_changeAnimationHost.IsValid()) _stateComponent->FinishMotionChange(_playingMotionChangeId);
}

UAnimMontage* AHellDiver::GetWeaponChangeAnimation(int32 Index, bool bEquipping) const
{
    return (Index == 1 ? (bEquipping ? _pistolEquipMontage : _pistolUnequipMontage)
        : (bEquipping ? _rifleEquipMontage : _rifleUnequipMontage)).LoadSynchronous();
}

void AHellDiver::SwitchGun(int32 Index)
{
    if (IsThrowInProgress() || _stateComponent->IsCheckingMap() || _stateComponent->IsInputtingStratagem()
        || _stateComponent->IsCookingGrenade() || !_stateComponent->CanStartExclusiveAction()
        || !_invenComponent->CanSwitchGun(Index)) return;
    AGunBase* const RequestedGun = _invenComponent->GetGunInSlot(Index);
    if (_stateComponent->GetWeaponState() == EWeaponType::Gun
        && _invenComponent->GetEquippedGun() == RequestedGun)
    {
        // 같은 총을 이미 들고 있어도 장비 인덱스나 연결된 레이어가 어긋나면 다시 맞춘다.
        const TSubclassOf<UCharacterAnimLayerInstance> ExpectedLayer = Index == 1 ? _pistolAnimLayer : _rifleAnimLayer;
        const bool bNeedsLayer = ExpectedLayer && GetMesh()
            && !GetMesh()->GetLinkedAnimLayerInstanceByClass(ExpectedLayer);
        if (_stateComponent->GetEquipIndex() != Index || bNeedsLayer)
        {
            _stateComponent->SetEquipIndex(Index);
            EquipGun(Index);
            SaveLastState(Index);
        }
        return;
    }
    // Validate both phases before changing inventory or acquiring a lock.
    if (!GetWeaponChangeAnimation(Index, true)
        || (_stateComponent->GetWeaponState() == EWeaponType::Gun
            && !GetWeaponChangeAnimation(_stateComponent->GetEquipIndex(), false))) return;
    if (!_stateComponent->BeginWeaponChange()) return;
    _pendingSwitchIndex = Index;
    _pendingSwitchGun = RequestedGun;
    _playingWeaponChangeId = _stateComponent->GetWeaponChangeId();
    if (AGunBase* Gun = _invenComponent->GetEquippedGun(); IsValid(Gun))
    {
        Gun->StopFire();
        Gun->StopAiming();
        if (_stateComponent->IsReloading()) Gun->CancelReload();
    }
    _stateComponent->SetFiring(false);
    _stateComponent->SetAiming(false);
    const bool NeedsHolster = _stateComponent->GetWeaponState() == EWeaponType::Gun;
    if (NeedsHolster && PlayWeaponChangePhase(false, _playingWeaponChangeId)) return;
    if (!NeedsHolster && CommitWeaponChange(Index) && PlayWeaponChangePhase(true, _playingWeaponChangeId)) return;
    _stateComponent->FinishWeaponChange(_playingWeaponChangeId);
    _pendingSwitchIndex = INDEX_NONE;
    _pendingSwitchGun.Reset();
}

// 무기 내리기와 들기 단계를 해당 재생 인스턴스에 묶어 블렌드아웃 중에도 정상 종료까지 기다린다.
bool AHellDiver::PlayWeaponChangePhase(bool bEquipping, uint32 RequestId)
{
    const int32 Index = bEquipping ? _pendingSwitchIndex : _stateComponent->GetEquipIndex();
    _weaponChangeMontage = PlayChangeAnimation(GetWeaponChangeAnimation(Index, bEquipping), TEXT("UpperBody"));
    UAnimInstance* Anim = _changeAnimationHost.Get();
    const FAnimMontageInstance* Instance = Anim && _weaponChangeMontage
        ? Anim->GetActiveInstanceForMontage(_weaponChangeMontage) : nullptr;
    if (!Instance)
    {
        _weaponChangeMontage = nullptr;
        _weaponChangeMontageInstanceId = INDEX_NONE;
        return false;
    }
    _weaponChangeMontageInstanceId = Instance->GetInstanceID();
    FOnMontageEnded End;
    End.BindUObject(this, &AHellDiver::OnWeaponChangeEnded, RequestId, bEquipping);
    Anim->Montage_SetEndDelegate(End, _weaponChangeMontage);
    return true;
}

void AHellDiver::OnWeaponChangeEnded(UAnimMontage* Montage, bool bInterrupted, uint32 RequestId, bool bEquipping)
{
    if (RequestId != _playingWeaponChangeId || Montage != _weaponChangeMontage
        || RequestId != _stateComponent->GetWeaponChangeId() || !_stateComponent->IsWeaponChanging()) return;
    _weaponChangeMontage = nullptr;
    _weaponChangeMontageInstanceId = INDEX_NONE;
    if (!bInterrupted && !bEquipping && _stateComponent->IsActionable()
        && CommitWeaponChange(_pendingSwitchIndex) && PlayWeaponChangePhase(true, RequestId)) return;
    _stateComponent->FinishWeaponChange(RequestId);
    _pendingSwitchIndex = INDEX_NONE;
    _pendingSwitchGun.Reset();
}

void AHellDiver::UpdateAnimationChanges()
{
    if (IsThrowInProgress())
    {
        UAnimInstance* Host = ThrowMontageHost.Get();
        if (!Host || Host != GetMesh()->GetAnimInstance() || !Host->GetMontageInstanceForID(ThrowMontageInstanceId))
            FinishThrow(false);
    }
    const bool StanceActive = _stateComponent->IsMotionChanging();
    if (!StanceActive && !_weaponChangeMontage) return;
    UAnimInstance* Current = GetMesh() ? GetMesh()->GetAnimInstance() : nullptr;
    // UE removes a montage from the active map when blend-out starts. Its
    // instance still exists until the end delegate decides whether to equip.
    if (!_stateComponent->IsActionable() || !Current || Current != _changeAnimationHost.Get()
        || (_weaponChangeMontage && (!_stateComponent->IsWeaponChanging()
            || !Current->GetMontageInstanceForID(_weaponChangeMontageInstanceId))))
        CancelAnimationChanges();
}

void AHellDiver::CancelAnimationChanges()
{
    UAnimInstance* Anim = _changeAnimationHost.Get();
    const int32 InstanceId = _weaponChangeMontageInstanceId;
    _stateComponent->CancelAnimationChanges();
    _weaponChangeMontage = nullptr;
    _weaponChangeMontageInstanceId = INDEX_NONE;
    _pendingSwitchIndex = INDEX_NONE;
    _pendingSwitchGun.Reset();
    if (FAnimMontageInstance* Instance = Anim && InstanceId != INDEX_NONE
        ? Anim->GetMontageInstanceForID(InstanceId) : nullptr)
        Instance->Stop(FAlphaBlend(.1f), true);
}

void AHellDiver::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    CleanupHeldThrow(false);
    CancelAnimationChanges();
    Super::EndPlay(EndPlayReason);
}
