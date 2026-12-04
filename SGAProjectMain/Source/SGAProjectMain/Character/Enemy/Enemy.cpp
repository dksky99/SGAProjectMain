// Fill out your copyright notice in the Description page of Project Settings.


#include "Enemy.h"

#include "../CharacterAnimInstance.h"
#include "../CharacterStateComponent.h"
#include "Components/WidgetComponent.h"
#include "../../UI/DummyHpBar.h"
#include "../StatComponent.h"
#include "GameFramework/CharacterMovementComponent.h"

#include "../../Controller/EnemyController.h"
#include "EnemySquad.h"
#include "PatrolComponent.h"

#include "Perception/AIPerceptionStimuliSourceComponent.h"
#include "Perception/AISense_Sight.h"
#include "Perception/AISense_Hearing.h"
#include "Perception/AISense_Damage.h"

#include "Kismet/KismetSystemLibrary.h"
#include "Engine/World.h"
#include "DrawDebugHelpers.h"      // GetWorld, Overlap 함수들
#include "Engine/OverlapResult.h"

#include "BehaviorControlComponent.h"

#include "NavigationInvokerComponent.h"
#include "Components/CapsuleComponent.h"


AEnemy::AEnemy(const FObjectInitializer& ObjectInitializer)
    : Super(ObjectInitializer)
{
    Super::_stateComp = CreateDefaultSubobject<UCharacterStateComponent>(TEXT("State"));

    _hpBarWidget = CreateDefaultSubobject<UWidgetComponent>(TEXT("HpBar"));
    _hpBarWidget->SetupAttachment(GetMesh());
    _hpBarWidget->SetWidgetSpace(EWidgetSpace::Screen);
    _hpBarWidget->SetRelativeLocation(FVector(0, 0, 230.0f));

    _patrolComponent=CreateDefaultSubobject<UPatrolComponent>(TEXT("Patrol"));
    _navInvokerComponent = CreateDefaultSubobject<UNavigationInvokerComponent>(TEXT("NavInvoker"));

    _behaviorControlComponent = CreateDefaultSubobject<UBehaviorControlComponent>("Behavior Control");
    //Tile Generation Radius(타일 생성 반경) : NavMesh를 생성할 플레이어 주변의 반경을 설정합니다. (예 : 5000 또는 10000 cm)
    //
    //    Tile Removal Radius
    _navInvokerComponent->SetGenerationRadii(5000    ,6000);
    SetGenericTeamId(FGenericTeamId((int32)ETeamID::Enemy));

    //GetCharacterMovement()->bUseRVOAvoidance = false;
    GetCharacterMovement()->RotationRate.Yaw = 180.f;
    bUseControllerRotationYaw = false;

    
}

void AEnemy::BeginPlay()
{
    Super::BeginPlay();



    auto hpBar = Cast<UDummyHpBar>(_hpBarWidget->GetWidget());
    if (hpBar)
    {
       // _statComponent->_enemyHpChanged.AddUObject(hpBar, &UDummyHpBar::SetHp);
        _statComponent->_coreHpChanged.AddUObject(hpBar, &UDummyHpBar::SetHp);
    }

    //UCapsuleComponent* Capsule = GetCapsuleComponent();
    //if (!Capsule) return;
    //
    //// 2. 캐릭터 무브먼트 컴포넌트 유효성 확인
    //UCharacterMovementComponent* MoveComp = GetCharacterMovement();
    //if (!MoveComp) return;
    //
    //
    //// 3. 캡슐 반지름(Half-Height)을 가져옵니다.
    //// 참고: CapsuleRadius가 횡방향(X, Y) 크기를 나타냅니다.
    //float CapsuleRadius = Capsule->GetScaledCapsuleRadius();

    // 4. 새로운 회피 반경 계산
    // 캡슐 반지름에 설정된 배율(Multiplier)을 곱하여 최종 RVO 반경을 설정합니다.
    // 예: 캡슐 반지름 50cm * 2.0 = RVO 반경 100cm
    //float NewAvoidanceRadius = CapsuleRadius * 2.0f;


    // 5. UCharacterMovementComponent에 RVO 값 설정
    // Avoidance Consideration Radius는 주변 유닛을 인지하는 반경입니다.
    //MoveComp->AvoidanceConsiderationRadius = NewAvoidanceRadius;


}

