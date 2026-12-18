// Fill out your copyright notice in the Description page of Project Settings.

#include "Settings/ControlsPanelWidget.h"

#include "Core/Controller/Spooky_SporesPlayerController.h"
#include "Engine/GameInstance.h"
#include "GameFramework/PlayerController.h"
#include "Input/Events.h"
#include "KeyBindings/KeyBindingsSubsystem.h"
#include "Settings/KeyBindingRowWidget.h"

namespace
{
	// Id of the settings menu in the UIEntries of the player controller (the menu this panel lives in)
	const FName ControlsPanelSettingsUIId(TEXT("Settings"));
}

void UControlsPanelWidget::InitializeForPlayer_Implementation(APlayerController* Controller, APawn*)
{
	// Rebound each time: never two listeners on the same controller
	if (ASpooky_SporesPlayerController* Previous = OwnerController.Get())
	{
		Previous->OnUIOpenChanged.RemoveDynamic(this, &UControlsPanelWidget::HandleUIOpenChanged);
	}

	ASpooky_SporesPlayerController* GameController = Cast<ASpooky_SporesPlayerController>(Controller);
	OwnerController = GameController;
	if (GameController)
	{
		GameController->OnUIOpenChanged.AddDynamic(this, &UControlsPanelWidget::HandleUIOpenChanged);
	}

	const UGameInstance* GameInstance = Controller ? Controller->GetGameInstance() : nullptr;
	BindSubsystem(GameInstance ? GameInstance->GetSubsystem<UKeyBindingsSubsystem>() : nullptr);
	RebuildRows();
}

void UControlsPanelWidget::SetupForTest(UKeyBindingsSubsystem* InKeyBindings)
{
	BindSubsystem(InKeyBindings);
	RebuildRows();
}

void UControlsPanelWidget::RebuildRows()
{
	RowWidgets.Reset();

	if (const UKeyBindingsSubsystem* Subsystem = KeyBindings.Get())
	{
		for (const FKeyBindingRow& Row : Subsystem->GetRows())
		{
			UKeyBindingRowWidget* RowWidget = CreateRowWidget();
			if (!RowWidget) continue;

			RowWidget->Setup(KeyBindings.Get(), Row.Id);
			RowWidgets.Add(RowWidget);
		}
	}

	TArray<UKeyBindingRowWidget*> Rows;
	for (const TObjectPtr<UKeyBindingRowWidget>& RowWidget : RowWidgets)
	{
		Rows.Add(RowWidget);
	}
	OnRowsRebuilt(Rows);
	OnStateRefreshed();
}

void UControlsPanelWidget::CancelCapture()
{
	if (UKeyBindingsSubsystem* Subsystem = KeyBindings.Get())
	{
		Subsystem->CancelCapture();
	}
}

FText UControlsPanelWidget::GetLastCaptureRefusal() const
{
	return LastCaptureRefusal;
}

const TArray<TObjectPtr<UKeyBindingRowWidget>>& UControlsPanelWidget::GetRowWidgets() const
{
	return RowWidgets;
}

UKeyBindingRowWidget* UControlsPanelWidget::CreateRowWidget()
{
	return RowClass ? CreateWidget<UKeyBindingRowWidget>(this, RowClass) : nullptr;
}

void UControlsPanelWidget::NativeDestruct()
{
	// Unbound first: the discard below must not refresh widgets that are being destroyed
	if (UKeyBindingsSubsystem* Subsystem = KeyBindings.Get())
	{
		Subsystem->OnBindingsChanged.RemoveDynamic(this, &UControlsPanelWidget::HandleBindingsChanged);
		Subsystem->DiscardPending();
	}
	KeyBindings.Reset();

	if (ASpooky_SporesPlayerController* GameController = OwnerController.Get())
	{
		GameController->OnUIOpenChanged.RemoveDynamic(this, &UControlsPanelWidget::HandleUIOpenChanged);
	}
	OwnerController.Reset();

	Super::NativeDestruct();
}

FReply UControlsPanelWidget::NativeOnPreviewKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	if (RelayCaptureKey(InKeyEvent.GetKey()))
	{
		return FReply::Handled();
	}
	return Super::NativeOnPreviewKeyDown(InGeometry, InKeyEvent);
}

FReply UControlsPanelWidget::NativeOnPreviewMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (RelayCaptureKey(InMouseEvent.GetEffectingButton()))
	{
		return FReply::Handled();
	}
	return Super::NativeOnPreviewMouseButtonDown(InGeometry, InMouseEvent);
}

void UControlsPanelWidget::HandleBindingsChanged()
{
	const UKeyBindingsSubsystem* Subsystem = KeyBindings.Get();
	if (Subsystem && Subsystem->IsCapturing())
	{
		// The panel reads the keys (see NativeOnPreviewKeyDown)
		SetKeyboardFocus();
	}
	else
	{
		LastCaptureRefusal = FText::GetEmpty();
	}

	for (const TObjectPtr<UKeyBindingRowWidget>& RowWidget : RowWidgets)
	{
		if (RowWidget)
		{
			RowWidget->RefreshRow();
		}
	}
	OnStateRefreshed();
}

void UControlsPanelWidget::HandleUIOpenChanged(FName Id, bool bIsOpen)
{
	if (Id != ControlsPanelSettingsUIId || bIsOpen) return;

	// Closing the menu abandons what was not saved
	if (UKeyBindingsSubsystem* Subsystem = KeyBindings.Get())
	{
		Subsystem->DiscardPending();
	}
}

void UControlsPanelWidget::BindSubsystem(UKeyBindingsSubsystem* InKeyBindings)
{
	if (UKeyBindingsSubsystem* Previous = KeyBindings.Get())
	{
		Previous->OnBindingsChanged.RemoveDynamic(this, &UControlsPanelWidget::HandleBindingsChanged);
	}

	KeyBindings = InKeyBindings;
	if (InKeyBindings)
	{
		InKeyBindings->OnBindingsChanged.AddDynamic(this, &UControlsPanelWidget::HandleBindingsChanged);
	}
}

bool UControlsPanelWidget::RelayCaptureKey(const FKey& Key)
{
	UKeyBindingsSubsystem* Subsystem = KeyBindings.Get();
	if (!Subsystem || !Subsystem->IsCapturing()) return false;

	FText Refusal;
	Subsystem->HandleCaptureKey(Key, Refusal);
	LastCaptureRefusal = Refusal;
	// After the refusal is stored: a refused key changes nothing in the subsystem, so nothing else notifies the Blueprint
	HandleBindingsChanged();
	return true;
}
