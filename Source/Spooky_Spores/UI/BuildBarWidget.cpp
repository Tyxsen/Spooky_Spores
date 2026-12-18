// Fill out your copyright notice in the Description page of Project Settings.


#include "UI/BuildBarWidget.h"

#include "Core/Controller/Spooky_SporesPlayerController.h"
#include "Engine/GameInstance.h"
#include "InputCoreTypes.h"
#include "Engine/World.h"
#include "Inventory/BaseInventorySubsystem.h"
#include "Inventory/HotbarSubsystem.h"
#include "KeyBindings/KeyBindingsSubsystem.h"

namespace
{
	// Row of DA_KeyBindingCatalog for the demolish key (its id is written in the key bindings file: never renamed).
	const FName BuildBarDemolishRowId(TEXT("BuildDemolish"));
}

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

FText UBuildBarWidget::GetRefusalText(EBuildRefusal Refusal) const
{
	switch (Refusal)
	{
	case EBuildRefusal::OnLockedPath:
		return NSLOCTEXT("BuildBar", "RefusalLockedPath", "Chemin verrouill\u00e9");
	case EBuildRefusal::OutOfZone:
		return NSLOCTEXT("BuildBar", "RefusalOutOfZone", "Hors zone");
	case EBuildRefusal::Occupied:
		return NSLOCTEXT("BuildBar", "RefusalOccupied", "Case occup\u00e9e");
	case EBuildRefusal::BlockedByActor:
		return NSLOCTEXT("BuildBar", "RefusalBlocked", "Quelque chose bloque");
	case EBuildRefusal::TooSteep:
		return NSLOCTEXT("BuildBar", "RefusalTooSteep", "Terrain trop pentu");
	default:
		// None, NotEnoughResources (the cost has its own display)
		return FText::GetEmpty();
	}
}

FText UBuildBarWidget::GetDemolishHint() const
{
	if (GetBuildMode() != EBuildMode::Browsing) return FText::GetEmpty();

	const UWorld* World = GetWorld();
	const UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
	const UKeyBindingsSubsystem* KeyBindings = GameInstance ? GameInstance->GetSubsystem<UKeyBindingsSubsystem>() : nullptr;
	if (!KeyBindings) return FText::GetEmpty();

	const FKey Key = KeyBindings->GetCommittedKey(BuildBarDemolishRowId);
	const FText KeyName = Key.IsValid() ? Key.GetDisplayName() : FText::GetEmpty();
	if (KeyName.IsEmpty()) return FText::GetEmpty();

	return FText::Format(NSLOCTEXT("BuildBar", "DemolishHint", "{0} : d\u00e9molir"), KeyName);
}

void UBuildBarWidget::HandleGhostRefusalChanged(EBuildRefusal Refusal)
{
	OnGhostRefusalChanged(Refusal);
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
		CurrentPlacement->OnGhostRefusalChanged.AddUniqueDynamic(this, &UBuildBarWidget::HandleGhostRefusalChanged);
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
		CurrentPlacement->OnGhostRefusalChanged.RemoveDynamic(this, &UBuildBarWidget::HandleGhostRefusalChanged);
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
