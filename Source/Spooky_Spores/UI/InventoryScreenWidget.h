// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "UI/PlayerUIWidget.h"
#include "InventoryScreenWidget.generated.h"

class UHotbarWidget;
class UInventoryGridWidget;
class UServantTaskMenuWidget;

UENUM(BlueprintType)
enum class EInventoryTab : uint8
{
	Inventory,
	Servants
};

/**
 * Logic of the inventory screen (parent of WBP_InventoryScreen): holds the current tab and forwards the player
 * dependencies to both tabs (the controller only initializes the root widget).
 * The Blueprint child only does the layout (WidgetSwitcher + buttons calling SelectTab).
 */
UCLASS(Abstract)
class SPOOKY_SPORES_API UInventoryScreenWidget : public UUserWidget, public IPlayerUIWidget
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	// IPlayerUIWidget: forwards the call to the tabs that implement it.
	virtual void InitializeForPlayer_Implementation(APlayerController* Controller, APawn* Pawn) override;

	// Closing the screen (any hidden state) cancels a drag in progress: nothing is moved before the drop, so the item stays in place.
	virtual void SetVisibility(ESlateVisibility InVisibility) override;

	// Changes the current tab. Fires OnTabChanged only if the tab actually changes.
	UFUNCTION(BlueprintCallable, Category = "Inventory|UI")
	void SelectTab(EInventoryTab Tab);

	UFUNCTION(BlueprintPure, Category = "Inventory|UI")
	EInventoryTab GetSelectedTab() const;

protected:
	// Show the page of NewTab (the current tab is kept between two openings).
	UFUNCTION(BlueprintImplementableEvent, Category = "Inventory|UI")
	void OnTabChanged(EInventoryTab NewTab);

// -----------PROPERTIES-----------
public:
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional))
	TObjectPtr<UInventoryGridWidget> InventoryTab;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional))
	TObjectPtr<UServantTaskMenuWidget> ServantsTab;

	// Hotbar row: the screen covers the HUD hotbar and is the drop target to move items to it.
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional))
	TObjectPtr<UHotbarWidget> HotbarRow;

private:
	UPROPERTY(VisibleInstanceOnly, Category = "Inventory|UI", meta = (AllowPrivateAccess = "true"))
	EInventoryTab SelectedTab = EInventoryTab::Inventory;
};
