// Fill out your copyright notice in the Description page of Project Settings.


#include "Enemies/WaveSpawnerSubsystem.h"

#include "Enemies/EnemyWaveSpawner.h"
#include "Spooky_Spores.h"

AEnemyWaveSpawner* UWaveSpawnerSubsystem::GetWaveSpawner() const
{
	return RegisteredSpawner.Get();
}

bool UWaveSpawnerSubsystem::IsWaveActive() const
{
	const AEnemyWaveSpawner* Spawner = RegisteredSpawner.Get();
	return Spawner && Spawner->IsWaveActive();
}

void UWaveSpawnerSubsystem::RegisterSpawner(AEnemyWaveSpawner* Spawner)
{
	if (!Spawner) return;

	AEnemyWaveSpawner* Current = RegisteredSpawner.Get();
	if (Current == Spawner) return;

	if (Current)
	{
		// Deterministic: the first spawner stays, the second is ignored.
		UE_LOG(LogSpooky_Spores, Error, TEXT("Several wave spawners in one world: keeping %s, ignoring %s."),
			*Current->GetName(), *Spawner->GetName());
		return;
	}

	RegisteredSpawner = Spawner;
	OnSpawnerRegistered.Broadcast(Spawner);
}

void UWaveSpawnerSubsystem::UnregisterSpawner(AEnemyWaveSpawner* Spawner)
{
	// Only the registered instance can unregister itself (an ignored second spawner must not clear the first).
	if (Spawner && RegisteredSpawner.Get() == Spawner)
	{
		RegisteredSpawner.Reset();
	}
}
