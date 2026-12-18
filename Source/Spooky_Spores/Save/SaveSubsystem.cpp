// Fill out your copyright notice in the Description page of Project Settings.


#include "Save/SaveSubsystem.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Engine/EngineTypes.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineDefines.h"
#include "GameFramework/Actor.h"
#include "HAL/FileManager.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "UObject/SoftObjectPath.h"

DEFINE_LOG_CATEGORY(LogSave);

namespace
{
	// Layout version of the file itself (not of a participant's data).
	constexpr int32 SaveFormatVersion = 1;

	// A bigger file is refused unread (hand-edited or hostile), and never written.
	constexpr int64 SaveMaxFileBytes = 8 * 1024 * 1024;

	// More dynamic actors than this in a file: the excess is rejected.
	constexpr int32 SaveMaxDynamicActors = 1000;

	constexpr int32 SaveMaxSlotNameLength = 32;

	// Metadata keys become FNames: a longer one is ignored rather than trusted.
	constexpr int32 SaveMaxMetadataKeyLength = 128;

	// A saved actor class path longer than this is rejected before it becomes a FName (limit 1023 per segment).
	constexpr int32 SaveMaxClassPathLength = 512;

	const TCHAR* const SaveFileExtension = TEXT(".json");
}

// A file that passed validation, ready to be applied. Sections are keyed by their lowercase key (FName comparison ignores case).
struct FParsedSaveSection
{
	int32 Version = 0;
	TSharedPtr<FJsonObject> Data;
	bool bClaimed = false;
};

struct FParsedSaveFile
{
	FDateTime SavedAtUtc = FDateTime(0);
	TMap<FName, FString> Metadata;
	TMap<FString, FParsedSaveSection> Sections;

	// Raw entries: each one is checked when its actor is recreated (a bad entry is rejected alone, not the file).
	TArray<TSharedPtr<FJsonValue>> Dynamic;
};

namespace
{
	// Reads and validates a slot file. Everything that makes the file unusable as a whole is checked here, before any apply.
	bool ParseSaveFile(const FString& Path, FParsedSaveFile& OutParsed)
	{
		IFileManager& FileManager = IFileManager::Get();

		const int64 FileSize = FileManager.FileSize(*Path);
		if (FileSize < 0)
		{
			UE_LOG(LogSave, Log, TEXT("Save file '%s' does not exist"), *Path);
			return false;
		}
		if (FileSize == 0 || FileSize > SaveMaxFileBytes)
		{
			UE_LOG(LogSave, Error, TEXT("Save file '%s' refused: size %lld bytes (max %lld)"), *Path, FileSize, SaveMaxFileBytes);
			return false;
		}

		TArray<uint8> Bytes;
		if (!FFileHelper::LoadFileToArray(Bytes, *Path))
		{
			UE_LOG(LogSave, Error, TEXT("Save file '%s' could not be read"), *Path);
			return false;
		}

		// Written as UTF-8; a BOM (added by some text editors) is skipped
		int32 FirstByte = 0;
		if (Bytes.Num() >= 3 && Bytes[0] == 0xEF && Bytes[1] == 0xBB && Bytes[2] == 0xBF)
		{
			FirstByte = 3;
		}
		const FUTF8ToTCHAR Converter(reinterpret_cast<const ANSICHAR*>(Bytes.GetData() + FirstByte), Bytes.Num() - FirstByte);
		const FString Content(Converter.Length(), Converter.Get());

		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Content);
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
		{
			UE_LOG(LogSave, Error, TEXT("Save file '%s' refused: not a JSON object"), *Path);
			return false;
		}

		const FSaveSection RootSection(Root);

		int32 FileFormatVersion = 0;
		if (!RootSection.TryGetInt(TEXT("FormatVersion"), FileFormatVersion, 1, MAX_int32))
		{
			UE_LOG(LogSave, Error, TEXT("Save file '%s' refused: missing or invalid FormatVersion"), *Path);
			return false;
		}
		if (FileFormatVersion > SaveFormatVersion)
		{
			UE_LOG(LogSave, Error, TEXT("Save file '%s' refused: format %d is newer than the supported %d"), *Path, FileFormatVersion, SaveFormatVersion);
			return false;
		}

		FString SavedAtText;
		if (!RootSection.TryGetString(TEXT("SavedAtUtc"), SavedAtText) || !FDateTime::ParseIso8601(*SavedAtText, OutParsed.SavedAtUtc))
		{
			UE_LOG(LogSave, Error, TEXT("Save file '%s' refused: missing or invalid SavedAtUtc"), *Path);
			return false;
		}

