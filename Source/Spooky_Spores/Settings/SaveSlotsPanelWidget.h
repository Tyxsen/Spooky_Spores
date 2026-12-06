// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "UI/PlayerUIWidget.h"
#include "SaveSlotsPanelWidget.generated.h"

class ASpooky_SporesPlayerController;
class USaveSubsystem;
class UWaveSpawnerSubsystem;

UENUM(BlueprintType)
enum class ESaveSlotAction : uint8
{
	Save = 0,
	Delete,
	Load
};

// What the status banner announces after an action.
UENUM(BlueprintType)
enum class ESaveStatus : uint8
{
	Saved = 0,
	Deleted,
	LoadRequested,
	Failed,
	LockedByWave
};

// One row of the panel, computed by USaveSlotsPanelWidget::Refresh. The Blueprint only lays it out.
USTRUCT(BlueprintType)
struct SPOOKY_SPORES_API FSaveSlotView
{
	GENERATED_BODY()

// -----------PROPERTIES-----------
public:
	UPROPERTY(BlueprintReadOnly, Category = "Save")
	FName SlotName = NAME_None;

	// A file is present in the slot (readable or not).
	UPROPERTY(BlueprintReadOnly, Category = "Save")
	bool bExists = false;

	// The header of the file could be read. Only meaningful with bExists: bExists && !bHeaderReadable is the "unreadable save" row.
	UPROPERTY(BlueprintReadOnly, Category = "Save")
	bool bHeaderReadable = false;

	// The automatic slot: load only, never written or deleted by hand.
	UPROPERTY(BlueprintReadOnly, Category = "Save")
	bool bIsAuto = false;

	// Create (empty slot) or Overwrite (occupied slot). False during a wave.
	UPROPERTY(BlueprintReadOnly, Category = "Save")
	bool bCanSave = false;

	UPROPERTY(BlueprintReadOnly, Category = "Save")
	bool bCanDelete = false;

	UPROPERTY(BlueprintReadOnly, Category = "Save")
	bool bCanLoad = false;

	// Local time of the last write, or a dash.
	UPROPERTY(BlueprintReadOnly, Category = "Save")
	FText DateText;

	// Texts of the header metadata (keys Wave, Servants, PlayTime), a dash when the key is absent.
	UPROPERTY(BlueprintReadOnly, Category = "Save")
	FText WaveText;

	UPROPERTY(BlueprintReadOnly, Category = "Save")
	FText ServantsText;

	UPROPERTY(BlueprintReadOnly, Category = "Save")
	FText PlayTimeText;
};

/**
 * Logic of the "Saves" tab of the settings menu (parent of WBP_SaveSlotsPanel): four rows (Auto, Manual1..3), the wave lock,
 * the confirmations and the status banner. The Blueprint child only does the layout (OnSlotsRefreshed) and the dialog
 * (OnConfirmationRequested -> ConfirmPending / CancelPending).
 * Rules: Auto is load only. Create and Overwrite are locked while a wave is active (also refused in the logic, not only greyed).
 * Overwrite, Delete and Load ask for a confirmation; Create on an empty slot runs at once. An unreadable file can not be loaded
 * but can be overwritten or deleted. Receives its dependencies (it does not look for them).
 */
