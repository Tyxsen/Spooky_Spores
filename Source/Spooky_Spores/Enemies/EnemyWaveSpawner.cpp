#include "Enemies/EnemyWaveSpawner.h"
#include "Enemies/EnemyPathSpline.h"
#include "Enemies/EnemySoldier.h"
#include "Enemies/WaveSpawnerSubsystem.h"
#include "Save/SaveSubsystem.h"
#include "Components/SceneComponent.h"
#include "Components/SplineComponent.h"
#include "Engine/World.h"
#include "TimerManager.h"
#include "Spooky_Spores.h"

namespace
{
	// Placeholder wave count and size, to tune in the placed instance.
	constexpr int32 DefaultWaveCount = 20;
	constexpr int32 PlaceholderEnemyCount = 3;

	// Bounds of a saved timer remaining (the file is untrusted); a written remaining is never below the minimum
	constexpr float MinSavedTimerRemaining = 0.01f;
	constexpr float MaxSavedTimerRemaining = 86400.0f;
}

AEnemyWaveSpawner::AEnemyWaveSpawner()
{
	PrimaryActorTick.bCanEverTick = false;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	Waves.SetNum(DefaultWaveCount);
	for (FEnemyWaveEntry& Entry : Waves)
	{
		Entry.Count = PlaceholderEnemyCount;
	}
}

void AEnemyWaveSpawner::BeginPlay()
{
	Super::BeginPlay();

	// Lets the UI and the autosave reach the spawner without a level reference
	if (UWaveSpawnerSubsystem* Registry = GetWorld()->GetSubsystem<UWaveSpawnerSubsystem>())
	{
		Registry->RegisterSpawner(this);
	}

	if (bAutoStart)
	{
		GetWorldTimerManager().SetTimer(WaveTimerHandle, this, &AEnemyWaveSpawner::StartWaves, FirstWaveDelay, false);
	}

	// Registered at BeginPlay: a load is applied after every actor has begun play, so this spawner is there to receive it
	if (USaveSubsystem* SaveSubsystem = USaveSubsystem::Get(this))
	{
		SaveSubsystem->RegisterParticipant(this);
	}
}

void AEnemyWaveSpawner::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (USaveSubsystem* SaveSubsystem = USaveSubsystem::Get(this))
	{
		SaveSubsystem->UnregisterParticipant(this);
	}

	if (UWorld* World = GetWorld())
	{
		if (UWaveSpawnerSubsystem* Registry = World->GetSubsystem<UWaveSpawnerSubsystem>())
		{
			Registry->UnregisterSpawner(this);
		}
	}

	Super::EndPlay(EndPlayReason);
}

void AEnemyWaveSpawner::StartWaves()
{
	if (bIsRunning) return;

	if (!PathSplineActor)
	{
		UE_LOG(LogSpooky_Spores, Error, TEXT("WaveSpawner %s has no PathSplineActor, cannot start waves."), *GetNameSafe(this));
		return;
	}
	if (Waves.IsEmpty())
	{
		UE_LOG(LogSpooky_Spores, Error, TEXT("WaveSpawner %s has an empty Waves array, cannot start waves."), *GetNameSafe(this));
		return;
	}

	// Cancels a pending auto-start timer (no-op when StartWaves is the timer callback itself).
	GetWorldTimerManager().ClearTimer(WaveTimerHandle);

	bIsRunning = true;
	CurrentWaveIndex = -1;
	BeginWave(0);
}

void AEnemyWaveSpawner::StopWaves()
{
	GetWorldTimerManager().ClearTimer(WaveTimerHandle);
	GetWorldTimerManager().ClearTimer(SpawnTimerHandle);

	for (const TWeakObjectPtr<AEnemySoldier>& Soldier : AliveSoldiers)
	{
		if (Soldier.IsValid())
		{
			Soldier->OnDestroyed.RemoveDynamic(this, &AEnemyWaveSpawner::HandleSoldierDestroyed);
		}
	}
	AliveSoldiers.Reset();

	bIsRunning = false;
	bIsWaveInProgress = false;
}

int32 AEnemyWaveSpawner::GetWaveIndex() const
{
	return CurrentWaveIndex;
}

