#include "ApproachSlotComponent.h"

#include "AIController.h"
#include "AISystem.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "NavigationPath.h"
#include "NavigationSystem.h"
#include "NavFilters/NavigationQueryFilter.h"
#include "../../Interface/Targetable.h"

namespace
{
    bool IsActiveCharacter(const ACharacter* Character)
    {
        if (!IsValid(Character) || !Character->GetActorEnableCollision())
        {
            return false;
        }
        const auto* Targetable = Cast<ITargetable>(Character);
        return !Targetable || Targetable->IsTargetable();
    }

    FVector SlotDirection(int32 Sector, int32 Count)
    {
        const float Angle = 2.f * PI * Sector / Count;
        return FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.f);
    }

    double CombinedRadius(const ACharacter& A, const ACharacter& B)
    {
        return A.GetCapsuleComponent()->GetScaledCapsuleRadius() + B.GetCapsuleComponent()->GetScaledCapsuleRadius();
    }
}

UApproachSlotComponent::UApproachSlotComponent()
{
    PrimaryComponentTick.bCanEverTick = false;
}

int32 UApproachSlotComponent::GetSlotCount() const
{
    return FMath::Clamp(SlotsPerRing, 1, 16);
}

int32 UApproachSlotComponent::GetFrontCapacity() const
{
    return FMath::Clamp(InnerCapacity, 1, GetSlotCount());
}

int32 UApproachSlotComponent::CountOccupiedFrontSlots() const
{
    int32 Count = 0;
    for (int32 Index = 0; Index < GetSlotCount(); ++Index)
    {
        Count += Occupancies[Index].Requester.IsValid() ? 1 : 0;
    }
    return Count;
}

uint64 UApproachSlotComponent::GetActivation(const ACharacter& Character)
{
    const auto* Slots = Character.FindComponentByClass<UApproachSlotComponent>();
    return Slots ? Slots->Generation : 0;
}

FVector UApproachSlotComponent::GetTranslatedGoal(const ACharacter& Target, const FSlotOccupancy& Slot) const
{
    return Slot.Goal + (Target.GetNavAgentLocation() - Slot.TargetFeet);
}

bool UApproachSlotComponent::HasArrived(const ACharacter& Requester, const FVector& Goal) const
{
    const FVector Feet = Requester.GetNavAgentLocation();
    return FVector::DistSquared2D(Feet, Goal) <= FMath::Square(ArrivalRadius)
        && FMath::Abs(Feet.Z - Goal.Z) <= ArrivalHeight;
}

