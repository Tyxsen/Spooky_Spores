// Fill out your copyright notice in the Description page of Project Settings.


#include "UI/InventoryScreenWidget.h"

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
