// Fill out your copyright notice in the Description page of Project Settings.


#include "Settings/SaveSlotsPanelWidget.h"

#include "Core/Controller/Spooky_SporesPlayerController.h"
#include "Enemies/EnemyWaveSpawner.h"
#include "Enemies/WaveSpawnerSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameSave/SaveSlotNames.h"
#include "Internationalization/Internationalization.h"
#include "Kismet/GameplayStatics.h"
#include "Save/SaveSubsystem.h"

#define LOCTEXT_NAMESPACE "SaveSlotsPanel"

namespace
{
	// Id of the settings menu in the UIEntries of the player controller (the menu this panel lives in)
	const FName SettingsUIId(TEXT("Settings"));

	// Keys of the header metadata that the participants write (5b-2). A missing key shows a dash.
	const FName WaveMetadataKey(TEXT("Wave"));
	const FName ServantsMetadataKey(TEXT("Servants"));
	const FName PlayTimeMetadataKey(TEXT("PlayTime"));

	FText EmptyFieldText()
	{
		// Em dash
		return LOCTEXT("EmptyField", "\u2014");
	}

	FText MetadataText(const FSaveSlotHeader& Header, FName Key)
	{
		const FString* Value = Header.Metadata.Find(Key);
		return Value ? FText::FromString(*Value) : EmptyFieldText();
	}
}

void USaveSlotsPanelWidget::InitializeForPlayer_Implementation(APlayerController* Controller, APawn*)
{
	// Rebound each time: never two listeners on the same controller
	if (ASpooky_SporesPlayerController* Previous = OwnerController.Get())
	{
		Previous->OnUIOpenChanged.RemoveDynamic(this, &USaveSlotsPanelWidget::HandleUIOpenChanged);
	}

	ASpooky_SporesPlayerController* GameController = Cast<ASpooky_SporesPlayerController>(Controller);
	OwnerController = GameController;
	if (GameController)
	{
		GameController->OnUIOpenChanged.AddDynamic(this, &USaveSlotsPanelWidget::HandleUIOpenChanged);
	}

	const UGameInstance* GameInstance = Controller ? Controller->GetGameInstance() : nullptr;
	SaveSubsystem = GameInstance ? GameInstance->GetSubsystem<USaveSubsystem>() : nullptr;

	const UWorld* World = Controller ? Controller->GetWorld() : nullptr;
	WaveSpawnerSubsystem = World ? World->GetSubsystem<UWaveSpawnerSubsystem>() : nullptr;
}

void USaveSlotsPanelWidget::SetupForTest(USaveSubsystem* InSaveSubsystem, UWaveSpawnerSubsystem* InWaveSpawnerSubsystem)
{
	SaveSubsystem = InSaveSubsystem;
	WaveSpawnerSubsystem = InWaveSpawnerSubsystem;
}

void USaveSlotsPanelWidget::Refresh()
{
	SlotViews.Reset();
	for (const FName& SlotName : SaveSlotNames::GetAllInOrder())
	{
		SlotViews.Add(BuildView(SlotName));
	}

	OnSlotsRefreshed(SlotViews);
}

const TArray<FSaveSlotView>& USaveSlotsPanelWidget::GetSlotViews() const
{
	return SlotViews;
}

bool USaveSlotsPanelWidget::IsWriteLocked() const
{
	const UWaveSpawnerSubsystem* Waves = WaveSpawnerSubsystem.Get();
	return Waves && Waves->IsWaveActive();
}

void USaveSlotsPanelWidget::RequestAction(ESaveSlotAction Action, FName SlotName)
{
	// A new request drops the pending one
	CancelPending();

	FSaveSlotView View;
	if (!CheckAction(Action, SlotName, View)) return;

	if (NeedsConfirmation(Action, View))
	{
		bHasPendingAction = true;
		PendingAction = Action;
		PendingSlot = SlotName;
		OnConfirmationRequested(Action, SlotName);
		return;
	}

	PerformAction(Action, SlotName);
}

bool USaveSlotsPanelWidget::HasPendingConfirmation() const
{
	return bHasPendingAction;
}

void USaveSlotsPanelWidget::ConfirmPending()
{
	if (!bHasPendingAction) return;

	const ESaveSlotAction Action = PendingAction;
	const FName SlotName = PendingSlot;
	CancelPending();

	// The state may have changed since the request (file removed by hand): checked again before touching anything
	FSaveSlotView View;
	if (!CheckAction(Action, SlotName, View)) return;

	PerformAction(Action, SlotName);
}

void USaveSlotsPanelWidget::CancelPending()
{
	bHasPendingAction = false;
	PendingAction = ESaveSlotAction::Save;
	PendingSlot = NAME_None;
}

FText USaveSlotsPanelWidget::GetLoadConfirmationText()
{
	return LOCTEXT("LoadConfirmation", "En chargeant cette sauvegarde vous perdrez votre progression non sauvegard\u00e9e.");
}

void USaveSlotsPanelWidget::ExecuteLoad(const FString& SlotFileName, FName LevelName)
{
	if (USaveSubsystem* Subsystem = SaveSubsystem.Get())
	{
		Subsystem->RequestLoad(SlotFileName, LevelName);
	}
}

FName USaveSlotsPanelWidget::GetCurrentLevelNameForLoad() const
{
	const UObject* WorldContext = OwnerController.Get();
	if (!WorldContext)
	{
		WorldContext = this;
	}
	return FName(*UGameplayStatics::GetCurrentLevelName(WorldContext, true));
}

