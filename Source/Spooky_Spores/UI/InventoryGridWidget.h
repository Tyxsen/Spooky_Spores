// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Inventory/BaseInventorySubsystem.h"
#include "UI/PlayerUIWidget.h"
#include "InventoryGridWidget.generated.h"

/**
 * Logic of the inventory grid (parent of WBP_InventoryGrid): reads the shared inventory slots and requests a refresh
 * at every change, even while the screen is closed. The Blueprint child only does the layout (SlotsPerRow, one cell per slot).
 */
UCLASS(Abstract)
class SPOOKY_SPORES_API UInventoryGridWidget : public UUserWidget, public IPlayerUIWidget
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	// IPlayerUIWidget: takes the inventory from the controller. Idempotent: unbinds from the previous inventory first.
	virtual void InitializeForPlayer_Implementation(APlayerController* Controller, APawn* Pawn) override;

	// Copies slot Index into OutSlot. False (OutSlot untouched) without inventory or on an invalid index.
	// An empty slot has Amount == 0 (its Type is meaningless).
	UFUNCTION(BlueprintCallable, BlueprintPure = false, Category = "Inventory|UI")
	bool GetSlotAt(int32 Index, FInventorySlot& OutSlot) const;

	// Number of slots of the inventory, 0 without inventory.
	UFUNCTION(BlueprintPure, Category = "Inventory|UI")
	int32 GetSlotCount() const;

	UFUNCTION(BlueprintPure, Category = "Inventory|UI")
	UBaseInventorySubsystem* GetInventory() const;

protected:
	// Rebinds after RemoveFromParent + AddToViewport (NativeDestruct unbinds)
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	// Redraw every cell from GetSlotAt (Amount == 0: empty cell).
	UFUNCTION(BlueprintImplementableEvent, Category = "Inventory|UI")
	void OnInventoryRefreshRequested();

private:
	UFUNCTION()
	void HandleResourceChanged(EResourceType Type, int32 NewCount);

	void UnbindFromInventory();

// -----------PROPERTIES-----------
public:
	// Layout hint for the Blueprint (cells per row).
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Inventory|UI", meta = (ClampMin = "1"))
	int32 SlotsPerRow = 9;

private:
	// Weak: the widget must not keep the world's inventory alive
	TWeakObjectPtr<UBaseInventorySubsystem> Inventory;
};
