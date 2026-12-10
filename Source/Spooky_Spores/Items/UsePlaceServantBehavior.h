// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Items/ItemUseBehavior.h"
#include "UsePlaceServantBehavior.generated.h"

class AServant;

/** Necrospore: places a servant on the aimed ground point, paying 1 from the active slot. No valid ground = does not apply. */
UCLASS()
class SPOOKY_SPORES_API UUsePlaceServantBehavior : public UItemUseBehavior
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	virtual bool TryUse(const FItemUseContext& Context) const override;

	// The placement itself, shared with the Character's DoPlaceServant. False (nothing spent) without class, ground point or Necrospore in the active slot.
	static bool PlaceServant(const FItemUseContext& Context, TSubclassOf<AServant> InServantClass);

// -----------PROPERTIES-----------
protected:
	// Servant class spawned (set to the Blueprint child)
	UPROPERTY(EditAnywhere, Category = "Servants")
	TSubclassOf<AServant> ServantClass = nullptr;
};
