#include "HelldiverReinforceManager.h"

#include "NavigationSystem.h"
#include "CollisionQueryParams.h"
#include "Kismet/GameplayStatics.h"
#include "Engine/World.h"
#include "GameFramework/Controller.h"

#include "../../Object/Stratagem/Pod/HellDiverDroppodInput.h"
#include "../../Object/Stratagem/Pod/HellDiverDropPod.h"

#include "../../MainGameMode.h"
#include "../PlayerCharacter.h"

AHelldiverReinforceManager::AHelldiverReinforceManager()
{
	PrimaryActorTick.bCanEverTick = false;
}

void AHelldiverReinforceManager::BeginPlay()
{
	Super::BeginPlay();

	// 시작 시 풀 구성(헬다이버를 미리 스폰해 두고 비활성화)
	InitSquad();

	// 예산 자동 회복(쿨타임이 양수일 때만)
	if (_addReinforceBudgetCoolTime > 0.0f)
	{
		GetWorldTimerManager().SetTimer(
			_reinforceBudgetTimer,
			this,
			&AHelldiverReinforceManager::AddReinforceBudgetTick,
			_addReinforceBudgetCoolTime,
			true
		);
	}
}

void AHelldiverReinforceManager::ReinforceHelldiver(const FVector& deathPoint)
{
	// 보강 가능 여부 확인
	if (_remainReinforceBudget <= 0)
	{
		AMainGameMode* GM = Cast<AMainGameMode>(UGameplayStatics::GetGameMode(GetWorld()));
		if (GM)
			GM->EndBattle();
		return;
	}

	// 대기 중 컨트롤러 획득(없으면 복귀)
	AController* controller = nullptr;
	if (!_controllerQ.Dequeue(controller) || controller == nullptr) return;

    if (!SpawnDeploymentPod(*controller, ComputeGroundPoint(deathPoint), 0.35f))
    {
        _controllerQ.Enqueue(controller);
        return;
    }

    --_remainReinforceBudget;
}

bool AHelldiverReinforceManager::FindInitialLandingSurface(const FVector& StartLocation, FVector& OutGround) const
{
    const AHellDiverDropPod* PodDefaults = _playerDropPodClass.GetDefaultObject();
    if (!PodDefaults)
    {
        return false;
    }

    // PlayerStart sits above the surface. Test the same landing types as the live pod.
    const FVector Up(0, 0, 1);
    FCollisionObjectQueryParams LandingObjects(FCollisionObjectQueryParams::AllStaticObjects);
    LandingObjects.AddObjectTypesToQuery(ECC_WorldDynamic);
    TArray<FHitResult> Hits;
    GetWorld()->LineTraceMultiByObjectType(Hits, StartLocation + Up * 500.f, StartLocation - Up * 5000.f,
        LandingObjects, FCollisionQueryParams(SCENE_QUERY_STAT(InitialHellpodGround)));
    for (const FHitResult& Hit : Hits)
    {
        if (Hit.ImpactNormal.Z > UE_KINDA_SMALL_NUMBER && PodDefaults->IsLandableSurface(Hit.GetActor(), Hit.GetComponent()))
        {
            OutGround = Hit.ImpactPoint;
            return true;
        }
    }

    return false;
}

AHellDiverDropPod* AHelldiverReinforceManager::DeployInitialHelldiver(AController& Controller, const FVector& Ground)
{
    AHellDiverDropPod* Pod = SpawnDeploymentPod(Controller, Ground, 0.f);
    if (Pod)
    {
        Pod->SuspendNavigationDuringDescent();
    }
    return Pod;
}

