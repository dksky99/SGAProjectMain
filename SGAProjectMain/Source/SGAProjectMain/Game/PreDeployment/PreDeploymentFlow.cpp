// Fill out your copyright notice in the Description page of Project Settings.


#include "PreDeploymentFlow.h"

#include "EnhancedInputSubsystems.h"
#include "Kismet/GameplayStatics.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "PreDeploymentState.h"
#include "../../Data/MissionDataAsset.h"
#include "../../UI/PreDeployment/PreDeployHubWidget.h"
#include "../../Character/PlayerCharacter.h"
#include "../../CGameInstance.h"
#include "../../UI/PreviewStage.h"

void UPreDeploymentFlow::Initialize(APlayerCharacter* player)
{
	_player = player;

    _previewStage = Cast<APreviewStage>(UGameplayStatics::GetActorOfClass(this, APreviewStage::StaticClass()));
}

void UPreDeploymentFlow::EnterFlow()
{
    if (!_player || (_hubWidget && _hubWidget->IsInViewport())) return;

    if (_previewStage)
    {
		_previewStage->SetPreviewStageFromCharacter(_player);
    }

    APlayerController* PC = Cast<APlayerController>(_player->GetController());
    if (!PC) return;

    UCGameInstance* GI = Cast<UCGameInstance>(GetWorld()->GetGameInstance());
    if (!GI) return;
    _state = GI->GetPreDeployState();
    
    _hubWidgetClass = LoadClass<UPreDeployHubWidget>(nullptr, TEXT("/Game/Blueprints/UI/PreDeployment/BP_PreDeployHub.BP_PreDeployHub_C"));

    _hubWidget = _hubWidgetClass ? CreateWidget<UPreDeployHubWidget>(PC, _hubWidgetClass) : nullptr;
    if (!_hubWidget || !_state)
    {
        return;
    }

    if (auto* Subsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(PC->GetLocalPlayer()))
    {
        Subsystem->RemoveMappingContext(_gameIMC);
        Subsystem->AddMappingContext(_preDeployWidgetIMC, 10);
    }

    _hubWidget->InitializeHubWidget(_state);
    _hubWidget->AddToViewport();
    _hubWidget->_OnLaunchEvent.AddDynamic(this, &UPreDeploymentFlow::HandleLaunch);

    FInputModeGameAndUI mode;
    mode.SetWidgetToFocus(_hubWidget->TakeWidget());
    mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
    PC->SetInputMode(mode);
    PC->bShowMouseCursor = true;
}

void UPreDeploymentFlow::HandleLaunch()
{
    APlayerController* PC = _player ? Cast<APlayerController>(_player->GetController()) : nullptr;
    UMissionDataAsset* Mission = _state ? _state->GetCurMission() : nullptr;
    if (!PC || bLaunchRequested || !Mission || !FMath::IsFinite(Mission->GetTimeLimitSeconds())
        || Mission->GetTimeLimitSeconds() <= 0.f)
    {
        return;
    }
    bLaunchRequested = true;

    if (auto* subsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(PC->GetLocalPlayer()))
    { // IMC ±³Ã¼
        subsystem->RemoveMappingContext(_preDeployWidgetIMC);
        subsystem->AddMappingContext(_gameIMC, 0);
    }
    
    FInputModeGameOnly mode;
    PC->SetInputMode(mode);
    PC->bShowMouseCursor = false;

    UWidgetBlueprintLibrary::SetFocusToGameViewport();

    if (auto* GI = GetWorld()->GetGameInstance<UCGameInstance>())
    {
        GI->PrepareDeploymentTravelScreen();
    }
    UGameplayStatics::OpenLevel(PC, FName(TEXT("/Game/Level/LeveL_Proto3")));
}
