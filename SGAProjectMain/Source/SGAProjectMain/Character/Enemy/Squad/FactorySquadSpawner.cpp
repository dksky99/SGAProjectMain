// Fill out your copyright notice in the Description page of Project Settings.


#include "FactorySquadSpawner.h"
#include "../EnemySquad.h"
#include "../Enemy.h"
#include "../../../Controller/EnemyController.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "NavFilters/NavigationQueryFilter.h"
#include "NavigationSystem.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#if WITH_EDITOR
#include "StaticMeshCompiler.h"
#endif
#include "TimerManager.h"
#include "Kismet/GameplayStatics.h"
#include "../../../Object/CDamageType.h"
AFactorySquadSpawner::AFactorySquadSpawner():Super()
{

    PrimaryActorTick.bCanEverTick = true; 

    PrimaryActorTick.bStartWithTickEnabled = false;
    PrimaryActorTick.TickInterval = 0.5f;
    _callRadius = 0.0f;

    _minSpawnInterval = 4.0f;
    _maxSpawnInterval = 6.0f;

    _maxSpawnCount = 4;
}
void AFactorySquadSpawner::BeginPlay()
{
    Super::BeginPlay();

    for (UPrimitiveComponent* Part : TInlineComponentArray<UPrimitiveComponent*>(this))
    {
        if (Part->GetFName() == TEXT("Plane"))
        {
            EntrancePlane = Part;
        }
        else if (Part->GetFName() == TEXT("Outer"))
        {
            // 파괴 판정은 유지하되 보이지 않는 구체가 AI 시야와 카메라 조준을 가리지 않게 한다.
            Part->SetCollisionResponseToChannel(ECC_Visibility, ECR_Ignore);
        }
    }
}

FVector AFactorySquadSpawner::GetEmergenceStart() const
{
    return _spawnPoint ? _spawnPoint->GetComponentLocation() : GetActorLocation();
}

FVector AFactorySquadSpawner::GetEmergenceDirection() const
{
    if (const USceneComponent* Plane = EntrancePlane.Get())
    {
        // Proto3의 SpawnPoint는 회전이 입구 방향과 일치하지 않는 인스턴스가 있다.
        const FVector Outward = Plane->GetUpVector().GetSafeNormal2D();
        if (!Outward.IsNearlyZero())
        {
            return Outward;
        }
    }
    const FVector Offset = _spawnPoint ? (_spawnPoint->GetComponentLocation() - GetActorLocation()).GetSafeNormal2D()
        : FVector::ZeroVector;
    return Offset.IsNearlyZero() ? GetActorForwardVector().GetSafeNormal2D() : Offset;
}

