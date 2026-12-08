// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Resources/ResourceTypes.h"
#include "Save/SaveParticipant.h"
#include "BaseInventorySubsystem.generated.h"

// Type, new total of that type in the shared inventory.
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnResourceChanged, EResourceType, Type, int32, NewCount);

// One slot of the inventory: a type and a quantity. Amount == 0 means the slot is empty (Type is then meaningless).
USTRUCT(BlueprintType)
struct FInventorySlot
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, VisibleAnywhere, Category = "Inventory")
	EResourceType Type = EResourceType::Seed;

	UPROPERTY(BlueprintReadOnly, VisibleAnywhere, Category = "Inventory")
	int32 Amount = 0;
};

/**
 * The shared, limited inventory of the base (one per world: the subsystem IS the inventory). The player and the servants
 * read and change it "remotely". A fixed number of slots (3 bars of 9), each holding one type up to a per-type stack size.
 * Every addition is atomic: if the whole quantity does not fit, nothing is added and nothing is broadcast.
 * The hotbar (4th bar) is a separate container (UHotbarSubsystem) that this class does not know.
 * Also a save participant (key "Inventory"): it registers itself in Initialize and leaves in Deinitialize.
 */
UCLASS(Config = Game, BlueprintType)
class SPOOKY_SPORES_API UBaseInventorySubsystem : public UWorldSubsystem, public ISaveParticipant
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	UBaseInventorySubsystem();

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	// ISaveParticipant: the non-empty slots only, as { Slot, Type (enum name), Amount }.
	virtual FName GetSaveKey() const override;
	virtual int32 GetSaveVersion() const override;
	virtual void WriteSave(FSaveSection& Section) const override;
	virtual bool ReadSave(const FSaveSection& Section, int32 SavedVersion) override;

	// Replaces every slot at once (padded or cut to the current slot count), then broadcasts OnResourceChanged once
	// per type present before or after. No validation: ReadSave does it.
	void RestoreSlots(const TArray<FInventorySlot>& InSlots);

	// Adds Amount (> 0) of Type, or nothing at all if it does not fit (returns false).
	UFUNCTION(BlueprintCallable, Category = "Inventory")
	bool TryAddResource(EResourceType Type, int32 Amount);

	// Adds every entry or none (slots can be contested between types). Entries <= 0 are skipped with a warning.
	bool TryAddResources(const TMap<EResourceType, int32>& Entries);

	// True if TryAddResources(Entries) would succeed. Changes nothing.
	bool CanFit(const TMap<EResourceType, int32>& Entries) const;

	// Removes Amount (> 0) of Type, spread over the slots if needed, or nothing at all if the stock is too low (returns false).
	UFUNCTION(BlueprintCallable, Category = "Inventory")
	bool TrySpendResource(EResourceType Type, int32 Amount);

	// Takes at most Amount out of one slot (for the hotbar). False, and nothing changes, on an invalid index or an empty slot.
	bool TryRemoveFromSlot(int32 SlotIndex, int32 Amount, FInventorySlot& OutRemoved);

	// Adds Amount (> 0) of Type into ONE slot: it must be empty, or hold the same type with enough room. Otherwise false, nothing changes.
	bool TryAddToSlot(int32 SlotIndex, EResourceType Type, int32 Amount);

	// Moves the whole stack of FromIndex onto ToIndex (inside this inventory): into an empty slot, merged with the same type up to
	// the stack size (the rest stays in the source), or swapped with a stack of another type. False, nothing changes and nothing
	// is broadcast, on an invalid or equal index, an empty source or a full target of the same type. Broadcasts each type once.
	bool TryMoveBetweenSlots(int32 FromIndex, int32 ToIndex);

	// Puts NewContent in ONE slot and gives back what it held (empty included), then broadcasts each type involved once.
	// For a swap with another container: the caller guarantees NewContent respects the stack size. False on an invalid index.
	bool ReplaceSlot(int32 SlotIndex, const FInventorySlot& NewContent, FInventorySlot& OutPrevious);

	// The two steps of an addition, for a caller that spreads one quantity over several containers (the hotbar pickup).
	// Both work on a scratch copy (see GetSlots), never on the real slots, and return the quantity that did NOT fit.
	// Step 1: completes the not full stacks of the same type, in index order.
	int32 CompleteStacks(TArray<FInventorySlot>& WorkSlots, EResourceType Type, int32 Amount) const;
	// Step 2: opens empty slots, in index order.
	int32 FillEmptySlots(TArray<FInventorySlot>& WorkSlots, EResourceType Type, int32 Amount) const;

	// Replaces the slots with a scratch copy that CompleteStacks / FillEmptySlots filled with Type, then broadcasts Type once.
	void CommitSlotsAfterAddition(const TArray<FInventorySlot>& NewSlots, EResourceType Type);

	UFUNCTION(BlueprintPure, Category = "Inventory")
	int32 GetResourceCount(EResourceType Type) const;

	UFUNCTION(BlueprintPure, Category = "Inventory")
	int32 GetStackMax(EResourceType Type) const;

	UFUNCTION(BlueprintPure, Category = "Inventory")
	int32 GetSlotCount() const;

	const TArray<FInventorySlot>& GetSlots() const;

	// Replaces the settings and EMPTIES the inventory. For tests: production values come from the config defaults.
	void Configure(int32 InSlotCount, int32 InDefaultStackMax, const TMap<EResourceType, int32>& InOverrides);

private:
	// Puts Amount of Type into WorkSlots: not full stacks of the same type first, then empty slots, in index order.
	// False if it did not all fit (WorkSlots is then partially filled: only use it as a scratch copy).
	bool FitInto(TArray<FInventorySlot>& WorkSlots, EResourceType Type, int32 Amount) const;

	// Fires OnResourceChanged once per type, with the new total, after the slots are fully updated.
	void BroadcastChanged(const TSet<EResourceType>& TouchedTypes);

// -----------PROPERTIES-----------
public:
	UPROPERTY(BlueprintAssignable, Category = "Inventory")
	FOnResourceChanged OnResourceChanged;

private:
	// Number of slots (3 bars of 9).
	UPROPERTY(Config)
	int32 SlotCount = 27;

	// Stack size of every type not listed in StackMaxOverrides.
	UPROPERTY(Config)
	int32 DefaultStackMax = 64;

	UPROPERTY(Config)
	TMap<EResourceType, int32> StackMaxOverrides;

	// Always SlotCount entries, in a stable order; a slot with Amount 0 is empty.
	UPROPERTY(VisibleInstanceOnly, Category = "Inventory")
	TArray<FInventorySlot> Slots;
};
