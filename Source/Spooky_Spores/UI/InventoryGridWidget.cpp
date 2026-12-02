// Fill out your copyright notice in the Description page of Project Settings.


#include "UI/InventoryGridWidget.h"

#include "Core/Controller/Spooky_SporesPlayerController.h"

void UInventoryGridWidget::InitializeForPlayer_Implementation(APlayerController* Controller, APawn*)
{
	// The inventory comes from the controller (it survives pawn changes), never from the pawn
	UnbindFromInventory();

	const ASpooky_SporesPlayerController* SpookyController = Cast<ASpooky_SporesPlayerController>(Controller);
	Inventory = SpookyController ? SpookyController->GetBaseInventory() : nullptr;

	if (UBaseInventorySubsystem* NewInventory = Inventory.Get())
	{
		NewInventory->OnResourceChanged.AddUniqueDynamic(this, &UInventoryGridWidget::HandleResourceChanged);
	}

	// Also without inventory: the Blueprint then reads 0 slots and clears its cells
	OnInventoryRefreshRequested();
}

bool UInventoryGridWidget::GetSlotAt(int32 Index, FInventorySlot& OutSlot) const
{
	const UBaseInventorySubsystem* CurrentInventory = Inventory.Get();
	if (!CurrentInventory) return false;

	const TArray<FInventorySlot>& Slots = CurrentInventory->GetSlots();
	if (!Slots.IsValidIndex(Index)) return false;

	OutSlot = Slots[Index];
	return true;
}

int32 UInventoryGridWidget::GetSlotCount() const
{
	const UBaseInventorySubsystem* CurrentInventory = Inventory.Get();
	return CurrentInventory ? CurrentInventory->GetSlotCount() : 0;
}

UBaseInventorySubsystem* UInventoryGridWidget::GetInventory() const
{
	return Inventory.Get();
}

void UInventoryGridWidget::NativeConstruct()
{
	Super::NativeConstruct();

	// First construction usually happens before InitializeForPlayer: nothing to rebind yet
	if (UBaseInventorySubsystem* CurrentInventory = Inventory.Get())
	{
		CurrentInventory->OnResourceChanged.AddUniqueDynamic(this, &UInventoryGridWidget::HandleResourceChanged);
		OnInventoryRefreshRequested();
	}
}

void UInventoryGridWidget::NativeDestruct()
{
	UnbindFromInventory();

	Super::NativeDestruct();
}

void UInventoryGridWidget::HandleResourceChanged(EResourceType, int32)
{
	OnInventoryRefreshRequested();
}

void UInventoryGridWidget::UnbindFromInventory()
{
	// The inventory may already be destroyed (world gone): nothing left to unbind from
	if (UBaseInventorySubsystem* CurrentInventory = Inventory.Get())
	{
		CurrentInventory->OnResourceChanged.RemoveDynamic(this, &UInventoryGridWidget::HandleResourceChanged);
	}
}
