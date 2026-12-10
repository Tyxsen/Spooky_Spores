// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Items/ItemUseBehavior.h"
#include "UseSeedBehavior.generated.h"

/** Seeds: plants on the empty field in range, paying from the active slot. Anything else does not apply. */
UCLASS()
class SPOOKY_SPORES_API UUseSeedBehavior : public UItemUseBehavior
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	virtual bool TryUse(const FItemUseContext& Context) const override;
};
