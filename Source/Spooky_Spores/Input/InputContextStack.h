// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "InputContextStack.generated.h"

class UInputContextDefinition;
class UInputMappingContext;

// One mapping context that must be active in Enhanced Input, with its priority.
struct FActiveInputMapping
{
	const UInputMappingContext* IMC = nullptr;
	int32 Priority = 0;

	bool operator==(const FActiveInputMapping& Other) const
	{
		return IMC == Other.IMC && Priority == Other.Priority;
	}
};

// Fired once per real change of the active set. Removed and Added are exact: apply the removals first, then the additions.
DECLARE_MULTICAST_DELEGATE_TwoParams(FOnActiveMappingsChanged, const TArray<FActiveInputMapping>& /*Removed*/, const TArray<FActiveInputMapping>& /*Added*/);

/**
 * Stack of input contexts (Gameplay, screens, tabs), in pushing order.
 * Active mappings = from the top down to the first blocking context included.
 * Knows nothing about widgets nor Enhanced Input subsystems: the owner (the PlayerController) applies the diff.
 * Not a singleton: a plain UObject, created and owned by the controller.
 */
UCLASS()
class SPOOKY_SPORES_API UInputContextStack : public UObject
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:

	// False (warning) for a null or an already stacked context; the stack is left unchanged.
	bool PushContext(UInputContextDefinition* Context);

	// Removes the context wherever it is in the stack. False if it is not stacked.
	bool PopContext(UInputContextDefinition* Context);

	bool IsActive(const UInputContextDefinition* Context) const;

	// Last pushed context, nullptr if the stack is empty.
	const UInputContextDefinition* GetTop() const;

	int32 GetDepth() const;

	// True if any stacked context is an exclusive screen.
	bool HasExclusiveScreen() const;

	// Replaces the content of OutMappings by the active (IMC, priority) pairs, from the top down.
	void GetActiveMappings(TArray<FActiveInputMapping>& OutMappings) const;

private:

	// Pushes or pops, then broadcasts the diff of the active set if there is one.
	void NotifyIfChanged(const TArray<FActiveInputMapping>& Before);

// -----------PROPERTIES-----------
public:

	FOnActiveMappingsChanged OnActiveMappingsChanged;

private:

	// Bottom first. Transient: runtime state only.
	UPROPERTY(Transient)
	TArray<TObjectPtr<UInputContextDefinition>> Contexts;
};
