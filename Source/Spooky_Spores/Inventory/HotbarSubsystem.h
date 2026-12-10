// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Resources/ResourceTypes.h"
#include "Save/SaveParticipant.h"
#include "HotbarSubsystem.generated.h"

class UBaseInventorySubsystem;

// The two containers an item can be moved between.
UENUM(BlueprintType)
enum class EItemContainer : uint8
{
	Inventory,
	Hotbar
};

// What a hotbar slot holds. The remote is a unique item, not a resource: it has no EResourceType.
UENUM(BlueprintType)
enum class EHotbarItemKind : uint8
{
	Empty,
	Resource,
	Remote
};

// Index of the slot that changed.
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnHotbarSlotChanged, int32, SlotIndex);

// Index of the newly selected slot.
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnActiveHotbarSlotChanged, int32, NewIndex);

// One hotbar slot. Kind == Empty means nothing is held (Type and Amount are then meaningless, Amount is 0).
// Type and Amount are only meaningful for Kind == Resource.
USTRUCT(BlueprintType)
struct FHotbarSlot
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, VisibleAnywhere, Category = "Hotbar")
	EHotbarItemKind Kind = EHotbarItemKind::Empty;

	UPROPERTY(BlueprintReadOnly, VisibleAnywhere, Category = "Hotbar")
	EResourceType Type = EResourceType::Seed;

	UPROPERTY(BlueprintReadOnly, VisibleAnywhere, Category = "Hotbar")
	int32 Amount = 0;
};

/**
 * The player's hotbar (4th bar of the shared inventory): 9 slots that the servants do not see. A separate container from the
 * 27 slots of UBaseInventorySubsystem, which does not know it. The player's own stock is "hotbar + inventory" (hotbar first):
 * the player-side pickup, planting, cauldron and Necrospore placement go through this class; the servants never do.
 * Holds a unique Remote (slot 9 at the start of a game): it can only move between hotbar slots.
 * Also a save participant (key "Hotbar"): it registers itself in Initialize and leaves in Deinitialize.
 */
