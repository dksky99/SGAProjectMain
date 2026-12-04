#include "Enemy.h"

#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Squad/FactorySquadSpawner.h"

bool AEnemy::IsFactoryExitClear(const FVector& Center) const
{
    const UCapsuleComponent* Capsule = GetCapsuleComponent();
    const FCollisionShape Shape = FCollisionShape::MakeCapsule(
        Capsule->GetScaledCapsuleRadius(), Capsule->GetScaledCapsuleHalfHeight());
    return !GetWorld()->OverlapBlockingTestByChannel(Center, FQuat::Identity, Capsule->GetCollisionObjectType(),
        Shape, FCollisionQueryParams(SCENE_QUERY_STAT(FactoryExitClearance), false, this),
        FCollisionResponseParams(Capsule->GetCollisionResponseToChannels()));
}

void AEnemy::SpawnFromFactory(AFactorySquadSpawner& Factory, const FVector& ExitLocation)
{
    // 기존 스폰 몽타주와 행동 잠금 절차를 그대로 사용한다.
    Spawn();
    if (bInEnemyPool || bAwaitingDeathRecovery)
    {
        return;
    }

    FFactoryEmergence& Emergence = FactoryEmergence.Emplace();
    Emergence.Factory = &Factory;
    Emergence.Start = GetActorLocation();
    Emergence.Exit = ExitLocation;
    Emergence.CapsuleCollision = GetCapsuleComponent()->GetCollisionEnabled();

    UAnimInstance* Anim = ActionAnimInstance.Get();
    const UAnimMontage* Montage = _spawnMontage;
    if (!Anim || !Montage || !Anim->GetMontageInstanceForID(ActionMontageInstanceId))
    {
        // 몽타주가 없거나 재생에 실패해도 캡슐은 검증된 출구에서 시작한다.
        FinishFactoryEmergence();
        return;
    }

    Emergence.Anim = Anim;
    Emergence.RootMotionMode = Anim->RootMotionMode.GetValue();
    Emergence.AuthoredRootDelta = Montage->HasRootMotion()
        ? Montage->ExtractRootMotionFromTrackRange(0.f, Montage->GetPlayLength()).GetTranslation()
        : FVector::ZeroVector;
    Emergence.AuthoredRootDelta.Z = 0.;

    // 원본 루트 이동은 포즈에서 추출하고, 월드 이동은 아래 몽타주 진행도에 맞춰 한 번만 적용한다.
    Anim->SetRootMotionMode(ERootMotionMode::IgnoreRootMotion);
    GetCharacterMovement()->DisableMovement();
    // 시작점에서 껍질과 이미 겹칠 수 있다. 이동 캡슐만 끄고 부위 피해 판정은 유지한다.
    GetCapsuleComponent()->SetCollisionEnabled(ECollisionEnabled::NoCollision);
}

void AEnemy::TickFactoryEmergence(const FAnimMontageInstance& Instance)
{
    if (!FactoryEmergence.IsSet() || !Instance.Montage)
    {
        return;
    }

    FFactoryEmergence& Emergence = FactoryEmergence.GetValue();
    const UAnimMontage& Montage = *Instance.Montage;
    const float Length = Montage.GetPlayLength();
    if (Length <= KINDA_SMALL_NUMBER)
    {
        return;
    }

    const float Position = FMath::Clamp(Instance.GetPosition(), 0.f, Length);
    float Progress = FMath::SmoothStep(0.10f, 0.88f, Position / Length);
    if (Emergence.AuthoredRootDelta.SizeSquared() > FMath::Square(5.))
    {
        const FVector RootAtPosition = Montage.ExtractRootMotionFromTrackRange(0.f, Position).GetTranslation();
        const double AuthoredProgress = FVector::DotProduct(RootAtPosition, Emergence.AuthoredRootDelta)
            / Emergence.AuthoredRootDelta.SizeSquared();
        // 루트 이동 타이밍은 활용하되, 끝부분에서도 출구로 수렴하도록 재생 진행도를 함께 반영한다.
        Progress = FMath::Lerp(Progress, static_cast<float>(FMath::Clamp(AuthoredProgress, 0., 1.)), .8f);
    }

    Emergence.Progress = FMath::Max(Emergence.Progress, Progress);
    SetActorLocation(FMath::Lerp(Emergence.Start, Emergence.Exit, Emergence.Progress), false, nullptr,
        ETeleportType::TeleportPhysics);
}

void AEnemy::FinishFactoryEmergence()
{
    if (!FactoryEmergence.IsSet())
    {
        return;
    }

    const FFactoryEmergence Emergence = FactoryEmergence.GetValue();
    FactoryEmergence.Reset();
    if (UAnimInstance* Anim = Emergence.Anim.Get())
    {
        Anim->SetRootMotionMode(Emergence.RootMotionMode);
    }

    // 풀 반환 중이라면 지형으로 다시 이동할 필요 없이 원래 충돌 설정만 돌려놓는다.
    if (bInEnemyPool)
    {
        GetCapsuleComponent()->SetCollisionEnabled(Emergence.CapsuleCollision);
        return;
    }

    FVector Exit = Emergence.Exit;
    bool bCanPlace = IsFactoryExitClear(Exit);
    if (!bCanPlace)
    {
        if (AFactorySquadSpawner* Factory = Emergence.Factory.Get())
        {
            bCanPlace = Factory->FindEmergenceExit(*this, Exit);
        }
    }

    if (bCanPlace)
    {
        SetActorLocation(Exit, false, nullptr, ETeleportType::TeleportPhysics);
    }

    GetCapsuleComponent()->SetCollisionEnabled(Emergence.CapsuleCollision);
    if (!bAwaitingDeathRecovery)
    {
        if (bCanPlace)
        {
            GetCharacterMovement()->SetDefaultMovementMode();
        }
        else
        {
            // 출구가 가려진 채로 몽타주가 끝난 유닛은 풀로 보내 다음 배치에서 다시 시도한다.
            UnitDeactivate();
        }
    }
}

