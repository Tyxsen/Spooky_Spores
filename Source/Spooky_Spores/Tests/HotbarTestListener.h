// Test-only listener for the hotbar Automation Specs (docs/specs/item-8-hotbar-drag-drop.md, removed at merge).
// A dynamic multicast delegate can only call a UFUNCTION of a UObject, and UHT does not accept a UCLASS inside
// #if WITH_DEV_AUTOMATION_TESTS: the class is compiled in every configuration, NotBlueprintable, never used by the game
// (same approach as InventoryTestListener.h).

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "HotbarTestListener.generated.h"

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
	}

	UFUNCTION()
	void HandleActiveChanged(int32 NewIndex)
	{
		ActiveChanges.Add(NewIndex);
	}

	void Reset()
	{
		SlotChanges.Reset();
		ActiveChanges.Reset();
	}

// -----------PROPERTIES-----------
public:
	// One entry per OnHotbarChanged broadcast, in order.
	TArray<int32> SlotChanges;

	// One entry per OnActiveSlotChanged broadcast, in order.
	TArray<int32> ActiveChanges;
};
