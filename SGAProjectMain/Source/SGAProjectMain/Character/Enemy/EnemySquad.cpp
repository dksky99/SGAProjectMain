// Fill out your copyright notice in the Description page of Project Settings.


#include "EnemySquad.h"
#include "Squad/FactorySquadSpawner.h"
#include "Algo/Count.h"
#include "Enemy.h"
#include "PatrolComponent.h"
#include "NavigationSystem.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "NavFilters/NavigationQueryFilter.h"
#include "../../Controller/EnemyController.h"
#include "../StatComponent.h"

// Sets default values
AEnemySquad::AEnemySquad()
{
 	// Set this actor to call Tick() every frame.  You can turn this off to improve performance if you don't need it.
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;
	//부대가 호출되고 10초단위로 부대를 복귀시킬지 확인한다. 탐색 혹은 공격 임무를받은 부대만 틱이 켜진다.
	PrimaryActorTick.TickInterval = 10.f;
	_rootComponent = CreateDefaultSubobject<USceneComponent>("RootComp");
	RootComponent = _rootComponent;
	
	_spawnPoint = CreateDefaultSubobject<USceneComponent>("SpawnPoint");
	_spawnPoint->SetupAttachment(RootComponent);
}

// Called when the game starts or when spawned
void AEnemySquad::BeginPlay()
{
	Super::BeginPlay();


	Init();
}

// Called every frame
void AEnemySquad::Tick(float DeltaTime)
{
    Super::Tick(DeltaTime);
    CheckSquadReturn();
}

void AEnemySquad::Init()
{
    if (bPoolInitialized)
    {
        return;
    }
    bPoolInitialized = true;

    FActorSpawnParameters Spawn;
    Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    for (const auto& Entry : _unitList)
    {
        if (!Entry.Key)
        {
            continue;
        }
        for (int32 Index = 0; Index < Entry.Value; ++Index)
        {
            AEnemy* Unit = GetWorld()->SpawnActor<AEnemy>(Entry.Key, FVector::ZeroVector, FRotator::ZeroRotator, Spawn);
            if (Unit)
            {
                Unit->SpawnDefaultController();
                Unit->AddToSquad(this);
                _unitPool.Add(Unit);
                ReturnUnitToPool(Unit);
            }
        }
    }
}




void AEnemySquad::UnitSpawnAct(AEnemy* Unit)
{
    auto* Controller = Cast<AEnemyController>(Unit->GetController());
    if (!Controller)
    {
        return;
    }

    switch (_squadState)
    {
    case ESquadState::Stationed:
    case ESquadState::Search:
        Controller->SetSearchOrder(_targetLoc);
        break;
    case ESquadState::Patrol:
        AssignPatrolRoute(*Unit);
        Controller->ClearSearchOrder();
        break;
    case ESquadState::Attack:
        Controller->RecieveTarget(_target);
        break;
    default:
        break;
    }
}


void AEnemySquad::Command_Search(FVector TargetLocation)
{
    ClearPatrolOrder();
    _target = nullptr;
    _targetLoc = TargetLocation;
    _squadState = ESquadState::Search;
    SetActorTickEnabled(true);
    for (AEnemy* Unit : _unitPool)
    {
        if (auto* Controller = IsValid(Unit) ? Cast<AEnemyController>(Unit->GetController()) : nullptr)
        {
            Controller->SetSearchOrder(_targetLoc);
        }
    }
}

void AEnemySquad::Command_Stationed(FVector TargetLocation)
{
    if (TargetLocation != FVector::ZeroVector)
    {
        _targetLoc = TargetLocation;
    }
    ClearPatrolOrder();
    _target = nullptr;
    _squadState = ESquadState::Stationed;
    SetActorTickEnabled(false);
    for (AEnemy* Unit : _unitPool)
    {
        if (IsValid(Unit))
        {
            if (auto* Controller = Cast<AEnemyController>(Unit->GetController()))
            {
                Controller->SetSearchOrder(_targetLoc);
            }
        }
    }
}

