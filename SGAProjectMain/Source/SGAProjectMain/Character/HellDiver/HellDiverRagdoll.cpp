#include "HellDiver.h"

#include "Animation/AnimInstance.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "PhysicsEngine/BodyInstance.h"
#include "TimerManager.h"

#include "../../Data/CollisionCameraDataAsset.h"
#include "../../Object/CDamageType.h"

namespace
{
    const FName RagdollPelvis(TEXT("pelvis"));
    constexpr float RecoveryRetryTime = .15f;
    constexpr float RecoveryMaxSpeed = 120.f;
    constexpr float RecoveryClearance = 2.f;
}

void AHellDiver::CharacterToRagdoll()
{
    USkeletalMeshComponent* CharacterMesh = GetMesh();
    UCapsuleComponent* Capsule = GetCapsuleComponent();
    UCharacterMovementComponent* Movement = GetCharacterMovement();
    if (bRagdollActive || !CharacterMesh || !CharacterMesh->GetPhysicsAsset() || !Capsule || !Movement)
        return;

    const FVector Momentum = Movement->Velocity;
    RagdollMeshRelativeTransform = CharacterMesh->GetRelativeTransform();
    RagdollMeshCollisionProfile = CharacterMesh->GetCollisionProfileName();
    RagdollMeshCollision = CharacterMesh->GetCollisionEnabled();
    RagdollMeshObjectType = CharacterMesh->GetCollisionObjectType();
    RagdollMeshResponses = CharacterMesh->GetCollisionResponseToChannels();
    RagdollCapsuleCollision = Capsule->GetCollisionEnabled();
    if (RagdollCapsuleCollision == ECollisionEnabled::NoCollision)
        RagdollCapsuleCollision = ECollisionEnabled::QueryAndPhysics;
    RagdollStartBodyLocation = GetRagdollBodyLocation();

    // 상태 변경과 몽타주 종료 콜백보다 먼저 래그돌의 이동 소유권을 확정한다.
    bRagdollActive = true;
    Movement->StopMovementImmediately();
    Movement->ClearAccumulatedForces();
    Movement->ConsumeInputVector();
    Movement->DisableMovement();
    _stateComponent->KnockDown();
    ClearDodge();
    CancelAnimationChanges();
    if (UAnimInstance* Anim = CharacterMesh->GetAnimInstance())
        Anim->StopAllMontages(0.f);

    // 월드 포즈를 유지한 채 메시를 분리한다. 캡슐은 ACharacter의 루트로 남는다.
    CharacterMesh->DetachFromComponent(FDetachmentTransformRules::KeepWorldTransform);
    Capsule->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    CharacterMesh->SetCollisionProfileName(TEXT("Ragdoll"));
    CharacterMesh->SetSimulatePhysics(true);
    CharacterMesh->SetAllBodiesSimulatePhysics(true);
    CharacterMesh->SetPhysicsBlendWeight(1.f);
    SetRagdollMomentum(Momentum);
    CharacterMesh->WakeAllRigidBodies();
}

FVector AHellDiver::GetRagdollBodyLocation() const
{
    const USkeletalMeshComponent* CharacterMesh = GetMesh();
    if (const FBodyInstance* Pelvis = CharacterMesh->GetBodyInstance(RagdollPelvis))
        return Pelvis->GetUnrealWorldTransform().GetLocation();

    return CharacterMesh->GetSocketLocation(RagdollPelvis);
}

FVector AHellDiver::GetRagdollDisplacement() const
{
    return bRagdollActive ? GetRagdollBodyLocation() - RagdollStartBodyLocation : FVector::ZeroVector;
}

void AHellDiver::SetRagdollMomentum(FVector Velocity)
{
    // 착지 충돌이 이미 소모한 법선 방향 속도를 래그돌에 다시 넣으면 바닥을 누르게 된다.
    const double NormalSpeed = FVector::DotProduct(Velocity, RagdollLandingNormal);
    if (NormalSpeed < 0.)
        Velocity -= RagdollLandingNormal * NormalSpeed;

    GetMesh()->SetAllPhysicsLinearVelocity(Velocity);
}

void AHellDiver::ApplyStaggerImpulse(const FCDamageEvent& Damage)
{
    if (!bRagdollActive || Damage.PushForce <= 0)
        return;

    // ShotDirection은 공격원에서 피해 대상으로 향한다. 기존 PushForce의 속도 단위를 유지한다.
    USkeletalMeshComponent* CharacterMesh = GetMesh();
    const FName Body = CharacterMesh->GetBodyInstance(RagdollPelvis) ? RagdollPelvis : NAME_None;
    CharacterMesh->AddImpulse(Damage.ShotDirection.GetSafeNormal() * (10.f * Damage.PushForce), Body, true);
}