void UApproachSlotComponent::RefreshApproachSlots()
{
    const auto* Target = Cast<ACharacter>(GetOwner());
    if (!IsActiveCharacter(Target) || Occupancies.IsEmpty())
    {
        return;
    }

    const double Now = GetWorld()->GetTimeSeconds();
    const int32 Count = GetSlotCount();
    for (int32 Index = 0; Index < Count; ++Index)
    {
        FSlotOccupancy& Slot = Occupancies[Index];
        const ACharacter* Occupant = Slot.Requester.Get();
        if (!IsActiveCharacter(Occupant) || Slot.RequesterGeneration != GetActivation(*Occupant))
        {
            Slot = {};
            continue;
        }

        // 마지막 투영 결과를 타깃이 이동한 만큼 옮겨, 다른 유닛의 요청에서도 오래된 점유를 회수한다.
        const FVector Goal = GetTranslatedGoal(*Target, Slot);
        const FVector Feet = Occupant->GetNavAgentLocation();
        const float ExitRadius = FMath::Max(ArrivalRadius, ReleaseDistance);
        const bool bOutOfRange = FVector::DistSquared2D(Feet, Goal) > FMath::Square(ExitRadius)
            || FMath::Abs(Feet.Z - Goal.Z) > FMath::Max(ArrivalHeight, ReleaseDistance);
        if (!bOutOfRange)
        {
            Slot.OutsideSince = -1.;
            continue;
        }
        if (Slot.OutsideSince < 0.)
        {
            Slot.OutsideSince = Now;
        }
        if (Now - Slot.OutsideSince >= ReleaseDelay)
        {
            Slot = {};
        }
    }

    const bool bFrontFull = CountOccupiedFrontSlots() >= GetFrontCapacity();
    for (int32 Index = Count; Index < Occupancies.Num(); ++Index)
    {
        FSlotOccupancy& Waiting = Occupancies[Index];
        const FSlotOccupancy& Front = Occupancies[Index - Count];
        const ACharacter* Lead = Front.Requester.Get();
        const ACharacter* Follower = Waiting.Requester.Get();
        // 앞줄이 다시 접근 중이면 대기 유닛도 기존 경로를 끊도록 다음 요청에서 재평가한다.
        if (!bFrontFull || !Lead || Waiting.Lead.Get() != Lead || !HasArrived(*Lead, GetTranslatedGoal(*Target, Front))
            || !IsActiveCharacter(Follower) || Waiting.RequesterGeneration != GetActivation(*Follower))
        {
            Waiting = {};
        }
    }

    for (auto It = Intents.CreateIterator(); It; ++It)
    {
        const ACharacter* Requester = It.Key().Get();
        if (It.Value().ExpiresAt <= Now || !IsActiveCharacter(Requester)
            || It.Value().RequesterGeneration != GetActivation(*Requester))
        {
            It.RemoveCurrent();
        }
    }
}