UCLASS(Abstract)
class SPOOKY_SPORES_API USaveSlotsPanelWidget : public UUserWidget, public IPlayerUIWidget
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	// IPlayerUIWidget: gets the save subsystem (game instance) and the wave registry (world) from the controller, and listens to
	// the controller to refresh when the menu opens. Idempotent: called again at every possession, it never adds a second listener.
	virtual void InitializeForPlayer_Implementation(APlayerController* Controller, APawn* Pawn) override;

	// Test seam: injects the dependencies without a controller. Does not touch the controller link.
	void SetupForTest(USaveSubsystem* InSaveSubsystem, UWaveSpawnerSubsystem* InWaveSpawnerSubsystem);

	// Recomputes the four rows from the files and the wave state, then fires OnSlotsRefreshed.
	UFUNCTION(BlueprintCallable, Category = "Save|UI")
	void Refresh();

	const TArray<FSaveSlotView>& GetSlotViews() const;

	// True while the wave spawner of the world has an active wave. No spawner = false.
	UFUNCTION(BlueprintPure, Category = "Save|UI")
	bool IsWriteLocked() const;

	// Entry point of the row buttons. Refused actions fire OnStatusChanged (Failed or LockedByWave) and touch nothing.
	// Overwrite, Delete and Load fire OnConfirmationRequested and wait for ConfirmPending; Create on an empty slot runs at once.
	// A new request drops the pending one.
	UFUNCTION(BlueprintCallable, Category = "Save|UI")
	void RequestAction(ESaveSlotAction Action, FName SlotName);

	UFUNCTION(BlueprintPure, Category = "Save|UI")
	bool HasPendingConfirmation() const;

	// Runs the pending action (checked again against the current state). Nothing if none is pending.
	UFUNCTION(BlueprintCallable, Category = "Save|UI")
	void ConfirmPending();

	// Drops the pending action without calling anything.
	UFUNCTION(BlueprintCallable, Category = "Save|UI")
	void CancelPending();

	// The sentence the load confirmation dialog must show (one source: the Blueprint displays it, it does not rewrite it).
	UFUNCTION(BlueprintPure, Category = "Save|UI")
	static FText GetLoadConfirmationText();

protected:
	// Test seam: asks the save subsystem to reload LevelName and apply the slot there.
	virtual void ExecuteLoad(const FString& SlotFileName, FName LevelName);

	// Test seam: the level to reload (the current one).
	virtual FName GetCurrentLevelNameForLoad() const;

	// Lay out the rows (also fired after every action that changed a file).
	UFUNCTION(BlueprintImplementableEvent, Category = "Save|UI")
	void OnSlotsRefreshed(const TArray<FSaveSlotView>& Views);

	// Show the dialog of the action; its buttons call ConfirmPending / CancelPending.
	UFUNCTION(BlueprintImplementableEvent, Category = "Save|UI")
	void OnConfirmationRequested(ESaveSlotAction Action, FName SlotName);

	// Status banner: Saved / Deleted / LoadRequested / Failed / LockedByWave.
	UFUNCTION(BlueprintImplementableEvent, Category = "Save|UI")
	void OnStatusChanged(ESaveStatus Status, FName SlotName);

private:
	UFUNCTION()
	void HandleUIOpenChanged(FName Id, bool bIsOpen);

	// Row of a slot, from the files and the lock (single source of what is permitted).
	FSaveSlotView BuildView(FName SlotName) const;

	// True if the action is permitted on the slot as it is now. Otherwise fires the status of the refusal and returns false.
	bool CheckAction(ESaveSlotAction Action, FName SlotName, FSaveSlotView& OutView);

	// Runs an action that CheckAction accepted.
	void PerformAction(ESaveSlotAction Action, FName SlotName);

	// Overwrite of an occupied slot, Delete and Load ask first; Create on an empty slot does not.
	static bool NeedsConfirmation(ESaveSlotAction Action, const FSaveSlotView& View);

// -----------PROPERTIES-----------
private:
	// The views of the last Refresh, in display order.
	TArray<FSaveSlotView> SlotViews;

	// Weak: the widget must not keep a world or a controller alive.
	TWeakObjectPtr<USaveSubsystem> SaveSubsystem;
	TWeakObjectPtr<UWaveSpawnerSubsystem> WaveSpawnerSubsystem;
	TWeakObjectPtr<ASpooky_SporesPlayerController> OwnerController;

	bool bHasPendingAction = false;
	ESaveSlotAction PendingAction = ESaveSlotAction::Save;
	FName PendingSlot = NAME_None;
};
