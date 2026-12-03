// Fill out your copyright notice in the Description page of Project Settings.


#include "FactorySquadSpawner.h"
#include "../EnemySquad.h"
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