EApproachSlotResult UApproachSlotComponent::UpdateApproachSlot(ACharacter& Requester, FApproachSlotGoal& OutGoal)
{
    OutGoal = {};
    const auto* Target = Cast<ACharacter>(GetOwner());
    if (!IsActiveCharacter(Target) || !IsActiveCharacter(&Requester) || Target == &Requester
        || Target->GetWorld() != Requester.GetWorld())
    {
        return EApproachSlotResult::InvalidRequest;
    }

    const int32 Count = GetSlotCount();
    Occupancies.SetNum(Count * 2);
    RefreshApproachSlots();

    const TWeakObjectPtr<ACharacter> RequesterKey(&Requester);
    const FSlotIntent* Intent = Intents.Find(RequesterKey);
    const int32 PreviousIntent = Intent ? Intent->SlotIndex : INDEX_NONE;
    const int32 OccupiedIndex = Occupancies.IndexOfByPredicate([&Requester](const FSlotOccupancy& Slot)
        { return Slot.Requester.Get() == &Requester; });

    TArray<FGoalCandidate> Candidates;
    int32 Selected = INDEX_NONE;
    FVector Goal;
    if (OccupiedIndex != INDEX_NONE)
    {
        FSlotOccupancy& Slot = Occupancies[OccupiedIndex];
        AddCandidates(*Target, Requester, OccupiedIndex, Candidates);
        Candidates.StableSort([PreviousGoal = Slot.Goal](const FGoalCandidate& A, const FGoalCandidate& B)
        {
            return FVector::DistSquared2D(PreviousGoal, A.Location) < FVector::DistSquared2D(PreviousGoal, B.Location);
        });
        if (ResolveGoal(*Target, Requester, Candidates, Selected, Goal) == EApproachSlotResult::Success)
        {
            Slot.Goal = Goal;
            Slot.TargetFeet = Target->GetNavAgentLocation();
            OutGoal = {Goal, Selected, Selected < Count ? EApproachSlotPhase::Occupied : EApproachSlotPhase::Waiting};
            return EApproachSlotResult::Success;
        }
        // 현재 자리가 막혔다면 이번 요청에서 바로 다른 빈자리를 검사한다.
        Slot = {};
        RefreshApproachSlots();
        Candidates.Reset();
    }

    const bool bFrontFull = CountOccupiedFrontSlots() >= GetFrontCapacity();
    const int32 First = bFrontFull ? Count : 0;
    for (int32 Index = First; Index < First + Count; ++Index)
    {
        if (!Occupancies[Index].Requester.IsValid())
        {
            AddCandidates(*Target, Requester, Index, Candidates);
        }
    }
    if (Candidates.IsEmpty())
    {
        Intents.Remove(RequesterKey);
        return EApproachSlotResult::AtCapacity;
    }

    TArray<int32, TInlineAllocator<16>> Approaching;
    Approaching.SetNumZeroed(Count);
    for (const auto& Pair : Intents)
    {
        if (Pair.Key != RequesterKey && Approaching.IsValidIndex(Pair.Value.SlotIndex))
        {
            ++Approaching[Pair.Value.SlotIndex];
        }
    }
    // 같은 슬롯을 향해 갈 수 있다. 조건이 비슷할 때만 몰림과 잦은 목표 변경을 줄인다.
    const auto Score = [&](const FGoalCandidate& Candidate)
    {
        const int32 OtherApproaching = Approaching.IsValidIndex(Candidate.Index) ? Approaching[Candidate.Index] : 0;
        // 유효한 기존 목표는 유지한다. 점유되거나 막힌 경우에만 다음 후보를 쓴다.
        return Candidate.Index == PreviousIntent ? -1.
            : FVector::Dist2D(Requester.GetNavAgentLocation(), Candidate.Location) + OtherApproaching * 55.;
    };
    Candidates.StableSort([&](const FGoalCandidate& A, const FGoalCandidate& B) { return Score(A) < Score(B); });

    const EApproachSlotResult Result = ResolveGoal(*Target, Requester, Candidates, Selected, Goal);
    if (Result != EApproachSlotResult::Success)
    {
        Intents.Remove(RequesterKey);
        return Result;
    }

    const uint64 Activation = GetActivation(Requester);
    OutGoal = {Goal, Selected, EApproachSlotPhase::Approaching};
    if (bFrontFull || HasArrived(Requester, Goal))
    {
        // 점유 요청과 배정은 같은 게임 스레드 호출에서 처리한다. 두 유닛이 동시에 소유할 수 없다.
        Intents.Remove(RequesterKey);
        FSlotOccupancy& Slot = Occupancies[Selected];
        Slot.Requester = &Requester;
        Slot.RequesterGeneration = Activation;
        Slot.Goal = Goal;
        Slot.TargetFeet = Target->GetNavAgentLocation();
        if (bFrontFull)
        {
            Slot.Lead = Occupancies[Selected - Count].Requester;
        }
        OutGoal.Phase = bFrontFull ? EApproachSlotPhase::Waiting : EApproachSlotPhase::Occupied;
    }
    else
    {
        Intents.Add(RequesterKey, {Selected, Activation, GetWorld()->GetTimeSeconds() + .9});
    }
    return EApproachSlotResult::Success;
}

void UApproachSlotComponent::ReleaseApproachSlot(ACharacter& Requester)
{
    Intents.Remove(TWeakObjectPtr<ACharacter>(&Requester));
    for (FSlotOccupancy& Slot : Occupancies)
    {
        if (Slot.Requester.Get() == &Requester || Slot.Lead.Get() == &Requester)
        {
            Slot = {};
        }
    }
}

bool UApproachSlotComponent::TryAcquireMeleeAttack(ACharacter& Requester)
{
    const auto* Target = Cast<ACharacter>(GetOwner());
    if (!IsActiveCharacter(Target) || !IsActiveCharacter(&Requester) || Target == &Requester
        || Target->GetWorld() != Requester.GetWorld())
    {
        return false;
    }

    for (auto It = MeleeAttackers.CreateIterator(); It; ++It)
    {
        const ACharacter* Attacker = It.Key().Get();
        if (!IsActiveCharacter(Attacker) || It.Value() != GetActivation(*Attacker))
        {
            It.RemoveCurrent();
        }
    }

    const TWeakObjectPtr<ACharacter> Key(&Requester);
    if (MeleeAttackers.Contains(Key))
    {
        return true;
    }
    if (MeleeAttackers.Num() >= FMath::Clamp(MaxSimultaneousMeleeAttacks, 1, 16))
    {
        return false;
    }

    MeleeAttackers.Add(Key, GetActivation(Requester));
    return true;
}

