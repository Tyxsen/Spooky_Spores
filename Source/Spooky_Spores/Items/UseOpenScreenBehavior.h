// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Items/ItemUseBehavior.h"
#include "UseOpenScreenBehavior.generated.h"

/** Remote in hand: opens the inventory screen, always on the Inventory tab. Does nothing (false) if the controller refuses. */
UCLASS()
class SPOOKY_SPORES_API UUseOpenScreenBehavior : public UItemUseBehavior
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	virtual bool TryUse(const FItemUseContext& Context) const override;
};
