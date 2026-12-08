// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Resources/ResourceTypes.h"
#include "GameFramework/Actor.h"
#include "Interaction/Interactable.h"
#include "Save/SaveParticipant.h"
#include "Cauldron.generated.h"

class UBaseInventorySubsystem;
class UHotbarSubsystem;

UENUM()
enum class ECauldronState : uint8
{
	Idle,
	Brewing,
	Ready
};

// One cauldron recipe: ingredients consumed at start, output delivered on collection.
USTRUCT(BlueprintType)
struct FCauldronRecipe
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Cauldron")
	TMap<EResourceType, int32> Ingredients;

	UPROPERTY(EditAnywhere, Category = "Cauldron")
	EResourceType OutputType = EResourceType::Potion;

	UPROPERTY(EditAnywhere, Category = "Cauldron", meta = (ClampMin = "1"))
	int32 OutputAmount = 1;

	UPROPERTY(EditAnywhere, Category = "Cauldron", meta = (ClampMin = "0.0"))
	float BrewDuration = 30.0f;
};

// Also a save participant (key "Cauldron.<actor name>"): { Class, State, RecipeIndex, BrewRemaining }.
UCLASS()
class SPOOKY_SPORES_API ACauldron : public AActor, public IInteractable, public ISaveParticipant
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	// Sets default values for this actor's properties
	ACauldron();

	virtual void OnInteract_Implementation(AActor* InteractingActor) override;

	UFUNCTION(BlueprintPure, Category = "Cauldron")
	float GetBrewProgress() const;

	ECauldronState GetState() const { return CurrentState; }

	// Index into Recipes of the brew in progress or ready, INDEX_NONE when idle.
	int32 GetActiveRecipeIndex() const { return ActiveRecipeIndex; }

	// ISaveParticipant: RecipeIndex is written when Brewing or Ready, BrewRemaining when Brewing. Reading never spends or
	// refunds an ingredient. A recipe or duration that no longer fits the current configuration refuses the section.
	virtual FName GetSaveKey() const override;
	virtual int32 GetSaveVersion() const override;
	virtual void WriteSave(FSaveSection& Section) const override;
	virtual bool ReadSave(const FSaveSection& Section, int32 SavedVersion) override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaTime) override;

private:
	void DrawDebugState() const;
	void OnBrewComplete();
	void TryStartBrewing();
	// Moves the finished brew to the shared inventory. If it does not fit, the cauldron stays Ready and nothing is lost.
	void CollectOutput();

	// The player's stock is the hotbar plus the inventory.
	bool CanAfford(const FCauldronRecipe& Recipe, const UHotbarSubsystem& Hotbar) const;

	// Returns the index of the first affordable recipe in array order, INDEX_NONE if none.
	int32 FindFirstAffordableRecipe(const UHotbarSubsystem& Hotbar) const;

// -----------PROPERTIES-----------
protected:
	UPROPERTY(BlueprintReadOnly, VisibleAnywhere, Category = "Cauldron")
	TObjectPtr<UStaticMeshComponent> MeshComponent;

private:
	UPROPERTY(VisibleInstanceOnly, Category = "Cauldron")
	ECauldronState CurrentState = ECauldronState::Idle;

	// Tried in order: the first affordable recipe wins (temporary rule until a recipe selection UI exists).
	UPROPERTY(EditAnywhere, Category = "Cauldron")
	TArray<FCauldronRecipe> Recipes;

	// Index into Recipes of the brew in progress (or ready to collect), INDEX_NONE when idle.
	UPROPERTY(VisibleInstanceOnly, Category = "Cauldron")
	int32 ActiveRecipeIndex = INDEX_NONE;

	// Debug sphere above the cauldron (grey = idle, red = brewing, green = ready) with the active recipe and its progress.
	UPROPERTY(EditAnywhere, Category = "Cauldron|Debug")
	bool bShowDebug = true;

	float BrewStartTime = 0.0f;
	FTimerHandle BrewTimerHandle;
};
