// Test-only participants and helpers for the save framework Automation Specs (docs/specs/save.md, removed at merge).
// UHT does not accept a UCLASS inside #if WITH_DEV_AUTOMATION_TESTS, so the classes below are compiled in every configuration;
// they are NotBlueprintable / HideDropdown and never used by the game (same approach as SettingsTestHelpers.h).
//
// Written from the spec and the public headers only (signatures), never from the implementation.
//
// - USaveTestParticipant: a fake keyed participant (no game type) with every value type, a list, a version, dependencies, metadata,
//   call counters and an optional shared event log (order of Prepare / Write / Read calls).
// - ASaveTestDynamicActor: a fake dynamic actor (no key, registers at BeginPlay, leaves at EndPlay) that records whether it had begun play
//   when ReadSave reached it (deferred spawn) and what its state was at BeginPlay.
// - ASaveTestPlacedActor: a fake placed actor, key SaveKeys::ForPlacedActor. It never unregisters itself (the weak registry must cope).
// - ASaveTestPlainActor / ASaveTestAbstractActor: invalid dynamic classes (no interface / abstract).
// - ASaveTestMeshDrop: an AResourceDrop with an engine sphere mesh, so that the drop has a physics body in a test world.
// - ATestStoryTrigger: an AStoryTrigger that exposes bHasTriggered and counts the calls of OnStoryTriggered (ProcessEvent hook).
// - SaveTest::FSaveTestEnv: a UGameInstance (Init-ed, so the real USaveSubsystem exists) pointed at a temporary folder, attachable to a world.
// - SaveTest::FSaveLogCapture: records the log lines (verbosity, category) so that "logged" can be asserted.

#pragma once

#include "CoreMinimal.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/OutputDevice.h"
#include "Misc/OutputDeviceRedirector.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "UObject/ConstructorHelpers.h"
#include "UObject/StrongObjectPtr.h"
#include "Narrative/StoryTrigger.h"
#include "Resources/ResourceDrop.h"
#include "Save/SaveParticipant.h"
#include "Save/SaveSection.h"
#include "Save/SaveSubsystem.h"
#include <limits>
#include "SaveTestParticipants.generated.h"

// What a fake participant writes to make the save system refuse the file (JSON cannot hold such values).
enum class ESaveTestNonFinite : uint8
{
	None,
	NaNFloat,
	InfiniteFloat,
	InfiniteVector,
	NaNInArrayEntry
};

namespace SaveTest
{
	// Shared event log of the fake dynamic actors ("Read:Dyn"). Set by a test, reset to null in AfterEach.
	inline TArray<FString>* GDynamicLog = nullptr;

	inline float NaNValue() { return std::numeric_limits<float>::quiet_NaN(); }
	inline float InfValue() { return std::numeric_limits<float>::infinity(); }

	inline TArray<uint8> ToBytes(const FString& Text)
	{
		FTCHARToUTF8 Utf8(*Text);
		TArray<uint8> Bytes;
		Bytes.Append(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());
		return Bytes;
	}

	inline bool ReadFileBytes(const FString& Path, TArray<uint8>& OutBytes)
	{
		return FFileHelper::LoadFileToArray(OutBytes, *Path);
	}

	inline bool WriteFileBytes(const FString& Path, const TArray<uint8>& Bytes)
	{
		return FFileHelper::SaveArrayToFile(Bytes, *Path);
	}

	inline TSharedPtr<FJsonObject> ReadJsonFile(const FString& Path)
	{
		FString Text;
		if (!FFileHelper::LoadFileToString(Text, *Path))
		{
			return nullptr;
		}
		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
		{
			return nullptr;
		}
		return Root;
	}

