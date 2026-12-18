// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Inventory/HotbarSubsystem.h"
#include "UI/PlayerUIWidget.h"
#include "HotbarWidget.generated.h"

/**
 * Logic of the hotbar (parent of WBP_Hotbar): reads the player's hotbar and requests a refresh at every content change
 * and every active slot change, even while hidden. The Blueprint child only does the layout (one UItemSlotWidget per slot,
 * Container = Hotbar) and the highlight of the active slot (read with GetActiveSlot).
 * Used both in the HUD (UIEntries) and as a row of the inventory screen.
 */
UCLASS(Abstract)
class SPOOKY_SPORES_API UHotbarWidget : public UUserWidget, public IPlayerUIWidget
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	// IPlayerUIWidget: takes the hotbar from the controller. Idempotent: unbinds from the previous hotbar first.
	virtual void InitializeForPlayer_Implementation(APlayerController* Controller, APawn* Pawn) override;

	// Copies slot Index into OutSlot. False (OutSlot untouched) without hotbar or on an invalid index.
	UFUNCTION(BlueprintCallable, BlueprintPure = false, Category = "Hotbar|UI")
	bool GetSlotAt(int32 SlotIndex, FHotbarSlot& OutSlot) const;

	// Number of slots of the hotbar, 0 without hotbar.
	UFUNCTION(BlueprintPure, Category = "Hotbar|UI")
	int32 GetSlotCount() const;

	// Selected slot, 0 without hotbar.
	UFUNCTION(BlueprintPure, Category = "Hotbar|UI")
	int32 GetActiveSlot() const;

protected:
	// Rebinds after RemoveFromParent + AddToViewport (NativeDestruct unbinds)
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	// Redraw every cell from GetSlotAt and the highlight from GetActiveSlot.
	UFUNCTION(BlueprintImplementableEvent, Category = "Hotbar|UI")
	void OnHotbarRefreshRequested();

private:
	UFUNCTION()
	void HandleHotbarChanged(int32 SlotIndex);

	UFUNCTION()
	void HandleActiveSlotChanged(int32 NewIndex);

	void BindToHotbar();
	void UnbindFromHotbar();

// -----------PROPERTIES-----------
private:
	// Weak: the widget must not keep the world's hotbar alive
	TWeakObjectPtr<UHotbarSubsystem> Hotbar;
};
