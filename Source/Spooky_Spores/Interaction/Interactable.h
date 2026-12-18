// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "Interactable.generated.h"

class AActor;

// Outcome of a left click on an interactable. Only Performed interrupts a timed use (drinking).
UENUM(BlueprintType)
enum class EPrimaryInteractResult : uint8
{
	// Not concerned: the click falls back to the attack
	Ignored = 0,
	// Click consumed without effect (a growing field): no attack
	Claimed,
	// Click consumed and the action was done (a harvest)
	Performed
};

// This class does not need to be modified.
UINTERFACE(MinimalAPI)
class UInteractable : public UInterface
{
	GENERATED_BODY()
};

/**
 * 
 */
class SPOOKY_SPORES_API IInteractable
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Interaction")
	void OnInteract(AActor* InteractingActor);

	// Left click. Default: Ignored (the click becomes an attack).
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Interaction")
	EPrimaryInteractResult OnPrimaryInteract(AActor* InteractingActor);

	// Right click with an item that has no use on this target (or no item). Default: false (nothing happens).
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Interaction")
	bool OnSecondaryInteract(AActor* InteractingActor);
};