	inline FString SerializeJson(const TSharedPtr<FJsonObject>& Root)
	{
		FString Text;
		const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Text);
		FJsonSerializer::Serialize(Root.ToSharedRef(), Writer);
		return Text;
	}

	// UTF-8 without BOM: the default AutoDetect would write UTF-16 as soon as a string is not ASCII.
	inline bool WriteJsonFile(const FString& Path, const TSharedPtr<FJsonObject>& Root)
	{
		return FFileHelper::SaveStringToFile(SerializeJson(Root), *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	}

	// The path convention of a slot file is not in the spec: the file is found by its base name (a .tmp is never a slot).
	inline FString FindSlotFile(const FString& SlotsDir, const FString& Slot)
	{
		TArray<FString> Files;
		IFileManager::Get().FindFiles(Files, *FPaths::Combine(SlotsDir, TEXT("*")), true, false);
		for (const FString& File : Files)
		{
			if (FPaths::GetBaseFilename(File) == Slot && !FPaths::GetExtension(File).Equals(TEXT("tmp"), ESearchCase::IgnoreCase))
			{
				return FPaths::Combine(SlotsDir, File);
			}
		}
		return FString();
	}

	inline int32 CountFilesRecursive(const FString& Directory, const TCHAR* Pattern = TEXT("*"))
	{
		TArray<FString> Files;
		IFileManager::Get().FindFilesRecursive(Files, *Directory, Pattern, true, false);
		return Files.Num();
	}

	inline TSharedPtr<FJsonObject> SectionObject(const TSharedPtr<FJsonObject>& Root, const FString& Key)
	{
		const TSharedPtr<FJsonObject>* Sections = nullptr;
		const TSharedPtr<FJsonObject>* Section = nullptr;
		if (!Root.IsValid() || !Root->TryGetObjectField(TEXT("Sections"), Sections) || !(*Sections)->TryGetObjectField(Key, Section))
		{
			return nullptr;
		}
		return *Section;
	}

	inline TSharedPtr<FJsonObject> SectionData(const TSharedPtr<FJsonObject>& Root, const FString& Key)
	{
		const TSharedPtr<FJsonObject> Section = SectionObject(Root, Key);
		const TSharedPtr<FJsonObject>* Data = nullptr;
		if (!Section.IsValid() || !Section->TryGetObjectField(TEXT("Data"), Data))
		{
			return nullptr;
		}
		return *Data;
	}

	inline int32 SectionCount(const TSharedPtr<FJsonObject>& Root)
	{
		const TSharedPtr<FJsonObject>* Sections = nullptr;
		return (Root.IsValid() && Root->TryGetObjectField(TEXT("Sections"), Sections)) ? (*Sections)->Values.Num() : INDEX_NONE;
	}

	// Number of entries of the "Dynamic" list (0 if the list is absent).
	inline int32 DynamicCount(const TSharedPtr<FJsonObject>& Root)
	{
		const TArray<TSharedPtr<FJsonValue>>* Dynamic = nullptr;
		return (Root.IsValid() && Root->TryGetArrayField(TEXT("Dynamic"), Dynamic)) ? Dynamic->Num() : 0;
	}

	inline TSharedPtr<FJsonValue> JsonNumber(double Number) { return MakeShared<FJsonValueNumber>(Number); }
	inline TSharedPtr<FJsonValue> JsonString(const FString& Text) { return MakeShared<FJsonValueString>(Text); }
	inline TSharedPtr<FJsonValue> JsonArray() { return MakeShared<FJsonValueArray>(TArray<TSharedPtr<FJsonValue>>()); }
	inline TSharedPtr<FJsonValue> JsonObject() { return MakeShared<FJsonValueObject>(MakeShared<FJsonObject>()); }

	// A shallow copy of an object (FJsonObject is a handle: sub-objects stay shared, only top-level fields can be overridden independently).
	inline TSharedPtr<FJsonObject> ShallowCopy(const TSharedPtr<FJsonObject>& Source)
	{
		TSharedPtr<FJsonObject> Copy = MakeShared<FJsonObject>();
		// The key type of FJsonObject::Values depends on the build (UE::FSharedString by default, FString in legacy mode): `*Key` works for both.
		for (const auto& Pair : Source->Values)
		{
			Copy->SetField(*Pair.Key, Pair.Value);
		}
		return Copy;
	}

	// Overwrites one component (0 X, 1 Y, 2 Z) of the "Location" of a Dynamic entry. The JSON shape of a location is not in the spec: a list of
	// numbers and an object with X / Y / Z fields are both handled. False if the entry has neither (the test then reports a harness problem).
	inline bool SetLocationComponent(const TSharedPtr<FJsonObject>& Entry, int32 Axis, double Number)
	{
		const TArray<TSharedPtr<FJsonValue>>* List = nullptr;
		if (Entry->TryGetArrayField(TEXT("Location"), List) && List->IsValidIndex(Axis))
		{
			TArray<TSharedPtr<FJsonValue>> Copy = *List;
			Copy[Axis] = JsonNumber(Number);
			Entry->SetArrayField(TEXT("Location"), Copy);
			return true;
		}
		const TSharedPtr<FJsonObject>* Object = nullptr;
		const TCHAR* Names[3] = { TEXT("X"), TEXT("Y"), TEXT("Z") };
		if (Axis >= 0 && Axis < 3 && Entry->TryGetObjectField(TEXT("Location"), Object) && (*Object)->HasField(Names[Axis]))
		{
			const TSharedPtr<FJsonObject> Copy = ShallowCopy(*Object);
			Copy->SetNumberField(Names[Axis], Number);
			Entry->SetObjectField(TEXT("Location"), Copy);
			return true;
		}
		return false;
	}

	// Records the log lines written while it lives. Lower verbosity value = worse (Fatal 1, Error 2, Warning 3).
	class FSaveLogCapture : public FOutputDevice
	{
	public:
		struct FLine
		{
			ELogVerbosity::Type Verbosity = ELogVerbosity::Log;
			FName Category;
			FString Text;
		};

		FSaveLogCapture() { GLog->AddOutputDevice(this); }
		virtual ~FSaveLogCapture() override { GLog->RemoveOutputDevice(this); }

		virtual void Serialize(const TCHAR* Message, ELogVerbosity::Type Verbosity, const FName& Category) override
		{
			FLine Line;
			Line.Verbosity = Verbosity;
			Line.Category = Category;
			Line.Text = Message;
			Lines.Add(MoveTemp(Line));
		}

		// LogSave lines at AtLeast or worse (AtLeast = Warning counts warnings and errors).
		int32 CountSave(ELogVerbosity::Type AtLeast) const
		{
			GLog->FlushThreadedLogs();
			int32 Count = 0;
			for (const FLine& Line : Lines)
			{
				Count += (Line.Category == FName(TEXT("LogSave")) && (Line.Verbosity & ELogVerbosity::VerbosityMask) <= AtLeast) ? 1 : 0;
			}
			return Count;
		}

		// Lines of any category at AtLeast or worse (used for engine categories such as LogSubsystemCollection).
		int32 CountCategory(const TCHAR* CategoryName, ELogVerbosity::Type AtLeast) const
		{
			GLog->FlushThreadedLogs();
			int32 Count = 0;
			for (const FLine& Line : Lines)
			{
				Count += (Line.Category == FName(CategoryName) && (Line.Verbosity & ELogVerbosity::VerbosityMask) <= AtLeast) ? 1 : 0;
			}
			return Count;
		}

		bool HasSaveLine(ELogVerbosity::Type AtLeast, const FString& Fragment) const
		{
			GLog->FlushThreadedLogs();
			for (const FLine& Line : Lines)
			{
				if (Line.Category == FName(TEXT("LogSave")) && (Line.Verbosity & ELogVerbosity::VerbosityMask) <= AtLeast && Line.Text.Contains(Fragment))
				{
					return true;
				}
			}
			return false;
		}

		TArray<FLine> Lines;
	};

	// A UGameInstance with its subsystems (so USaveSubsystem is the real one) pointed at a temporary folder that is deleted at Teardown.
	// It can be attached to a test world and detached again: the subsystem (like the real one) outlives the worlds.
	// The world wrapper shuts down whatever GameInstance is attached when it destroys the world: always Detach before.
	struct FSaveTestEnv
	{
		TStrongObjectPtr<UGameInstance> GameInstance;
		USaveSubsystem* Save = nullptr;
		FString RootDir;
		FString SlotsDir;

		bool Setup()
		{
			if (GEngine == nullptr)
			{
				return false;
			}
			RootDir = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Automation"),
				FString::Printf(TEXT("SpookySaveTest_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits))));
			SlotsDir = FPaths::Combine(RootDir, TEXT("Slots"));
			IFileManager::Get().MakeDirectory(*SlotsDir, true);
			GameInstance.Reset(NewObject<UGameInstance>(GEngine));
			GameInstance->Init();
			Save = GameInstance->GetSubsystem<USaveSubsystem>();
			if (Save == nullptr)
			{
				return false;
			}
			Save->SetSaveDirectory(SlotsDir);
			return true;
		}

		void Attach(UWorld* World) const
		{
			if (World != nullptr)
			{
				// FTestWorldWrapper gave the world its own Init-ed GameInstance. Replacing it orphans that one: the wrapper only shuts down the
				// instance attached when it destroys the world, so the orphan's subsystem collection would be garbage collected without being
				// deinitialized (LogSubsystemCollection warning). It is shut down here, once (a re-Attach finds a null or our own instance).
				UGameInstance* Previous = World->GetGameInstance();
				if (Previous != nullptr && Previous != GameInstance.Get())
				{
					Previous->Shutdown();
				}
				World->SetGameInstance(GameInstance.Get());
			}
		}

		void Detach(UWorld* World) const
		{
			if (World != nullptr)
			{
				World->SetGameInstance(nullptr);
			}
		}

		void Teardown()
		{
			Save = nullptr;
			if (GameInstance.IsValid())
			{
				GameInstance->Shutdown();
				GameInstance.Reset();
			}
			if (!RootDir.IsEmpty())
			{
				IFileManager::Get().DeleteDirectory(*RootDir, false, true);
			}
		}

		FString SlotFile(const FString& Slot) const { return FindSlotFile(SlotsDir, Slot); }

		TSharedPtr<FJsonObject> ReadJson(const FString& Slot) const
		{
			const FString Path = SlotFile(Slot);
			return Path.IsEmpty() ? nullptr : ReadJsonFile(Path);
		}

		bool WriteJson(const FString& Slot, const TSharedPtr<FJsonObject>& Root) const
		{
			const FString Path = SlotFile(Slot);
			return !Path.IsEmpty() && WriteJsonFile(Path, Root);
		}

		bool ReadBytes(const FString& Slot, TArray<uint8>& OutBytes) const
		{
			const FString Path = SlotFile(Slot);
			return !Path.IsEmpty() && ReadFileBytes(Path, OutBytes);
		}
	};
}

UCLASS(NotBlueprintable, NotBlueprintType, HideDropdown)
class USaveTestParticipant : public UObject, public ISaveParticipant
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	virtual FName GetSaveKey() const override { return Key; }
	virtual int32 GetSaveVersion() const override { return Version; }
	virtual TArray<FName> GetSaveDependencies() const override { return Dependencies; }
	virtual void CollectSaveMetadata(TMap<FName, FString>& OutMetadata) const override { OutMetadata.Append(Metadata); }

	virtual void PrepareForSave() override
	{
		++PrepareCalls;
		Record(TEXT("Prepare:"));
		if (bPrepareSetsInt)
		{
			IntValue = PrepareInt;
		}
	}

	virtual void WriteSave(FSaveSection& Section) const override
	{
		++WriteCalls;
		Record(TEXT("Write:"));
		Section.SetInt(TEXT("Int"), IntValue);
		Section.SetFloat(TEXT("Float"), FloatValue);
		Section.SetBool(TEXT("Bool"), bBoolValue);
		Section.SetString(TEXT("Text"), TextValue);
		Section.SetVector(TEXT("Vec"), VectorValue);
		for (const int32 ListValue : ListValues)
		{
			FSaveSection Entry = Section.AddArrayEntry(TEXT("List"));
			Entry.SetInt(TEXT("V"), ListValue);
		}
		switch (NonFinite)
		{
		case ESaveTestNonFinite::NaNFloat:
			Section.SetFloat(TEXT("Bad"), SaveTest::NaNValue());
			break;
		case ESaveTestNonFinite::InfiniteFloat:
			Section.SetFloat(TEXT("Bad"), SaveTest::InfValue());
			break;
		case ESaveTestNonFinite::InfiniteVector:
			Section.SetVector(TEXT("BadVec"), FVector(0.0, std::numeric_limits<double>::infinity(), 0.0));
			break;
		case ESaveTestNonFinite::NaNInArrayEntry:
			{
				FSaveSection BadEntry = Section.AddArrayEntry(TEXT("BadList"));
				BadEntry.SetFloat(TEXT("X"), SaveTest::NaNValue());
				break;
			}
		default:
			break;
		}
	}

	// All or nothing, like a real participant: everything is validated before anything is assigned.
	virtual bool ReadSave(const FSaveSection& Section, int32 SavedVersion) override
	{
		++ReadCalls;
		LastSavedVersion = SavedVersion;
		Record(TEXT("Read:"));
		if (OnRead)
		{
			OnRead();
		}
		if (!bAcceptRead)
		{
			return false;
		}

		// Infinite bounds on purpose: only the finiteness check of TryGetFloat can then refuse an infinity.
		const float Infinity = std::numeric_limits<float>::infinity();
		int32 NewInt = 0;
		float NewFloat = 0.0f;
		bool bNewBool = false;
		FString NewText;
		FVector NewVector = FVector::ZeroVector;
		if (!Section.TryGetInt(TEXT("Int"), NewInt, MIN_int32, MAX_int32)
			|| !Section.TryGetFloat(TEXT("Float"), NewFloat, -Infinity, Infinity)
			|| !Section.TryGetBool(TEXT("Bool"), bNewBool)
			|| !Section.TryGetString(TEXT("Text"), NewText)
			|| !Section.TryGetVector(TEXT("Vec"), NewVector))
		{
			return false;
		}
		TArray<int32> NewList;
		TArray<FSaveSection> Entries;
		if (Section.TryGetArray(TEXT("List"), Entries, 1000))
		{
			for (const FSaveSection& Entry : Entries)
			{
				int32 ListValue = 0;
				if (!Entry.TryGetInt(TEXT("V"), ListValue, MIN_int32, MAX_int32))
				{
					return false;
				}
				NewList.Add(ListValue);
			}
		}
		else if (Section.HasField(TEXT("List")))
		{
			return false;
		}
		IntValue = NewInt;
		FloatValue = NewFloat;
		bBoolValue = bNewBool;
		TextValue = NewText;
		VectorValue = NewVector;
		ListValues = NewList;
		return true;
	}

private:
	void Record(const TCHAR* Prefix) const
	{
		if (EventLog != nullptr)
		{
			EventLog->Add(FString(Prefix) + Key.ToString());
		}
	}

// -----------PROPERTIES-----------
public:
	FName Key = NAME_None;
	int32 Version = 1;
	TArray<FName> Dependencies;
	TMap<FName, FString> Metadata;

	int32 IntValue = 0;
	float FloatValue = 0.0f;
	bool bBoolValue = false;
	FString TextValue;
	FVector VectorValue = FVector::ZeroVector;
	TArray<int32> ListValues;

	bool bAcceptRead = true;
	ESaveTestNonFinite NonFinite = ESaveTestNonFinite::None;

	// PrepareForSave overwrites IntValue with PrepareInt (stands for "release the held object").
	bool bPrepareSetsInt = false;
	int32 PrepareInt = 0;

	// Not owned: the test owns the log. Shared by several participants to record the order of the calls.
	TArray<FString>* EventLog = nullptr;

	// Called at the very start of ReadSave: lets a test observe the world at the moment the section is applied.
	TFunction<void()> OnRead;

	int32 PrepareCalls = 0;
	mutable int32 WriteCalls = 0;
	int32 ReadCalls = 0;
	int32 LastSavedVersion = INDEX_NONE;
};

UCLASS(NotBlueprintable, NotPlaceable, HideDropdown)
class ASaveTestDynamicActor : public AActor, public ISaveParticipant
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	ASaveTestDynamicActor()
	{
		PrimaryActorTick.bCanEverTick = false;
		SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
	}

	virtual FName GetSaveKey() const override { return NAME_None; }
	virtual int32 GetSaveVersion() const override { return 1; }
	virtual void WriteSave(FSaveSection& Section) const override
	{
		Section.SetInt(TEXT("Value"), Value);
		if (bWriteNaN)
		{
			Section.SetFloat(TEXT("Bad"), SaveTest::NaNValue());
		}
	}

	virtual bool ReadSave(const FSaveSection& Section, int32 SavedVersion) override
	{
		++ReadCalls;
		bHadBegunPlayAtRead = HasActorBegunPlay();
		if (SaveTest::GDynamicLog != nullptr)
		{
			SaveTest::GDynamicLog->Add(TEXT("Read:Dyn"));
		}
		int32 NewValue = 0;
		if (!Section.TryGetInt(TEXT("Value"), NewValue, -1000000, 1000000))
		{
			return false;
		}
		Value = NewValue;
		return true;
	}

protected:
	virtual void BeginPlay() override
	{
		Super::BeginPlay();
		ValueAtBeginPlay = Value;
		if (USaveSubsystem* Save = USaveSubsystem::Get(this))
		{
			bRegistered = Save->RegisterDynamicActor(this);
		}
	}

	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override
	{
		if (USaveSubsystem* Save = USaveSubsystem::Get(this))
		{
			Save->UnregisterDynamicActor(this);
		}
		Super::EndPlay(EndPlayReason);
	}

// -----------PROPERTIES-----------
public:
	int32 Value = 0;
	int32 ValueAtBeginPlay = INDEX_NONE;
	int32 ReadCalls = 0;
	bool bHadBegunPlayAtRead = true;
	bool bRegistered = false;
	bool bWriteNaN = false;
};

