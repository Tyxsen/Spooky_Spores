// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Building/BuildPlacementComponent.h"
#include "Building/BuildingSubsystem.h"
#include "Resources/ResourceTypes.h"
#include "UI/PlayerUIWidget.h"
#include "BuildBarWidget.generated.h"

class UBaseInventorySubsystem;
class UHotbarSubsystem;

/**
 * Logic of the construction bar (parent of WBP_BuildBar): one slot per catalog entry, shown in the management view.
 * It takes the placement component, the inventory and the hotbar from the controller, asks the Blueprint to redraw the slots at
 * every change of the player's stock (the slot shows the cost, what is owned and what is missing) and tells it when the
 * mode changes (the Blueprint hides the bar while placing and shows the banner). The Blueprint child only does the layout.
 * A click on a slot must call SelectBuilding from a non focusable Button (its OnClicked): Slate then handles the click, so the
 * placement input of the left button does not also fire.
 */
UCLASS(Abstract)
class SPOOKY_SPORES_API UBuildBarWidget : public UUserWidget, public IPlayerUIWidget
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	// IPlayerUIWidget: takes the dependencies from the controller. Idempotent: unbinds from the previous ones first.
	virtual void InitializeForPlayer_Implementation(APlayerController* Controller, APawn* Pawn) override;

	// A slot was clicked: starts the placement of this entry. False if it is refused (unknown id, view not open).
	UFUNCTION(BlueprintCallable, Category = "Building|UI")
	bool SelectBuilding(FName Id);

	// The "Repair mode" button (non focusable UMG Button, OnClicked): toggles Browsing <-> Repairing. No Input Action: a UI click.
	UFUNCTION(BlueprintCallable, Category = "Building|UI")
	void ToggleRepairMode();

	UFUNCTION(BlueprintPure, Category = "Building|UI")
	EBuildMode GetBuildMode() const;

	// Id of the entry being placed (the banner shows its cost), NAME_None while browsing.
	UFUNCTION(BlueprintPure, Category = "Building|UI")
	FName GetSelectedBuildingId() const;

	// Banner text of a refusal: one distinct text per refusal the ghost can show, empty for None and NotEnoughResources.
	UFUNCTION(BlueprintPure, Category = "Building|UI")
	FText GetRefusalText(EBuildRefusal Refusal) const;

	// "<key>: demolish" with the committed key of the BuildDemolish row (follows the remapping). Empty outside Browsing, without
	// key bindings, or when the row has no key with a display name.
	UFUNCTION(BlueprintPure, Category = "Building|UI")
	FText GetDemolishHint() const;

protected:
	// Rebinds after RemoveFromParent + AddToViewport (NativeDestruct unbinds)
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	// Redraw every slot (and the banner) from these views, one per catalog entry. Called at every change of the player's stock.
	// Not called while the world is being torn down (the slots would be recreated in a dying world).
	UFUNCTION(BlueprintImplementableEvent, Category = "Building|UI")
	void OnBarRefreshed(const TArray<FBuildingSlotView>& Views);

	// Repair mode: the building under the cursor changed. bShown true: fill the tooltip from View (name, health, cost with owned and
	// missing amounts, intact or not affordable states) and show it; false: hide it. Called at every hover change (and when leaving
	// the mode): it must not create widgets.
	UFUNCTION(BlueprintImplementableEvent, Category = "Building|UI")
	void OnRepairHoverChanged(const FRepairView& View, bool bShown);

	// Browsing: show the bar. Placing: hide it and show the banner. Repairing: show the repair legend.
	UFUNCTION(BlueprintImplementableEvent, Category = "Building|UI")
	void OnBuildModeChanged(EBuildMode NewMode);

	// Placing: the reason why the ghost is refused changed (None = placeable). The Blueprint shows GetRefusalText(Refusal) in the banner,
	// in Placing only. Called at every change: it must not create widgets.
	UFUNCTION(BlueprintImplementableEvent, Category = "Building|UI")
	void OnGhostRefusalChanged(EBuildRefusal Refusal);

private:
	UFUNCTION()
	void HandleGhostRefusalChanged(EBuildRefusal Refusal);

	UFUNCTION()
	void HandleResourceChanged(EResourceType Type, int32 NewCount);

	UFUNCTION()
	void HandleHotbarChanged(int32 SlotIndex);

	UFUNCTION()
	void HandleModeChanged(EBuildMode NewMode);

	UFUNCTION()
	void HandleRepairHoverChanged(const FRepairView& View, bool bShown);

	void BindToPlayer();
	void UnbindFromPlayer();

	void Refresh();

// -----------PROPERTIES-----------
private:
	// Weak: the widget must not keep these alive
	TWeakObjectPtr<UBuildPlacementComponent> Placement;
	TWeakObjectPtr<UBaseInventorySubsystem> Inventory;
	TWeakObjectPtr<UHotbarSubsystem> Hotbar;
};
