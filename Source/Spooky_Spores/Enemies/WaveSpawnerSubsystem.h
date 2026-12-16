// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "WaveSpawnerSubsystem.generated.h"

class AEnemyWaveSpawner;

// Broadcast when a spawner is accepted as THE spawner of the world (never for an ignored second one).
DECLARE_MULTICAST_DELEGATE_OneParam(FOnWaveSpawnerRegistered, AEnemyWaveSpawner*);

/**
 * One-entry registry so code that has no level reference (the save UI, the autosave) can reach the wave spawner.
 * The first registered spawner wins; later ones are ignored with an error. No spawner = no wave.
 */
UCLASS()
class SPOOKY_SPORES_API UWaveSpawnerSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	// Returns the registered spawner, or nullptr when none is registered (yet). Do not cache a nullptr result.
	UFUNCTION(BlueprintPure, Category = "Waves")
	AEnemyWaveSpawner* GetWaveSpawner() const;

	// True while a registered spawner has a wave in progress. The shared "in combat" criterion (save lock, management view).
	// False without a spawner, with a stopped spawner, or between two waves. Does not cover a lone enemy outside a wave.
	UFUNCTION(BlueprintPure, Category = "Waves")
	bool IsWaveActive() const;

	// Called by AEnemyWaveSpawner::BeginPlay / EndPlay only.
	void RegisterSpawner(AEnemyWaveSpawner* Spawner);
	void UnregisterSpawner(AEnemyWaveSpawner* Spawner);

// -----------PROPERTIES-----------
public:
	// Actors begin play AFTER the world subsystems (UWorld::BeginPlay), so a subsystem cannot find the spawner at its own
	// OnWorldBeginPlay: it listens to this instead.
	FOnWaveSpawnerRegistered OnSpawnerRegistered;

private:
	TWeakObjectPtr<AEnemyWaveSpawner> RegisteredSpawner;
};