UCLASS(NotBlueprintable, NotPlaceable, HideDropdown)
class ASaveTestPlacedActor : public AActor, public ISaveParticipant
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	ASaveTestPlacedActor()
	{
		PrimaryActorTick.bCanEverTick = false;
		SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
	}

	virtual FName GetSaveKey() const override { return SaveKeys::ForPlacedActor(FName(TEXT("SaveTestPlaced")), this); }
	virtual int32 GetSaveVersion() const override { return 1; }
	virtual void WriteSave(FSaveSection& Section) const override { Section.SetInt(TEXT("Value"), Value); }

	virtual bool ReadSave(const FSaveSection& Section, int32 SavedVersion) override
	{
		++ReadCalls;
		int32 NewValue = 0;
		if (!Section.TryGetInt(TEXT("Value"), NewValue, -1000000, 1000000))
		{
			return false;
		}
		Value = NewValue;
		return true;
	}

protected:
	// Deliberately no unregistration at EndPlay: a destroyed placed actor must simply be ignored (and its key reusable).
	virtual void BeginPlay() override
	{
		Super::BeginPlay();
		if (USaveSubsystem* Save = USaveSubsystem::Get(this))
		{
			bRegistered = Save->RegisterParticipant(this);
		}
	}

// -----------PROPERTIES-----------
public:
	int32 Value = 0;
	int32 ReadCalls = 0;
	bool bRegistered = false;
};

