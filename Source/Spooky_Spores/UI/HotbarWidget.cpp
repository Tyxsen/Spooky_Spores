// Fill out your copyright notice in the Description page of Project Settings.


#include "UI/HotbarWidget.h"

#include "Core/Controller/Spooky_SporesPlayerController.h"

void UHotbarWidget::InitializeForPlayer_Implementation(APlayerController* Controller, APawn*)
{
	// The hotbar comes from the controller (it survives pawn changes), never from the pawn
	UnbindFromHotbar();

	const ASpooky_SporesPlayerController* SpookyController = Cast<ASpooky_SporesPlayerController>(Controller);
	Hotbar = SpookyController ? SpookyController->GetHotbar() : nullptr;
	BindToHotbar();

	// Also without hotbar: the Blueprint then reads 0 slots and clears its cells
	OnHotbarRefreshRequested();
}

bool UHotbarWidget::GetSlotAt(int32 SlotIndex, FHotbarSlot& OutSlot) const
{
	const UHotbarSubsystem* CurrentHotbar = Hotbar.Get();
	return CurrentHotbar && CurrentHotbar->GetSlotAt(SlotIndex, OutSlot);
}

int32 UHotbarWidget::GetSlotCount() const
{
	const UHotbarSubsystem* CurrentHotbar = Hotbar.Get();
	return CurrentHotbar ? CurrentHotbar->GetSlotCount() : 0;
}

int32 UHotbarWidget::GetActiveSlot() const
{
	const UHotbarSubsystem* CurrentHotbar = Hotbar.Get();
	return CurrentHotbar ? CurrentHotbar->GetActiveSlot() : 0;
}

void UHotbarWidget::NativeConstruct()
{
	Super::NativeConstruct();

	// First construction usually happens before InitializeForPlayer: nothing to rebind yet
	if (Hotbar.IsValid())
	{
		BindToHotbar();
		OnHotbarRefreshRequested();
	}
}

void UHotbarWidget::NativeDestruct()
{
	UnbindFromHotbar();

	Super::NativeDestruct();
}

void UHotbarWidget::HandleHotbarChanged(int32)
{
	OnHotbarRefreshRequested();
}

void UHotbarWidget::HandleActiveSlotChanged(int32)
{
	OnHotbarRefreshRequested();
}

void UHotbarWidget::BindToHotbar()
{
	if (UHotbarSubsystem* CurrentHotbar = Hotbar.Get())
	{
		CurrentHotbar->OnHotbarChanged.AddUniqueDynamic(this, &UHotbarWidget::HandleHotbarChanged);
		CurrentHotbar->OnActiveSlotChanged.AddUniqueDynamic(this, &UHotbarWidget::HandleActiveSlotChanged);
	}
}

void UHotbarWidget::UnbindFromHotbar()
{
	// The hotbar may already be destroyed (world gone): nothing left to unbind from
	if (UHotbarSubsystem* CurrentHotbar = Hotbar.Get())
	{
		CurrentHotbar->OnHotbarChanged.RemoveDynamic(this, &UHotbarWidget::HandleHotbarChanged);
		CurrentHotbar->OnActiveSlotChanged.RemoveDynamic(this, &UHotbarWidget::HandleActiveSlotChanged);
	}
}
