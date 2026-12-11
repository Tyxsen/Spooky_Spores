// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Inventory/HotbarSubsystem.h"
#include "Resources/ResourceTypes.h"
#include "ItemUseCatalog.generated.h"

class UItemUseBehavior;

/**
 * Which behavior the right click runs for which hotbar item. The Character only reads this table: it knows no item.
 * The remote and the staff have no EResourceType, hence their own entries.
 */
UCLASS(BlueprintType)
class SPOOKY_SPORES_API UItemUseCatalog : public UDataAsset
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	// Behavior (class default object) of a resource, nullptr if the type has none (wood, stone...).
	const UItemUseBehavior* FindBehavior(EResourceType Type) const;

	// Behavior of what a hotbar slot holds (resource, remote, staff), nullptr if it has none or the slot is empty.
	const UItemUseBehavior* FindBehaviorFor(const FHotbarSlot& Slot) const;

// -----------PROPERTIES-----------
protected:
	UPROPERTY(EditAnywhere, Category = "Items")
	TMap<EResourceType, TSubclassOf<UItemUseBehavior>> Behaviors;

	UPROPERTY(EditAnywhere, Category = "Items")
	TSubclassOf<UItemUseBehavior> RemoteUse = nullptr;

	UPROPERTY(EditAnywhere, Category = "Items")
	TSubclassOf<UItemUseBehavior> StaffUse = nullptr;
};
