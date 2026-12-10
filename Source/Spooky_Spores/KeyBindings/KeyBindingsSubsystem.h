// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "InputCoreTypes.h"
#include "KeyBindings/KeyBindingCatalog.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "KeyBindingsSubsystem.generated.h"

class UInputMappingContext;

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnKeyBindingsChanged);

/**
 * Key remapping of the player. Holds three states per row of the catalog: the default key (from the catalog), the committed key
 * (applied and written to Saved/Settings/KeyBindings.txt) and the pending key (edited in the Controls tab, not applied yet).
 * Never modifies an input mapping context asset: ResolveIMC gives a transient copy whose keys follow the committed keys.
 * Lives as long as the process (survives levels and pawns). Not a save participant: a preference of the machine.
 * The file is a trust boundary (hand edited): a bad line goes back to the default, with a warning, never an error.
 */
UCLASS(BlueprintType)
class SPOOKY_SPORES_API UKeyBindingsSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:

	// Test seam: resets the state (rows, copies, pending, capture), keeps the valid rows and loads the slot file.
	void InitializeFromCatalog(const UKeyBindingCatalog* Catalog, const FString& InSlotName);

	// Called by the player controller before it pushes the gameplay context: InitializeFromCatalog with the slot "KeyBindings".
	// Does nothing if this catalog is already the current one.
	void SetCatalog(const UKeyBindingCatalog* Catalog);

	// The valid rows, in display order
	UFUNCTION(BlueprintPure, Category = "KeyBindings")
	TArray<FKeyBindingRow> GetRows() const;

	// Texts of the row in the catalog. Empty for an unknown or empty Id (no log).
	UFUNCTION(BlueprintPure, Category = "KeyBindings")
	FText GetRowDisplayName(FName RowId) const;

	UFUNCTION(BlueprintPure, Category = "KeyBindings")
	FText GetRowSection(FName RowId) const;

	// Key of the row in the catalog. Invalid (and a warning) for an unknown row, like the two getters below.
	UFUNCTION(BlueprintPure, Category = "KeyBindings")
	FKey GetDefaultKey(FName RowId) const;

	// Key that is applied (and written in the file)
	UFUNCTION(BlueprintPure, Category = "KeyBindings")
	FKey GetCommittedKey(FName RowId) const;

	// Key being edited (equals the committed key until a change is made)
	UFUNCTION(BlueprintPure, Category = "KeyBindings")
	FKey GetPendingKey(FName RowId) const;

	// Sets the pending key if the row accepts it. Otherwise the pending key is unchanged, OutRefusal says why and false is returned.
	UFUNCTION(BlueprintCallable, Category = "KeyBindings")
	bool TrySetPendingKey(FName RowId, FKey Key, FText& OutRefusal);

	// Pending key of the row (or of every row) back to its default. Nothing is applied nor written.
	UFUNCTION(BlueprintCallable, Category = "KeyBindings")
	void ResetRowToDefault(FName RowId);

	UFUNCTION(BlueprintCallable, Category = "KeyBindings")
	void ResetAllToDefault();

	// Pending: move rows on W (forward), A (left), S (backward), D (right). No other row is touched.
	UFUNCTION(BlueprintCallable, Category = "KeyBindings")
	void ApplyQwertyLayout();

	// Pending keys back to the committed keys, and the capture ends. Nothing is applied nor written.
	UFUNCTION(BlueprintCallable, Category = "KeyBindings")
	void DiscardPending();

	// False while a SameIMC conflict exists (the Blueprint greys the save button and shows the reason, it does not rewrite it)
	UFUNCTION(BlueprintPure, Category = "KeyBindings")
	bool CanSave(FText& OutReason) const;

	// Applies (transient copies of the IMCs, OnBindingsApplied) then writes the file: one line Id=Key per committed row that differs
	// from its default. False, nothing written nor applied, if CanSave is false or if the write fails (OutReason says why).
	UFUNCTION(BlueprintCallable, Category = "KeyBindings")
	bool SaveAndApply(FText& OutReason);

	// Number of rows whose pending key differs from the committed key
	UFUNCTION(BlueprintPure, Category = "KeyBindings")
	int32 GetPendingChangeCount() const;

	// Number of rows in conflict (any kind) with another row, on the pending keys
	UFUNCTION(BlueprintPure, Category = "KeyBindings")
	int32 GetConflictCount() const;

	// The pending key of the row differs from its committed key
	UFUNCTION(BlueprintPure, Category = "KeyBindings")
	bool IsRowModified(FName RowId) const;

	// The conflicts of the row on the pending keys: one per other row (SameIMC wins over Masked). Rows of other groups never conflict.
	UFUNCTION(BlueprintPure, Category = "KeyBindings")
	TArray<FKeyBindingConflict> GetConflicts(FName RowId) const;

	// Sentence naming the other row, one source of the text (the Blueprint displays it)
	UFUNCTION(BlueprintPure, Category = "KeyBindings")
	FText GetConflictMessage(const FKeyBindingConflict& Conflict) const;

	// Starts waiting for a key for this row (ends a previous capture). False for an unknown row.
	UFUNCTION(BlueprintCallable, Category = "KeyBindings")
	bool BeginCapture(FName RowId);

	// Ends the capture without changing any key
	UFUNCTION(BlueprintCallable, Category = "KeyBindings")
	void CancelCapture();

	// The panel relays every key (or mouse button) pressed during a capture. Escape cancels. Otherwise the key goes through
	// TrySetPendingKey. True = the capture ended (key set, or cancelled by Escape). False = it goes on (not capturing, or key
	// refused: OutRefusal says why).
	UFUNCTION(BlueprintCallable, Category = "KeyBindings")
	bool HandleCaptureKey(FKey Key, FText& OutRefusal);

	UFUNCTION(BlueprintPure, Category = "KeyBindings")
	bool IsCapturing() const;

	// The row being captured (None if none)
	UFUNCTION(BlueprintPure, Category = "KeyBindings")
	FName GetCapturingRowId() const;

	// True during a capture and for EscapeGuardFrames frames after it: Escape must not close the menu then (Slate and Enhanced
	// Input may handle the same key press in either order).
	UFUNCTION(BlueprintPure, Category = "KeyBindings")
	bool IsEscapeGuardActive() const;

	// The transient copy of the IMC with the committed keys (created at the first call, then kept: same pointer every time).
	// The source asset is never modified. An IMC that no row drives, or a call before any catalog, gives Source itself.
	UInputMappingContext* ResolveIMC(const UInputMappingContext* Source);

