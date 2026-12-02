#pragma once

#include "Components/ActorComponent.h"
#include "ApproachSlotComponent.generated.h"

class ACharacter;

enum class EApproachSlotResult : uint8
{
    Success,
    AtCapacity,
    NavigationUnavailable,
    NoReachableSlot,
    InvalidRequest
};

enum class EApproachSlotPhase : uint8
{
    Approaching,
    Occupied,
    Waiting
};

struct FApproachSlotGoal
{
    FVector Location = FVector::ZeroVector;
    int32 SlotIndex = INDEX_NONE;
    EApproachSlotPhase Phase = EApproachSlotPhase::Approaching;
};

UCLASS(ClassGroup=(AI), meta=(BlueprintSpawnableComponent))
class SGAPROJECTMAIN_API UApproachSlotComponent : public UActorComponent
{
    GENERATED_BODY()

public:
    UApproachSlotComponent();

    // 접근 의도는 점유 한도에 포함하지 않는다. 실제 도착한 요청만 앞줄 자리를 획득한다.
    EApproachSlotResult UpdateApproachSlot(ACharacter& Requester, FApproachSlotGoal& OutGoal);
    void RefreshApproachSlots();
    void ReleaseApproachSlot(ACharacter& Requester);
    bool TryAcquireMeleeAttack(ACharacter& Requester);
    void ReleaseMeleeAttack(ACharacter& Requester);
    void ClearReservations();
    bool HasArrived(const ACharacter& Requester, const FVector& Goal) const;
    float GetArrivalRadius() const { return ArrivalRadius; }

private:
    struct FSlotOccupancy
    {
        TWeakObjectPtr<ACharacter> Requester;
        TWeakObjectPtr<ACharacter> Lead;
        FVector Goal = FVector::ZeroVector;
        FVector TargetFeet = FVector::ZeroVector;
        uint64 RequesterGeneration = 0;
        double OutsideSince = -1.;
    };

    struct FSlotIntent
    {
        int32 SlotIndex = INDEX_NONE;
        uint64 RequesterGeneration = 0;
        double ExpiresAt = 0.;
    };

    struct FGoalCandidate
    {
        int32 Index = INDEX_NONE;
        FVector Location = FVector::ZeroVector;
        const ACharacter* Lead = nullptr;
    };

    int32 GetSlotCount() const;
    int32 CountOccupiedFrontSlots() const;
    int32 GetFrontCapacity() const;
    static uint64 GetActivation(const ACharacter& Character);
    FVector GetTranslatedGoal(const ACharacter& Target, const FSlotOccupancy& Slot) const;
    void AddCandidates(const ACharacter& Target, const ACharacter& Requester, int32 Index,
        TArray<FGoalCandidate>& OutCandidates) const;
    EApproachSlotResult ResolveGoal(const ACharacter& Target, const ACharacter& Requester,
        TConstArrayView<FGoalCandidate> Candidates, int32& OutSlotIndex, FVector& OutGoal) const;

    // 월드 방향을 사용하므로 타깃이 제자리에서 회전해도 접근 목표가 돌지 않는다.
    UPROPERTY(EditDefaultsOnly, Category="Approach Slots", meta=(ClampMin="1", ClampMax="16"))
    int32 SlotsPerRing = 8;

    UPROPERTY(EditDefaultsOnly, Category="Approach Slots", meta=(ClampMin="1", ClampMax="16"))
    int32 InnerCapacity = 3;

    UPROPERTY(EditDefaultsOnly, Category="Approach Slots", meta=(ClampMin="0"))
    float Clearance = 35.f;

    // 슬롯에 도착했는지와 별개로, 현재 타깃을 동시에 공격할 수 있는 워리어 수다.
    UPROPERTY(EditDefaultsOnly, Category="Approach Slots", meta=(ClampMin="1", ClampMax="16"))
    int32 MaxSimultaneousMeleeAttacks = 3;

    UPROPERTY(EditDefaultsOnly, Category="Approach Slots", meta=(ClampMin="0"))
    float SpacingBetweenSlots = 20.f;

    UPROPERTY(EditDefaultsOnly, Category="Approach Slots", meta=(ClampMin="1"))
    float ArrivalRadius = 30.f;

    UPROPERTY(EditDefaultsOnly, Category="Approach Slots", meta=(ClampMin="1"))
    float ArrivalHeight = 60.f;

    UPROPERTY(EditDefaultsOnly, Category="Approach Slots", meta=(ClampMin="1"))
    float ReleaseDistance = 75.f;

    UPROPERTY(EditDefaultsOnly, Category="Approach Slots", meta=(ClampMin="0"))
    float ReleaseDelay = .35f;

    UPROPERTY(EditDefaultsOnly, Category="Approach Slots", meta=(ClampMin="0"))
    float MaxHorizontalProjection = 55.f;

    UPROPERTY(EditDefaultsOnly, Category="Approach Slots", meta=(ClampMin="0"))
    float MaxVerticalProjection = 150.f;

    // 앞쪽 절반은 실제 점유, 뒤쪽 절반은 앞줄 한 마리당 대기 위치 한 곳이다.
    TArray<FSlotOccupancy> Occupancies;
    TMap<TWeakObjectPtr<ACharacter>, FSlotIntent> Intents;
    TMap<TWeakObjectPtr<ACharacter>, uint64> MeleeAttackers;
    uint64 Generation = 1;
};
