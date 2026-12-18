// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "InputContextDefinition.generated.h"

class UInputMappingContext;

/**
 * One input context (Gameplay, an inventory screen, a tab...) managed by UInputContextStack.
 * Pure data: a new context is a new DataAsset, no C++ change.
 * Pausing stays on FUIWidgetEntry::bPausesGame, it is not duplicated here.
 */
UCLASS(BlueprintType)
class SPOOKY_SPORES_API UInputContextDefinition : public UDataAsset
{
	GENERATED_BODY()

// -----------PROPERTIES-----------
public:

	// Mapping contexts activated while this context is active (may be empty: a context can exist only to block or to be exclusive).
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Input|Context")
	TArray<TObjectPtr<UInputMappingContext>> Mappings;

	// Enhanced Input priority, shared by all the mappings of this context.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Input|Context")
	int32 Priority = 0;

	// While this context is on the stack, the contexts pushed before it have their mappings disabled.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Input|Context")
	bool bBlocksLowerContexts = true;

	// Only one exclusive screen can be open at a time (the controller refuses to open a second one).
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Input|Context")
	bool bExclusiveScreen = false;
};
