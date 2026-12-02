// Test-only listener for the shared inventory Automation Specs (docs/specs/inventory.md, removed at merge).
// A dynamic multicast delegate can only call a UFUNCTION of a UObject, and UHT does not accept a UCLASS inside
// #if WITH_DEV_AUTOMATION_TESTS: the class is compiled in every configuration, NotBlueprintable, never used by the game
// (same approach as EnemyTestActors.h).

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "Inventory/BaseInventorySubsystem.h"
#include "Resources/ResourceTypes.h"
#include "InventoryTestListener.generated.h"

namespace InventoryTest
{
	// One OnResourceChanged broadcast, with what the inventory said at the very moment of the broadcast.
	struct FChange
	{
		EResourceType Type = EResourceType::Seed;
		int32 NewCount = 0;
		int32 WheatWhenHeard = 0;
		int32 SeedWhenHeard = 0;
	};
}

UCLASS(NotBlueprintable, NotBlueprintType, HideDropdown)
class UInventoryTestListener : public UObject
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	UFUNCTION()
	void HandleChanged(EResourceType Type, int32 NewCount)
	{
		InventoryTest::FChange Change;
		Change.Type = Type;
		Change.NewCount = NewCount;
		if (Watched != nullptr)
		{
			Change.WheatWhenHeard = Watched->GetResourceCount(EResourceType::Wheat);
			Change.SeedWhenHeard = Watched->GetResourceCount(EResourceType::Seed);
		}
		Changes.Add(Change);
	}

	int32 CountOf(EResourceType Type) const
	{
		int32 Result = 0;
		for (const InventoryTest::FChange& Change : Changes)
		{
			Result += (Change.Type == Type) ? 1 : 0;
		}
		return Result;
	}

	// The last NewCount heard for this type, or -1 when the type was never announced.
	int32 LastCountOf(EResourceType Type) const
	{
		for (int32 Index = Changes.Num() - 1; Index >= 0; --Index)
		{
			if (Changes[Index].Type == Type)
			{
				return Changes[Index].NewCount;
			}
		}
		return -1;
	}

// -----------PROPERTIES-----------
public:
	// Not UPROPERTY on purpose: owned by the test, valid for the whole lifetime of the test world.
	const UBaseInventorySubsystem* Watched = nullptr;
	TArray<InventoryTest::FChange> Changes;
};
