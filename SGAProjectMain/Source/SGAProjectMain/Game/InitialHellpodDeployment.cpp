#include "../MainGameMode.h"

#include "../CGameInstance.h"
#include "../Character/HellDiver/HelldiverReinforceManager.h"
#include "../Character/PlayerCharacter.h"
#include "../Object/Stratagem/Pod/HellDiverDroppodInput.h"
#include "../Object/Stratagem/Pod/HellDiverDropPod.h"
#include "Components/WorldPartitionStreamingSourceComponent.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"
#include "WorldPartition/WorldPartition.h"

DEFINE_LOG_CATEGORY_STATIC(LogInitialDeployment, Log, All);

namespace
{
    constexpr float DeploymentCheckInterval = 0.1f;
    constexpr float LandingAreaTimeout = 30.f;
    constexpr float TouchdownTimeout = 30.f;
    constexpr float LandingStreamingRadius = 12800.f;
}

AMainGameMode::AMainGameMode()
{
    static ConstructorHelpers::FClassFinder<AActor> Ship(TEXT("/Game/Blueprints/SuperDestroyer/BP_SuperDestroyer"));
    SuperDestroyerClass = Ship.Class;
}

bool AMainGameMode::UsesInitialDeployment() const
{
    const UWorld* World = GetWorld();
    return World && World->GetNetMode() == NM_Standalone
        && UWorld::RemovePIEPrefix(World->GetOutermost()->GetName()) == TEXT("/Game/Level/LeveL_Proto3");
}

void AMainGameMode::HandleStartingNewPlayer_Implementation(APlayerController* NewPlayer)
{
    if (!UsesInitialDeployment() || !IsValid(NewPlayer) || !NewPlayer->IsLocalController()
        || MustSpectate(NewPlayer) || bInitialDeploymentFinished
        || (InitialDeploymentPlayer.IsValid() && InitialDeploymentPlayer.Get() != NewPlayer))
    {
        Super::HandleStartingNewPlayer_Implementation(NewPlayer);
        return;
    }

    if (InitialDeploymentPlayer.IsValid())
    {
        return;
    }

    // Leave the controller unpossessed until the destination is ready. Other maps keep their normal restart path.
    InitialDeploymentPlayer = NewPlayer;
    InitialDeploymentDeadline = GetWorld()->GetTimeSeconds() + LandingAreaTimeout;
    if (auto* GI = GetGameInstance<UCGameInstance>())
    {
        GI->SetDeploymentScreenVisible(true);
    }

    GetWorldTimerManager().SetTimer(InitialDeploymentTimer, this, &AMainGameMode::CheckInitialDeployment,
        DeploymentCheckInterval, true);
    UE_LOG(LogInitialDeployment, Display, TEXT("Waiting for the Proto3 PlayerStart landing area."));
}

void AMainGameMode::CheckInitialDeployment()
{
    APlayerController* Player = InitialDeploymentPlayer.Get();
    if (!Player || bBattleEnded)
    {
        ClearInitialDeployment();
        return;
    }

    if (Player->GetPawn<APlayerCharacter>())
    {
        FinishInitialDeployment();
        return;
    }

    const double Now = GetWorld()->GetTimeSeconds();
    if (bInitialDropLaunched)
    {
        if (!InitialDropPod.IsValid() || Now >= InitialDeploymentDeadline)
        {
            HandleInitialDeploymentFailure(*Player, TEXT("the first pod did not deliver its passenger"));
        }
        return;
    }

    if (Now >= InitialDeploymentDeadline)
    {
        HandleInitialDeploymentFailure(*Player, TEXT("the landing area or deployment manager did not become ready"));
        return;
    }

    if (!HasActorBegunPlay() || !IsValid(_helldiverReinforceManager))
    {
        return;
    }

    AActor* Start = InitialDeploymentStart.Get();
    if (!Start)
    {
        Start = Player->StartSpot.Get();
        if (!IsValid(Start))
        {
            Start = FindPlayerStart(Player);
        }
        if (!IsValid(Start))
        {
            HandleInitialDeploymentFailure(*Player, TEXT("there is no PlayerStart"));
            return;
        }

        InitialDeploymentStart = Start;
        const UWorldPartition* Partition = GetWorld()->GetWorldPartition();
        if (Partition && Partition->IsStreamingEnabled())
        {
            // Keep the destination active through touchdown. The controller's source takes over after possession.
            InitialDeploymentSource = NewObject<UWorldPartitionStreamingSourceComponent>(Start, NAME_None, RF_Transient);
            InitialDeploymentSource->Priority = EStreamingSourcePriority::High;
            auto& Shape = InitialDeploymentSource->Shapes.AddDefaulted_GetRef();
            Shape.bUseGridLoadingRange = false;
            Shape.Radius = LandingStreamingRadius;
            InitialDeploymentSource->RegisterComponent();
            InitialDeploymentSource->EnableStreamingSource();
        }
    }

    if (InitialDeploymentSource && !InitialDeploymentSource->IsStreamingCompleted())
    {
        return;
    }

    FVector Ground;
    if (!_helldiverReinforceManager->FindInitialLandingSurface(Start->GetActorLocation(), Ground))
    {
        return;
    }

    AHellDiverDropPod* Pod = _helldiverReinforceManager->DeployInitialHelldiver(*Player, Ground);
    if (!Pod)
    {
        HandleInitialDeploymentFailure(*Player, TEXT("the initial pod or input pawn could not spawn"));
        return;
    }

    SpawnSuperDestroyer(Ground);
    InitialDropPod = Pod;
    bInitialDropLaunched = true;
    InitialDeploymentDeadline = Now + TouchdownTimeout;
    if (auto* GI = GetGameInstance<UCGameInstance>())
    {
        GI->SetDeploymentScreenVisible(false);
    }
    UE_LOG(LogInitialDeployment, Display, TEXT("First hellpod launched above %s. Ground=%s Pod=%s"),
        *GetNameSafe(Start), *Ground.ToCompactString(), *Pod->GetActorLocation().ToCompactString());
}