void USaveSlotsPanelWidget::HandleUIOpenChanged(FName Id, bool bIsOpen)
{
	if (Id != SettingsUIId) return;

	// A confirmation never survives the menu closing (nor a reopening): the dialog it belongs to is gone
	CancelPending();
	if (bIsOpen)
	{
		Refresh();
	}
}

FSaveSlotView USaveSlotsPanelWidget::BuildView(FName SlotName) const
{
	FSaveSlotView View;
	View.SlotName = SlotName;
	View.bIsAuto = (SlotName == SaveSlotNames::Auto);
	View.DateText = EmptyFieldText();
	View.WaveText = EmptyFieldText();
	View.ServantsText = EmptyFieldText();
	View.PlayTimeText = EmptyFieldText();

	const USaveSubsystem* Subsystem = SaveSubsystem.Get();
	if (Subsystem)
	{
		const FString FileName = SlotName.ToString();
		View.bExists = Subsystem->DoesSlotExist(FileName);

		FSaveSlotHeader Header;
		if (View.bExists && Subsystem->ReadSlotHeader(FileName, Header))
		{
			View.bHeaderReadable = true;
			// Stored in UTC; with no time zone argument FText converts to the local time zone of the player
			View.DateText = FText::AsDateTime(Header.SavedAtUtc);
			View.WaveText = MetadataText(Header, WaveMetadataKey);
			View.ServantsText = MetadataText(Header, ServantsMetadataKey);
			View.PlayTimeText = MetadataText(Header, PlayTimeMetadataKey);
		}
	}

	// Create (empty slot) and Overwrite share bCanSave; both are locked during a wave. Auto is never written nor deleted by hand.
	const ASpooky_SporesPlayerController* SlotsOwner = OwnerController.Get();
	// Without a world to save (main menu) the controller refuses every Save and Load
	const bool bSlotsAvailable = !SlotsOwner || SlotsOwner->AreSaveSlotsAvailable();
	View.bCanSave = Subsystem && bSlotsAvailable && !View.bIsAuto && !IsWriteLocked();
	View.bCanDelete = View.bExists && !View.bIsAuto;
	// An unreadable file can not be loaded (but can be overwritten or deleted to repair the slot)
	View.bCanLoad = View.bHeaderReadable && bSlotsAvailable;
	return View;
}

bool USaveSlotsPanelWidget::CheckAction(ESaveSlotAction Action, FName SlotName, FSaveSlotView& OutView)
{
	if (!SaveSubsystem.IsValid() || !SaveSlotNames::GetAllInOrder().Contains(SlotName))
	{
		OnStatusChanged(ESaveStatus::Failed, SlotName);
		return false;
	}

	OutView = BuildView(SlotName);

	bool bPermitted = false;
	switch (Action)
	{
	case ESaveSlotAction::Save:
		bPermitted = OutView.bCanSave;
		break;
	case ESaveSlotAction::Delete:
		bPermitted = OutView.bCanDelete;
		break;
	case ESaveSlotAction::Load:
		bPermitted = OutView.bCanLoad;
		break;
	}
	if (bPermitted) return true;

	// A write refused by the wave lock is announced as such; every other refusal is a plain failure
	const bool bRefusedByWave = (Action == ESaveSlotAction::Save) && !OutView.bIsAuto && IsWriteLocked();
	OnStatusChanged(bRefusedByWave ? ESaveStatus::LockedByWave : ESaveStatus::Failed, SlotName);
	return false;
}

void USaveSlotsPanelWidget::PerformAction(ESaveSlotAction Action, FName SlotName)
{
	USaveSubsystem* Subsystem = SaveSubsystem.Get();
	if (!Subsystem) return;

	const FString FileName = SlotName.ToString();
	switch (Action)
	{
	case ESaveSlotAction::Save:
		if (Subsystem->SaveGame(FileName))
		{
			Refresh();
			OnStatusChanged(ESaveStatus::Saved, SlotName);
		}
		else
		{
			OnStatusChanged(ESaveStatus::Failed, SlotName);
		}
		break;

	case ESaveSlotAction::Delete:
		if (Subsystem->DeleteSlot(FileName))
		{
			Refresh();
			OnStatusChanged(ESaveStatus::Deleted, SlotName);
		}
		else
		{
			OnStatusChanged(ESaveStatus::Failed, SlotName);
		}
		break;

	case ESaveSlotAction::Load:
		// Closed first: restores the pause and the input mode before the level is reloaded
		if (ASpooky_SporesPlayerController* OwnerPlayer = OwnerController.Get())
		{
			OwnerPlayer->CloseUI(SettingsUIId);
		}
		ExecuteLoad(FileName, GetCurrentLevelNameForLoad());
		OnStatusChanged(ESaveStatus::LoadRequested, SlotName);
		break;
	}
}

bool USaveSlotsPanelWidget::NeedsConfirmation(ESaveSlotAction Action, const FSaveSlotView& View)
{
	switch (Action)
	{
	case ESaveSlotAction::Save:
		// Overwriting loses the old save; creating in an empty slot loses nothing
		return View.bExists;
	case ESaveSlotAction::Delete:
	case ESaveSlotAction::Load:
		return true;
	}
	return true;
}

#undef LOCTEXT_NAMESPACE
