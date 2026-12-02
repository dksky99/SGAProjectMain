#include "BT_Task_SurroudingMove.h"

#include "AIController.h"
#include "BehaviorTree/BehaviorTree.h"
#include "BehaviorTree/BlackboardComponent.h"
#include "BehaviorTree/BlackboardData.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_Bool.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "../../../../Helper/AIActingHelperLibrary.h"
#include "../../../../Interface/Targetable.h"

namespace
{
    struct FStrafeTaskMemory
    {
        TWeakObjectPtr<ACharacter> Pawn;
        bool bOriginalOrientRotationToMovement = false;
        bool bRestoreRotation = false;
    };
}

UBT_Task_SurroudingMove::UBT_Task_SurroudingMove()
{
    NodeName = TEXT("Strafe Orbit Target");
    bNotifyTick = true;
    bNotifyTaskFinished = true;
    TargetActorKey.SelectedKeyName = TEXT("Target");
    TargetActorKey.AddObjectFilter(this, GET_MEMBER_NAME_CHECKED(UBT_Task_SurroudingMove, TargetActorKey), AActor::StaticClass());
    StrafeDirectionKey.SelectedKeyName = TEXT("StrafeRight");
    StrafeDirectionKey.AddBoolFilter(this, GET_MEMBER_NAME_CHECKED(UBT_Task_SurroudingMove, StrafeDirectionKey));
}

void UBT_Task_SurroudingMove::InitializeFromAsset(UBehaviorTree& Asset)
{
    Super::InitializeFromAsset(Asset);
    if (UBlackboardData* Blackboard = GetBlackboardAsset())
    {
        TargetActorKey.ResolveSelectedKey(*Blackboard);
        StrafeDirectionKey.ResolveSelectedKey(*Blackboard);
    }
}

uint16 UBT_Task_SurroudingMove::GetInstanceMemorySize() const
{
    return sizeof(FStrafeTaskMemory);
}

void UBT_Task_SurroudingMove::InitializeMemory(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, EBTMemoryInit::Type InitType) const
{
    InitializeNodeMemory<FStrafeTaskMemory>(NodeMemory, InitType);
}

void UBT_Task_SurroudingMove::CleanupMemory(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, EBTMemoryClear::Type CleanupType) const
{
    if (CleanupType == EBTMemoryClear::Destroy) RestoreMovement(OwnerComp, NodeMemory);
    CleanupNodeMemory<FStrafeTaskMemory>(NodeMemory, CleanupType);
}

// 좌우 방향은 컨트롤러별 블랙보드에 기록하고 실행 중 임시 이동 설정은 노드 메모리에서 복원한다.
EBTNodeResult::Type UBT_Task_SurroudingMove::ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory)
{
    if (!NodeMemory) return EBTNodeResult::Failed;
    auto& State = *reinterpret_cast<FStrafeTaskMemory*>(NodeMemory);
    State = FStrafeTaskMemory();
    AAIController* Controller = OwnerComp.GetAIOwner();
    UBlackboardComponent* Blackboard = OwnerComp.GetBlackboardComponent();
    ACharacter* Pawn = Controller ? Cast<ACharacter>(Controller->GetPawn()) : nullptr;
    if (!IsValid(Pawn) || !Blackboard || !Pawn->GetCharacterMovement()) return EBTNodeResult::Failed;
    AActor* Target = Cast<AActor>(Blackboard->GetValueAsObject(TargetActorKey.SelectedKeyName));
    if (!IsValid(Target) || !Cast<ITargetable>(Target)) return EBTNodeResult::Failed;

    const FBlackboard::FKey KeyID = Blackboard->GetKeyID(StrafeDirectionKey.SelectedKeyName);
    const auto KeyType = Blackboard->GetKeyType(KeyID);
    const UBlackboardData* Data = Blackboard->GetBlackboardAsset();
    // An Instance Synced bool would recreate the same cross-AI bug even in a blackboard.
    if (!Data || KeyID == FBlackboard::InvalidKey || !KeyType
        || !KeyType->IsChildOf(UBlackboardKeyType_Bool::StaticClass()) || Data->IsKeyInstanceSynced(KeyID))
        return EBTNodeResult::Failed;

    Blackboard->SetValueAsBool(StrafeDirectionKey.SelectedKeyName, FMath::RandBool());
    State.Pawn = Pawn;
    State.bOriginalOrientRotationToMovement = Pawn->GetCharacterMovement()->bOrientRotationToMovement;
    State.bRestoreRotation = true;
    Controller->SetFocus(Target);
    Pawn->GetCharacterMovement()->bOrientRotationToMovement = false;
    return EBTNodeResult::InProgress;
}