bool AEnemyWaveSpawner::IsWaveActive() const
{
	return bIsRunning && bIsWaveInProgress;
}

void AEnemyWaveSpawner::BeginWave(int32 WaveIndex)
{
	CurrentWaveIndex = WaveIndex;
	SpawnedInCurrentWave = 0;
	CurrentWaveSize = 0;
	bIsWaveInProgress = true;

	const FEnemyWaveEntry& Entry = Waves[WaveIndex];
	if (!Entry.EnemyClass)
	{
		UE_LOG(LogSpooky_Spores, Error, TEXT("WaveSpawner %s: wave %d has no EnemyClass, the wave is empty."), *GetNameSafe(this), WaveIndex);
	}
	else if (Entry.Count > 0)
	{
		CurrentWaveSize = Entry.Count;
	}

	OnWaveStarted.Broadcast(WaveIndex);
	// A listener may have called StopWaves.
	if (!bIsRunning) return;

	if (CurrentWaveSize == 0)
	{
		HandleWaveCleared();
		return;
	}

	// Armed before the first spawn: SpawnNextSoldier clears it once the wave is fully spawned.
	if (CurrentWaveSize > 1)
	{
		GetWorldTimerManager().SetTimer(SpawnTimerHandle, this, &AEnemyWaveSpawner::SpawnNextSoldier, SpawnStagger, true);
	}
	SpawnNextSoldier();
}

void AEnemyWaveSpawner::SpawnNextSoldier()
{
	USplineComponent* Spline = PathSplineActor->GetSplineComponent();
	const FVector SpawnLocation = Spline->GetLocationAtSplinePoint(0, ESplineCoordinateSpace::World);
	FRotator SpawnRotation = Spline->GetDirectionAtSplinePoint(0, ESplineCoordinateSpace::World).Rotation();
	// A character stays upright: only the heading of the tangent is used.
	SpawnRotation.Pitch = 0.0f;
	SpawnRotation.Roll = 0.0f;
	const FTransform SpawnTransform(SpawnRotation, SpawnLocation);

	// Deferred spawn: the path must be set before FinishSpawning, because OnPossess reads it.
	AEnemySoldier* Soldier = GetWorld()->SpawnActorDeferred<AEnemySoldier>(
		Waves[CurrentWaveIndex].EnemyClass, SpawnTransform, nullptr, nullptr,
		ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn);
	if (Soldier)
	{
		Soldier->SetPathSplineActor(PathSplineActor);
		Soldier->FinishSpawning(SpawnTransform);
	}

	++SpawnedInCurrentWave;
	if (SpawnedInCurrentWave >= CurrentWaveSize)
	{
		GetWorldTimerManager().ClearTimer(SpawnTimerHandle);
	}

	// A soldier already destroyed at spawn counts as dead: never bound, never alive.
	if (IsValid(Soldier))
	{
		Soldier->OnDestroyed.AddDynamic(this, &AEnemyWaveSpawner::HandleSoldierDestroyed);
		AliveSoldiers.Add(Soldier);
	}

	if (IsCurrentWaveFinished())
	{
		HandleWaveCleared();
	}
}

void AEnemyWaveSpawner::StartNextWave()
{
	BeginWave(CurrentWaveIndex + 1);
}

void AEnemyWaveSpawner::HandleSoldierDestroyed(AActor* DestroyedActor)
{
	const TWeakObjectPtr<AEnemySoldier> DestroyedSoldier(Cast<AEnemySoldier>(DestroyedActor));
	AliveSoldiers.RemoveSingleSwap(DestroyedSoldier);

	if (IsCurrentWaveFinished())
	{
		HandleWaveCleared();
	}
}

bool AEnemyWaveSpawner::IsCurrentWaveFinished() const
{
	return bIsRunning && bIsWaveInProgress && SpawnedInCurrentWave >= CurrentWaveSize && AliveSoldiers.IsEmpty();
}

