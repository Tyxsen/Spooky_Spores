// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Items/ItemUseBehavior.h"
#include "UseDrinkPotionBehavior.generated.h"

class UHealthComponent;

/**
 * Potion: starts a drink of DrinkDuration seconds (movement forbidden). At the end, 1 potion is spent from the active slot
 * and the heal target recovers PotionHealAmount. Interrupted = nothing spent, nothing healed.
 * Does not apply (false) at full health or when an interactable is aimed.
 */
UCLASS()
class SPOOKY_SPORES_API UUseDrinkPotionBehavior : public UItemUseBehavior
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	virtual bool TryUse(const FItemUseContext& Context) const override;

protected:
	// Who recovers the health. The player's health component by default; the future heart of the player will override it.
	virtual UHealthComponent* FindHealTarget(const FItemUseContext& Context) const;

// -----------PROPERTIES-----------
protected:
	// Health given at the end of the drink (capped by the maximum)
	UPROPERTY(EditAnywhere, Category = "Items|Potion", meta = (ClampMin = "0.0"))
	float PotionHealAmount = 30.0f;

	// Time to drink (seconds)
	UPROPERTY(EditAnywhere, Category = "Items|Potion", meta = (ClampMin = "0.1", Units = "s"))
	float DrinkDuration = 10.0f;
};
