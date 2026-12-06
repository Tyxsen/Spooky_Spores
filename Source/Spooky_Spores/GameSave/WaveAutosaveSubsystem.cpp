// Fill out your copyright notice in the Description page of Project Settings.


#include "GameSave/WaveAutosaveSubsystem.h"

#include "Engine/World.h"
#include "Enemies/EnemyWaveSpawner.h"
#include "Enemies/WaveSpawnerSubsystem.h"
#include "GameSave/SaveSlotNames.h"
#include "Save/SaveSubsystem.h"
#include "Spooky_Spores.h"
#include "TimerManager.h"

void UWaveAutosaveSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	// The registry must exist before this subsystem listens to it
	UWaveSpawnerSubsystem* WaveRegistry = Collection.InitializeDependency<UWaveSpawnerSubsystem>();
	if (!WaveRegistry)
	{
		UE_LOG(LogSpooky_Spores, Error, TEXT("WaveAutosave: no wave spawner registry, the autosave is disabled"));
		return;
	}

	ConnectToRegistry(*WaveRegistry);
}

void UWaveAutosaveSubsystem::ConnectToRegistry(UWaveSpawnerSubsystem& WaveRegistry)
{
	Registry = &WaveRegistry;

	WaveRegistry.OnSpawnerRegistered.AddUObject(this, &UWaveAutosaveSubsystem::HandleSpawnerRegistered);

	// A spawner registered before this subsystem listened would never be announced again (the binding itself is unique: AddUniqueDynamic)
	if (AEnemyWaveSpawner* ExistingSpawner = WaveRegistry.GetWaveSpawner())
	{
		HandleSpawnerRegistered(ExistingSpawner);
	}
}

void UWaveAutosaveSubsystem::Deinitialize()
{
	if (UWaveSpawnerSubsystem* WaveRegistry = Registry.Get())
	{
		WaveRegistry->OnSpawnerRegistered.RemoveAll(this);
	}
	if (AEnemyWaveSpawner* Spawner = BoundSpawner.Get())
	{
		Spawner->OnWaveCleared.RemoveDynamic(this, &UWaveAutosaveSubsystem::HandleWaveCleared);
	}

	Super::Deinitialize();
}

void UWaveAutosaveSubsystem::HandleSpawnerRegistered(AEnemyWaveSpawner* Spawner)
{
	if (!Spawner) return;

	BoundSpawner = Spawner;
	Spawner->OnWaveCleared.AddUniqueDynamic(this, &UWaveAutosaveSubsystem::HandleWaveCleared);
}

void UWaveAutosaveSubsystem::HandleWaveCleared(int32)
{
	// Next frame, not now: the spawner is still inside its broadcast (see the class comment)
	GetWorld()->GetTimerManager().SetTimerForNextTick(this, &UWaveAutosaveSubsystem::WriteAutosave);
}

void UWaveAutosaveSubsystem::WriteAutosave()
{
	USaveSubsystem* SaveSubsystem = USaveSubsystem::Get(this);
	if (!SaveSubsystem)
	{
		UE_LOG(LogSpooky_Spores, Warning, TEXT("WaveAutosave: no save subsystem, the wave was not saved"));
		return;
	}

	if (!SaveSubsystem->SaveGame(SaveSlotNames::Auto.ToString()))
	{
		UE_LOG(LogSpooky_Spores, Warning, TEXT("WaveAutosave: writing the slot '%s' failed"), *SaveSlotNames::Auto.ToString());
	}
}
