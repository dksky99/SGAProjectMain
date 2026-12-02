// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "AIController.h"
#include "AITypes.h"
#include "Perception/AIPerceptionTypes.h"
#include "../Character/Enemy/Enemy.h"
#include "EnemyController.generated.h"

UENUM(BlueprintType)
enum class EAIPerceptionSense : uint8
{
    EPS_None UMETA(DisplayName = "EPS_None"),
    EPS_Sight UMETA(DisplayName = "EPS_Sight"),
    EPS_Hearing UMETA(DisplayName = "EPS_Hearing"),
    EPS_Damage UMETA(DisplayName = "EPS_Damage"),
    EPS_MAX
};

UENUM(BlueprintType)
enum class EAIAlertStep : uint8
{
    None UMETA(DisplayName = "None"),
    LowAlert UMETA(DisplayName = "LowAlert"),
    MediumAlert UMETA(DisplayName = "MediumAlert"),
    HighAlert UMETA(DisplayName = "HighAlert"),
    MAX
};

UCLASS()
// 감지한 대상과 기억한 조사 좌표는 소유 기간에 귀속되므로 소유가 바뀌면 함께 초기화한다.
class SGAPROJECTMAIN_API AEnemyController : public AAIController
{
    GENERATED_BODY()
    friend class FPatrolNavigationRetryTest;

public:
    AEnemyController(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());
    virtual FPathFollowingRequestResult MoveTo(const FAIMoveRequest& MoveRequest, FNavPathSharedPtr* OutPath = nullptr) override;

    static constexpr float StrongAlertThreshold = 5.f;

    UFUNCTION()
    void OnTargetDetected(AActor* Actor, FAIStimulus Stimulus);

    UFUNCTION()
    void PerceptionUpdated(const TArray<AActor*>& UpdatedActors);

    void SetAlertStep(EUnitState UnitState);
    void SetNone();
    AActor* GetCurTargetActor();
    float GetAlertStack();
    FVector GetTargetLoc() const;

    void RecieveTargetLoc(FVector TargetLocation);
    void RecieveTarget(AActor* Target);
    void SetSearchOrder(const FVector& Location);
    void ClearSearchOrder();

    class UBehaviorControlComponent* GetBehaviorControl() { return _behaviorControlComponent; }
    virtual ETeamAttitude::Type GetTeamAttitudeTowards(const AActor& Other) const override;

protected:
    virtual void OnPossess(APawn* InPawn) override;
    virtual void OnUnPossess() override;
    virtual void BeginPlay() override;

private:
    void ResetAwareness();
    void ApplyAlertStep(EAIAlertStep Step, float SightRange, float HearingRange);
    void SetConfiguredSensesEnabled(bool bEnabled);
    void HandleSensedHearing(const FVector& Location);
    void ScheduleAlertDecay(float Delay);
    void DecayAlert();
    void RefreshSearchOrder();
    bool CheckTargetable(AActor* Target) const;
    FVector ReadSightLocation(const AActor& Actor) const;
    void LoseSightOfTarget(AActor* PreviousTarget, const FVector& StimulusLocation);

    UPROPERTY(VisibleAnywhere, Category = "AI|Awareness")
    EAIAlertStep _alertStep = EAIAlertStep::None;

    UPROPERTY(EditDefaultsOnly, Category = "AI|Awareness", meta = (ClampMin = "0.01"))
    float HearingStackInterval = .5f;

    UPROPERTY(EditDefaultsOnly, Category = "AI|Awareness", meta = (ClampMin = "0.01"))
    float AlertHoldTime = 15.f;

    UPROPERTY(EditDefaultsOnly, Category = "AI|Awareness", meta = (ClampMin = "0.01"))
    float WeakAlertHoldTime = 5.f;

    UPROPERTY(EditDefaultsOnly, Category = "AI|Awareness", meta = (ClampMin = "0.01"))
    float SearchOrderTimeout = 60.f;

    AEnemy* _pawn = nullptr;
    class UBehaviorControlComponent* _behaviorControlComponent = nullptr;

    // Combat uses the visible actor. Investigation stores only positions and can outlive that actor.
    TWeakObjectPtr<AActor> VisibleTarget;
    FVector LastSeenLocation = FAISystem::InvalidLocation;
    FVector LastInvestigationLocation = FAISystem::InvalidLocation;
    FVector SearchOrderLocation = FAISystem::InvalidLocation;
    double SearchOrderDeadline = 0.;
    double LastHearingStackTime = -1.;
    float LoudnessStack = 0.f;
    FTimerHandle AlertDecayTimer;

    UPROPERTY()
    class UAISenseConfig_Sight* _sightConfig;

    UPROPERTY()
    class UAISenseConfig_Hearing* _hearingConfig;

    UPROPERTY()
    class UAISenseConfig_Damage* _damageSenseConfig;

    FGenericTeamId TeamId;
};