void AEnemyWaveSpawner::HandleWaveCleared()
{
	// Reset before broadcasting: a listener may call StopWaves or re-enter through a synchronous callback.
	bIsWaveInProgress = false;
	const int32 ClearedIndex = CurrentWaveIndex;

	OnWaveCleared.Broadcast(ClearedIndex);
	if (!bIsRunning) return;

	if (ClearedIndex >= Waves.Num() - 1)
	{
		bIsRunning = false;
		OnAllWavesCleared.Broadcast();
		return;
	}

	GetWorldTimerManager().SetTimer(WaveTimerHandle, this, &AEnemyWaveSpawner::StartNextWave, WaveInterval, false);
}

FName AEnemyWaveSpawner::GetSaveKey() const
{
	return SaveKeys::ForPlacedActor(TEXT("WaveSpawner"), this);
}

int32 AEnemyWaveSpawner::GetSaveVersion() const
{
	return 1;
}

void AEnemyWaveSpawner::WriteSave(FSaveSection& Section) const
{
	Section.SetString(TEXT("Class"), GetClass()->GetPathName());
	Section.SetBool(TEXT("Running"), bIsRunning);

	if (IsWaveActive())
	{
		// Soldiers are not saved: the wave in progress comes back as "waiting before this same wave", a full interval away
		Section.SetInt(TEXT("WaveIndex"), CurrentWaveIndex - 1);
		Section.SetFloat(TEXT("TimerRemaining"), FMath::Max(WaveInterval, MinSavedTimerRemaining));
		return;
	}

	Section.SetInt(TEXT("WaveIndex"), CurrentWaveIndex);

	// GetTimerRemaining is -1 when the timer is not active (not started without auto-start, finished, stopped)
	const float Remaining = GetWorldTimerManager().GetTimerRemaining(WaveTimerHandle);
	if (Remaining >= 0.0f)
	{
		Section.SetFloat(TEXT("TimerRemaining"), FMath::Max(Remaining, MinSavedTimerRemaining));
	}
}

bool AEnemyWaveSpawner::ReadSave(const FSaveSection& Section, int32 SavedVersion)
{
	// Everything is validated before anything is changed. The index is checked against the current configuration.
	FString SavedClass;
	bool bReadRunning = false;
	int32 ReadWaveIndex = -1;
	if (!Section.TryGetString(TEXT("Class"), SavedClass) || SavedClass != GetClass()->GetPathName()
		|| !Section.TryGetBool(TEXT("Running"), bReadRunning)
		|| !Section.TryGetInt(TEXT("WaveIndex"), ReadWaveIndex, -1, Waves.Num() - 1))
	{
		return false;
	}

	const bool bHasTimer = Section.HasField(TEXT("TimerRemaining"));
	float ReadRemaining = 0.0f;
	if (bHasTimer && !Section.TryGetFloat(TEXT("TimerRemaining"), ReadRemaining, MinSavedTimerRemaining, MaxSavedTimerRemaining))
	{
		return false;
	}

	if (bReadRunning)
	{
		// Running always waits for the next wave: a timer, and a next wave that exists
		if (!bHasTimer || ReadWaveIndex > Waves.Num() - 2)
		{
			return false;
		}
	}
	else if (bHasTimer && ReadWaveIndex != -1)
	{
		// Not running with a timer = the auto-start delay of a spawner that never started
		return false;
	}

	// StopWaves clears the timer armed by BeginPlay (and the soldier bindings); no wave event is emitted from here
	StopWaves();
	CurrentWaveIndex = ReadWaveIndex;
	bIsRunning = bReadRunning;

	if (bReadRunning)
	{
		GetWorldTimerManager().SetTimer(WaveTimerHandle, this, &AEnemyWaveSpawner::StartNextWave, ReadRemaining, false);
	}
	else if (bHasTimer)
	{
		GetWorldTimerManager().SetTimer(WaveTimerHandle, this, &AEnemyWaveSpawner::StartWaves, ReadRemaining, false);
	}
	return true;
}

void AEnemyWaveSpawner::CollectSaveMetadata(TMap<FName, FString>& OutMetadata) const
{
	const int32 Cleared = CurrentWaveIndex + (IsWaveActive() ? 0 : 1);
	OutMetadata.Add(TEXT("Wave"), FString::Printf(TEXT("%d/%d"), Cleared, Waves.Num()));
}
