// Fill out your copyright notice in the Description page of Project Settings.


#include "UI/BuildBarWidget.h"

#include "Core/Controller/Spooky_SporesPlayerController.h"
#include "Engine/World.h"
#include "Inventory/BaseInventorySubsystem.h"
#include "Inventory/HotbarSubsystem.h"

void UBuildBarWidget::InitializeForPlayer_Implementation(APlayerController* Controller, APawn*)
{
	// Everything comes from the controller (it survives pawn changes), never from the pawn
	UnbindFromPlayer();

	const ASpooky_SporesPlayerController* SpookyController = Cast<ASpooky_SporesPlayerController>(Controller);
	Placement = SpookyController ? SpookyController->GetBuildPlacement() : nullptr;
	Inventory = SpookyController ? SpookyController->GetBaseInventory() : nullptr;
	Hotbar = SpookyController ? SpookyController->GetHotbar() : nullptr;
	BindToPlayer();

	// Also without dependencies: the Blueprint then gets no slot and clears its cells
	Refresh();
	OnBuildModeChanged(GetBuildMode());
}

bool UBuildBarWidget::SelectBuilding(FName Id)
{
	UBuildPlacementComponent* CurrentPlacement = Placement.Get();
	return CurrentPlacement && CurrentPlacement->SelectEntry(Id);
}

void UBuildBarWidget::ToggleRepairMode()
{
	if (UBuildPlacementComponent* CurrentPlacement = Placement.Get())
	{
		CurrentPlacement->SetRepairMode(CurrentPlacement->GetMode() != EBuildMode::Repairing);
	}
}

EBuildMode UBuildBarWidget::GetBuildMode() const
{
	const UBuildPlacementComponent* CurrentPlacement = Placement.Get();
	return CurrentPlacement ? CurrentPlacement->GetMode() : EBuildMode::Browsing;
}

FName UBuildBarWidget::GetSelectedBuildingId() const
{
	const UBuildPlacementComponent* CurrentPlacement = Placement.Get();
	return CurrentPlacement ? CurrentPlacement->GetSelectedId() : NAME_None;
}

void UBuildBarWidget::NativeConstruct()
{
	Super::NativeConstruct();

	// First construction usually happens before InitializeForPlayer: nothing to rebind yet
	if (Placement.IsValid())
	{
		BindToPlayer();
		Refresh();
	}
}

void UBuildBarWidget::NativeDestruct()
{
	UnbindFromPlayer();

	Super::NativeDestruct();
}

void UBuildBarWidget::HandleResourceChanged(EResourceType, int32)
{
	Refresh();
}

void UBuildBarWidget::HandleHotbarChanged(int32)
{
	Refresh();
}

void UBuildBarWidget::HandleModeChanged(EBuildMode NewMode)
{
	OnBuildModeChanged(NewMode);
}

void UBuildBarWidget::HandleRepairHoverChanged(const FRepairView& View, bool bShown)
{
	OnRepairHoverChanged(View, bShown);
}

void UBuildBarWidget::BindToPlayer()
{
	if (UBuildPlacementComponent* CurrentPlacement = Placement.Get())
	{
		CurrentPlacement->OnModeChanged.AddUniqueDynamic(this, &UBuildBarWidget::HandleModeChanged);
		CurrentPlacement->OnRepairHoverChanged.AddUniqueDynamic(this, &UBuildBarWidget::HandleRepairHoverChanged);
	}
	if (UBaseInventorySubsystem* CurrentInventory = Inventory.Get())
	{
		CurrentInventory->OnResourceChanged.AddUniqueDynamic(this, &UBuildBarWidget::HandleResourceChanged);
	}
	if (UHotbarSubsystem* CurrentHotbar = Hotbar.Get())
	{
		CurrentHotbar->OnHotbarChanged.AddUniqueDynamic(this, &UBuildBarWidget::HandleHotbarChanged);
	}
}

void UBuildBarWidget::UnbindFromPlayer()
{
	// Any of them may already be destroyed (world gone): nothing left to unbind from
	if (UBuildPlacementComponent* CurrentPlacement = Placement.Get())
	{
		CurrentPlacement->OnModeChanged.RemoveDynamic(this, &UBuildBarWidget::HandleModeChanged);
		CurrentPlacement->OnRepairHoverChanged.RemoveDynamic(this, &UBuildBarWidget::HandleRepairHoverChanged);
	}
	if (UBaseInventorySubsystem* CurrentInventory = Inventory.Get())
	{
		CurrentInventory->OnResourceChanged.RemoveDynamic(this, &UBuildBarWidget::HandleResourceChanged);
	}
	if (UHotbarSubsystem* CurrentHotbar = Hotbar.Get())
	{
		CurrentHotbar->OnHotbarChanged.RemoveDynamic(this, &UBuildBarWidget::HandleHotbarChanged);
	}
}

void UBuildBarWidget::Refresh()
{
	// A level reload empties the stock while the world is dying: the Blueprint would recreate its slots there
	const UWorld* World = GetWorld();
	if (World && World->bIsTearingDown) return;

	const UBuildPlacementComponent* CurrentPlacement = Placement.Get();
	OnBarRefreshed(CurrentPlacement ? CurrentPlacement->GetBarViews() : TArray<FBuildingSlotView>());
}
