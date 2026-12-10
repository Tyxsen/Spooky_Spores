// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Resources/ResourceTypes.h"
#include "ItemUseCatalog.generated.h"

class UItemUseBehavior;

/**
 * Which behavior the right click runs for which hotbar item. The Character only reads this table: it knows no item.
 * The remote has no EResourceType, hence its own entry.
 */
UCLASS(BlueprintType)
class SPOOKY_SPORES_API UItemUseCatalog : public UDataAsset
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	// Behavior (class default object) of a resource, nullptr if the type has none (wood, stone...).
	const UItemUseBehavior* FindBehavior(EResourceType Type) const;

	// Behavior of the remote, nullptr if none.
	const UItemUseBehavior* FindRemoteBehavior() const;

// -----------PROPERTIES-----------
protected:
	UPROPERTY(EditAnywhere, Category = "Items")
	TMap<EResourceType, TSubclassOf<UItemUseBehavior>> Behaviors;

	UPROPERTY(EditAnywhere, Category = "Items")
	TSubclassOf<UItemUseBehavior> RemoteUse = nullptr;
};
