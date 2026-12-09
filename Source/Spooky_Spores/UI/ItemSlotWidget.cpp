// Fill out your copyright notice in the Description page of Project Settings.


#include "UI/ItemSlotWidget.h"

#include "Blueprint/DragDropOperation.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Core/Controller/Spooky_SporesPlayerController.h"
#include "Inventory/BaseInventorySubsystem.h"
#include "Inventory/InventoryCursorSubsystem.h"
#include "InputCoreTypes.h"
#include "Input/Events.h"
#include "UI/ItemDragDropOperation.h"
#include "UI/ItemDragVisualWidget.h"

FReply UItemSlotWidget::NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	const ASpooky_SporesPlayerController* SpookyController = Cast<ASpooky_SporesPlayerController>(GetOwningPlayer());
	UInventoryCursorSubsystem* InventoryCursor = FindInventoryCursor();

	if (InMouseEvent.GetEffectingButton() == EKeys::RightMouseButton)
	{
		// Handled even when refused: the click is on a cell, so it is not a "right click outside the slots" (throw) for the screen
		if (InventoryCursor)
		{
			InventoryCursor->RightClickSlot(Container, Index);
		}
		return FReply::Handled();
	}

	if (InMouseEvent.GetEffectingButton() != EKeys::LeftMouseButton)
	{
		return FReply::Unhandled();
	}

	// A held stack: the click puts it on this cell (no drag, there is nothing to pick up while the cursor is busy). Shift is ignored then.
	if (InventoryCursor && InventoryCursor->GetCursorStack().Kind != EHotbarItemKind::Empty)
	{
		InventoryCursor->LeftClickSlot(Container, Index);
		return FReply::Handled();
	}

	// Shift + click: the stack goes to the other container, no drag
	if (InMouseEvent.IsShiftDown())
	{
		if (UHotbarSubsystem* Hotbar = SpookyController ? SpookyController->GetHotbar() : nullptr)
		{
			Hotbar->TryQuickMove(Container, Index);
		}
		return FReply::Handled();
	}

	// Nothing to drag from an empty cell: the click is left unhandled
	FHotbarSlot Content;
	if (!ReadContent(Content) || Content.Kind == EHotbarItemKind::Empty)
	{
		return FReply::Unhandled();
	}

	return UWidgetBlueprintLibrary::DetectDragIfPressed(InMouseEvent, this, EKeys::LeftMouseButton).NativeReply;
}

void UItemSlotWidget::NativeOnMouseEnter(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	Super::NativeOnMouseEnter(InGeometry, InMouseEvent);

	if (UInventoryCursorSubsystem* InventoryCursor = FindInventoryCursor())
	{
		InventoryCursor->SetHoveredSlot(Container, Index);
	}
}

void UItemSlotWidget::NativeOnMouseLeave(const FPointerEvent& InMouseEvent)
{
	Super::NativeOnMouseLeave(InMouseEvent);

	if (UInventoryCursorSubsystem* InventoryCursor = FindInventoryCursor())
	{
		InventoryCursor->ClearHoveredSlot(Container, Index);
	}
}

UInventoryCursorSubsystem* UItemSlotWidget::FindInventoryCursor() const
{
	const ASpooky_SporesPlayerController* SpookyController = Cast<ASpooky_SporesPlayerController>(GetOwningPlayer());
	return SpookyController ? SpookyController->GetInventoryCursor() : nullptr;
}

void UItemSlotWidget::NativeOnDragDetected(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent, UDragDropOperation*& OutOperation)
{
	// Same check as the mouse down: no operation for an empty cell
	FHotbarSlot Content;
	if (!ReadContent(Content) || Content.Kind == EHotbarItemKind::Empty) return;

	UItemDragDropOperation* Operation = NewObject<UItemDragDropOperation>(this);
	Operation->Container = Container;
	Operation->Index = Index;

	// The cell itself stays in place: only this visual follows the mouse
	if (UItemDragVisualWidget* Visual = CreateDragVisual())
	{
		Visual->SetDraggedContent(Content.Type, Content.Amount, Content.Kind == EHotbarItemKind::Remote);
		Operation->DefaultDragVisual = Visual;
	}
	OutOperation = Operation;
}

UItemDragVisualWidget* UItemSlotWidget::CreateDragVisual()
{
	APlayerController* OwningController = GetOwningPlayer();
	if (!DragVisualClass || !OwningController) return nullptr;

	return CreateWidget<UItemDragVisualWidget>(OwningController, DragVisualClass);
}

bool UItemSlotWidget::NativeOnDrop(const FGeometry& InGeometry, const FDragDropEvent& InDragDropEvent, UDragDropOperation* InOperation)
{
	const UItemDragDropOperation* ItemOperation = Cast<UItemDragDropOperation>(InOperation);
	if (!ItemOperation) return false;

	// The hotbar comes from the controller (the widget receives it, it does not search the world)
	const ASpooky_SporesPlayerController* SpookyController = Cast<ASpooky_SporesPlayerController>(GetOwningPlayer());
	UHotbarSubsystem* Hotbar = SpookyController ? SpookyController->GetHotbar() : nullptr;
	if (!Hotbar) return false;

	// A refusal is silent: the dragged item simply stays where it is
	Hotbar->TryTransfer(ItemOperation->Container, ItemOperation->Index, Container, Index);
	return true;
}

bool UItemSlotWidget::ReadContent(FHotbarSlot& OutContent) const
{
	const ASpooky_SporesPlayerController* SpookyController = Cast<ASpooky_SporesPlayerController>(GetOwningPlayer());
	if (!SpookyController) return false;

	if (Container == EItemContainer::Hotbar)
	{
		const UHotbarSubsystem* Hotbar = SpookyController->GetHotbar();
		return Hotbar && Hotbar->GetSlotAt(Index, OutContent);
	}

	const UBaseInventorySubsystem* Inventory = SpookyController->GetBaseInventory();
	if (!Inventory) return false;

	const TArray<FInventorySlot>& InventorySlots = Inventory->GetSlots();
	if (!InventorySlots.IsValidIndex(Index)) return false;

	// An empty inventory slot has Amount == 0 (its Type is meaningless)
	const FInventorySlot& InventorySlot = InventorySlots[Index];
	OutContent = FHotbarSlot();
	if (InventorySlot.Amount > 0)
	{
		OutContent.Kind = EHotbarItemKind::Resource;
		OutContent.Type = InventorySlot.Type;
		OutContent.Amount = InventorySlot.Amount;
	}
	return true;
}
