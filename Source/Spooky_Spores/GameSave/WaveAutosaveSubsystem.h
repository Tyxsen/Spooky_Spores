// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "WaveAutosaveSubsystem.generated.h"

class AEnemyWaveSpawner;
class UWaveSpawnerSubsystem;

/**
 * Writes the Auto slot when a wave is cleared. Lives in GameSave/ because it is the game that links the wave spawner to the
 * save core (Save/ knows nothing about waves).
 * The write happens on the next frame: AEnemyWaveSpawner broadcasts OnWaveCleared BEFORE it arms the timer of the next wave,
 * so a state read during the broadcast would be inconsistent.
 * One OnWaveCleared per cleared wave, the last one included (OnAllWavesCleared is not used): one write per wave.
 */
UCLASS()
class SPOOKY_SPORES_API UWaveAutosaveSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	// Listens to the registry and binds the spawner it already holds, if any. Called by Initialize.
	// Public as a test seam: a world subsystem can not be initialized a second time from a test.
	void ConnectToRegistry(UWaveSpawnerSubsystem& WaveRegistry);

private:
	// Actors begin play after the world subsystems: the spawner is not there yet at Initialize / OnWorldBeginPlay,
	// so the subscription is made when the registry announces it.
	void HandleSpawnerRegistered(AEnemyWaveSpawner* Spawner);

	UFUNCTION()
	void HandleWaveCleared(int32 WaveIndex);

	// Writes the Auto slot. A failure is only logged (no UI).
	void WriteAutosave();

// -----------PROPERTIES-----------
private:
	TWeakObjectPtr<UWaveSpawnerSubsystem> Registry;

	TWeakObjectPtr<AEnemyWaveSpawner> BoundSpawner;
};
