// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Resources/ResourceTypes.h"
#include "GameFramework/Actor.h"
#include "Interaction/Interactable.h"
#include "Save/SaveParticipant.h"
#include "FieldPlot.generated.h"

class UBaseInventorySubsystem;
class UHotbarSubsystem;

UENUM()
enum class EFieldState : uint8
{
	Empty,
	Growing,
	Grown
};

// Also a save participant (key "Field.<actor name>"): { Class, State, GrowthRemaining }.
UCLASS()
class SPOOKY_SPORES_API AFieldPlot : public AActor, public IInteractable, public ISaveParticipant
{
	GENERATED_BODY()
	
// -----------FUNCTIONS-----------
public:
	// Sets default values for this actor's properties
	AFieldPlot();

	virtual void OnInteract_Implementation(AActor* InteractingActor) override;

	// Left click: always consumed (no attack on a field). Grown = harvest (Performed, or Claimed if refused for lack of room), Empty / Growing = Claimed.
	virtual EPrimaryInteractResult OnPrimaryInteract_Implementation(AActor* InteractingActor) override;

	UFUNCTION(BlueprintPure, Category = "Farming")
	bool IsReadyToHarvest() const;

	EFieldState GetState() const { return CurrentState; }

	// ISaveParticipant: GrowthRemaining is written for a Growing field only. Reading re-arms the growth timer with the saved
	// remaining time (not GrowthDuration) and notifies the field subsystem once. Servant reservations are not saved.
	virtual FName GetSaveKey() const override;
	virtual int32 GetSaveVersion() const override;
	virtual void WriteSave(FSaveSection& Section) const override;
	virtual bool ReadSave(const FSaveSection& Section, int32 SavedVersion) override;

	// Harvests without spawning drops: on a Grown field, fills OutYield (total amount per type) and empties the field.
	// Returns false (field untouched, OutYield empty) otherwise. The caller decides where the yield goes.
	bool TryHarvestYield(TMap<EResourceType, int32>& OutYield);

	UFUNCTION(BlueprintPure, Category = "Farming")
	bool IsReadyToPlant() const;

	UFUNCTION(BlueprintPure, Category = "Farming")
	int32 GetSeedCost() const;

	// Plants on an Empty field: spends SeedCost seeds from SeedSource and starts the growth.
	// Returns false (field and inventory untouched) if the field is not Empty, SeedSource is null or holds too few seeds.
	// Shared by the player (OnInteract) and the servants.
	UFUNCTION(BlueprintCallable, Category = "Farming")
	bool TryPlant(UBaseInventorySubsystem* SeedSource);

	// Plants on an Empty field, paying SeedCost from the ACTIVE hotbar slot only. False (nothing changes) if the field is not Empty,
	// Hotbar is null or the active slot holds too few seeds.
	bool TryPlantFromActiveSlot(UHotbarSubsystem* Hotbar);

	// What a harvest yields, from HarvestDrops: Amount * SpawnCount per type, whether or not the entry has a DropClass.
	// Lets a caller check that it fits somewhere before calling TryHarvestYield.
	TMap<EResourceType, int32> GetHarvestYield() const;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaTime) override;

private:
	void OnGrowthComplete();

	// Starts the growth timer and enters the Growing state (the seeds are already paid).
	void StartGrowth();
	// True if harvested (drops spawned, field emptied); false if refused (field stays Grown).
	bool Harvest(AActor* HarvestingActor);

	// Only place that changes CurrentState: tells the field subsystem so that servants react without polling.
	void SetState(EFieldState NewState);

// -----------PROPERTIES-----------
protected:
	UPROPERTY(BlueprintReadOnly, VisibleAnywhere, Category = "Farming")
	TObjectPtr<UStaticMeshComponent> MeshComponent;

private:
	UPROPERTY(VisibleInstanceOnly, Category = "Farming")
	EFieldState CurrentState = EFieldState::Empty;
	
	UPROPERTY(EditAnywhere, Category = "Farming")
	int32 SeedCost = 1;

	UPROPERTY(EditAnywhere, Category = "Farming")
	float GrowthDuration = 30.0f;

	UPROPERTY(EditAnywhere, Category = "Farming")
	TArray<FResourceDropEntry> HarvestDrops;

	UPROPERTY(EditAnywhere, Category = "Farming")
	float DropSpawnRadius = 30.0f;

	FTimerHandle GrowthTimerHandle;
};