// 순찰 명령이 이미 깨어난 유닛과 이후 풀에서 꺼낼 유닛에 모두 적용되게 분대에 경로를 남긴다.
void AEnemySquad::Command_Patrol(ACPatrolPath* Path)
{
    _patrolPath = Path;
    if (!_patrolPath)
    {
        Command_Stationed();
        return;
    }

    _target = nullptr;
    _squadState = ESquadState::Patrol;
    SetActorTickEnabled(false);

    // 가장 큰 유닛의 캡슐을 기준으로 분대 전체에 같은 좌우 간격을 적용한다.
    ActivePatrolLaneSpacing = PatrolLaneSpacing;
    for (const AEnemy* Unit : _unitPool)
    {
        if (IsValid(Unit))
        {
            const float Diameter = 2.f * Unit->GetCapsuleComponent()->GetScaledCapsuleRadius();
            ActivePatrolLaneSpacing = FMath::Max(ActivePatrolLaneSpacing, Diameter + 100.f);
        }
    }
    for (AEnemy* Unit : _unitPool)
    {
        if (IsValid(Unit))
        {
            AssignPatrolRoute(*Unit);
            if (auto* Controller = Cast<AEnemyController>(Unit->GetController()))
            {
                Controller->ClearSearchOrder();
            }
        }
    }
}

void AEnemySquad::AssignPatrolRoute(AEnemy& Unit)
{
    // 풀의 순서를 사용해 복귀하거나 다시 스폰된 유닛도 같은 쪽을 사용한다.
    const int32 Index = _unitPool.IndexOfByKey(&Unit);
    const int32 Lane = (Index + 1) / 2 * (Index % 2 == 0 ? -1 : 1);
    Unit.GetPatrol()->SetPatrolPath(_patrolPath, Lane * ActivePatrolLaneSpacing);
}

void AEnemySquad::Command_Attack(AActor* Target)
{
    _target = Target;
    if (!IsValid(_target))
    {
        Command_Stationed();
        return;
    }

    ClearPatrolOrder();
    _squadState = ESquadState::Attack;
    SetActorTickEnabled(true);
    for (AEnemy* Unit : _unitPool)
    {
        if (auto* Controller = IsValid(Unit) ? Cast<AEnemyController>(Unit->GetController()) : nullptr)
        {
            Controller->RecieveTarget(_target);
        }
    }
}

void AEnemySquad::ClearPatrolOrder()
{
    // Individual perception leaves the patrol route intact. A new squad order replaces it.
    if (_squadState != ESquadState::Patrol && !_patrolPath)
    {
        return;
    }
    _patrolPath = nullptr;
    for (AEnemy* Unit : _unitPool)
    {
        if (IsValid(Unit))
        {
            Unit->GetPatrol()->SetPatrolPath(nullptr);
        }
    }
}

void AEnemySquad::Command_Deactivate()
{
    ClearPatrolOrder();
    _target = nullptr;
    _squadState = ESquadState::Deactivate;
    SetActorTickEnabled(false);
}

//병력 복귀. 살아있는 병력은 다시 땅속으로 들어가 재호출을 기다린다. 이렇게되면 이미 죽은 병력만 다시 되살아나면 소환이 가능.
void AEnemySquad::ReturnToSquad()
{
}

AEnemy* AEnemySquad::GetUnitFromPool(TSubclassOf<AEnemy> EnemyClass)
{
    for (AEnemy* Unit : _unitPool)
    {
        if (IsValid(Unit) && Unit->GetClass() == EnemyClass && Unit->CanSpawnFromPool())
        {
            return Unit;
        }
    }
    return nullptr;
}

void AEnemySquad::ReturnUnitToPool(AEnemy* Unit)
{
    if (IsValid(Unit))
    {
        Unit->UnitDeactivate();
    }
}

void AEnemySquad::DeactivateAllUnits()
{
    for (AEnemy* Unit : _unitPool)
    {
        ReturnUnitToPool(Unit);
    }
}

AEnemy* AEnemySquad::CheckExtraUnit()
{
    for (AEnemy* Unit : _unitPool)
    {
        if (IsValid(Unit) && Unit->CanSpawnFromPool())
        {
            return Unit;
        }
    }
    return nullptr;
}

int32 AEnemySquad::GetReadyUnitCount() const
{
    return static_cast<int32>(Algo::CountIf(_unitPool, [](const AEnemy* Unit)
    {
        return IsValid(Unit) && Unit->CanSpawnFromPool();
    }));
}

// 배치가 성립하기 전까지 유닛을 풀 상태로 관리해 실패한 요청이 활성 인원을 늘리지 않게 한다.
bool AEnemySquad::TrySpawnPooledUnit(const FVector& Location)
{
    if (!FAISystem::IsValidLocation(Location))
    {
        return false;
    }

    for (AEnemy* Unit : _unitPool)
    {
        if (IsValid(Unit) && Unit->CanSpawnFromPool() && SpawnPooledUnit(*Unit, Location))
        {
            return true;
        }
    }
    return false;
}