UCLASS(BlueprintType)
class SPOOKY_SPORES_API UHotbarSubsystem : public UWorldSubsystem, public ISaveParticipant
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	// ISaveParticipant: the non-empty slots only, as { Slot, Kind (enum name), Type, Amount } (a Remote has no Type nor Amount).
	// ReadSave validates the whole file section before changing anything: a bad entry refuses the section (never clamped).
	// The active slot is UI state: it is not saved.
	virtual FName GetSaveKey() const override;
	virtual int32 GetSaveVersion() const override;
	virtual void WriteSave(FSaveSection& Section) const override;
	virtual bool ReadSave(const FSaveSection& Section, int32 SavedVersion) override;

	UFUNCTION(BlueprintPure, Category = "Hotbar")
	int32 GetSlotCount() const;

	// False, and Out untouched, on an invalid index.
	UFUNCTION(BlueprintCallable, BlueprintPure = false, Category = "Hotbar")
	bool GetSlotAt(int32 SlotIndex, FHotbarSlot& Out) const;

	// Moves the whole stack of one slot onto another one, whatever the containers (drop of a drag). Empty target: move.
	// Same type: merge up to the stack size, the rest stays in the source (full target: refused). Different type: the two stacks
	// are swapped. Invalid or equal index, empty source: refused (false), nothing changes and nothing is broadcast.
	// The Remote goes to an EMPTY hotbar slot or swaps with a hotbar stack; never to or from the inventory, never merged.
	UFUNCTION(BlueprintCallable, Category = "Hotbar")
	bool TryTransfer(EItemContainer From, int32 FromIndex, EItemContainer To, int32 ToIndex);

	// Player pickup: all or nothing over both containers. Order: not full stacks of the same type (hotbar, then inventory),
	// the first empty hotbar slot, then the empty inventory slots. Changes nothing and broadcasts nothing if it does not all fit.
	bool TryAddPlayerResource(EResourceType Type, int32 Amount);

	// The player's stock: hotbar + inventory.
	UFUNCTION(BlueprintPure, Category = "Hotbar")
	int32 GetPlayerResourceCount(EResourceType Type) const;

	// Spends Amount (> 0) of the player's stock, hotbar first, or nothing at all if the stock is too low (returns false).
	UFUNCTION(BlueprintCallable, Category = "Hotbar")
	bool TrySpendPlayerResource(EResourceType Type, int32 Amount);

	// Spends Amount (> 0) from the ACTIVE hotbar slot only: it must hold a resource stack of this type with at least Amount.
	// Otherwise false and nothing changes. Broadcasts OnHotbarChanged for the slot. The slot stays active when emptied.
	bool TrySpendActiveItem(EResourceType Type, int32 Amount);

	// Reads a slot of either container as a hotbar slot (an empty inventory slot gives Kind Empty). False, Out untouched, on an invalid index.
	bool ReadContainerSlot(EItemContainer Container, int32 SlotIndex, FHotbarSlot& Out) const;

	// Takes at most Amount (> 0) out of ONE slot of either container. Only a resource stack can be taken: an empty slot, the Remote or an
	// invalid index is refused (false, nothing changes, OutTaken untouched). OutTaken holds what actually came out (Kind Resource).
	bool TryTakeFromSlot(EItemContainer Container, int32 SlotIndex, int32 Amount, FHotbarSlot& OutTaken);

	// Puts as much as fits of Amount (> 0) of Type into ONE slot of either container: the slot must be empty or hold the same type.
	// OutRemainder is what did not fit (always set: Amount when refused). False (nothing changes) if nothing could be put: invalid index,
	// the Remote, another type or a full stack.
	bool TryPutIntoSlot(EItemContainer Container, int32 SlotIndex, EResourceType Type, int32 Amount, int32& OutRemainder);

	// Shift + click: moves the stack of the slot to the OTHER container. Completes the not full stacks of the same type first (index order),
	// then fills the empty slots; moves the most it can, the rest stays in the source. False (nothing changes) if nothing moved:
	// empty slot, invalid index, no room, or the Remote (it never goes to the inventory).
	bool TryQuickMove(EItemContainer Container, int32 SlotIndex);

	UFUNCTION(BlueprintPure, Category = "Hotbar")
	int32 GetActiveSlot() const;

	// Selects the next (Direction > 0) or previous (Direction < 0) slot, wrapping 9 <-> 1. 0 does nothing.
	// Broadcasts OnActiveSlotChanged once.
	UFUNCTION(BlueprintCallable, Category = "Hotbar")
	void StepActiveSlot(int32 Direction);

	// Selects the slot SlotIndex (0-based). Broadcasts OnActiveSlotChanged once. False, nothing broadcast, on an invalid index or an already active slot.
	UFUNCTION(BlueprintCallable, Category = "Hotbar")
	bool SetActiveSlot(int32 SlotIndex);

private:
	UBaseInventorySubsystem* FindInventory() const;

	// Exchanges two hotbar slots (an empty one included: that is a move), then signals both. Indices must be valid and different.
	bool SwapHotbarSlots(int32 FirstIndex, int32 SecondIndex);

	void BroadcastSlotsChanged(const TArray<int32>& ChangedIndices);

// -----------PROPERTIES-----------
public:
	// Number of slots of the bar.
	static constexpr int32 HotbarSlotCount = 9;

	UPROPERTY(BlueprintAssignable, Category = "Hotbar")
	FOnHotbarSlotChanged OnHotbarChanged;

	UPROPERTY(BlueprintAssignable, Category = "Hotbar")
	FOnActiveHotbarSlotChanged OnActiveSlotChanged;

private:
	// Always HotbarSlotCount entries.
	UPROPERTY(VisibleInstanceOnly, Category = "Hotbar")
	TArray<FHotbarSlot> Slots;

	// Selected slot (0..HotbarSlotCount - 1).
	UPROPERTY(VisibleInstanceOnly, Category = "Hotbar")
	int32 ActiveSlot = 0;
};