		// Metadata: optional, but an object when present
		const TSharedPtr<FJsonValue> MetadataValue = Root->TryGetField(TEXT("Metadata"));
		if (MetadataValue.IsValid())
		{
			if (MetadataValue->Type != EJson::Object)
			{
				UE_LOG(LogSave, Error, TEXT("Save file '%s' refused: Metadata is not an object"), *Path);
				return false;
			}
			for (const auto& Pair : MetadataValue->AsObject()->Values)
			{
				const FString MetadataKey(*Pair.Key);
				if (MetadataKey.IsEmpty() || MetadataKey.Len() > SaveMaxMetadataKeyLength || !Pair.Value.IsValid() || Pair.Value->Type != EJson::String)
				{
					UE_LOG(LogSave, Warning, TEXT("Save file '%s': metadata entry '%s' ignored"), *Path, *MetadataKey);
					continue;
				}
				OutParsed.Metadata.Add(FName(*MetadataKey), Pair.Value->AsString());
			}
		}

		// Sections: optional, but an object of { Version >= 1, Data object } when present
		const TSharedPtr<FJsonValue> SectionsValue = Root->TryGetField(TEXT("Sections"));
		if (SectionsValue.IsValid())
		{
			if (SectionsValue->Type != EJson::Object)
			{
				UE_LOG(LogSave, Error, TEXT("Save file '%s' refused: Sections is not an object"), *Path);
				return false;
			}
			for (const auto& Pair : SectionsValue->AsObject()->Values)
			{
				const FString SectionKey(*Pair.Key);
				if (!Pair.Value.IsValid() || Pair.Value->Type != EJson::Object)
				{
					UE_LOG(LogSave, Error, TEXT("Save file '%s' refused: section '%s' is not an object"), *Path, *SectionKey);
					return false;
				}

				const TSharedPtr<FJsonObject>& SectionObject = Pair.Value->AsObject();
				FParsedSaveSection ParsedSection;
				const TSharedPtr<FJsonObject>* DataObject = nullptr;
				if (!FSaveSection(SectionObject).TryGetInt(TEXT("Version"), ParsedSection.Version, 1, MAX_int32)
					|| !SectionObject->TryGetObjectField(TEXT("Data"), DataObject) || !DataObject || !DataObject->IsValid())
				{
					UE_LOG(LogSave, Error, TEXT("Save file '%s' refused: section '%s' has an invalid Version or Data"), *Path, *SectionKey);
					return false;
				}
				ParsedSection.Data = *DataObject;
				OutParsed.Sections.Add(SectionKey.ToLower(), ParsedSection);
			}
		}

		// Dynamic: optional, but a list when present
		const TSharedPtr<FJsonValue> DynamicValue = Root->TryGetField(TEXT("Dynamic"));
		if (DynamicValue.IsValid())
		{
			if (DynamicValue->Type != EJson::Array)
			{
				UE_LOG(LogSave, Error, TEXT("Save file '%s' refused: Dynamic is not a list"), *Path);
				return false;
			}
			OutParsed.Dynamic = DynamicValue->AsArray();
		}

		return true;
	}

	// Orders nodes (already sorted by key) so that every node comes after the ones it depends on.
	// Members of a dependency cycle are not ordered: they are returned in OutCycleMembers instead.
	void OrderByDependencies(const TArray<FName>& Keys, const TArray<TArray<FName>>& Dependencies,
		TArray<int32>& OutOrder, TSet<int32>& OutCycleMembers)
	{
		const int32 NodeCount = Keys.Num();

		TArray<TArray<int32>> Edges;
		Edges.SetNum(NodeCount);
		for (int32 Node = 0; Node < NodeCount; ++Node)
		{
			for (const FName DependencyKey : Dependencies[Node])
			{
				const int32 DependencyIndex = Keys.IndexOfByKey(DependencyKey);
				if (DependencyIndex == INDEX_NONE)
				{
					UE_LOG(LogSave, Warning, TEXT("Save participant '%s' depends on '%s', which is not registered: loaded anyway"),
						*Keys[Node].ToString(), *DependencyKey.ToString());
					continue;
				}
				Edges[Node].Add(DependencyIndex);
			}
		}

		// A node is in a cycle if it can reach itself by following its dependencies
		for (int32 Start = 0; Start < NodeCount; ++Start)
		{
			TArray<int32> Stack = Edges[Start];
			TBitArray<> Visited(false, NodeCount);
			while (Stack.Num() > 0)
			{
				const int32 Current = Stack.Pop();
				if (Current == Start)
				{
					OutCycleMembers.Add(Start);
					break;
				}
				if (Visited[Current])
				{
					continue;
				}
				Visited[Current] = true;
				Stack.Append(Edges[Current]);
			}
		}

		// Everything else can always be ordered: a dependency on a cycle member counts as satisfied (that member is refused)
		TBitArray<> Done(false, NodeCount);
		bool bProgress = true;
		while (bProgress)
		{
			bProgress = false;
			for (int32 Node = 0; Node < NodeCount; ++Node)
			{
				if (Done[Node] || OutCycleMembers.Contains(Node))
				{
					continue;
				}

				bool bReady = true;
				for (const int32 DependencyIndex : Edges[Node])
				{
					if (!Done[DependencyIndex] && !OutCycleMembers.Contains(DependencyIndex))
					{
						bReady = false;
						break;
					}
				}
				if (bReady)
				{
					Done[Node] = true;
					OutOrder.Add(Node);
					bProgress = true;
				}
			}
		}
	}
}