private:

	void LoadFromFile();

	// Writes the rows of Keys that differ from their default. True if written.
	bool WriteFile(const TMap<FName, FKey>& Keys) const;

	// Why the key cannot be used on this row (empty text if it can): the one rule of capture, of the file and of the layouts
	FText GetKeyRefusal(const FKeyBindingRow& Row, FKey Key) const;

	const FKeyBindingRow* FindRow(FName RowId) const;

	// A row is "at default" when its key is the key of its first target in the catalog
	FKey GetRowDefaultKey(const FKeyBindingRow& Row) const;

	// Conflicts of the row for these keys (Keys has one entry per row)
	TArray<FKeyBindingConflict> ComputeConflicts(const FKeyBindingRow& Row, const TMap<FName, FKey>& Keys) const;

	bool HasSameIMCConflict(const TMap<FName, FKey>& Keys, FName& OutRowId, FName& OutOtherRowId) const;

	// Sets the keys of the mappings of the copy from the rows and the committed keys
	void ApplyCommittedKeys(const UInputMappingContext* Source, UInputMappingContext* Copy) const;

	void EndCapture();

// -----------PROPERTIES-----------
public:

	// Pending keys, capture or conflicts changed
	UPROPERTY(BlueprintAssignable, Category = "KeyBindings")
	FOnKeyBindingsChanged OnBindingsChanged;

	// The committed keys were applied to the IMC copies: the controller rebuilds the control mappings
	FSimpleMulticastDelegate OnBindingsApplied;

private:

	// Valid rows only
	UPROPERTY()
	TArray<FKeyBindingRow> Rows;

	// Only compared (SetCatalog does nothing twice for the same catalog), never dereferenced
	TWeakObjectPtr<const UKeyBindingCatalog> SourceCatalog;

	// Source IMC -> transient copy
	UPROPERTY()
	TMap<TObjectPtr<UInputMappingContext>, TObjectPtr<UInputMappingContext>> IMCCopies;

	TMap<FName, FKey> CommittedKeys;
	TMap<FName, FKey> PendingKeys;

	FString SlotName;

	FName CapturingRowId = NAME_None;

	// GFrameCounter at the end of the last capture (only meaningful with bHasCaptured)
	uint64 LastCaptureEndFrame = 0;
	bool bHasCaptured = false;
};