void UBT_Task_SurroudingMove::TickTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, float DeltaSeconds)
{
    AAIController* Controller = OwnerComp.GetAIOwner();
    UBlackboardComponent* Blackboard = OwnerComp.GetBlackboardComponent();
    ACharacter* Pawn = Controller ? Cast<ACharacter>(Controller->GetPawn()) : nullptr;
    AActor* Target = Blackboard ? Cast<AActor>(Blackboard->GetValueAsObject(TargetActorKey.SelectedKeyName)) : nullptr;
    ITargetable* Targetable = IsValid(Target) ? Cast<ITargetable>(Target) : nullptr;
    const auto* State = reinterpret_cast<const FStrafeTaskMemory*>(NodeMemory);
    if (!IsValid(Pawn) || !Blackboard || !Targetable || !State || State->Pawn.Get() != Pawn)
    {
        FinishLatentTask(OwnerComp, EBTNodeResult::Failed);
        return;
    }
    if (Controller->GetFocusActorForPriority(EAIFocusPriority::Gameplay) != Target)
        Controller->SetFocus(Target);
    FVector TargetLocation, TargetLook;
    if (!Targetable->GetTargetLook(TargetLocation, TargetLook))
    {
        FinishLatentTask(OwnerComp, EBTNodeResult::Failed);
        return;
    }
    float Angle = 0.f;
    if (!UAIActingHelperLibrary::IsFacingTarget_WithAngle(Pawn->GetActorLocation(), TargetLocation,
        TargetLook, Angle, _angleTolerence))
    {
        FinishLatentTask(OwnerComp, EBTNodeResult::Succeeded);
        return;
    }
    const FVector ToTarget = (Target->GetActorLocation() - Pawn->GetActorLocation()).GetSafeNormal2D();
    const FVector Right = FVector::CrossProduct(FVector::UpVector, ToTarget).GetSafeNormal();
    const float Sign = Blackboard->GetValueAsBool(StrafeDirectionKey.SelectedKeyName) ? 1.f : -1.f;
    Pawn->AddMovementInput(Right * Sign);
}

void UBT_Task_SurroudingMove::RestoreMovement(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory) const
{
    auto* State = reinterpret_cast<FStrafeTaskMemory*>(NodeMemory);
    if (!State || !State->bRestoreRotation) return;
    if (ACharacter* Pawn = State->Pawn.Get())
    {
        if (UCharacterMovementComponent* Movement = Pawn->GetCharacterMovement())
        {
            // Preserve a newer external state that already changed the task's forced false value.
            if (!Movement->bOrientRotationToMovement)
                Movement->bOrientRotationToMovement = State->bOriginalOrientRotationToMovement;
        }
        Pawn->ConsumeMovementInputVector();
        if (AAIController* Controller = OwnerComp.GetAIOwner())
        {
            // A controller may have possessed another pawn while this task was running.
            if (Controller->GetPawn() == Pawn)
            {
                Controller->ClearFocus(EAIFocusPriority::Gameplay);
                Controller->StopMovement();
            }
        }
    }
    State->bRestoreRotation = false;
    State->Pawn.Reset();
}

EBTNodeResult::Type UBT_Task_SurroudingMove::AbortTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory)
{
    RestoreMovement(OwnerComp, NodeMemory);
    return EBTNodeResult::Aborted;
}

void UBT_Task_SurroudingMove::OnTaskFinished(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, EBTNodeResult::Type TaskResult)
{
    RestoreMovement(OwnerComp, NodeMemory);
    Super::OnTaskFinished(OwnerComp, NodeMemory, TaskResult);
}