EPatrolSpawnResult AEnemySquad::TrySpawnFactoryUnit(AFactorySquadSpawner& Factory)
{
    const FVector SpawnLocation = Factory.GetEmergenceStart();
    TSet<const UClass*> BlockedTypes;
    for (AEnemy* Unit : _unitPool)
    {
        if (!IsValid(Unit) || !Unit->CanSpawnFromPool() || BlockedTypes.Contains(Unit->GetClass()))
        {
            continue;
        }

        FVector ExitLocation;
        if (!Factory.FindEmergenceExit(*Unit, ExitLocation))
        {
            BlockedTypes.Add(Unit->GetClass());
            continue;
        }
        if (SpawnPooledUnit(*Unit, SpawnLocation, &Factory, ExitLocation))
        {
            return EPatrolSpawnResult::Spawned;
        }
    }
    return BlockedTypes.IsEmpty() ? EPatrolSpawnResult::NoReadyUnit : EPatrolSpawnResult::WaitingForNavigation;
}

EPatrolSpawnResult AEnemySquad::TrySpawnNavigationUnit(const FVector& Origin, float PlacementRadius)
{
    auto* Navigation = UNavigationSystemV1::GetCurrent(GetWorld());
    bool bWaitingForNavigation = false;
    for (AEnemy* Unit : _unitPool)
    {
        if (!IsValid(Unit) || !Unit->CanSpawnFromPool())
        {
            continue;
        }

        const FNavAgentProperties& Agent = Unit->GetNavAgentPropertiesRef();
        ANavigationData* NavData = Navigation ? Navigation->GetNavDataForProps(Agent, Origin) : nullptr;
        if (!NavData)
        {
            bWaitingForNavigation = true;
            continue;
        }

        const auto Filter = UNavigationQueryFilter::GetQueryFilter(
            *NavData, Unit->GetCachedController(), Unit->GetCachedController()->GetDefaultNavigationFilterClass());
        FNavLocation StartOnNav;
        if (!Navigation->ProjectPointToNavigation(Origin, StartOnNav, FVector(350., 350., 1200.), NavData, Filter))
        {
            UE_LOG(LogTemp, Verbose, TEXT("Squad deployment origin %s has no navigation for %s"), *Origin.ToString(), *Unit->GetName());
            bWaitingForNavigation = true;
            continue;
        }

        const UCapsuleComponent* Capsule = Unit->GetCapsuleComponent();
        const ECollisionChannel Channel = Capsule->GetCollisionObjectType();
        const float Radius = Capsule->GetScaledCapsuleRadius();
        const float HalfHeight = Capsule->GetScaledCapsuleHalfHeight();
        const FCollisionResponseParams CapsuleResponses(Capsule->GetCollisionResponseToChannels());
        FCollisionResponseParams FloorResponses = CapsuleResponses;
        FloorResponses.CollisionResponse.SetResponse(ECC_Pawn, ECR_Ignore);
        FCollisionQueryParams CollisionQuery(SCENE_QUERY_STAT(PatrolSpawn), false, Unit);

        const FCollisionShape CapsuleShape = FCollisionShape::MakeCapsule(Radius, HalfHeight);
        bool bFoundPlacement = false;
        for (int32 Attempt = 0; Attempt < 10; ++Attempt)
        {
            FNavLocation Candidate = StartOnNav;
            // Place the first unit near the origin, then spread out if the spot is occupied.
            if (Attempt > 0 && (PlacementRadius <= 0.f
                || !Navigation->GetRandomReachablePointInRadius(StartOnNav.Location, PlacementRadius, Candidate, NavData, Filter)))
            {
                break;
            }

            // Sweep the full capsule to place its center above slopes and steps near the nav point.
            const FVector NominalCenter = Candidate.Location + FVector(0, 0, HalfHeight);
            FHitResult Floor;
            if (!GetWorld()->SweepSingleByChannel(Floor, NominalCenter + FVector(0, 0, 100),
                NominalCenter - FVector(0, 0, 100), FQuat::Identity, Channel, CapsuleShape, CollisionQuery, FloorResponses)
                || !Unit->GetCharacterMovement()->IsWalkable(Floor))
            {
                continue;
            }

            const FVector Center = Floor.Location + FVector(0, 0, 2.f);
            if (GetWorld()->OverlapBlockingTestByChannel(Center, FQuat::Identity, Channel,
                CapsuleShape, CollisionQuery, CapsuleResponses))
            {
                continue;
            }

            bFoundPlacement = true;
            if (SpawnPooledUnit(*Unit, Center))
            {
                return EPatrolSpawnResult::Spawned;
            }
            break;
        }
        if (!bFoundPlacement)
        {
            UE_LOG(LogTemp, Verbose, TEXT("Squad deployment origin %s has no walkable capsule placement for %s"), *StartOnNav.Location.ToString(), *Unit->GetName());
            bWaitingForNavigation = true;
        }
    }
    return bWaitingForNavigation ? EPatrolSpawnResult::WaitingForNavigation : EPatrolSpawnResult::NoReadyUnit;
}

