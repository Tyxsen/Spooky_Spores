// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Save/SaveParticipant.h"
#include "Servants/ServantTask.h"
#include "ServantSubsystem.generated.h"

class AServant;

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnServantAssignmentsChanged);

// Bound of a servant number read from a save file (the game never gets near it)
inline constexpr int32 MaxSavedServantNumber = 1000000;

// One registered servant. Weak pointer: the registry never keeps a servant alive and never dangles.
struct FServantTaskEntry
{
	TWeakObjectPtr<AServant> Servant;
	EServantTask Task = EServantTask::Unassigned;
	int32 Number = 0;
};

/**
 * Registry of the servants of a world and single source of truth for their task.
 * Servants register on BeginPlay and unregister on EndPlay. Nothing is stored on AServant,
 * so a task can never change without OnAssignmentsChanged being broadcast.
 * Also a save participant (key "Servants"): it saves the number counter; the servants themselves are dynamic save actors.
 */
UCLASS()
class SPOOKY_SPORES_API UServantSubsystem : public UWorldSubsystem, public ISaveParticipant
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	// ISaveParticipant: { LastServantNumber }. Metadata: Servants = number of living servants.
	virtual FName GetSaveKey() const override;
	virtual int32 GetSaveVersion() const override;
	virtual void WriteSave(FSaveSection& Section) const override;
	virtual bool ReadSave(const FSaveSection& Section, int32 SavedVersion) override;
	virtual void CollectSaveMetadata(TMap<FName, FString>& OutMetadata) const override;

	// Returns true only if the task actually changed (broadcasts OnAssignmentsChanged in that case).
	UFUNCTION(BlueprintCallable, Category = "Servant|Task")
	bool AssignTask(AServant* Servant, EServantTask NewTask);

	// Unassigned if the servant is not registered.
	UFUNCTION(BlueprintPure, Category = "Servant|Task")
	EServantTask GetServantTask(const AServant* Servant) const;

	// Servants with this task, in registration order.
	UFUNCTION(BlueprintPure, Category = "Servant|Task")
	TArray<AServant*> GetServantsWithTask(EServantTask Task) const;

	// Display number ("Servant N"), 0 if the servant is not registered. Numbers are never reused.
	UFUNCTION(BlueprintPure, Category = "Servant|Task")
	int32 GetServantNumber(const AServant* Servant) const;

	UFUNCTION(BlueprintPure, Category = "Servant|Task")
	int32 GetServantCount() const;

	UFUNCTION(BlueprintPure, Category = "Servant|Task")
	bool IsServantRegistered(const AServant* Servant) const;

	// Called by AServant::BeginPlay / EndPlay only. Duplicates and unknown servants are ignored.
	void RegisterServant(AServant* Servant);
	void UnregisterServant(AServant* Servant);

	// Same as RegisterServant for a servant restored from a save: it keeps its saved Task and Number, with a single
	// OnAssignmentsChanged. If Number is already taken by a living servant it gets a new number (and a warning).
	// LastServantNumber never goes down, so a number is never reused.
	void RegisterRestoredServant(AServant* Servant, EServantTask Task, int32 Number);

private:
	// INDEX_NONE if not registered
	int32 FindEntryIndex(const AServant* Servant) const;

// -----------PROPERTIES-----------
public:
	UPROPERTY(BlueprintAssignable, Category = "Servant|Task")
	FOnServantAssignmentsChanged OnAssignmentsChanged;

private:
	// Registration order
	TArray<FServantTaskEntry> Entries;

	// Last number handed out in this world
	int32 LastServantNumber = 0;
};