bool AHellDiver::FindRagdollRecoveryLocation(FVector& CapsuleLocation) const
{
    const USkeletalMeshComponent* CharacterMesh = GetMesh();
    const FBodyInstance* Body = CharacterMesh->GetBodyInstance(RagdollPelvis);
    if (!Body)
        Body = CharacterMesh->GetBodyInstance();
    if (!Body || Body->GetUnrealWorldVelocity().SizeSquared() > FMath::Square(RecoveryMaxSpeed))
        return false;

    const UCapsuleComponent* Capsule = GetCapsuleComponent();
    const float Radius = _proningStance ? _proningStance->_capsuleRadius : Capsule->GetUnscaledCapsuleRadius();
    const float DesiredHalfHeight = _proningStance ? _proningStance->_capsuleHalfHeight : Capsule->GetUnscaledCapsuleHalfHeight();
    const float Scale = Capsule->GetShapeScale();
    const float HalfHeight = FMath::Max(Radius, DesiredHalfHeight) * Scale;
    const FCollisionShape Shape = FCollisionShape::MakeCapsule(Radius * Scale, HalfHeight);
    const FCollisionResponseParams Responses(Capsule->GetCollisionResponseToChannels());
    const FCollisionQueryParams Query(SCENE_QUERY_STAT(HellDiverRagdollRecovery), false, this);
    const ECollisionChannel Channel = Capsule->GetCollisionObjectType();
    const FVector Pelvis = GetRagdollBodyLocation();
    const FVector Start = Pelvis + FVector::UpVector * (HalfHeight + 35.f);
    const FVector End = Pelvis + FVector::UpVector * (HalfHeight - 70.f);

    // 같은 수평 위치에서 실제로 사용할 캡슐을 내려 걸을 수 있는 바닥과 여유 공간을 함께 검사한다.
    FHitResult Floor;
    UWorld* World = GetWorld();
    if (!World->SweepSingleByChannel(Floor, Start, End, FQuat::Identity, Channel, Shape, Query, Responses)
        || Floor.bStartPenetrating || !GetCharacterMovement()->IsWalkable(Floor))
        return false;

    CapsuleLocation = Floor.Location + FVector::UpVector * RecoveryClearance;
    return !World->OverlapBlockingTestByChannel(CapsuleLocation, FQuat::Identity, Channel, Shape, Query, Responses);
}

void AHellDiver::RecoverFromKnockDown()
{
    if (!bRagdollActive || _stateComponent->GetLifeState() != ELifeState::Alive)
        return;

    FVector CapsuleLocation;
    if (!FindRagdollRecoveryLocation(CapsuleLocation))
    {
        GetWorldTimerManager().SetTimer(_knockDownTimerHandle, this, &AHellDiver::RecoverFromKnockDown, RecoveryRetryTime, false);
        return;
    }

    // 메시가 분리된 상태에서 검증된 위치로 캡슐을 옮긴 다음 캐릭터 이동을 인계한다.
    GetWorldTimerManager().ClearTimer(_knockDownTimerHandle);
    SetActorLocation(CapsuleLocation, false, nullptr, ETeleportType::TeleportPhysics);
    FinishRagdoll();
    _stateComponent->KnockDownRecovery();
    if (_proningStance)
        Proning();
    GetCapsuleComponent()->SetCollisionEnabled(RagdollCapsuleCollision);
    GetCharacterMovement()->SetMovementMode(MOVE_Walking);
}

void AHellDiver::FinishRagdoll()
{
    if (!bRagdollActive)
        return;

    USkeletalMeshComponent* CharacterMesh = GetMesh();
    CharacterMesh->SetPhysicsBlendWeight(0.f);
    CharacterMesh->SetAllBodiesSimulatePhysics(false);
    CharacterMesh->SetSimulatePhysics(false);
    CharacterMesh->SetCollisionProfileName(RagdollMeshCollisionProfile);
    if (CharacterMesh->GetCollisionObjectType() != RagdollMeshObjectType)
        CharacterMesh->SetCollisionObjectType(RagdollMeshObjectType);
    if (CharacterMesh->GetCollisionResponseToChannels() != RagdollMeshResponses)
        CharacterMesh->SetCollisionResponseToChannels(RagdollMeshResponses);
    CharacterMesh->SetCollisionEnabled(RagdollMeshCollision);
    CharacterMesh->AttachToComponent(GetCapsuleComponent(), FAttachmentTransformRules::KeepRelativeTransform);
    CharacterMesh->SetRelativeTransform(RagdollMeshRelativeTransform, false, nullptr, ETeleportType::TeleportPhysics);
    bRagdollActive = false;
}