void UApproachSlotComponent::ReleaseMeleeAttack(ACharacter& Requester)
{
    MeleeAttackers.Remove(TWeakObjectPtr<ACharacter>(&Requester));
}

void UApproachSlotComponent::ClearReservations()
{
    Occupancies.Reset();
    Intents.Reset();
    MeleeAttackers.Reset();
    // 풀에서 같은 객체를 다시 꺼내도 이전 활성화 세션의 점유는 회수한다.
    if (++Generation == 0)
    {
        ++Generation;
    }
}

void UApproachSlotComponent::AddCandidates(const ACharacter& Target, const ACharacter& Requester, int32 Index,
    TArray<FGoalCandidate>& OutCandidates) const
{
    const int32 Count = GetSlotCount();
    if (Index < Count)
    {
        const double Radius = CombinedRadius(Target, Requester) + Clearance;
        OutCandidates.Add({Index, Target.GetNavAgentLocation() + SlotDirection(Index, Count) * Radius, nullptr});
        return;
    }

    // 대기 유닛의 슬롯은 이 후보에 들어오지 않는다. 타깃에 붙은 앞줄 유닛만 기준으로 삼는다.
    const FSlotOccupancy& LeadSlot = Occupancies[Index - Count];
    const ACharacter* Lead = LeadSlot.Requester.Get();
    if (!Lead || Lead == &Requester)
    {
        return;
    }
    const auto* LeadSlots = Lead->FindComponentByClass<UApproachSlotComponent>();
    const FVector LeadFeet = Lead->GetNavAgentLocation();
    const FVector TargetFeet = Target.GetNavAgentLocation();
    const FVector Away = (LeadFeet - TargetFeet).GetSafeNormal2D();
    if (!LeadSlots || Away.IsNearlyZero()
        || !HasArrived(*Lead, GetTranslatedGoal(Target, LeadSlot)))
    {
        return;
    }
    const double Radius = CombinedRadius(*Lead, Requester) + LeadSlots->Clearance;
    const int32 LeadCount = LeadSlots->GetSlotCount();
    // 후보 수가 적어도 뒤쪽 한 자리는 항상 검사한다. 나머지는 앞줄 유닛의 월드 방향 슬롯을 사용한다.
    OutCandidates.Add({Index, LeadFeet + Away * Radius, Lead});
    for (int32 Sector = 0; Sector < LeadCount; ++Sector)
    {
        const FVector Direction = SlotDirection(Sector, LeadCount);
        const double Alignment = FVector::DotProduct(Direction, Away);
        if (Alignment >= 0.5 && Alignment < 0.999)
        {
            OutCandidates.Add({Index, LeadFeet + Direction * Radius, Lead});
        }
    }
}