// A valid actor class that does not implement ISaveParticipant.
UCLASS(NotBlueprintable, NotPlaceable, HideDropdown)
class ASaveTestPlainActor : public AActor
{
	GENERATED_BODY()
};

// An abstract actor class that implements ISaveParticipant: it cannot be spawned.
UCLASS(Abstract, NotBlueprintable, NotPlaceable, HideDropdown)
class ASaveTestAbstractActor : public AActor, public ISaveParticipant
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	virtual FName GetSaveKey() const override { return NAME_None; }
	virtual int32 GetSaveVersion() const override { return 1; }
	virtual void WriteSave(FSaveSection& Section) const override {}
	virtual bool ReadSave(const FSaveSection& Section, int32 SavedVersion) override { return true; }
};

// A resource drop whose mesh component carries an engine sphere: the drop then has a physics body in a test world.
// A recreated drop is spawned from the saved class, so the saved class must itself carry the mesh.
UCLASS(NotBlueprintable, NotPlaceable, HideDropdown)
class ASaveTestMeshDrop : public AResourceDrop
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	// UHT forbids #if around a UCLASS, so the class exists in every configuration: only the BODY is compiled out, so that a Shipping CDO
	// never loads the engine sphere.
	ASaveTestMeshDrop()
	{
#if WITH_DEV_AUTOMATION_TESTS
		static ConstructorHelpers::FObjectFinder<UStaticMesh> Sphere(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
		if (Sphere.Succeeded() && MeshComponent != nullptr)
		{
			MeshComponent->SetStaticMesh(Sphere.Object);
		}
#endif
	}
};

