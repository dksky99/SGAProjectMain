// Fill out your copyright notice in the Description page of Project Settings.


#include "MissionWidget.h"

#include "MissionSlotWidget.h"
#include "../MainGameMode.h"
#include "../Data/MissionDataAsset.h"
#include "../Data/MissionObjectiveEntry.h"
#include "Components/VerticalBox.h"
#include "Components/TextBlock.h"

void UMissionWidget::NativeConstruct()
{
    Super::NativeConstruct();
    if (!_missionSlots || !_completedText)
    {
        return;
    }

    _completedText->SetVisibility(ESlateVisibility::Collapsed);
    _missionSlots->ClearChildren();
    auto* Mode = GetWorld() ? GetWorld()->GetAuthGameMode<AMainGameMode>() : nullptr;
    auto* Mission = Mode ? Mode->GetActiveMission() : nullptr;
    if (!Mission)
    {
        return;
    }

    Mode->_objectiveCompletedEvent.RemoveAll(this);
    Mode->_missionCompletedEvent.RemoveAll(this);
    Mode->OnMapObjectiveAdded.RemoveAll(this);
    Mode->_objectiveCompletedEvent.AddUObject(this, &UMissionWidget::SetMissionCompleted);
    Mode->_missionCompletedEvent.AddUObject(this, &UMissionWidget::OnMissionCompleted);
    Mode->OnMapObjectiveAdded.AddUObject(this, &UMissionWidget::AddMapObjective);

    const FName MainID = Mission->GetMissionID();
    const bool bMainCompleted = Mode->IsObjectiveCompleted(MainID);
    AddMissionSlot(Mission->GetMissionIcon(), Mission->GetMissionName(), MainID, bMainCompleted);
    for (const FMissionObjectiveEntry& Objective : Mode->GetOptionalMapObjectives())
    {
        AddMapObjective(Objective);
    }
    if (bMainCompleted)
    {
        OnMissionCompleted();
    }
}

void UMissionWidget::NativeDestruct()
{
    if (UWorld* World = GetWorld())
    {
        World->GetTimerManager().ClearTimer(CompletedMessageTimer);
        if (auto* Mode = World->GetAuthGameMode<AMainGameMode>())
        {
            Mode->_objectiveCompletedEvent.RemoveAll(this);
            Mode->_missionCompletedEvent.RemoveAll(this);
            Mode->OnMapObjectiveAdded.RemoveAll(this);
        }
    }
    Super::NativeDestruct();
}

void UMissionWidget::AddMapObjective(const FMissionObjectiveEntry& Objective)
{
    const auto* Mode = GetWorld() ? GetWorld()->GetAuthGameMode<AMainGameMode>() : nullptr;
    AddMissionSlot(Objective.Icon, Objective.Title, Objective.ID, Mode && Mode->IsObjectiveCompleted(Objective.ID));
}

void UMissionWidget::AddMissionSlot(UTexture2D* Texture, FText Text, FName ID, bool bCompleted)
{
    if (!_missionSlots || !_slotWidgetClass)
    {
        return;
    }

    if (auto* NewMissionSlot = CreateWidget<UMissionSlotWidget>(this, _slotWidgetClass))
    {
        NewMissionSlot->InitializeSlot(Texture, Text, ID);
        _missionSlots->AddChild(NewMissionSlot);
        if (bCompleted)
        {
            NewMissionSlot->DeactivateSlot();
        }
    }
}

void UMissionWidget::SetMissionCompleted(FName ID)
{
	for (auto& slot : _missionSlots->GetAllChildren())
	{
		if (auto missionSlot = Cast<UMissionSlotWidget>(slot))
		{
			if (missionSlot->GetMissionID() == ID)
			{
				missionSlot->DeactivateSlot();
				ShowMissionCompletedText();
				break;
			}
		}
	}
}

void UMissionWidget::ShowMissionCompletedText()
{
	_completedText->SetVisibility(ESlateVisibility::Visible);

	GetWorld()->GetTimerManager().SetTimer(CompletedMessageTimer,
		FTimerDelegate::CreateWeakLambda(this, [this]()
		{
			_completedText->SetVisibility(ESlateVisibility::Collapsed);
		}), 2.0f, false);
}

void UMissionWidget::OnMissionCompleted()
{
	AddMissionSlot(_planeMissionIcon, FText::FromString("Extraction Available"), FName("EscapePlaneMission"));
}