bool AFactorySquadSpawner::FindEmergenceExit(AEnemy& Unit, FVector& OutLocation)
{
    UWorld* World = GetWorld();
    UNavigationSystemV1* Navigation = UNavigationSystemV1::GetCurrent(World);
    const FVector Origin = GetEmergenceStart();
    const ANavigationData* NavData = Navigation ? Navigation->GetNavDataForProps(Unit.GetNavAgentPropertiesRef(), Origin) : nullptr;
    const UCapsuleComponent* Capsule = Unit.GetCapsuleComponent();
    if (!NavData || !Capsule || !Unit.GetCharacterMovement())
    {
        return false;
    }

    const AEnemyController* Controller = Unit.GetCachedController();
    const auto Filter = Controller ? UNavigationQueryFilter::GetQueryFilter(
        *NavData, Controller, Controller->GetDefaultNavigationFilterClass()) : NavData->GetDefaultQueryFilter();
    const double Radius = Capsule->GetScaledCapsuleRadius();
    const double HalfHeight = Capsule->GetScaledCapsuleHalfHeight();
    const ECollisionChannel Channel = Capsule->GetCollisionObjectType();
    const FCollisionShape Shape = FCollisionShape::MakeCapsule(Radius, HalfHeight);
    FCollisionResponseParams FloorResponse(Capsule->GetCollisionResponseToChannels());
    FloorResponse.CollisionResponse.SetResponse(ECC_Pawn, ECR_Ignore);
    const FCollisionQueryParams Query(SCENE_QUERY_STAT(FactoryEmergence), false, &Unit);
    const FVector Outward = GetEmergenceDirection();
    const FVector Side = FVector::CrossProduct(FVector::UpVector, Outward);
    const FVector FloorOrigin = Origin - FVector::UpVector * HalfHeight;
    double BestDistance = TNumericLimits<double>::Max();

    // 이 배치에서 실제 사용할 유닛 크기로, 같은 층의 입구 앞쪽을 가까운 후보부터 확인한다.
    for (const double Forward : {50., 140., 245., 365., 500., 640.})
    {
        for (const double Lateral : {0., -1., 1., -2., 2.})
        {
            const FVector Sample = FloorOrigin + Outward * Forward + Side * (Lateral * (Radius + 35.));
            FNavLocation Projected;
            if (!Navigation->ProjectPointToNavigation(Sample, Projected, FVector(95., 95., 280.), NavData, Filter))
            {
                continue;
            }

            const FVector Offset = Projected.Location - FloorOrigin;
            const double Distance = Offset.SizeSquared();
            if (Distance >= BestDistance || Distance > FMath::Square(780.)
                || FVector::DotProduct(Offset, Outward) < 12.)
            {
                continue;
            }

            FHitResult Floor;
            const FVector Nominal = Projected.Location + FVector::UpVector * HalfHeight;
            if (!World->SweepSingleByChannel(Floor, Nominal + FVector::UpVector * 85., Nominal - FVector::UpVector * 85.,
                FQuat::Identity, Channel, Shape, Query, FloorResponse)
                || Floor.bStartPenetrating || Floor.GetActor() == this || !Unit.GetCharacterMovement()->IsWalkable(Floor))
            {
                continue;
            }
            const FVector Center = Floor.Location + FVector::UpVector * 2.;
            if (!Unit.IsFactoryExitClear(Center))
            {
                continue;
            }

            BestDistance = Distance;
            OutLocation = Center;
        }
    }
    return BestDistance < TNumericLimits<double>::Max();
}

EPatrolSpawnResult AFactorySquadSpawner::TrySpawnNextUnit(AEnemySquad& Squad)
{
    // Only bug-hole Blueprints have an entrance plane; ordinary factories keep their spawn flow.
    if (!EntrancePlane.IsValid())
    {
        return Super::TrySpawnNextUnit(Squad);
    }

    const EPatrolSpawnResult Result = Squad.TrySpawnFactoryUnit(*this);
    if (Result != EPatrolSpawnResult::WaitingForNavigation)
    {
        ExitWaitStartedAt = -1.0;
        return Result;
    }

    // 동적으로 생성되는 타일이나 앞서 나온 유닛 때문에 잠시 막힌 자리는 같은 배치에서 재시도한다.
    const double Now = GetWorld()->GetTimeSeconds();
    if (ExitWaitStartedAt < 0.0)
    {
        ExitWaitStartedAt = Now;
    }
    if (Now - ExitWaitStartedAt > 6.0)
    {
        ExitWaitStartedAt = -1.0;
        return EPatrolSpawnResult::NoReadyUnit;
    }
    return Result;
}
void AFactorySquadSpawner::Tick(float DeltaTime)
{

	Super::Tick(DeltaTime);

    CheckDistanceToTarget();

}

void AFactorySquadSpawner::ActivateSpawner(AEnemySquad* Squad, FVector Location)
{
    if (!HasAuthority() || bFactoryDestroyed || !IsValid(Squad) || IsActivatedSpawner())
    {
        return;
    }

    Super::ActivateSpawner(Squad, Location);
    SetActorTickEnabled(true);
}