// An AStoryTrigger with test access to its flag, and a counter of OnStoryTriggered (a BlueprintImplementableEvent cannot be overridden in C++,
// but every call goes through ProcessEvent).
UCLASS(NotBlueprintable, NotPlaceable, HideDropdown)
class ATestStoryTrigger : public AStoryTrigger
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	void SetTriggeredForTest(bool bValue) { bHasTriggered = bValue; }
	bool IsTriggeredForTest() const { return bHasTriggered; }

	void SetTriggerOnceForTest(bool bValue) { bTriggerOnce = bValue; }
	bool GetTriggerOnceForTest() const { return bTriggerOnce; }

	// What a real BeginOverlap of Other with the trigger volume broadcasts (goes through the delegate binding, so OnBoxOverlap).
	void SimulateOverlapForTest(AActor* Other)
	{
		if (TriggerVolume != nullptr && Other != nullptr)
		{
			TriggerVolume->OnComponentBeginOverlap.Broadcast(TriggerVolume, Other, Cast<UPrimitiveComponent>(Other->GetRootComponent()), 0, false, FHitResult());
		}
	}

	// Control of the hook: a call made on purpose must be counted.
	void CallStoryEventForTest() { OnStoryTriggered(); }

	virtual void ProcessEvent(UFunction* Function, void* Parms) override
	{
		if (Function != nullptr && Function->GetFName() == FName(TEXT("OnStoryTriggered")))
		{
			++StoryEventCount;
		}
		Super::ProcessEvent(Function, Parms);
	}

// -----------PROPERTIES-----------
public:
	int32 StoryEventCount = 0;
};
