// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "InputCoreTypes.h"
#include "UI/PlayerUIWidget.h"
#include "ControlsPanelWidget.generated.h"

class ASpooky_SporesPlayerController;
class UKeyBindingRowWidget;
class UKeyBindingsSubsystem;

/**
 * Logic of the "Controls" tab of the settings menu (parent of WBP_ControlsPanel): creates one row widget per row of the key
 * bindings subsystem, refreshes them at every change, and relays the keys pressed during a capture to the subsystem.
 * The Blueprint child only does the layout (OnRowsRebuilt, OnStateRefreshed) and the fixed Save button (CanSave, SaveAndApply
 * of the subsystem). Closing the menu or destroying the panel ends the capture and drops the pending keys.
 * Needs bIsFocusable: the capture takes the keyboard focus.
 */
UCLASS(Abstract)
class SPOOKY_SPORES_API UControlsPanelWidget : public UUserWidget, public IPlayerUIWidget
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:

	// IPlayerUIWidget: gets the key bindings subsystem (game instance) from the controller, listens to it and to the controller
	// (menu closing), then rebuilds the rows. Idempotent: called again at every possession, it never adds a second listener.
	virtual void InitializeForPlayer_Implementation(APlayerController* Controller, APawn* Pawn) override;

	// Test seam: injects the subsystem without a controller, listens to it and rebuilds the rows.
	void SetupForTest(UKeyBindingsSubsystem* InKeyBindings);

	// Recreates one row widget per row of the subsystem, then fires OnRowsRebuilt
	UFUNCTION(BlueprintCallable, Category = "KeyBindings|UI")
	void RebuildRows();

	// Ends the capture in progress (the settings menu calls it when the tab changes)
	UFUNCTION(BlueprintCallable, Category = "KeyBindings|UI")
	void CancelCapture();

	// The reason the last captured key was refused (empty if the last key was accepted or no capture ran)
	UFUNCTION(BlueprintPure, Category = "KeyBindings|UI")
	FText GetLastCaptureRefusal() const;

	const TArray<TObjectPtr<UKeyBindingRowWidget>>& GetRowWidgets() const;

protected:

	// Creates the widget of a row (nullptr without RowClass). Test seam: CreateWidget is null in a test world.
	virtual UKeyBindingRowWidget* CreateRowWidget();

	virtual void NativeDestruct() override;

	// During a capture: every key goes to the subsystem and is handled (nothing else reacts to it)
	virtual FReply NativeOnPreviewKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;

	// During a capture: every mouse button goes to the subsystem and is handled
	virtual FReply NativeOnPreviewMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;

	// Lay out the freshly created rows (section titles, scroll box)
	UFUNCTION(BlueprintImplementableEvent, Category = "KeyBindings|UI")
	void OnRowsRebuilt(const TArray<UKeyBindingRowWidget*>& Rows);

	// The pending keys, the capture, the conflicts or the last refusal changed (counter, Save button, banner)
	UFUNCTION(BlueprintImplementableEvent, Category = "KeyBindings|UI")
	void OnStateRefreshed();

private:

	UFUNCTION()
	void HandleBindingsChanged();

	UFUNCTION()
	void HandleUIOpenChanged(FName Id, bool bIsOpen);

	// Listens to this subsystem instead of the previous one
	void BindSubsystem(UKeyBindingsSubsystem* InKeyBindings);

	// Relays a key of the capture. True if a capture was running (the event is then handled).
	bool RelayCaptureKey(const FKey& Key);

// -----------PROPERTIES-----------
protected:

	// Row widget class (WBP_KeyBindingRow)
	UPROPERTY(EditAnywhere, Category = "KeyBindings|UI")
	TSubclassOf<UKeyBindingRowWidget> RowClass = nullptr;

private:

	UPROPERTY()
	TArray<TObjectPtr<UKeyBindingRowWidget>> RowWidgets;

	// Weak: the widget must not keep a game instance or a controller alive
	TWeakObjectPtr<UKeyBindingsSubsystem> KeyBindings;
	TWeakObjectPtr<ASpooky_SporesPlayerController> OwnerController;

	FText LastCaptureRefusal;
};