void AFactorySquadSpawner::DeactivateSpawner()
{
    SetActorTickEnabled(false);
    ExitWaitStartedAt = -1.0;
    Super::DeactivateSpawner();
}

void AFactorySquadSpawner::CheckDistanceToTarget()
{
    if (!IsActivatedSpawner() || !IsSpawnerReady())
    {
        return;
    }

    // 인덱스 0은 항상 첫 번째 로컬 플레이어입니다.
    APlayerController* PlayerController0 = UGameplayStatics::GetPlayerController(
        GetWorld(),
        0 
    );

    if (PlayerController0)
    {
        auto pawn = PlayerController0->GetPawn();
        if (pawn == nullptr)
            return;
        float distance = GetDistanceTo(pawn);
        if (distance < _alertRange)
        {

            SpawnUnits();
        }
    }
}

float AFactorySquadSpawner::TakeDamage(float DamageAmount, const FDamageEvent& DamageEvent,
    AController* EventInstigator, AActor* DamageCauser)
{
    if (HasAuthority() && DamageEvent.GetTypeID() == FCDamageEvent::ClassID)
    {
        ProcessDamage(static_cast<const FCDamageEvent*>(&DamageEvent));
    }
    return Super::TakeDamage(DamageAmount, DamageEvent, EventInstigator, DamageCauser);
}

void AFactorySquadSpawner::ProcessDamage(const FCDamageEvent* DamageEvent)
{
    if (DamageEvent)
    {
        // Damage without a hit component gets the outside-surface threshold.
        const bool bCore = IsValid(DamageEvent->ColComp) && DamageEvent->ColComp->ComponentHasTag(TEXT("Core"));
        if (DamageEvent->DemolitionDamage >= (bCore ? 20.f : 40.f))
        {
            DestroyFactory();
        }
    }
}

// 공장이 파괴될 때 진행 중인 배치와 분대 연결을 정리해 파괴 후 추가 생성이 이어지지 않게 한다.
void AFactorySquadSpawner::DestroyFactory()
{
    if (!bFactoryDestroyed)
    {
        bFactoryDestroyed = true;
        DeactivateSpawner();
        ApplyBugHoleCollapse();
        _onFactoryDestroyed.Broadcast(this);
    }
}

