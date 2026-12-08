// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Inventory/HotbarSubsystem.h"
#include "ItemSlotWidget.generated.h"

class UItemDragVisualWidget;

/**
 * One item cell (parent of WBP_InventorySlot), in the inventory grid or in the hotbar: knows its container and index,
 * starts a drag with the left mouse button and moves the dragged stack onto itself at drop time (UHotbarSubsystem::TryTransfer).
 * An empty cell starts no drag (what moves is its content, not the cell).
 * The Blueprint child only does the look. It must not be focusable (a focusable cell would eat the Tab key that closes the screen).
 */
UCLASS(Abstract)
class SPOOKY_SPORES_API UItemSlotWidget : public UUserWidget
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
protected:
	// Left button only: any other button does not start a drag.
	virtual FReply NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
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
