// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Inventory/HotbarSubsystem.h"
#include "ItemSlotWidget.generated.h"

class UInventoryCursorSubsystem;
class UItemDragVisualWidget;

/**
 * One item cell (parent of WBP_InventorySlot), in the inventory grid or in the hotbar: knows its container and index,
 * starts a drag with the left mouse button and moves the dragged stack onto itself at drop time (UHotbarSubsystem::TryTransfer).
 * An empty cell starts no drag (what moves is its content, not the cell).
 * Also reports itself as the hovered slot to UInventoryCursorSubsystem, and forwards the clicks to it:
 * right click, left click while a stack is held at the cursor, Shift + left click (quick move to the other container).
 * The Blueprint child only does the look. It must not be focusable (a focusable cell would eat the Tab key that closes the screen).
 */
UCLASS(Abstract)
class SPOOKY_SPORES_API UItemSlotWidget : public UUserWidget
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
protected:
	// Right button: always handled here (a refused click must not reach the screen, which throws on a right click outside a slot).
	// Left button: with a held stack, puts it on the cell; with Shift, quick move; otherwise starts a drag (not from an empty cell).
	virtual FReply NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;

	// The cell becomes (mouse enter) or stops being (mouse leave) the hovered slot of the inventory cursor.
	virtual void NativeOnMouseEnter(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual void NativeOnMouseLeave(const FPointerEvent& InMouseEvent) override;
	virtual void NativeOnDragDetected(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent, UDragDropOperation*& OutOperation) override;

	// True if the operation is an item drag (whatever the result of the transfer, which may be refused). Other operations are ignored.
	virtual bool NativeOnDrop(const FGeometry& InGeometry, const FDragDropEvent& InDragDropEvent, UDragDropOperation* InOperation) override;

	// Creates the drag visual (DragVisualClass, owned by the owning player). Nullptr without class or without owning player.
	// Virtual only so a test can provide a visual without a LocalPlayer (CreateWidget fails for a non-local controller): test seam,
	// same reason as ASpooky_SporesPlayerController::CreateUIWidget.
	virtual UItemDragVisualWidget* CreateDragVisual();

private:
	// Reads what the cell holds right now (inventory slot or hotbar slot). False without controller / container or on an invalid index.
	// Out.Kind is Empty for an empty cell.
	bool ReadContent(FHotbarSlot& OutContent) const;

	// The inventory cursor, taken from the owning controller (the cell receives it, it does not search the world). Nullptr without controller.
	UInventoryCursorSubsystem* FindInventoryCursor() const;

// -----------PROPERTIES-----------
public:
	// Set by the Blueprint that creates the cell (Expose on Spawn).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Inventory|UI", meta = (ExposeOnSpawn = "true"))
	EItemContainer Container = EItemContainer::Inventory;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Inventory|UI", meta = (ExposeOnSpawn = "true"))
	int32 Index = 0;

	// Widget that follows the mouse during a drag (shows the dragged content). None: no visual.
	UPROPERTY(EditAnywhere, Category = "Inventory|UI")
	TSubclassOf<UItemDragVisualWidget> DragVisualClass = nullptr;
};