void AFactorySquadSpawner::ApplyBugHoleCollapse()
{
    if (!CollapsedBaseMesh)
        return;

    UStaticMeshComponent* Entrance = nullptr;
    UStaticMeshComponent* Glow = nullptr;
    for (UStaticMeshComponent* Mesh : TInlineComponentArray<UStaticMeshComponent*>(this))
    {
        if (Mesh->GetFName() == TEXT("Mesh"))
            Entrance = Mesh;
        else if (Mesh->GetFName() == TEXT("Plane"))
            Glow = Mesh;
    }
    if (!IsValid(Entrance))
        return;

#if WITH_EDITOR
    // 편집기에서 새 메시를 처음 열 때 빌드 중이면 물리 바디 없이 등록될 수 있다.
    TArray<UStaticMesh*> PendingMeshes;
    if (CollapsedBaseMesh->IsCompiling())
        PendingMeshes.Add(CollapsedBaseMesh);
    for (UStaticMesh* Rim : RimFragmentMeshes)
        if (IsValid(Rim) && Rim->IsCompiling())
            PendingMeshes.Add(Rim);
    if (!PendingMeshes.IsEmpty())
        FStaticMeshCompilingManager::Get().FinishCompilation(PendingMeshes);
#endif

    if (Glow)
    {
        Glow->SetHiddenInGame(true);
        Glow->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    }

    const FTransform EntranceTransform = Entrance->GetComponentTransform();
    const FVector Opening = Glow ? Glow->GetComponentLocation() : EntranceTransform.GetLocation();

    // 원본이 Static이면 플레이 중 메시를 교체할 수 없어, 같은 위치에 하부 메시를 등록한다.
    auto* Base = NewObject<UStaticMeshComponent>(this, TEXT("CollapsedBugHoleBase"));
    Base->SetupAttachment(GetRootComponent());
    Base->SetMobility(EComponentMobility::Movable);
    Base->SetRelativeTransform(EntranceTransform.GetRelativeTransform(GetRootComponent()->GetComponentTransform()));
    Base->SetStaticMesh(CollapsedBaseMesh);
    Base->SetCollisionProfileName(Entrance->GetCollisionProfileName());
    Base->SetCollisionObjectType(Entrance->GetCollisionObjectType());
    Base->SetCollisionResponseToChannels(Entrance->GetCollisionResponseToChannels());
    Base->SetCollisionEnabled(Entrance->GetCollisionEnabled());
    Base->SetGenerateOverlapEvents(false);
    Base->RegisterComponent();

    Entrance->SetHiddenInGame(true);
    Entrance->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    for (UPrimitiveComponent* Collider : TInlineComponentArray<UPrimitiveComponent*>(this))
    {
        if (Collider->ComponentHasTag(TEXT("Core")) || Collider->GetFName() == TEXT("Outer"))
            Collider->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    }

    // 잔해는 지형과만 물리 충돌을 하고, 캐릭터 이동이나 내비메시에 영향을 주지 않는다.
    for (UStaticMesh* Rim : RimFragmentMeshes)
    {
        if (!IsValid(Rim))
            continue;
        auto* Piece = NewObject<UStaticMeshComponent>(this,
            MakeUniqueObjectName(this, UStaticMeshComponent::StaticClass(), TEXT("BugHoleRimDebris")));
        Piece->SetMobility(EComponentMobility::Movable);
        Piece->SetStaticMesh(Rim);
        Piece->SetWorldTransform(EntranceTransform);
        Piece->SetGenerateOverlapEvents(false);
        Piece->SetCanEverAffectNavigation(false);
        Piece->SetCollisionEnabled(ECollisionEnabled::PhysicsOnly);
        Piece->SetCollisionObjectType(ECC_PhysicsBody);
        Piece->SetCollisionResponseToAllChannels(ECR_Ignore);
        Piece->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Block);
        Piece->SetLinearDamping(.4f);
        Piece->SetAngularDamping(1.f);
        Piece->SetSimulatePhysics(true);
        Piece->RegisterComponent();

        const FVector PieceCenter = EntranceTransform.TransformPosition(Rim->GetBoundingBox().GetCenter());
        const FVector Inward = (Opening - PieceCenter).GetSafeNormal2D();
        const FVector TumbleAxis = FVector::CrossProduct(FVector::UpVector, Inward);
        Piece->AddImpulse(Inward * 85.f - FVector::UpVector * 55.f, NAME_None, true);
        Piece->AddAngularImpulseInDegrees(TumbleAxis * 100.f, NAME_None, true);
        ActiveRimDebris.Add(Piece);
    }

    if (!ActiveRimDebris.IsEmpty())
    {
        FTimerHandle DebrisTimer;
        GetWorldTimerManager().SetTimer(DebrisTimer, this, &AFactorySquadSpawner::ClearBugHoleRimDebris, 7.f, false);
    }
}

void AFactorySquadSpawner::ClearBugHoleRimDebris()
{
    for (UStaticMeshComponent* Piece : ActiveRimDebris)
        if (IsValid(Piece))
            Piece->DestroyComponent();
    ActiveRimDebris.Reset();
}

void AFactorySquadSpawner::CallFinishAction()
{
    if (SuccessfulSpawnCount > 0 && _spawnerCoolTime > 0.f)
    {
        // Start cooldown after a real batch. An empty pool can be checked again on the next proximity tick.
        _spawnerReady = false;
        GetWorldTimerManager().SetTimer(_spawnerTimer, this, &ASquadSpawner::SpawnerCoolDownFinish, _spawnerCoolTime, false);
    }
}