FName SaveKeys::ForPlacedActor(FName Family, const AActor* Actor)
{
	if (!Actor || Family.IsNone())
	{
		return NAME_None;
	}
	return FName(*FString::Printf(TEXT("%s.%s"), *Family.ToString(), *Actor->GetName()));
}

USaveSubsystem* USaveSubsystem::Get(const UObject* WorldContext)
{
	if (!WorldContext)
	{
		return nullptr;
	}

	const UGameInstance* GameInstance = Cast<UGameInstance>(WorldContext);
	if (!GameInstance && GEngine)
	{
		const UWorld* World = GEngine->GetWorldFromContextObject(WorldContext, EGetWorldErrorMode::ReturnNull);
		GameInstance = World ? World->GetGameInstance() : nullptr;
	}
	return GameInstance ? GameInstance->GetSubsystem<USaveSubsystem>() : nullptr;
}

void USaveSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	// A pending load survives the level reload (this subsystem lives on the GameInstance): hook the next game world of this
	// GameInstance, and apply once all its actors have begun play.
	FWorldDelegates::OnPostWorldInitialization.AddWeakLambda(this, [this](UWorld* World, const UWorld::InitializationValues)
	{
		if (PendingLoadSlot.IsEmpty() || !World || !World->IsGameWorld())
		{
			return;
		}
		if (World->GetGameInstance() && World->GetGameInstance() != GetGameInstance())
		{
			return;
		}

		World->OnWorldBeginPlay.AddWeakLambda(this, [this, World]()
		{
			ApplyPendingLoad();
			World->OnWorldBeginPlay.RemoveAll(this);
		});
	});
}

void USaveSubsystem::Deinitialize()
{
	FWorldDelegates::OnPostWorldInitialization.RemoveAll(this);

	Participants.Reset();
	DynamicActors.Reset();

	Super::Deinitialize();
}

bool USaveSubsystem::RegisterParticipant(ISaveParticipant* Participant)
{
	if (!Participant)
	{
		return false;
	}

	PurgeStale();

	const FName Key = Participant->GetSaveKey();
	if (Key.IsNone())
	{
		UE_LOG(LogSave, Warning, TEXT("RegisterParticipant: a participant without a key (NAME_None) was refused"));
		return false;
	}

	for (const TWeakInterfacePtr<ISaveParticipant>& Existing : Participants)
	{
		if (Existing.Get() == Participant)
		{
			UE_LOG(LogSave, Error, TEXT("RegisterParticipant: '%s' is already registered, refused"), *Key.ToString());
			return false;
		}
		if (Existing.Get() && Existing.Get()->GetSaveKey() == Key)
		{
			UE_LOG(LogSave, Error, TEXT("RegisterParticipant: key '%s' is already taken by another participant, refused"), *Key.ToString());
			return false;
		}
	}

	Participants.Add(TWeakInterfacePtr<ISaveParticipant>(Participant));
	return true;
}

bool USaveSubsystem::UnregisterParticipant(ISaveParticipant* Participant)
{
	bool bWasRegistered = false;
	for (const TWeakInterfacePtr<ISaveParticipant>& Existing : Participants)
	{
		if (Participant && Existing.Get() == Participant)
		{
			bWasRegistered = true;
			break;
		}
	}

	Participants.RemoveAll([Participant](const TWeakInterfacePtr<ISaveParticipant>& Existing)
	{
		return !Existing.IsValid() || Existing.Get() == Participant;
	});
	return bWasRegistered;
}

bool USaveSubsystem::RegisterDynamicActor(AActor* Actor)
{
	if (!Actor)
	{
		return false;
	}
	if (!Actor->Implements<USaveParticipant>())
	{
		UE_LOG(LogSave, Error, TEXT("RegisterDynamicActor: '%s' does not implement ISaveParticipant, refused"), *Actor->GetName());
		return false;
	}

	PurgeStale();
	DynamicActors.AddUnique(Actor);
	return true;
}

bool USaveSubsystem::UnregisterDynamicActor(AActor* Actor)
{
	return Actor && DynamicActors.Remove(Actor) > 0;
}