void AMainGameMode::SpawnSuperDestroyer(const FVector& LandingPoint)
{
    if (SuperDestroyer.IsValid() || !SuperDestroyerClass)
    {
        return;
    }

    // 최초 착지점 바로 위에 구축함을 한 번 배치한다. 월드가 유지되는 동안 포탄의 출발점으로 사용한다.
    const FVector Location = LandingPoint + FVector(0.f, 0.f, SuperDestroyerHeight);
    FActorSpawnParameters Spawn;
    Spawn.Owner = this;
    Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    if (AActor* Ship = GetWorld()->SpawnActor<AActor>(SuperDestroyerClass, Location, FRotator::ZeroRotator, Spawn))
    {
        Ship->SetActorEnableCollision(false);
        SuperDestroyer = Ship;
        UE_LOG(LogInitialDeployment, Display, TEXT("Super Destroyer positioned at %s."), *Ship->GetActorLocation().ToCompactString());
    }
    else
    {
        UE_LOG(LogInitialDeployment, Warning, TEXT("Could not spawn the Super Destroyer at %s."), *Location.ToCompactString());
    }
}

void AMainGameMode::FinishInitialDeployment()
{
    bInitialDeploymentFinished = true;
    ClearInitialDeployment();
    StartMissionTimer();
    UE_LOG(LogInitialDeployment, Display, TEXT("First helldiver possessed. Mission time at handoff: %.2f."), GetRemainingMissionTime());
}

void AMainGameMode::HandleInitialDeploymentFailure(APlayerController& Player, const TCHAR* Reason)
{
    UE_LOG(LogInitialDeployment, Warning, TEXT("First hellpod deployment failed (%s). Using the normal player restart."), Reason);
    if (Player.GetPawn<AHellDiverDroppodInput>())
    {
        Player.UnPossess();
    }
    if (AHellDiverDropPod* Pod = InitialDropPod.Get())
    {
        Pod->AbortDeployment();
    }
    RestartPlayer(&Player);
    if (Player.GetPawn<APlayerCharacter>())
    {
        FinishInitialDeployment();
    }
    else
    {
        UE_LOG(LogInitialDeployment, Error, TEXT("Normal player restart could not spawn a helldiver."));
        ClearInitialDeployment();
    }
}

void AMainGameMode::ClearInitialDeployment()
{
    GetWorldTimerManager().ClearTimer(InitialDeploymentTimer);
    if (IsValid(InitialDeploymentSource))
    {
        InitialDeploymentSource->DestroyComponent();
    }
    InitialDeploymentSource = nullptr;
    InitialDeploymentStart.Reset();
    InitialDeploymentPlayer.Reset();
    InitialDropPod.Reset();
    bInitialDropLaunched = false;
    if (auto* GI = GetGameInstance<UCGameInstance>())
    {
        GI->SetDeploymentScreenVisible(false);
    }
}

void AMainGameMode::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    ClearInitialDeployment();
    Super::EndPlay(EndPlayReason);
}

