// Fill out your copyright notice in the Description page of Project Settings.


#include "UI/InventoryScreenWidget.h"

#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "Servants/ServantTaskMenuWidget.h"
#include "UI/HotbarWidget.h"
#include "UI/InventoryGridWidget.h"

void UInventoryScreenWidget::InitializeForPlayer_Implementation(APlayerController* Controller, APawn* Pawn)
{
	// Tabs are optional (BindWidgetOptional): a missing one is skipped
	if (InventoryTab)
	{
		IPlayerUIWidget::Execute_InitializeForPlayer(InventoryTab, Controller, Pawn);
	}
	if (ServantsTab)
	{
		IPlayerUIWidget::Execute_InitializeForPlayer(ServantsTab, Controller, Pawn);
	}
	if (HotbarRow)
	{
		IPlayerUIWidget::Execute_InitializeForPlayer(HotbarRow, Controller, Pawn);
	}
}

void UInventoryScreenWidget::SetVisibility(ESlateVisibility InVisibility)
{
	Super::SetVisibility(InVisibility);

	// The controller closes the screen through SetVisibility(Collapsed). Nothing to do for a visible state,
	// nor in a tearing-down world (level reload: the drag dies with it).
	const bool bIsClosing = InVisibility == ESlateVisibility::Collapsed || InVisibility == ESlateVisibility::Hidden;
	const UWorld* World = GetWorld();
	if (!bIsClosing || (World && World->bIsTearingDown)) return;

	if (FSlateApplication::IsInitialized() && FSlateApplication::Get().IsDragDropping())
	{
		FSlateApplication::Get().CancelDragDrop();
	}
}

void UInventoryScreenWidget::SelectTab(EInventoryTab Tab)
{
	if (SelectedTab == Tab) return;

	SelectedTab = Tab;
	OnTabChanged(Tab);
}

EInventoryTab UInventoryScreenWidget::GetSelectedTab() const
{
	return SelectedTab;
}