bool USaveSubsystem::SaveGame(const FString& Slot)
{
	if (!IsValidSlotName(Slot))
	{
		UE_LOG(LogSave, Error, TEXT("SaveGame: invalid slot name '%s' (1 to %d characters among A-Z a-z 0-9 _ -)"), *Slot, SaveMaxSlotNameLength);
		return false;
	}

	PurgeStale();

	TArray<TWeakInterfacePtr<ISaveParticipant>> Keyed = CopyParticipants();
	TArray<TWeakInterfacePtr<ISaveParticipant>> Dynamics;
	for (const TWeakObjectPtr<AActor>& DynamicActor : DynamicActors)
	{
		if (DynamicActor.IsValid())
		{
			Dynamics.Add(TWeakInterfacePtr<ISaveParticipant>(Cast<ISaveParticipant>(DynamicActor.Get())));
		}
	}

	// Every participant is prepared before the first one is written (a preparation can change another one's state)
	for (const TWeakInterfacePtr<ISaveParticipant>& Participant : Keyed)
	{
		if (ISaveParticipant* Live = Participant.Get())
		{
			Live->PrepareForSave();
		}
	}
	for (const TWeakInterfacePtr<ISaveParticipant>& Participant : Dynamics)
	{
		if (ISaveParticipant* Live = Participant.Get())
		{
			Live->PrepareForSave();
		}
	}

	// Sorted by key: two saves of the same state give the same bytes
	Keyed.Sort([](const TWeakInterfacePtr<ISaveParticipant>& A, const TWeakInterfacePtr<ISaveParticipant>& B)
	{
		const ISaveParticipant* LiveA = A.Get();
		const ISaveParticipant* LiveB = B.Get();
		if (!LiveA || !LiveB)
		{
			return LiveA != nullptr;
		}
		return LiveA->GetSaveKey().LexicalLess(LiveB->GetSaveKey());
	});

	FSaveSection Root;
	Root.SetInt(TEXT("FormatVersion"), SaveFormatVersion);
	Root.SetString(TEXT("SavedAtUtc"), FDateTime::UtcNow().ToIso8601());

	TMap<FName, FString> Metadata;
	TSharedPtr<FJsonObject> SectionsObject = MakeShared<FJsonObject>();
	for (const TWeakInterfacePtr<ISaveParticipant>& Participant : Keyed)
	{
		const ISaveParticipant* Live = Participant.Get();
		if (!Live)
		{
			continue;
		}

		const FName Key = Live->GetSaveKey();
		const int32 Version = Live->GetSaveVersion();
		if (Version < 1)
		{
			UE_LOG(LogSave, Error, TEXT("SaveGame: participant '%s' has an invalid version (%d), skipped"), *Key.ToString(), Version);
			continue;
		}
		if (SectionsObject->TryGetField(Key.ToString()).IsValid())
		{
			UE_LOG(LogSave, Error, TEXT("SaveGame: key '%s' appears twice, the second is skipped"), *Key.ToString());
			continue;
		}

		FSaveSection Data;
		Live->WriteSave(Data);
		if (Data.HasNonFiniteValue())
		{
			UE_LOG(LogSave, Error, TEXT("SaveGame: participant '%s' wrote a NaN or infinite value, nothing written, slot '%s' unchanged"), *Key.ToString(), *Slot);
			return false;
		}

		FSaveSection Wrapper;
		Wrapper.SetInt(TEXT("Version"), Version);
		Wrapper.GetJson()->SetObjectField(TEXT("Data"), Data.GetJson());
		SectionsObject->SetObjectField(Key.ToString(), Wrapper.GetJson());

		Live->CollectSaveMetadata(Metadata);
	}
	Root.GetJson()->SetObjectField(TEXT("Sections"), SectionsObject);

	TArray<TSharedPtr<FJsonValue>> DynamicValues;
	for (const TWeakInterfacePtr<ISaveParticipant>& Participant : Dynamics)
	{
		const ISaveParticipant* Live = Participant.Get();
		const AActor* LiveActor = Cast<AActor>(Participant.GetObject());
		if (!Live || !LiveActor)
		{
			continue;
		}

		const int32 Version = Live->GetSaveVersion();
		if (Version < 1)
		{
			UE_LOG(LogSave, Error, TEXT("SaveGame: dynamic actor '%s' has an invalid version (%d), skipped"), *LiveActor->GetName(), Version);
			continue;
		}

		const FRotator Rotation = LiveActor->GetActorRotation();
		FSaveSection Entry;
		Entry.SetString(TEXT("Class"), FSoftClassPath(LiveActor->GetClass()).ToString());
		Entry.SetVector(TEXT("Location"), LiveActor->GetActorLocation());
		Entry.SetVector(TEXT("Rotation"), FVector(Rotation.Pitch, Rotation.Yaw, Rotation.Roll));
		Entry.SetInt(TEXT("Version"), Version);

		FSaveSection Data;
		Live->WriteSave(Data);
		if (Data.HasNonFiniteValue() || Entry.HasNonFiniteValue())
		{
			UE_LOG(LogSave, Error, TEXT("SaveGame: dynamic actor '%s' wrote a NaN or infinite value, nothing written, slot '%s' unchanged"), *LiveActor->GetName(), *Slot);
			return false;
		}
		Entry.GetJson()->SetObjectField(TEXT("Data"), Data.GetJson());
		DynamicValues.Add(MakeShared<FJsonValueObject>(Entry.GetJson()));

		Live->CollectSaveMetadata(Metadata);
	}
	Root.GetJson()->SetArrayField(TEXT("Dynamic"), DynamicValues);

	// Metadata written in key order too
	TArray<FName> MetadataKeys;
	Metadata.GetKeys(MetadataKeys);
	MetadataKeys.Sort([](const FName& A, const FName& B) { return A.LexicalLess(B); });
	TSharedPtr<FJsonObject> MetadataObject = MakeShared<FJsonObject>();
	for (const FName MetadataKey : MetadataKeys)
	{
		MetadataObject->SetStringField(MetadataKey.ToString(), Metadata[MetadataKey]);
	}
	Root.GetJson()->SetObjectField(TEXT("Metadata"), MetadataObject);

	FString Output;
	const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Output);
	if (!FJsonSerializer::Serialize(Root.GetJson().ToSharedRef(), Writer))
	{
		UE_LOG(LogSave, Error, TEXT("SaveGame: could not serialize slot '%s'"), *Slot);
		return false;
	}

	const FTCHARToUTF8 Utf8(*Output);
	if (Utf8.Length() > SaveMaxFileBytes)
	{
		UE_LOG(LogSave, Error, TEXT("SaveGame: slot '%s' would be %d bytes, over the %lld limit: not written"), *Slot, Utf8.Length(), SaveMaxFileBytes);
		return false;
	}

	// Atomic write: a temporary file first, then it replaces the slot. A failure leaves the previous save intact.
	IFileManager& FileManager = IFileManager::Get();
	const FString Path = GetSlotPath(Slot);
	const FString TempPath = Path + TEXT(".tmp");
	FileManager.MakeDirectory(*GetSaveDirectory(), true);

	const TArrayView64<const uint8> Bytes(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());
	if (!FFileHelper::SaveArrayToFile(Bytes, *TempPath))
	{
		UE_LOG(LogSave, Error, TEXT("SaveGame: could not write '%s', slot '%s' unchanged"), *TempPath, *Slot);
		FileManager.Delete(*TempPath, false, true, true);
		return false;
	}
	if (!FileManager.Move(*Path, *TempPath, true, true))
	{
		UE_LOG(LogSave, Error, TEXT("SaveGame: could not replace '%s', slot '%s' unchanged"), *Path, *Slot);
		FileManager.Delete(*TempPath, false, true, true);
		return false;
	}

	return true;
}

