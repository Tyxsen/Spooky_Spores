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
	// Fills the 8 free slots of the bar (everything but the Remote) with full stacks of FillerType, taken from the player's pickup.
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
		const int32 FreeSlots = Hotbar->GetSlotCount() - 1; // the Remote holds the ninth one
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
}

#endif // WITH_DEV_AUTOMATION_TESTS
