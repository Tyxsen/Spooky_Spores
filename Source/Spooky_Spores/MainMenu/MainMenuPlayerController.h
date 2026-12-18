// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/Controller/Spooky_SporesPlayerController.h"
#include "MainMenuPlayerController.generated.h"

/**
 * Player controller of the main menu map (parent of BP_MainMenuPlayerController). No pawn: it reuses the UI entries, the context stack and
 * the Escape handling of the game controller. The Blueprint only fills UIEntries (MainMenu, Settings).
 */
UCLASS(abstract, config="Game")
class SPOOKY_SPORES_API AMainMenuPlayerController : public ASpooky_SporesPlayerController
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:

	// Resumes the most recent save slot, or starts a new game when there is none usable.
	UFUNCTION(BlueprintCallable, Category = "MainMenu")
	void StartGame();

	// The slot with the latest SavedAtUtc among the game slots (Auto included). A slot whose header can not be read is ignored (warning).
	// False = no usable slot.
	UFUNCTION(BlueprintCallable, BlueprintPure = false, Category = "MainMenu")
	bool FindMostRecentSlot(FString& OutSlot) const;

	// Opens the settings UI (SettingsId). False if refused.
	UFUNCTION(BlueprintCallable, Category = "MainMenu")
	bool OpenSettings();

	UFUNCTION(BlueprintCallable, Category = "MainMenu")
	void QuitGame();

	// The save slots tab is inert in the main menu.
	virtual bool AreSaveSlotsAvailable() const override;

protected:

	/** Opens the menu modal state at the end of the parent BeginPlay (the menu is not a pausing entry) */
	virtual void BeginPlay() override;

	// Cursor always visible, never paused, never UIOnly.
	virtual void ApplyModalState(bool bModal) override;

	// No-op: the menu applies its own state (visible cursor, GameAndUI) right after the parent BeginPlay; the game mode of the base would break it.
	virtual void ApplyGameInputMode() override;

	// OpenLevel on LevelName. Test seam.
	virtual void TravelToLevel(FName LevelName);

	// Quits the game. Test seam.
	virtual void ExecuteQuit();

// -----------PROPERTIES-----------
protected:

	// Short name of the level started by StartGame (never the current level).
	UPROPERTY(EditAnywhere, Category = "MainMenu")
	FName GameLevelName = TEXT("Lvl_Principal");

	// Id of the UIEntries entry holding the settings menu.
	UPROPERTY(EditAnywhere, Category = "MainMenu")
	FName SettingsId = TEXT("Settings");
};
