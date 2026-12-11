// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "ItemUseBehavior.generated.h"

class APawn;
class UHotbarSubsystem;
class UInteractionComponent;
class UTimedUseComponent;

// What a behavior may need to act. Built by the user (the Character) at every use; any pointer can be null.
struct FItemUseContext
{
	APawn* User = nullptr;
	UInteractionComponent* Interaction = nullptr;
	UHotbarSubsystem* Hotbar = nullptr;
	UTimedUseComponent* TimedUse = nullptr;
};

/**
 * What the right click does with the active hotbar item. One subclass per item, looked up through UItemUseCatalog.
 * Stateless: the Character calls it on the class default object, so the Blueprint children only hold settings.
 */
UCLASS(Abstract, Blueprintable)
class SPOOKY_SPORES_API UItemUseBehavior : public UObject
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	// True = the use was done, the click is consumed. False = the use does not apply (wrong target, nothing to spend...):
	// the caller falls back to the aimed interactable.
	virtual bool TryUse(const FItemUseContext& Context) const PURE_VIRTUAL(UItemUseBehavior::TryUse, return false;);

	// The right click is released after a TryUse that returned true (also when the input is cancelled). Nothing by default: only a held
	// use (the staff wheel) needs it. Called on the behavior whose TryUse succeeded, whatever the active slot is by then.
	virtual void OnUseReleased(const FItemUseContext& Context) const {}
};