bool USaveSubsystem::LoadGame(const FString& Slot)
{
	FSaveLoadReport Report;
	return LoadGameWithReport(Slot, Report);
}

bool USaveSubsystem::LoadGameWithReport(const FString& Slot, FSaveLoadReport& OutReport)
{
	OutReport = FSaveLoadReport();

	if (!IsValidSlotName(Slot))
	{
		UE_LOG(LogSave, Error, TEXT("LoadGame: invalid slot name '%s'"), *Slot);
		return false;
	}

	// The whole file is validated first: a refused file changes nothing and calls nobody
	FParsedSaveFile Parsed;
	if (!ParseSaveFile(GetSlotPath(Slot), Parsed))
	{
		return false;
	}
	OutReport.bFileUsable = true;

	// Order matters. The world is resolved first (a dynamic actor may be the only way to find it). The old dynamic actors
	// go before anything is applied: a drop that a player was waiting on would otherwise pick itself up into the restored
	// inventory, then be recreated from the file (duplicated resources). Then the keyed sections in dependency order,
	// then the dynamic actors from the file.
	UWorld* World = ResolveWorld();
	if (World)
	{
		// Without a world no dynamic actor can be recreated, so the old ones are kept (unreachable today: the world is found through them)
		DestroyDynamicActors();
	}
	ApplyKeyedSections(Parsed, OutReport);
	RecreateDynamicActors(Parsed, World, OutReport);

	UE_LOG(LogSave, Log, TEXT("LoadGame '%s': %d applied, %d refused, %d unknown sections, %d missing sections, %d actors recreated, %d rejected"),
		*Slot, OutReport.Applied, OutReport.Refused, OutReport.UnknownSections, OutReport.MissingSections,
		OutReport.DynamicRecreated, OutReport.DynamicRejected);
	return true;
}

