// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Resources/ResourceTypes.h"
#include "GameFramework/Actor.h"
#include "Building/BuildingSubsystem.h"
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

// What the recipe menu shows for one recipe: its output, and each ingredient with what the player owns (hotbar + inventory).
USTRUCT(BlueprintType)
struct FCauldronRecipeView
{
	GENERATED_BODY()

	// Index into the cauldron's Recipes (stable even when invalid recipes are omitted from the list)
	UPROPERTY(BlueprintReadOnly, Category = "Cauldron")
	int32 RecipeIndex = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category = "Cauldron")
	EResourceType OutputType = EResourceType::Potion;

	UPROPERTY(BlueprintReadOnly, Category = "Cauldron")
	int32 OutputAmount = 1;

	UPROPERTY(BlueprintReadOnly, Category = "Cauldron")
	float BrewDuration = 0.0f;

	// Type, Required, Owned
	UPROPERTY(BlueprintReadOnly, Category = "Cauldron")
	TArray<FCostLine> Ingredients;

	// Every ingredient is owned in the required amount
	UPROPERTY(BlueprintReadOnly, Category = "Cauldron")
	bool bAffordable = false;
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

	// Collects a finished brew. Starting one goes through the recipe menu (OnSecondaryInteract) and TryStartRecipe.
	virtual void OnInteract_Implementation(AActor* InteractingActor) override;

	// Right click. Idle: opens the recipe menu (true if the screen opened). Ready: collects the output (true if collected).
	// Brewing: nothing (false).
	virtual bool OnSecondaryInteract_Implementation(AActor* InteractingActor) override;

	// One view per valid recipe (no ingredient = omitted), in array order, with the player's current stock.
	UFUNCTION(BlueprintPure, Category = "Cauldron")
	TArray<FCauldronRecipeView> MakeRecipeViews() const;

	// Starts this recipe. False, nothing changed, if not Idle, the index is invalid, the recipe has no ingredient or one
	// ingredient is missing. Otherwise every ingredient is spent (hotbar + inventory) and the brew starts.
	UFUNCTION(BlueprintCallable, Category = "Cauldron")
	bool TryStartRecipe(int32 RecipeIndex);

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
	// Moves the finished brew to the shared inventory. If it does not fit, the cauldron stays Ready and nothing is lost.
	// True if collected.
	bool CollectOutput();

	// The player's stock is the hotbar plus the inventory.
	bool CanAfford(const FCauldronRecipe& Recipe, const UHotbarSubsystem& Hotbar) const;

// -----------PROPERTIES-----------
protected:
	UPROPERTY(BlueprintReadOnly, VisibleAnywhere, Category = "Cauldron")
	TObjectPtr<UStaticMeshComponent> MeshComponent;

private:
	UPROPERTY(VisibleInstanceOnly, Category = "Cauldron")
	ECauldronState CurrentState = ECauldronState::Idle;

	// Offered by the recipe menu in array order.
	UPROPERTY(EditAnywhere, Category = "Cauldron")
	TArray<FCauldronRecipe> Recipes;

	// Index into Recipes of the brew in progress (or ready to collect), INDEX_NONE when idle.
	UPROPERTY(VisibleInstanceOnly, Category = "Cauldron")
	int32 ActiveRecipeIndex = INDEX_NONE;

	// Debug sphere above the cauldron (grey = idle, red = brewing, green = ready) with the active recipe and its progress.
	UPROPERTY(EditAnywhere, Category = "Cauldron|Debug")
	bool bShowDebug = true;

	// Id of the UIEntries entry of the recipe menu (must match the entry's Id in the controller Blueprint).
	UPROPERTY(EditAnywhere, Category = "Cauldron|UI")
	FName RecipeMenuId = TEXT("CauldronRecipes");

	float BrewStartTime = 0.0f;
	FTimerHandle BrewTimerHandle;
};