EApproachSlotResult UApproachSlotComponent::ResolveGoal(const ACharacter& Target, const ACharacter& Requester,
    TConstArrayView<FGoalCandidate> Candidates, int32& OutSlotIndex, FVector& OutGoal) const
{
    UWorld* World = GetWorld();
    auto* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
    if (!Nav)
    {
        return EApproachSlotResult::NavigationUnavailable;
    }
    const FNavAgentProperties& Agent = Requester.GetNavAgentPropertiesRef();
    const FVector RequesterFeet = Requester.GetNavAgentLocation();
    const ANavigationData* NavData = Nav->GetNavDataForProps(Agent, RequesterFeet);
    if (!NavData)
    {
        return EApproachSlotResult::NavigationUnavailable;
    }

    const auto* Controller = Cast<AAIController>(Requester.GetController());
    const auto FilterClass = Controller ? Controller->GetDefaultNavigationFilterClass() : nullptr;
    const auto Filter = UNavigationQueryFilter::GetQueryFilter(*NavData, Controller, FilterClass);
    const FVector Extent(MaxHorizontalProjection, MaxHorizontalProjection, MaxVerticalProjection);
    FNavLocation Start;
    if (!Nav->ProjectPointToNavigation(RequesterFeet, Start, Extent, NavData, Filter))
    {
        return EApproachSlotResult::NavigationUnavailable;
    }

    const UCapsuleComponent* Capsule = Requester.GetCapsuleComponent();
    const double AgentRadius = Capsule->GetScaledCapsuleRadius();
    const double AgentHalfHeight = Capsule->GetScaledCapsuleHalfHeight();
    const FVector Center = Target.GetNavAgentLocation();
    const FCollisionQueryParams CollisionParams(SCENE_QUERY_STAT(ApproachSlot), false, &Requester);
    const FCollisionResponseParams Responses(Capsule->GetCollisionResponseToChannels());
    const FCollisionShape Shape = FCollisionShape::MakeCapsule(AgentRadius, AgentHalfHeight);

    for (const FGoalCandidate& Candidate : Candidates)
    {
        FNavLocation Goal;
        if (!Nav->ProjectPointToNavigation(Candidate.Location, Goal, Extent, NavData, Filter)
            || FVector::DistSquared2D(Candidate.Location, Goal.Location) > FMath::Square(MaxHorizontalProjection)
            || FVector::DistSquared2D(Center, Goal.Location) < FMath::Square(CombinedRadius(Target, Requester)))
        {
            continue;
        }
        if (Candidate.Lead)
        {
            const FVector LeadFeet = Candidate.Lead->GetNavAgentLocation();
            const FVector Away = (LeadFeet - Center).GetSafeNormal2D();
            if (FVector::DotProduct(Goal.Location - LeadFeet, Away) <= 0.
                || FVector::DistSquared2D(LeadFeet, Goal.Location) < FMath::Square(CombinedRadius(*Candidate.Lead, Requester)))
            {
                continue;
            }
        }

        const bool bConflicts = Occupancies.ContainsByPredicate([&](const FSlotOccupancy& Slot)
        {
            const ACharacter* Other = Slot.Requester.Get();
            if (!Other || Other == &Requester)
            {
                return false;
            }
            const auto* OtherCapsule = Other->GetCapsuleComponent();
            const double Separation = AgentRadius + OtherCapsule->GetScaledCapsuleRadius() + SpacingBetweenSlots;
            const FVector OtherGoal = Slot.Lead.IsValid() ? Slot.Goal : GetTranslatedGoal(Target, Slot);
            return FMath::Abs(Goal.Location.Z - OtherGoal.Z) < AgentHalfHeight + OtherCapsule->GetScaledCapsuleHalfHeight()
                && FVector::DistSquared2D(Goal.Location, OtherGoal) < FMath::Square(Separation);
        });
        const FVector CapsuleCenter = Goal.Location + FVector(0., 0., AgentHalfHeight + 2.);
        if (bConflicts || World->OverlapBlockingTestByChannel(CapsuleCenter, FQuat::Identity,
            Capsule->GetCollisionObjectType(), Shape, CollisionParams, Responses))
        {
            continue;
        }

        FPathFindingQuery Query(&Requester, *NavData, Start.Location, Goal.Location, Filter);
        Query.SetAllowPartialPaths(false);
        const FPathFindingResult Path = Nav->FindPathSync(Agent, Query);
        if (Path.IsSuccessful() && Path.Path.IsValid() && !Path.Path->IsPartial())
        {
            OutSlotIndex = Candidate.Index;
            OutGoal = Goal.Location;
            return EApproachSlotResult::Success;
        }
    }
    return EApproachSlotResult::NoReachableSlot;
}

