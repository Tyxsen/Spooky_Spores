// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "UObject/WeakInterfacePtr.h"
#include "Save/SaveParticipant.h"
#include "SaveSubsystem.generated.h"

class AActor;
struct FParsedSaveFile;

DECLARE_LOG_CATEGORY_EXTERN(LogSave, Log, All);

namespace SaveKeys
{
	// Key of an actor placed in the level: "<Family>.<actor name>". The name is stored in the level file, so it is stable
	// between sessions. NAME_None if Actor is null or Family is empty.
	SPOOKY_SPORES_API FName ForPlacedActor(FName Family, const AActor* Actor);
}

// What a slot shows without being loaded: when it was written and the facts its participants chose to expose.
USTRUCT(BlueprintType)
struct FSaveSlotHeader
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, VisibleAnywhere, Category = "Save")
	FDateTime SavedAtUtc = FDateTime(0);

	UPROPERTY(BlueprintReadOnly, VisibleAnywhere, Category = "Save")
	TMap<FName, FString> Metadata;
};

// Outcome of one load, in counts. Participants are sections read by key; dynamic actors are the recreated ones.
struct FSaveLoadReport
{
	// False if the file was refused as a whole (missing, corrupt, too big, newer format): nothing was applied.
	bool bFileUsable = false;

	// Participants whose ReadSave accepted their section.
	int32 Applied = 0;

	// Participants whose section was refused (newer version, ReadSave returned false, dependency cycle).
	int32 Refused = 0;

	// Sections in the file that no registered participant claims (ignored).
	int32 UnknownSections = 0;

	// Registered participants without a section in the file (left at their defaults, ReadSave not called).
	int32 MissingSections = 0;

	int32 DynamicRecreated = 0;
	int32 DynamicRejected = 0;
};

/**
 * Generic save framework. Participants (ISaveParticipant) register themselves and write/read one section each;
 * this subsystem only talks to that interface, never to a game type. Slots are JSON files named by the caller.
 * Lives on the GameInstance, so it survives a level reload: that is how a load requested before travelling is applied after it.
 * A loaded file is untrusted data: nothing is applied from a file that does not validate.
 */
UCLASS(BlueprintType)
class SPOOKY_SPORES_API USaveSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	// The save subsystem reached from any object of a world (or the GameInstance itself). Null if there is none.
	static USaveSubsystem* Get(const UObject* WorldContext);

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	// Refused (false) if Participant is null, its key is NAME_None or already taken (the first registration wins).
	bool RegisterParticipant(ISaveParticipant* Participant);

	// True if it was registered. Stale entries (destroyed participants) are dropped at the same time.
	bool UnregisterParticipant(ISaveParticipant* Participant);

	// For an actor spawned at runtime: it is destroyed and recreated by a load. The actor must implement ISaveParticipant.
	bool RegisterDynamicActor(AActor* Actor);
	bool UnregisterDynamicActor(AActor* Actor);

	// Writes every registered participant into the slot (atomically: the old file stays intact on failure).
	UFUNCTION(BlueprintCallable, Category = "Save")
	bool SaveGame(const FString& Slot);

	// Applies the slot to the current world. False if the file was refused as a whole.
	UFUNCTION(BlueprintCallable, Category = "Save")
	bool LoadGame(const FString& Slot);

	// Same as LoadGame, with the counts of what was applied, refused, ignored.
	bool LoadGameWithReport(const FString& Slot, FSaveLoadReport& OutReport);

	// Remembers the slot, then reloads LevelName; the slot is applied once, after every actor has begun play.
	// With NAME_None the level is not reloaded: the slot is only remembered (see ApplyPendingLoad).
	UFUNCTION(BlueprintCallable, Category = "Save")
	void RequestLoad(const FString& Slot, FName LevelName);

	bool HasPendingLoad() const;

	// Applies (once) the slot remembered by RequestLoad. False if nothing was pending or the load failed.
	// Called by the world's begin play after a reload; callable directly to apply on the current world.
	bool ApplyPendingLoad();

	UFUNCTION(BlueprintCallable, Category = "Save")
	bool DoesSlotExist(const FString& Slot) const;

	UFUNCTION(BlueprintCallable, Category = "Save")
	bool DeleteSlot(const FString& Slot);

	UFUNCTION(BlueprintCallable, BlueprintPure = false, Category = "Save")
	TArray<FString> ListSlots() const;

	// Reads the header only: no participant is called. False if the file is missing or refused.
	UFUNCTION(BlueprintCallable, BlueprintPure = false, Category = "Save")
	bool ReadSlotHeader(const FString& Slot, FSaveSlotHeader& OutHeader) const;

	// Replaces the folder the slots are stored in (tests). Default: Saved/SaveGames.
	void SetSaveDirectory(const FString& Directory);

private:
	FString GetSaveDirectory() const;
	FString GetSlotPath(const FString& Slot) const;

	// 1 to 32 characters among A-Z a-z 0-9 _ - (so a slot can never point outside the save folder).
	static bool IsValidSlotName(const FString& Slot);

	// World to spawn into: the GameInstance's, else the one of a live participant or dynamic actor (tests).
	UWorld* ResolveWorld() const;

	void PurgeStale();

	// Live participants of the keyed list, as a copy (a participant can register or unregister while they are called).
	TArray<TWeakInterfacePtr<ISaveParticipant>> CopyParticipants() const;

	void ApplyKeyedSections(FParsedSaveFile& Parsed, FSaveLoadReport& Report);
	// Destroys the registered dynamic actors (they are recreated from the file afterwards).
	void DestroyDynamicActors();

	// World is the one resolved before DestroyDynamicActors (it may depend on a dynamic actor that is gone since).
	void RecreateDynamicActors(const FParsedSaveFile& Parsed, UWorld* World, FSaveLoadReport& Report);

// -----------PROPERTIES-----------
private:
	// Participants and dynamic actors are weak: a destroyed one is simply ignored (and purged).
	TArray<TWeakInterfacePtr<ISaveParticipant>> Participants;
	TArray<TWeakObjectPtr<AActor>> DynamicActors;

	FString SaveDirectory;

	// Slot waiting for the next world to begin play (empty = none).
	FString PendingLoadSlot;
};