void USaveSubsystem::ApplyKeyedSections(FParsedSaveFile& Parsed, FSaveLoadReport& Report)
{
	PurgeStale();

	// Nodes sorted by key: the order of registration never matters, and ties are broken the same way every time
	TArray<TWeakInterfacePtr<ISaveParticipant>> Nodes = CopyParticipants();
	Nodes.Sort([](const TWeakInterfacePtr<ISaveParticipant>& A, const TWeakInterfacePtr<ISaveParticipant>& B)
	{
		return A.Get()->GetSaveKey().LexicalLess(B.Get()->GetSaveKey());
	});

	TArray<FName> Keys;
	TArray<TArray<FName>> Dependencies;
	for (const TWeakInterfacePtr<ISaveParticipant>& Node : Nodes)
	{
		Keys.Add(Node.Get()->GetSaveKey());
		Dependencies.Add(Node.Get()->GetSaveDependencies());
	}

	TArray<int32> Order;
	TSet<int32> CycleMembers;
	OrderByDependencies(Keys, Dependencies, Order, CycleMembers);

	// Claim the sections first, so a section whose participant is refused is not counted as unknown
	TArray<FParsedSaveSection*> NodeSections;
	for (const FName Key : Keys)
	{
		FParsedSaveSection* Section = Parsed.Sections.Find(Key.ToString().ToLower());
		if (Section)
		{
			Section->bClaimed = true;
		}
		NodeSections.Add(Section);
	}

	for (const int32 CycleMember : CycleMembers)
	{
		UE_LOG(LogSave, Error, TEXT("Save participant '%s' is part of a dependency cycle: refused"), *Keys[CycleMember].ToString());
		++Report.Refused;
	}

	for (const int32 Node : Order)
	{
		FParsedSaveSection* Section = NodeSections[Node];
		if (!Section)
		{
			++Report.MissingSections;
			continue;
		}

		// Reading an earlier participant may have destroyed this one
		ISaveParticipant* Participant = Nodes[Node].Get();
		if (!Participant)
		{
			continue;
		}

		if (Section->Version > Participant->GetSaveVersion())
		{
			UE_LOG(LogSave, Error, TEXT("Section '%s' refused: saved version %d is newer than the supported %d"),
				*Keys[Node].ToString(), Section->Version, Participant->GetSaveVersion());
			++Report.Refused;
			continue;
		}

		if (Participant->ReadSave(FSaveSection(Section->Data), Section->Version))
		{
			++Report.Applied;
		}
		else
		{
			UE_LOG(LogSave, Warning, TEXT("Section '%s' refused by its participant"), *Keys[Node].ToString());
			++Report.Refused;
		}
	}

	for (const TPair<FString, FParsedSaveSection>& Pair : Parsed.Sections)
	{
		if (!Pair.Value.bClaimed)
		{
			UE_LOG(LogSave, Warning, TEXT("Section '%s' has no registered participant: ignored"), *Pair.Key);
			++Report.UnknownSections;
		}
	}
}

void USaveSubsystem::DestroyDynamicActors()
{
	// Iterate on a copy and reset the list first: the actors' EndPlay then unregisters nothing
	const TArray<TWeakObjectPtr<AActor>> OldActors = DynamicActors;
	DynamicActors.Reset();
	for (const TWeakObjectPtr<AActor>& OldActor : OldActors)
	{
		if (OldActor.IsValid())
		{
			OldActor->Destroy();
		}
	}
}