AHellDiverDropPod* AHelldiverReinforceManager::SpawnDeploymentPod(
    AController& Controller, const FVector& Ground, float CameraBlendTime)
{
    if (!HasAuthority() || !_playerDropPodClass || !_dropPodInputClass)
    {
        return nullptr;
    }

    APlayerCharacter* Passenger = AcquirePooledDiver();
    if (!Passenger)
    {
        return nullptr;
    }

    const FVector DropPoint = Ground + FVector(0, 0, _dropHeight);
    FActorSpawnParameters SpawnParams;
    SpawnParams.Owner = &Controller;
    SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    AHellDiverDropPod* Pod = GetWorld()->SpawnActor<AHellDiverDropPod>(
        _playerDropPodClass, DropPoint, FRotator::ZeroRotator, SpawnParams);
    if (!Pod)
    {
        return nullptr;
    }

    AHellDiverDroppodInput* InputPawn = GetWorld()->SpawnActor<AHellDiverDroppodInput>(
        _dropPodInputClass, DropPoint, FRotator::ZeroRotator, SpawnParams);
    if (!InputPawn)
    {
        Pod->Destroy();
        return nullptr;
    }

    // Keep the passenger hidden and non-colliding until the pod raises it at the landing point.
    Passenger->UnitDeactivate();
    InFlightPassengers.Add(Passenger, Pod);
    Pod->SetPreSpawnedPlayer(Passenger);
    InputPawn->SetHellPodActor(Pod);
    Controller.Possess(InputPawn);
    if (Controller.GetPawn() != InputPawn)
    {
        InputPawn->Destroy();
        Pod->AbortDeployment();
        InFlightPassengers.Remove(Passenger);
        return nullptr;
    }

    Pod->ActivateOverlookCamera(&Controller, CameraBlendTime);
    return Pod;
}

void AHelldiverReinforceManager::ReturnDeadController(AController* controller)
{
	// 사망한 컨트롤러를 큐에 적재(차후 ReinforceHelldiver 호출 시 사용)
	if (!controller)
		return;

	_controllerQ.Enqueue(controller);
}

void AHelldiverReinforceManager::InitSquad()
{
	// 풀 구성: 초기 개수만큼 헬다이버를 스폰해서 비활성 상태로 저장
	if (!_hellDiverClass) return;

	FActorSpawnParameters sp;
	sp.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	for (int32 i = 0; i < _initialPoolSize; ++i)
	{
		APlayerCharacter* diver = GetWorld()->SpawnActor<APlayerCharacter>(_hellDiverClass, FVector::ZeroVector, FRotator::ZeroRotator, sp);
		if (!diver) continue;

		// 프로젝트 정책에 맞춰 입력/AI 오토 포제션 해제, 사용자 정의 비활성화 함수 호출
		diver->UnitDeactivate();
		diver->AutoPossessPlayer = EAutoReceiveInput::Disabled;
		diver->AutoPossessAI = EAutoPossessAI::Disabled;

		_hellDiverPool.Add(diver);
	}
}

APlayerCharacter* AHelldiverReinforceManager::AcquirePooledDiver()
{
	// 풀에서 "준비 완료" 상태의 유닛을 하나 찾아 반환
	// IsReadyToSpawn()은 프로젝트 정책에 맞춘 사용자 정의 함수(비활성/미점유/안전 상태 등 확인)
	for (APlayerCharacter* diver : _hellDiverPool)
	{
        if (IsValid(diver) && diver->IsReadyToSpawn())
        {
            const AHellDiverDropPod* Pod = InFlightPassengers.FindRef(diver).Get();
            if (!Pod || !Pod->IsPassengerPending())
            {
                return diver;
            }
        }
	}
	return nullptr;
}

FVector AHelldiverReinforceManager::ComputeGroundPoint(const FVector& deathPoint) const
{
	// 네비게이션 시스템을 이용해 "이동 가능한 지면" 좌표를 구합니다.
	// 1) ProjectPointToNavigation: 입력 점을 네비 메시 위로 수직 투영(가장 근접한 유효 지점)
	// 2) 실패 시 GetRandomPointInNavigableRadius: 반경 내 무작위 유효 지점
	// 모두 실패하면 deathPoint를 그대로 돌려 안정적으로 진행합니다.
	FVector ground = deathPoint;

	if (UNavigationSystemV1* navi = UNavigationSystemV1::GetNavigationSystem(GetWorld()))
	{
		FNavLocation projected;
		if (navi->ProjectPointToNavigation(deathPoint, projected))
		{
			// 가장 가까운 네비 지점
			ground = projected.Location;
		}
		else
		{
			// 투영 실패 → 근처 반경에서 임의의 유효 지점 탐색
			FNavLocation navLoc;
			if (navi->GetRandomPointInNavigableRadius(deathPoint, _reinforceSearchRadius, navLoc))
			{
				ground = navLoc.Location;
			}
		}
	}

	return ground;
}

void AHelldiverReinforceManager::AddReinforceBudgetTick()
{
	// 주기적으로 보강 예산 1 회복(상한 관리가 필요하면 여기서 Clamp 하십시오)
	++_remainReinforceBudget;
}
