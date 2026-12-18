// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Settings/SettingsCatalog.h"
#include "UI/PlayerUIWidget.h"
#include "SettingsMenuWidget.generated.h"

class UControlsPanelWidget;
class UPanelWidget;
class USaveSlotsPanelWidget;
class USettingRowWidget;
class USettingsSubsystem;

UENUM(BlueprintType)
enum class ESettingsTab : uint8
{
	Settings,
	Saves,
	Controls
};

/**
 * Settings menu (parent of WBP_SettingsMenu): one row per valid definition of the settings subsystem, and a second tab
 * for the save slots and a third one for the key bindings. Generic: a new setting appears here without any change. The Blueprint child only provides RowsContainer,
 * the row class of each setting type and the layout of the tabs (WidgetSwitcher + buttons calling SelectTab).
 */
UCLASS(Abstract)
class SPOOKY_SPORES_API USettingsMenuWidget : public UUserWidget, public IPlayerUIWidget
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:

	// IPlayerUIWidget: gets the subsystem from the controller's game instance, then rebuilds the rows (idempotent)
	virtual void InitializeForPlayer_Implementation(APlayerController* Controller, APawn* Pawn) override;

	// Changes the current tab. Fires OnTabChanged only if the tab actually changes; a real change also drops the pending confirmation of the Saves panel and ends the capture of the Controls panel; selecting Saves refreshes it.
	UFUNCTION(BlueprintCallable, Category = "Settings|UI")
	void SelectTab(ESettingsTab Tab);

	UFUNCTION(BlueprintPure, Category = "Settings|UI")
	ESettingsTab GetSelectedTab() const;

protected:
	// Show the page of NewTab (the current tab is kept between two openings).
	UFUNCTION(BlueprintImplementableEvent, Category = "Settings|UI")
	void OnTabChanged(ESettingsTab NewTab);

private:

	// Empties RowsContainer and recreates one row per definition. A type without row class skips only its row.
	void RebuildRows(USettingsSubsystem* Subsystem);

	void ClearRows();

// -----------PROPERTIES-----------
protected:

	// Row widget class used for each setting type
	UPROPERTY(EditAnywhere, Category = "Settings")
	TMap<ESettingType, TSubclassOf<USettingRowWidget>> RowClasses;

public:

	// Optional: a menu without a Saves tab keeps working (only the settings rows)
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional))
	TObjectPtr<USaveSlotsPanelWidget> SavesTab;

	// Optional: a menu without a Controls tab keeps working
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional))
	TObjectPtr<UControlsPanelWidget> ControlsTab;

private:

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UPanelWidget> RowsContainer;

	UPROPERTY(VisibleInstanceOnly, Category = "Settings|UI", meta = (AllowPrivateAccess = "true"))
	ESettingsTab SelectedTab = ESettingsTab::Settings;
};