void USaveSubsystem::RecreateDynamicActors(const FParsedSaveFile& Parsed, UWorld* World, FSaveLoadReport& Report)
{
	for (int32 Index = 0; Index < Parsed.Dynamic.Num(); ++Index)
	{
		if (Index >= SaveMaxDynamicActors)
		{
			const int32 Excess = Parsed.Dynamic.Num() - Index;
			UE_LOG(LogSave, Error, TEXT("%d dynamic actors beyond the limit of %d rejected"), Excess, SaveMaxDynamicActors);
			Report.DynamicRejected += Excess;
			break;
		}

		const TSharedPtr<FJsonValue>& Value = Parsed.Dynamic[Index];
		const TSharedPtr<FJsonObject>* DataObject = nullptr;
		FString ClassPath;
		FVector Location = FVector::ZeroVector;
		FVector RotationAngles = FVector::ZeroVector;
		int32 EntryVersion = 0;
		if (!Value.IsValid() || Value->Type != EJson::Object)
		{
			UE_LOG(LogSave, Warning, TEXT("Dynamic entry %d rejected: not an object"), Index);
			++Report.DynamicRejected;
			continue;
		}

		const FSaveSection Entry(Value->AsObject());
		if (!Entry.TryGetString(TEXT("Class"), ClassPath) || !Entry.TryGetVector(TEXT("Location"), Location)
			|| !Entry.TryGetVector(TEXT("Rotation"), RotationAngles) || !Entry.TryGetInt(TEXT("Version"), EntryVersion, 1, MAX_int32)
			|| !Value->AsObject()->TryGetObjectField(TEXT("Data"), DataObject) || !DataObject || !DataObject->IsValid())
		{
			UE_LOG(LogSave, Warning, TEXT("Dynamic entry %d rejected: invalid fields"), Index);
			++Report.DynamicRejected;
			continue;
		}

		// Checked before any FSoftClassPath/FName is built from the file: a too long name asserts in FName
		if (ClassPath.Len() > SaveMaxClassPathLength)
		{
			UE_LOG(LogSave, Warning, TEXT("Dynamic entry %d rejected: class path longer than %d characters"), Index, SaveMaxClassPathLength);
			++Report.DynamicRejected;
			continue;
		}

		// Finite is already checked; a position outside the world bounds cannot come from this game. The bound is HALF_WORLD_MAX
		// (the engine destroys the actors that go beyond it anyway), not WORLD_MAX
		if (FMath::Abs(Location.X) > HALF_WORLD_MAX || FMath::Abs(Location.Y) > HALF_WORLD_MAX || FMath::Abs(Location.Z) > HALF_WORLD_MAX)
		{
			UE_LOG(LogSave, Warning, TEXT("Dynamic entry %d rejected: location outside the world bounds"), Index);
			++Report.DynamicRejected;
			continue;
		}

		UClass* ActorClass = FSoftClassPath(ClassPath).TryLoadClass<AActor>();
		if (!World || !ActorClass || !ActorClass->IsChildOf(AActor::StaticClass()) || ActorClass->HasAnyClassFlags(CLASS_Abstract)
			|| !ActorClass->ImplementsInterface(USaveParticipant::StaticClass()))
		{
			UE_LOG(LogSave, Warning, TEXT("Dynamic entry %d rejected: class '%s' is missing, abstract, not an actor or not a save participant (or no world)"),
				Index, *ClassPath);
			++Report.DynamicRejected;
			continue;
		}

		// Deferred spawn: ReadSave must run before BeginPlay, which FinishSpawning triggers
		const FTransform Transform(FRotator(RotationAngles.X, RotationAngles.Y, RotationAngles.Z), Location);
		AActor* NewActor = World->SpawnActorDeferred<AActor>(ActorClass, Transform, nullptr, nullptr,
			ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		ISaveParticipant* Participant = Cast<ISaveParticipant>(NewActor);
		if (!NewActor || !Participant)
		{
			UE_LOG(LogSave, Warning, TEXT("Dynamic entry %d rejected: '%s' could not be spawned"), Index, *ClassPath);
			if (NewActor)
			{
				NewActor->Destroy();
			}
			++Report.DynamicRejected;
			continue;
		}

		if (EntryVersion > Participant->GetSaveVersion() || !Participant->ReadSave(FSaveSection(*DataObject), EntryVersion))
		{
			UE_LOG(LogSave, Warning, TEXT("Dynamic entry %d rejected: refused by '%s'"), Index, *ClassPath);
			NewActor->Destroy();
			++Report.DynamicRejected;
			continue;
		}

		// The saved transform is the actor's own (GetActorLocation). A native root component with an archetype offset (e.g. a wall
		// whose mesh is raised by a Blueprint override) gets that offset composed with the spawn transform, so spawning at the saved
		// location would drift by the offset on every load. Set the exact transform on the root; FinishSpawning with the same
		// transform as the deferred spawn keeps the root's current transform (Actor.cpp, FinishSpawning), and the archetype scale stays.
		NewActor->SetActorLocationAndRotation(Location, Transform.GetRotation(), false, nullptr, ETeleportType::TeleportPhysics);
		NewActor->FinishSpawning(Transform);
		++Report.DynamicRecreated;
	}
}

void USaveSubsystem::RequestLoad(const FString& Slot, FName LevelName)
{
	// Checked before travelling: reloading the level for a slot that cannot be loaded would only lose the current game
	FSaveSlotHeader Header;
	if (!ReadSlotHeader(Slot, Header))
	{
		UE_LOG(LogSave, Warning, TEXT("RequestLoad: slot '%s' is missing or unusable, nothing done"), *Slot);
		return;
	}

	PendingLoadSlot = Slot;
	if (LevelName.IsNone())
	{
		return;
	}

	UGameplayStatics::OpenLevel(GetGameInstance(), LevelName);
}

bool USaveSubsystem::HasPendingLoad() const
{
	return !PendingLoadSlot.IsEmpty();
}

bool USaveSubsystem::ApplyPendingLoad()
{
	if (PendingLoadSlot.IsEmpty())
	{
		return false;
	}

	// Cleared first: applied once, whatever the outcome
	const FString Slot = PendingLoadSlot;
	PendingLoadSlot.Reset();
	return LoadGame(Slot);
}

bool USaveSubsystem::DoesSlotExist(const FString& Slot) const
{
	return IsValidSlotName(Slot) && IFileManager::Get().FileExists(*GetSlotPath(Slot));
}

bool USaveSubsystem::DeleteSlot(const FString& Slot)
{
	if (!IsValidSlotName(Slot))
	{
		return false;
	}
	return IFileManager::Get().Delete(*GetSlotPath(Slot), true, true, true);
}

TArray<FString> USaveSubsystem::ListSlots() const
{
	TArray<FString> FileNames;
	IFileManager::Get().FindFiles(FileNames, *FPaths::Combine(GetSaveDirectory(), FString(TEXT("*")) + SaveFileExtension), true, false);

	TArray<FString> Slots;
	for (const FString& FileName : FileNames)
	{
		const FString Slot = FPaths::GetBaseFilename(FileName);
		if (FileName.EndsWith(SaveFileExtension) && IsValidSlotName(Slot))
		{
			Slots.Add(Slot);
		}
	}
	Slots.Sort();
	return Slots;
}

bool USaveSubsystem::ReadSlotHeader(const FString& Slot, FSaveSlotHeader& OutHeader) const
{
	if (!IsValidSlotName(Slot))
	{
		return false;
	}

	FParsedSaveFile Parsed;
	if (!ParseSaveFile(GetSlotPath(Slot), Parsed))
	{
		return false;
	}

	OutHeader.SavedAtUtc = Parsed.SavedAtUtc;
	OutHeader.Metadata = Parsed.Metadata;
	return true;
}

void USaveSubsystem::SetSaveDirectory(const FString& Directory)
{
	SaveDirectory = Directory;
}

FString USaveSubsystem::GetSaveDirectory() const
{
	return SaveDirectory.IsEmpty() ? FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("SaveGames")) : SaveDirectory;
}

