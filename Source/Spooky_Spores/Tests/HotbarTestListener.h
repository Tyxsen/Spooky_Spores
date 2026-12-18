// Test-only listener for the hotbar Automation Specs (docs/specs/item-8-hotbar-drag-drop.md, removed at merge).
// A dynamic multicast delegate can only call a UFUNCTION of a UObject, and UHT does not accept a UCLASS inside
// #if WITH_DEV_AUTOMATION_TESTS: the class is compiled in every configuration, NotBlueprintable, never used by the game
// (same approach as InventoryTestListener.h).
//
// Besides counting the signals, the listener reads BOTH containers at the very moment of every OnHotbarChanged and every
// OnResourceChanged it receives (a snapshot per signal), so that a test can check the state a listener really sees inside the callback.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "Inventory/BaseInventorySubsystem.h"
#include "Inventory/HotbarSubsystem.h"
#include "Resources/ResourceTypes.h"
#include "HotbarTestListener.generated.h"

namespace HotbarTest
{
	// What the two containers held when one signal was received.
	struct FSignalSnapshot
	{
		TArray<FInventorySlot> Inv;
		TArray<FHotbarSlot> Bar;
	};
}

UCLASS(NotBlueprintable, NotBlueprintType, HideDropdown)
class UHotbarTestListener : public UObject
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	UFUNCTION()
	void HandleSlotChanged(int32 SlotIndex)
	{
		SlotChanges.Add(SlotIndex);
		TakeSnapshot();
	}

	UFUNCTION()
	void HandleActiveChanged(int32 NewIndex)
	{
		ActiveChanges.Add(NewIndex);
	}

	// Bound to UBaseInventorySubsystem::OnResourceChanged: only the snapshot is taken (the counting is done by UInventoryTestListener).
	UFUNCTION()
	void HandleInventoryChanged(EResourceType Type, int32 NewCount)
	{
		TakeSnapshot();
	}

	void Reset()
	{
		SlotChanges.Reset();
		ActiveChanges.Reset();
		Snapshots.Reset();
	}

private:
	void TakeSnapshot()
	{
		if (WatchedBar == nullptr || WatchedInventory == nullptr)
		{
			return;
		}
		HotbarTest::FSignalSnapshot Snapshot;
		Snapshot.Inv = WatchedInventory->GetSlots();
		for (int32 Index = 0; Index < WatchedBar->GetSlotCount(); ++Index)
		{
			FHotbarSlot Slot;
			WatchedBar->GetSlotAt(Index, Slot);
			Snapshot.Bar.Add(Slot);
		}
		Snapshots.Add(Snapshot);
	}

// -----------PROPERTIES-----------
public:
	// One entry per OnHotbarChanged broadcast, in order.
	TArray<int32> SlotChanges;

	// One entry per OnActiveSlotChanged broadcast, in order.
	TArray<int32> ActiveChanges;

	// One entry per OnHotbarChanged AND per OnResourceChanged received (when the two subsystems below are set), in order of arrival.
	TArray<HotbarTest::FSignalSnapshot> Snapshots;

	// Not UPROPERTY on purpose: owned by the test, valid for the whole lifetime of the test world.
	const UHotbarSubsystem* WatchedBar = nullptr;
	const UBaseInventorySubsystem* WatchedInventory = nullptr;
};