void AEnemy::PossessedBy(AController* NewController)
{
    Super::PossessedBy(NewController);

    SetOwnController(NewController);
    //UE_LOG(LogTemp, Display, TEXT("%s PossesedBy :%s"), *(this->GetName()), *(NewController->GetName()));
    _navInvokerComponent->SetActive(true, true);
    _patrolComponent->UpdateStreamingSource();

    // 1. 무브먼트 컴포넌트 확인
    UCharacterMovementComponent* MoveComp = GetCharacterMovement();
    if (!MoveComp) return;

    // 2. 컨트롤러로부터 팀 ID 가져오기
    // (컨트롤러가 IGenericTeamAgentInterface를 상속받았다고 가정)
    IGenericTeamAgentInterface* TeamAgent = Cast<IGenericTeamAgentInterface>(NewController);
    if (TeamAgent)
    {
        // 컨트롤러의 팀 ID 획득
        uint8 TeamIndex = TeamAgent->GetGenericTeamId().GetId();

        // 3. 비트마스크 변환 (0->1, 1->2 ...)
        int32 MyGroupBit = 1 << TeamIndex;

        // 4. RVO 설정 적용
        //MoveComp->SetAvoidanceEnabled(true);
       // MoveComp->SetAvoidanceGroup(MyGroupBit);   // 나는 이 팀이다
       // MoveComp->SetGroupsToAvoid(MyGroupBit);    // 나는 내 팀만 피한다 (적은 무시)
       //
       // MoveComp->AvoidanceWeight=_unitRVOWeight;
       //
        // (옵션) 자연스러운 이동을 위한 회전 설정
    }

    MoveComp->bOrientRotationToMovement = true;
    MoveComp->bUseControllerDesiredRotation = false;

}

void AEnemy::UnPossessed()
{
    CancelMontageAction(GetActiveMontageActionId());
    Super::UnPossessed();

    _navInvokerComponent->SetActive(false, true);
    _patrolComponent->UpdateStreamingSource();

}

bool AEnemy::SetOwnController(AController* controller)
{
    auto temp = Cast<AEnemyController>(controller);
    if(temp==nullptr)
        return false;
    _controller = temp;
    return true;
}

bool AEnemy::CombineController()
{
    if (!IsValid(_controller) || _controller->GetPawn() || GetController())
    {
        return false;
    }

    _controller->Possess(this);
    return GetController() == _controller && _controller->GetPawn() == this;
}

void AEnemy::FoundTarget(ACharacterBase* target)
{
}

// 포효를 받은 주변 적이 전투 대상을 직접 보지 못해도 공유된 마지막 위치를 조사할 수 있게 한다.
void AEnemy::RaiseAlert()
{
    auto* EnemyController = Cast<AEnemyController>(GetController());
    if (!EnemyController)
    {
        return;
    }

    if (AActor* Target = EnemyController->GetCurTargetActor())
    {
        // Share a single position snapshot. A warning does not grant allies a live combat target.
        const FVector TargetLocation = Target->GetActorLocation();
        TArray<FOverlapResult> Overlaps;
        FCollisionQueryParams QueryParams;
        QueryParams.AddIgnoredActor(this);
        GetWorld()->OverlapMultiByChannel(Overlaps, GetActorLocation(), FQuat::Identity, ECC_Pawn,
            FCollisionShape::MakeSphere(1000.f), QueryParams);

        TSet<AEnemy*> WarnedEnemies;
        for (const FOverlapResult& Overlap : Overlaps)
        {
            if (auto* Ally = Cast<AEnemy>(Overlap.GetActor()); Ally && !WarnedEnemies.Contains(Ally))
            {
                WarnedEnemies.Add(Ally);
                Ally->RecieveAlert(TargetLocation);
            }
        }
    }

    // Alert propagation above still occurs if the cry cannot play.
    StartMontageAction(_warCryMontage);
}

void AEnemy::RecieveAlert(const FVector& TargetLocation)
{
    if (auto* EnemyController = Cast<AEnemyController>(GetController()))
    {
        EnemyController->RecieveTargetLoc(TargetLocation);
    }
}

bool AEnemy::AddToSquad(AEnemySquad* squad)
{
    if (squad == nullptr)
        return false;
    _squad = squad;
    if (_squad == nullptr)
        return false;
    return true;
}

void AEnemy::Dead()
{
    if (bAwaitingDeathRecovery || bInEnemyPool)
    {
        return;
    }

    bAwaitingDeathRecovery = true;
    GetWorldTimerManager().ClearTimer(_knockDownTimerHandle);
    CancelMontageAction(GetActiveMontageActionId());
    ResetPooledUnitState();
    SaveRagdollSetup();
    Super::Dead();

    if (AController* CurrentController = GetController())
    {
        CurrentController->UnPossess();
    }

    // Keep the corpse out of the available slots until its existing recovery delay ends.
    GetWorldTimerManager().SetTimer(CorpseRecoveryTimer, this, &AEnemy::RecoverFromDead, 60.f, false);
}

void AEnemy::SpawnGhost()
{
    Super::SpawnGhost();


}

