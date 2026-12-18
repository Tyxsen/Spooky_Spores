// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Inventory/HotbarSubsystem.h"
#include "UI/PlayerUIWidget.h"
#include "InventoryScreenWidget.generated.h"

class ASpooky_SporesPlayerController;
class UHotbarWidget;
class UInputContextDefinition;
class UInventoryCursorSubsystem;
class UInventoryGridWidget;
class UItemDragVisualWidget;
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
 * Pushes the input context of the current tab (TabContexts) on the controller's stack while the screen is visible.
 * Owns the look of the stack held at the cursor (UInventoryCursorSubsystem): a drag visual that follows the mouse while the stack is not empty.
 * Closing the screen gives the held stack back (ReturnCursorStack). A right click outside any slot throws 1 of the held stack.
 * The Blueprint child must make its root or background hit-testable, otherwise that right click never reaches the screen.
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
	// Also pushes (visible) or pops (Collapsed / Hidden) the context of the current tab.
	virtual void SetVisibility(ESlateVisibility InVisibility) override;

	// Changes the current tab. Fires OnTabChanged only if the tab actually changes. Screen visible: swaps the tab input context.
	UFUNCTION(BlueprintCallable, Category = "Inventory|UI")
	void SelectTab(EInventoryTab Tab);

	UFUNCTION(BlueprintPure, Category = "Inventory|UI")
	EInventoryTab GetSelectedTab() const;

protected:
	// Show the page of NewTab (the current tab is kept between two openings).
	UFUNCTION(BlueprintImplementableEvent, Category = "Inventory|UI")
	void OnTabChanged(EInventoryTab NewTab);

	// Keeps the cursor visual in sync with the held stack: shown (not hit-testable) on the mouse while the stack is not empty, hidden otherwise.
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

	// Right button: throws 1 of the held stack (a click on a cell never gets here: the cell handles it).
	virtual FReply NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;

	// The cursor visual leaves the screen with this widget.
	virtual void NativeDestruct() override;

	// Creates the cursor visual (CursorVisualClass, owned by the owning player, added to the player screen, collapsed). Nullptr without class
	// or without owning player. Virtual only so a test can provide a visual without a LocalPlayer (CreateWidget fails for a non-local
	// controller): test seam, same reason as UItemSlotWidget::CreateDragVisual.
	virtual UItemDragVisualWidget* CreateCursorVisual();

private:

	// The inventory cursor, taken from the controller received by InitializeForPlayer. Nullptr before that.
	UInventoryCursorSubsystem* FindInventoryCursor() const;

	void UpdateCursorVisual();

	void HideCursorVisual();

	// Pushes the context of the current tab if the controller is known and none is pushed yet
	void PushTabContext();

	// Pops the context this screen pushed, if any
	void PopTabContext();

// -----------PROPERTIES-----------
public:
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional))
	TObjectPtr<UInventoryGridWidget> InventoryTab;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional))
	TObjectPtr<UServantTaskMenuWidget> ServantsTab;

	// Hotbar row: the screen covers the HUD hotbar and is the drop target to move items to it.
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional))
	TObjectPtr<UHotbarWidget> HotbarRow;

	// Input context of each tab (a missing tab has none).
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Inventory|UI")
	TMap<EInventoryTab, TObjectPtr<UInputContextDefinition>> TabContexts;

	// Widget that follows the mouse while a stack is held (same class as the drag visual: it shows type and amount). None: no visual.
	UPROPERTY(EditAnywhere, Category = "Inventory|UI")
	TSubclassOf<UItemDragVisualWidget> CursorVisualClass = nullptr;

	// Layer of the cursor visual on the player screen: above the screen itself.
	UPROPERTY(EditAnywhere, Category = "Inventory|UI")
	int32 CursorVisualZOrder = 100;

private:

	// Created at the first tick that needs it, then kept (collapsed when nothing is held).
	UPROPERTY(Transient)
	TObjectPtr<UItemDragVisualWidget> CursorVisual = nullptr;

	// What the cursor visual shows right now (SetDraggedContent is only called when it changes)
	bool bCursorVisualHasContent = false;
	EResourceType ShownCursorType = EResourceType::Seed;
	int32 ShownCursorAmount = 0;

	// Controller received by InitializeForPlayer (owns the input context stack)
	TWeakObjectPtr<ASpooky_SporesPlayerController> OwnerController;

	// Tab context currently pushed by this screen
	UPROPERTY(Transient)
	TObjectPtr<UInputContextDefinition> PushedTabContext = nullptr;

	UPROPERTY(VisibleInstanceOnly, Category = "Inventory|UI", meta = (AllowPrivateAccess = "true"))
	EInventoryTab SelectedTab = EInventoryTab::Inventory;
};
