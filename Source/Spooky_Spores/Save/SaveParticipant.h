// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "Save/SaveSection.h"
#include "SaveParticipant.generated.h"

// C++ only: the signatures carry types that are not reflected (FSaveSection), so Blueprints cannot implement it.
UINTERFACE(NotBlueprintable)
class SPOOKY_SPORES_API USaveParticipant : public UInterface
{
	GENERATED_BODY()
};

/**
 * Something that has state to save. It writes and reads one section of the save file under a unique key.
 * Adding data to the save = implementing this interface and calling USaveSubsystem::RegisterParticipant
 * (or RegisterDynamicActor for an actor spawned at runtime). The save system knows nothing else about the implementer.
 */
class SPOOKY_SPORES_API ISaveParticipant
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	// Unique key of the section. Must be stable between sessions. Dynamic actors return NAME_None (they have no section of their own).
	virtual FName GetSaveKey() const = 0;

	// Version of the data written by WriteSave (>= 1). Raise it when the layout changes; ReadSave receives the saved one.
	virtual int32 GetSaveVersion() const = 0;

	virtual void WriteSave(FSaveSection& Section) const = 0;

	// Applies a section. Must validate everything before changing anything (all or nothing), and return false to refuse it.
	virtual bool ReadSave(const FSaveSection& Section, int32 SavedVersion) = 0;

	// Keys of the participants that must be read before this one.
	virtual TArray<FName> GetSaveDependencies() const { return TArray<FName>(); }

	// Called on every participant before any WriteSave (e.g. release a held object so it is written as a normal one).
	virtual void PrepareForSave() {}

	// Small facts shown in the slot list without loading the slot (e.g. "Wave"). The save system ignores their meaning.
	virtual void CollectSaveMetadata(TMap<FName, FString>& OutMetadata) const {}
};