void AEnemy::SetCombatMovementMode(bool bEnable)
{

    UCharacterMovementComponent* MoveComp = GetCharacterMovement();
    if (!MoveComp)
    {
        return;
    }

    if (bEnable)
    {
        MoveBattle();
    }
    else
    {
        MoveNormal();
    }

}

void AEnemy::MoveNormal()
{
    UCharacterMovementComponent* MoveComp = GetCharacterMovement();
    if (!MoveComp)
    {
        return;
    }

    // --- 평상시 모드 활성화 (이동 방향 주시) ---
    // 1. 이동 방향으로 회전하는 기능을 다시 켭니다.
    MoveComp->bOrientRotationToMovement = true;

    // 2. 컨트롤러가 회전을 제어할 필요가 없으므로 끕니다.
    MoveComp->bUseControllerDesiredRotation = false;
}

void AEnemy::MoveBattle()
{

    UCharacterMovementComponent* MoveComp = GetCharacterMovement();
    if (!MoveComp)
    {
        return;
    }

    // --- 전투 모드 활성화 (타겟 주시) ---
    // 1. 이동 방향으로 강제 회전하는 기능을 끕니다.
    MoveComp->bOrientRotationToMovement = false;

    // 2. 컨트롤러(AI)가 원하는 방향을 바라보도록 허용합니다.
    MoveComp->bUseControllerDesiredRotation = true;
    
}

// Pawn의 경계 상태를 적용한 뒤 소유 컨트롤러가 현재 단계의 감지 범위를 반영하게 한다.
void AEnemy::SetUnitState(EUnitState state)
{
    if (_unitState == state)
        return;
    switch (state)
    {
    case EUnitState::Stay:
        SetStay();
        break;
    case EUnitState::Patrol:
        SetPatrol();
        break;
    case EUnitState::Weak_Alert:
        SetWeak_Alert();
        break;
    case EUnitState::Strong_Alert:
        SetStrong_Alert();
        break;
    case EUnitState::InBattle:
        SetInBattle();
        break;
    case EUnitState::MAX:
        break;
    default:
        break;
    }
    if (auto* EnemyController = Cast<AEnemyController>(GetController()))
    {
        EnemyController->SetAlertStep(_unitState);
    }
}

void AEnemy::SetStay()
{
    _unitState = EUnitState::Stay;
    GetCharacterMovement()->bUseControllerDesiredRotation = false;
    GetCharacterMovement()->bOrientRotationToMovement = true;
    _statComponent->ChangeSpeed(200.0f);

}

void AEnemy::SetPatrol()
{
    _unitState = EUnitState::Patrol;
    GetCharacterMovement()->bUseControllerDesiredRotation = false;
    GetCharacterMovement()->bOrientRotationToMovement = true;
    _statComponent->ChangeSpeed(200.0f);
}

void AEnemy::SetWeak_Alert()
{
    _unitState = EUnitState::Weak_Alert;

    GetCharacterMovement()->bUseControllerDesiredRotation = true;
    GetCharacterMovement()->bOrientRotationToMovement = false;
    _statComponent->ChangeSpeed(_statComponent->GetDefaultSpeed());
}

void AEnemy::SetStrong_Alert()
{
    _unitState = EUnitState::Strong_Alert;
    GetCharacterMovement()->bUseControllerDesiredRotation = false;
    GetCharacterMovement()->bOrientRotationToMovement = true;
    _statComponent->ChangeSpeed(_statComponent->GetDefaultSpeed());
}

void AEnemy::SetInBattle()
{
    _unitState = EUnitState::InBattle;
    _statComponent->ChangeSpeed(_statComponent->GetDefaultSpeed());

    GetCharacterMovement()->bUseControllerDesiredRotation = true;
    GetCharacterMovement()->bOrientRotationToMovement = false;
    RaiseAlert();

}

void AEnemy::SetBattleMode()
{

}

void AEnemy::SetNormalMode()
{
}

void AEnemy::TurningBack()
{
    UnitDeactivate();
}

FVector AEnemy::GetTargetLoc()
{
    auto target = _behaviorControlComponent->GetTargetActor();
    if (target)
    {
        return target->GetActorLocation();
    }

    
    
    return GetActorLocation() + GetActorForwardVector() * 500.f;
}



//float AEnemy::TakeDamage(float damageAmount, FDamageEvent const& damageEvent, AController* eventInstigator, AActor* damageCauser)
//{
//	_statComponent->ChangeHp(-damageAmount);
//
//	UE_LOG(LogTemp, Log, TEXT("Damage : %f"), damageAmount);
//
//	if (_statComponent->IsDead())
//		Dead();
//
//	return 0.0f;
//}