bool AEnemySquad::SpawnPooledUnit(AEnemy& Unit, const FVector& Location,
    AFactorySquadSpawner* Factory, FVector ExitLocation)
{
    // The listener and behavior tree initialize at possession. Set the spawn location first.
    Unit.SetActorLocation(Location, false, nullptr, ETeleportType::TeleportPhysics);
    if (Factory)
    {
        const FVector FaceExit = (ExitLocation - Location).GetSafeNormal2D();
        Unit.SetActorRotation(FaceExit.IsNearlyZero() ? Factory->GetEmergenceDirection().Rotation() : FaceExit.Rotation());
    }
    if (!Unit.CombineController())
    {
        Unit.SetActorLocation(FVector::ZeroVector, false, nullptr, ETeleportType::TeleportPhysics);
        return false;
    }

    UnitSpawnAct(&Unit);
    if (Factory)
    {
        Unit.SpawnFromFactory(*Factory, ExitLocation);
    }
    else
    {
        Unit.Spawn();
    }
    return Unit.GetController() && !Unit.IsInEnemyPool();
}

void AEnemySquad::BeginSpawnBatch()
{
    ++ActiveSpawnBatches;
}

void AEnemySquad::EndSpawnBatch()
{
    ActiveSpawnBatches = FMath::Max(0, ActiveSpawnBatches - 1);
}

bool AEnemySquad::IsCallableSquad()
{
    return !IsActivatedSquad();
}

bool AEnemySquad::IsActivatedSquad()
{
    // A reserved batch and corpses awaiting recovery both occupy their squad.
    return ActiveSpawnBatches > 0 || _unitPool.IsEmpty() || GetReadyUnitCount() < _unitPool.Num();
}

bool AEnemySquad::CheckSquadReturn()
{
    // A reinforcement may be reserved for several seconds before its first pawn appears.
    if (ActiveSpawnBatches > 0 || (_squadState != ESquadState::Attack && _squadState != ESquadState::Search))
    {
        return false;
    }

    for (AEnemy* Unit : _unitPool)
    {
        if (!IsActivatedUnit(Unit))
        {
            continue;
        }

        AEnemyController* Controller = Unit->GetCachedController();
        if (Unit->GetUnitState() != EUnitState::Stay
            || (Controller && (Controller->GetCurTargetActor() || Controller->GetAlertStack() >= 1.f)))
        {
            return false;
        }
    }

    SquadReturn();
    return true;
}

void AEnemySquad::SquadReturn()
{
    for (AEnemy* Unit : _unitPool)
    {
        if (IsActivatedUnit(Unit) && !Unit->GetStatComponent()->IsDead())
        {
            ReturnUnitToPool(Unit);
        }
    }
    Command_Deactivate();
}

int32 AEnemySquad::CheckActivateUnitCount()
{
    return static_cast<int32>(Algo::CountIf(_unitPool, [this](AEnemy* Unit) { return IsActivatedUnit(Unit); }));
}

bool AEnemySquad::IsActivatedUnit(AEnemy* Unit)
{
    return IsValid(Unit) && IsValid(Unit->GetController());
}



FVector AEnemySquad::MakeRandomLocation()
{
	FVector pos = _targetLoc;

	//NavMesh 찾기 : 이 지점을 기준으로 특정범위내에 소환가능위치가 있는지 확인. 
	auto naviSystem = UNavigationSystemV1::GetNavigationSystem(GetWorld());

	if (!naviSystem)
		return _targetLoc;



	//반환받을 랜덤한 위치.
	FNavLocation randLocation;
	//일정 반경안의 랜덤한 지점을 가져오는 함수 여기서 가능한 위치가 없으면 false를 반환.
	if (naviSystem->GetRandomPointInNavigableRadius(pos, _targetLocRadius, randLocation))
	{


		return randLocation;
	}



	return _targetLoc;
}

