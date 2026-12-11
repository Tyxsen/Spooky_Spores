// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Items/ItemUseBehavior.h"
#include "UseStaffBehavior.generated.h"

/** Staff in hand: holding the right click opens the spell wheel, releasing it validates the aimed spell (USpellWheelComponent). */
UCLASS()
class SPOOKY_SPORES_API UUseStaffBehavior : public UItemUseBehavior
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	// Opens the wheel of the user. False if the user has none or it is already open.
	virtual bool TryUse(const FItemUseContext& Context) const override;

	// Closes the wheel, validating the aimed sector.
	virtual void OnUseReleased(const FItemUseContext& Context) const override;
};