FString USaveSubsystem::GetSlotPath(const FString& Slot) const
{
	return FPaths::Combine(GetSaveDirectory(), Slot + SaveFileExtension);
}

bool USaveSubsystem::IsValidSlotName(const FString& Slot)
{
	if (Slot.Len() < 1 || Slot.Len() > SaveMaxSlotNameLength)
	{
		return false;
	}

	for (const TCHAR Character : Slot)
	{
		const bool bAllowed = (Character >= TEXT('a') && Character <= TEXT('z')) || (Character >= TEXT('A') && Character <= TEXT('Z'))
			|| (Character >= TEXT('0') && Character <= TEXT('9')) || Character == TEXT('_') || Character == TEXT('-');
		if (!bAllowed)
		{
			return false;
		}
	}
	return true;
}

UWorld* USaveSubsystem::ResolveWorld() const
{
	if (const UGameInstance* GameInstance = GetGameInstance())
	{
		if (UWorld* World = GameInstance->GetWorld())
		{
			return World;
		}
	}

	for (const TWeakInterfacePtr<ISaveParticipant>& Participant : Participants)
	{
		if (const UObject* Object = Participant.GetObject())
		{
			if (UWorld* World = Object->GetWorld())
			{
				return World;
			}
		}
	}
	for (const TWeakObjectPtr<AActor>& DynamicActor : DynamicActors)
	{
		if (DynamicActor.IsValid() && DynamicActor->GetWorld())
		{
			return DynamicActor->GetWorld();
		}
	}
	return nullptr;
}

void USaveSubsystem::PurgeStale()
{
	Participants.RemoveAll([](const TWeakInterfacePtr<ISaveParticipant>& Existing) { return !Existing.IsValid(); });
	DynamicActors.RemoveAll([](const TWeakObjectPtr<AActor>& Existing) { return !Existing.IsValid(); });
}

TArray<TWeakInterfacePtr<ISaveParticipant>> USaveSubsystem::CopyParticipants() const
{
	TArray<TWeakInterfacePtr<ISaveParticipant>> Live;
	for (const TWeakInterfacePtr<ISaveParticipant>& Participant : Participants)
	{
		if (Participant.IsValid())
		{
			Live.Add(Participant);
		}
	}
	return Live;
}
