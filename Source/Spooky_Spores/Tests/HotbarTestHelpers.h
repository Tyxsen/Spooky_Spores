// Shared helpers for the Specs that need the player's hotbar out of the way (item 8a).
// Since item 8a a player pickup tries the hotbar before the inventory: a test that wants "the player has no room" or "the drop lands in the
// inventory" must fill the hotbar first. These helpers do it through the public API and fail loudly (harness lines) if the premise does not hold.

#pragma once

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Inventory/BaseInventorySubsystem.h"
#include "Inventory/HotbarSubsystem.h"
#include "Resources/ResourceTypes.h"
#include "Engine/World.h"

namespace HotbarTest
{
	// Fills every EMPTY slot of the bar (7 in a new game: the Staff and the Remote hold the two others) with full stacks of FillerType,
	// taken from the player's pickup.
	// Call it AFTER the inventory is configured (the stack size comes from it) and with a filler type that the test does not use
	// (an existing non-full stack of the filler type would take part of it). Leaves the inventory untouched.
	inline bool FillBar(FAutomationTestBase& Test, UWorld* World, EResourceType FillerType = EResourceType::Bone)
	{
		UHotbarSubsystem* Hotbar = World != nullptr ? World->GetSubsystem<UHotbarSubsystem>() : nullptr;
		UBaseInventorySubsystem* Inventory = World != nullptr ? World->GetSubsystem<UBaseInventorySubsystem>() : nullptr;
		if (!Test.TestTrue(TEXT("harness: the world has a hotbar and an inventory"), Hotbar != nullptr && Inventory != nullptr))
		{
			return false;
		}
		const int32 InventoryCountBefore = Inventory->GetResourceCount(FillerType);
		int32 FreeSlots = 0;
		for (int32 Index = 0; Index < Hotbar->GetSlotCount(); ++Index)
		{
			FHotbarSlot Probe;
			FreeSlots += (Hotbar->GetSlotAt(Index, Probe) && Probe.Kind == EHotbarItemKind::Empty) ? 1 : 0;
		}
		if (!Test.TestTrue(TEXT("harness: the filler stacks fit in an empty bar"), Hotbar->TryAddPlayerResource(FillerType, FreeSlots * Inventory->GetStackMax(FillerType))))
		{
			return false;
		}
		bool bFull = true;
		for (int32 Index = 0; Index < Hotbar->GetSlotCount(); ++Index)
		{
			FHotbarSlot Slot;
			bFull = bFull && Hotbar->GetSlotAt(Index, Slot) && Slot.Kind != EHotbarItemKind::Empty;
		}
		return Test.TestTrue(TEXT("harness: the bar is full (no empty slot left)"), bFull)
			&& Test.TestEqual(TEXT("harness: the filler did not spill into the inventory"), Inventory->GetResourceCount(FillerType), InventoryCountBefore);
	}

	// Parks a stack in one inventory slot (TryAddToSlot: the slot must be empty or hold the same type with room).
	inline bool PutInInventory(FAutomationTestBase& Test, UWorld* World, EResourceType Type, int32 Amount, int32 InventoryIndex)
	{
		UBaseInventorySubsystem* Inventory = World != nullptr ? World->GetSubsystem<UBaseInventorySubsystem>() : nullptr;
		return Test.TestTrue(*FString::Printf(TEXT("harness: %d of resource %d placed in inventory slot %d"), Amount, static_cast<int32>(Type), InventoryIndex),
		                     Inventory != nullptr && Inventory->TryAddToSlot(InventoryIndex, Type, Amount));
	}

	// Parks a stack in one EMPTY bar slot, through the public API only: a scratch inventory slot receives it (TryAddToSlot), then TryTransfer
	// moves it. Needs one free inventory slot (it is left empty again afterwards).
	inline bool PutInHotbar(FAutomationTestBase& Test, UWorld* World, EResourceType Type, int32 Amount, int32 HotbarIndex)
	{
		UBaseInventorySubsystem* Inventory = World != nullptr ? World->GetSubsystem<UBaseInventorySubsystem>() : nullptr;
		UHotbarSubsystem* Hotbar = World != nullptr ? World->GetSubsystem<UHotbarSubsystem>() : nullptr;
		if (!Test.TestTrue(TEXT("harness: the world has a hotbar and an inventory"), Hotbar != nullptr && Inventory != nullptr))
		{
			return false;
		}
		int32 Scratch = INDEX_NONE;
		const TArray<FInventorySlot>& Slots = Inventory->GetSlots();
		for (int32 Index = 0; Index < Slots.Num() && Scratch == INDEX_NONE; ++Index)
		{
			Scratch = Slots[Index].Amount == 0 ? Index : INDEX_NONE;
		}
		if (!Test.TestTrue(TEXT("harness: a scratch inventory slot is free"), Scratch != INDEX_NONE))
		{
			return false;
		}
		return PutInInventory(Test, World, Type, Amount, Scratch)
			&& Test.TestTrue(*FString::Printf(TEXT("harness: %d of resource %d moved into the EMPTY bar slot %d"), Amount, static_cast<int32>(Type), HotbarIndex),
			                 Hotbar->TryTransfer(EItemContainer::Inventory, Scratch, EItemContainer::Hotbar, HotbarIndex));
	}
}

#endif // WITH_DEV_AUTOMATION_TESTS
