// Automation Spec for USaveSubsystem (docs/specs/save.md, removed at merge): criteria C1 to C4, C7 to C9 and the generic dynamic-actor path of C6.
// Written from the spec and the public headers only (signatures), never from the implementation: the core is tested with fake participants
// (USaveTestParticipant, ASaveTestDynamicActor, ASaveTestPlacedActor: no game type). The real demos are in SaveDemoParticipantsSpec.
//
// Environment: FSaveTestEnv = a UGameInstance (Init-ed, so the subsystem is the real one) whose save folder is a temporary folder deleted in
// AfterEach. The path convention of a slot file is NOT in the spec: a slot file is found by its base name, and every corruption is forged by
// editing (or overwriting) a valid file that the core has just written. Fake participants do not need a world; the dynamic and placed actors
// do: a test world is created and the GameInstance is attached to it (and detached before the world is destroyed, because the wrapper would
// shut it down).
//
// Logs: the level of most "logged" refusals is not in the spec, so tests that cause refusals ignore Warning and worse (AddExpectedMessage with
// Occurrences = -1) and assert what the spec states through FSaveLogCapture (Error for a dependency cycle, Warning for a missing dependency,
// the participant key for a non-finite value, "logged" for a rejected dynamic entry).
//
// Assumptions that the spec does not state (a red test may come from them, see the report):
//   - the temporary file of a slot is "<slot file>.tmp" or "<slot file without extension>.tmp" (C8 blocks both with a directory);
//   - SaveGame creates the save folder when it does not exist;
//   - a participant that refuses its section does not make LoadGame return false (only the report is asserted);
//   - when the file holds dynamic entries, at least one registered dynamic actor is alive at load (the world is resolved from it).
// Every test lists its mutation: the change of behaviour that must turn it red.

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/SaveTestParticipants.h"
#include "Save/SaveParticipant.h"
#include "Save/SaveSection.h"
#include "Save/SaveSubsystem.h"
#include "Engine/World.h"
#include "Engine/EngineTypes.h"
#include "EngineDefines.h"
#include "EngineUtils.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Templates/Function.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/WeakObjectPtrTemplates.h"
#include "Tests/AutomationCommon.h"

namespace SaveSubsystemSpecPrivate
{
	const FString Slot1(TEXT("Manual1"));

	// One participant of a dependency scenario: its key and the key it depends on (empty = none).
	struct FOrderEntry
	{
		FString Key;
		FString Dependency;
	};

	struct FMutation
	{
		const TCHAR* Name;
		TFunction<void(const TSharedPtr<FJsonObject>&)> Apply;
	};

	void SetSectionField(const TSharedPtr<FJsonObject>& Root, const FString& Key, const TCHAR* Field, const TSharedPtr<FJsonValue>& Value)
	{
		const TSharedPtr<FJsonObject> Section = SaveTest::SectionObject(Root, Key);
		if (Section.IsValid())
		{
			Section->SetField(Field, Value);
		}
	}

	void AddMetadataPadding(const TSharedPtr<FJsonObject>& Root, int32 Characters)
	{
		const TSharedPtr<FJsonObject>* Metadata = nullptr;
		if (Root->TryGetObjectField(TEXT("Metadata"), Metadata))
		{
			(*Metadata)->SetStringField(TEXT("Padding"), FString::ChrN(Characters, TEXT('x')));
		}
		else
		{
			const TSharedPtr<FJsonObject> NewMetadata = MakeShared<FJsonObject>();
			NewMetadata->SetStringField(TEXT("Padding"), FString::ChrN(Characters, TEXT('x')));
			Root->SetObjectField(TEXT("Metadata"), NewMetadata);
		}
	}

	// A copy of a Dynamic entry (the copy can then be edited without touching the original).
	TSharedPtr<FJsonValue> CloneEntry(const TSharedPtr<FJsonObject>& Template)
	{
		return MakeShared<FJsonValueObject>(SaveTest::ShallowCopy(Template));
	}

	// Replaces the Dynamic array of a file that holds exactly one entry: Build receives that entry and fills the new list. False (and the file is
	// left alone) if the file does not hold exactly one entry; the callers check the resulting entry count.
	bool RewriteDynamicList(const TSharedPtr<FJsonObject>& Root,
		TFunctionRef<void(const TSharedPtr<FJsonObject>&, TArray<TSharedPtr<FJsonValue>>&)> Build)
	{
		const TArray<TSharedPtr<FJsonValue>>* Dynamic = nullptr;
		if (!Root->TryGetArrayField(TEXT("Dynamic"), Dynamic) || Dynamic->Num() != 1)
		{
			return false;
		}
		const TSharedPtr<FJsonObject> Template = (*Dynamic)[0]->AsObject();
		TArray<TSharedPtr<FJsonValue>> List;
		Build(Template, List);
		Root->SetArrayField(TEXT("Dynamic"), List);
		return true;
	}

	TArray<uint8> LongBinary()
	{
		TArray<uint8> Bytes;
		for (int32 Index = 0; Index < 4096; ++Index)
		{
			Bytes.Add(static_cast<uint8>((Index * 37 + 11) & 0xFF));
		}
		return Bytes;
	}
}

BEGIN_DEFINE_SPEC(FSaveSubsystemSpec, "SpookySpores.Save.Subsystem",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

	SaveTest::FSaveTestEnv Env;
	bool bEnvReady = false;
	TArray<TStrongObjectPtr<USaveTestParticipant>> Participants;
	TArray<FString> EventLog;
	TUniquePtr<FTestWorldWrapper> Wrapper;
	UWorld* World = nullptr;

	bool RequireEnv();
	bool RequireWorld();
	bool StartWorld();
	// Detaches the GameInstance, destroys the world and collects the garbage (actors of that world are gone afterwards).
	void EndWorld();

	USaveTestParticipant* MakeParticipant(const TCHAR* Key, int32 IntValue = 0, bool bRegister = true);
	// Warning and worse are expected and ignored: the spec does not give the level of every refusal log.
	void IgnoreLogs();
	// Loads the slot file as JSON, applies Edit, writes it back (same slot file).
	bool EditSlot(const FString& Slot, TFunctionRef<void(const TSharedPtr<FJsonObject>&)> Edit);
	// Saves a clean file, checks that it loads (control), forges the damage, then checks that the load is refused and that nothing was called.
	void ExpectFileRefused(const FString& What, USaveTestParticipant* Participant, TFunctionRef<bool(const FString&)> Forge);
	// Registers the participants in the given order, saves, loads, and returns the keys in the order ReadSave was called (comma separated).
	FString ReadOrderFor(const TArray<SaveSubsystemSpecPrivate::FOrderEntry>& Entries);

	ASaveTestDynamicActor* SpawnDynamic(int32 Value, const FVector& Location, const FRotator& Rotation);
	TArray<ASaveTestDynamicActor*> LiveDynamics() const;

END_DEFINE_SPEC(FSaveSubsystemSpec)

bool FSaveSubsystemSpec::RequireEnv()
{
	if (!bEnvReady)
	{
		AddError(TEXT("Save test environment unavailable: harness problem, the assertions of this test did not run."));
	}
	return bEnvReady;
}

bool FSaveSubsystemSpec::RequireWorld()
{
	if (World == nullptr)
	{
		AddError(TEXT("Test world unavailable: harness problem, the assertions of this test did not run."));
	}
	return World != nullptr;
}

bool FSaveSubsystemSpec::StartWorld()
{
	Wrapper = MakeUnique<FTestWorldWrapper>();
	if (!Wrapper->CreateTestWorld(EWorldType::Game) || !Wrapper->BeginPlayInTestWorld())
	{
		TArray<FString> Messages;
		Wrapper->AppendErrorMessages(Messages);
		for (const FString& Message : Messages)
		{
			AddError(FString::Printf(TEXT("FTestWorldWrapper: %s"), *Message));
		}
		Wrapper.Reset();
		World = nullptr;
		return false;
	}
	World = Wrapper->GetTestWorld();
	Env.Attach(World);
	return true;
}

void FSaveSubsystemSpec::EndWorld()
{
	if (!Wrapper.IsValid())
	{
		return;
	}
	Env.Detach(World);
	World = nullptr;
	Wrapper.Reset();
	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
}

USaveTestParticipant* FSaveSubsystemSpec::MakeParticipant(const TCHAR* Key, int32 IntValue, bool bRegister)
{
	USaveTestParticipant* Participant = NewObject<USaveTestParticipant>(GetTransientPackage());
	Participants.Add(TStrongObjectPtr<USaveTestParticipant>(Participant));
	Participant->Key = FName(Key);
	Participant->IntValue = IntValue;
	Participant->EventLog = &EventLog;
	if (bRegister)
	{
		TestTrue(FString::Printf(TEXT("harness: %s registers"), Key), Env.Save->RegisterParticipant(Participant));
	}
	return Participant;
}

void FSaveSubsystemSpec::IgnoreLogs()
{
	AddExpectedMessage(TEXT(".*"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
}

bool FSaveSubsystemSpec::EditSlot(const FString& Slot, TFunctionRef<void(const TSharedPtr<FJsonObject>&)> Edit)
{
	const TSharedPtr<FJsonObject> Root = Env.ReadJson(Slot);
	if (!TestTrue(TEXT("harness: the slot file is readable JSON"), Root.IsValid()))
	{
		return false;
	}
	Edit(Root);
	return TestTrue(TEXT("harness: the edited file is written"), Env.WriteJson(Slot, Root));
}

void FSaveSubsystemSpec::ExpectFileRefused(const FString& What, USaveTestParticipant* Participant, TFunctionRef<bool(const FString&)> Forge)
{
	using namespace SaveSubsystemSpecPrivate;
	Participant->IntValue = 5;
	if (!TestTrue(FString::Printf(TEXT("%s: harness, a clean file is saved"), *What), Env.Save->SaveGame(Slot1))) { return; }

	// Control: the clean file loads, so the refusal below can only come from the damage.
	Participant->IntValue = 0;
	Participant->ReadCalls = 0;
	TestTrue(FString::Printf(TEXT("%s: control, the clean file loads"), *What), Env.Save->LoadGame(Slot1));
	TestEqual(FString::Printf(TEXT("%s: control, the state is restored"), *What), Participant->IntValue, 5);

	const FString Path = Env.SlotFile(Slot1);
	if (!TestTrue(FString::Printf(TEXT("%s: harness, the damage is forged"), *What), !Path.IsEmpty() && Forge(Path))) { return; }

	Participant->IntValue = 123;
	Participant->ReadCalls = 0;
	FSaveLoadReport Report;
	const bool bLoaded = Env.Save->LoadGameWithReport(Slot1, Report);
	TestFalse(FString::Printf(TEXT("%s: LoadGame returns false"), *What), bLoaded);
	TestFalse(FString::Printf(TEXT("%s: the report says the file is unusable"), *What), Report.bFileUsable);
	TestEqual(FString::Printf(TEXT("%s: nothing applied"), *What), Report.Applied, 0);
	TestEqual(FString::Printf(TEXT("%s: no participant was called"), *What), Participant->ReadCalls, 0);
	TestEqual(FString::Printf(TEXT("%s: the state is untouched"), *What), Participant->IntValue, 123);

	// The subsystem stays usable: the damaged slot can be overwritten and read again.
	Participant->IntValue = 5;
	TestTrue(FString::Printf(TEXT("%s: the damaged slot can be overwritten"), *What), Env.Save->SaveGame(Slot1));
	Participant->IntValue = 0;
	TestTrue(FString::Printf(TEXT("%s: and read again"), *What), Env.Save->LoadGame(Slot1));
	TestEqual(FString::Printf(TEXT("%s: with its state"), *What), Participant->IntValue, 5);
}

FString FSaveSubsystemSpec::ReadOrderFor(const TArray<SaveSubsystemSpecPrivate::FOrderEntry>& Entries)
{
	TArray<USaveTestParticipant*> Made;
	for (const SaveSubsystemSpecPrivate::FOrderEntry& Entry : Entries)
	{
		USaveTestParticipant* Participant = MakeParticipant(*Entry.Key, 1, false);
		if (!Entry.Dependency.IsEmpty())
		{
			Participant->Dependencies.Add(FName(*Entry.Dependency));
		}
		Made.Add(Participant);
	}
	for (USaveTestParticipant* Participant : Made)
	{
		TestTrue(TEXT("harness: registers"), Env.Save->RegisterParticipant(Participant));
	}
	TestTrue(TEXT("harness: SaveGame"), Env.Save->SaveGame(TEXT("Order")));
	EventLog.Reset();
	TestTrue(TEXT("harness: LoadGame"), Env.Save->LoadGame(TEXT("Order")));
	TArray<FString> Order;
	for (const FString& Line : EventLog)
	{
		if (Line.StartsWith(TEXT("Read:")))
		{
			Order.Add(Line.Mid(5));
		}
	}
	for (USaveTestParticipant* Participant : Made)
	{
		Env.Save->UnregisterParticipant(Participant);
	}
	return FString::Join(Order, TEXT(","));
}

ASaveTestDynamicActor* FSaveSubsystemSpec::SpawnDynamic(int32 Value, const FVector& Location, const FRotator& Rotation)
{
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ASaveTestDynamicActor* Actor = World->SpawnActor<ASaveTestDynamicActor>(ASaveTestDynamicActor::StaticClass(), FTransform(Rotation, Location), Params);
	if (Actor != nullptr)
	{
		Actor->Value = Value;
	}
	return Actor;
}

TArray<ASaveTestDynamicActor*> FSaveSubsystemSpec::LiveDynamics() const
{
	TArray<ASaveTestDynamicActor*> Result;
	for (TActorIterator<ASaveTestDynamicActor> Iter(World); Iter; ++Iter)
	{
		if (IsValid(*Iter))
		{
			Result.Add(*Iter);
		}
	}
	return Result;
}

void FSaveSubsystemSpec::Define()
{
	using namespace SaveSubsystemSpecPrivate;

	BeforeEach([this]()
	{
		bEnvReady = Env.Setup();
		Participants.Empty();
		EventLog.Reset();
		SaveTest::GDynamicLog = nullptr;
		Wrapper.Reset();
		World = nullptr;
	});

	AfterEach([this]()
	{
		SaveTest::GDynamicLog = nullptr;
		Participants.Empty();
		EndWorld();
		Env.Teardown();
		bEnvReady = false;
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// C1: round trip, PrepareForSave before every WriteSave, only registered participants and sorted by key
	// ------------------------------------------------------------------------------------------------------------------------------

	// Mutation: a value type is not written or not read (e.g. the list or the vector) -> that line turns red; the load does nothing -> every
	//           "restored" line turns red; the float goes through a lossy format -> the exact float line turns red.
	It("Criterion 1: two participants are restored after a load for every value type and a list", [this]()
	{
		if (!RequireEnv()) { return; }
		USaveTestParticipant* A = MakeParticipant(TEXT("Round_A"), 5);
		A->FloatValue = 0.1f;
		A->bBoolValue = true;
		A->TextValue = FString(TEXT("Caf")) + FString::Chr(0x00E9);
		A->VectorValue = FVector(0.5, -2.25, 1048576.0);
		A->ListValues = { 3, 1, 2 };
		USaveTestParticipant* B = MakeParticipant(TEXT("Round_B"), -7);
		B->TextValue = TEXT("beta");

		TestTrue(TEXT("SaveGame returns true"), Env.Save->SaveGame(Slot1));
		TestTrue(TEXT("the slot exists"), Env.Save->DoesSlotExist(Slot1));

		// Change everything, so that a load that does nothing cannot pass.
		A->IntValue = 0;
		A->FloatValue = 9.0f;
		A->bBoolValue = false;
		A->TextValue = TEXT("changed");
		A->VectorValue = FVector::ZeroVector;
		A->ListValues.Reset();
		B->IntValue = 99;
		B->TextValue.Reset();

		FSaveLoadReport Report;
		TestTrue(TEXT("LoadGame returns true"), Env.Save->LoadGameWithReport(Slot1, Report));
		TestEqual(TEXT("A int"), A->IntValue, 5);
		TestTrue(TEXT("A float is bit exact"), A->FloatValue == 0.1f);
		TestTrue(TEXT("A bool"), A->bBoolValue);
		TestEqual(TEXT("A text (non-ASCII kept)"), A->TextValue, FString(TEXT("Caf")) + FString::Chr(0x00E9));
		TestTrue(TEXT("A vector"), A->VectorValue == FVector(0.5, -2.25, 1048576.0));
		const TArray<int32> ExpectedList = { 3, 1, 2 };
		TestTrue(TEXT("A list (order kept)"), A->ListValues == ExpectedList);
		TestEqual(TEXT("B int"), B->IntValue, -7);
		TestEqual(TEXT("B text"), B->TextValue, FString(TEXT("beta")));
		TestTrue(TEXT("the report says the file is usable"), Report.bFileUsable);
		TestEqual(TEXT("Applied"), Report.Applied, 2);
		TestEqual(TEXT("Refused"), Report.Refused, 0);
		TestEqual(TEXT("UnknownSections"), Report.UnknownSections, 0);
		TestEqual(TEXT("MissingSections"), Report.MissingSections, 0);
		TestEqual(TEXT("DynamicRecreated"), Report.DynamicRecreated, 0);
		TestEqual(TEXT("DynamicRejected"), Report.DynamicRejected, 0);
	});

	// Mutation: PrepareForSave is never called -> the file holds 1 / 2 and the loaded values are not 42 / 43, red;
	//           it is called per participant just before its own WriteSave -> a Write precedes the last Prepare, red.
	It("Criterion 1: PrepareForSave of every participant runs before the first WriteSave", [this]()
	{
		if (!RequireEnv()) { return; }
		USaveTestParticipant* A = MakeParticipant(TEXT("Order_A"), 1);
		USaveTestParticipant* B = MakeParticipant(TEXT("Order_B"), 2);
		A->bPrepareSetsInt = true;
		A->PrepareInt = 42;
		B->bPrepareSetsInt = true;
		B->PrepareInt = 43;
		EventLog.Reset();

		TestTrue(TEXT("SaveGame returns true"), Env.Save->SaveGame(Slot1));
		int32 LastPrepare = INDEX_NONE;
		int32 FirstWrite = INDEX_NONE;
		for (int32 Index = 0; Index < EventLog.Num(); ++Index)
		{
			if (EventLog[Index].StartsWith(TEXT("Prepare:")))
			{
				LastPrepare = Index;
			}
			else if (EventLog[Index].StartsWith(TEXT("Write:")) && FirstWrite == INDEX_NONE)
			{
				FirstWrite = Index;
			}
		}
		TestEqual(TEXT("A prepared once"), A->PrepareCalls, 1);
		TestEqual(TEXT("B prepared once"), B->PrepareCalls, 1);
		TestEqual(TEXT("A written once"), A->WriteCalls, 1);
		TestEqual(TEXT("B written once"), B->WriteCalls, 1);
		TestTrue(TEXT("both lists are non-empty"), LastPrepare != INDEX_NONE && FirstWrite != INDEX_NONE);
		TestTrue(FString::Printf(TEXT("the last Prepare (%d) comes before the first Write (%d)"), LastPrepare, FirstWrite), LastPrepare < FirstWrite);

		// What Prepare changed is what was written.
		A->IntValue = 0;
		B->IntValue = 0;
		TestTrue(TEXT("LoadGame returns true"), Env.Save->LoadGame(Slot1));
		TestEqual(TEXT("A holds the value set by PrepareForSave"), A->IntValue, 42);
		TestEqual(TEXT("B holds the value set by PrepareForSave"), B->IntValue, 43);
	});

	// Mutation: the sort is removed (registration order Zeta Alpha Mid) -> the offsets are not increasing, red; the order is reversed -> red;
	//           an unregistered participant is still written -> the section count line turns red.
	It("Criterion 1: the file holds only the registered participants and sorted by key", [this]()
	{
		if (!RequireEnv()) { return; }
		IgnoreLogs(); // the second UnregisterParticipant may log
		MakeParticipant(TEXT("Key_Zeta"), 1);
		MakeParticipant(TEXT("Key_Alpha"), 2);
		MakeParticipant(TEXT("Key_Mid"), 3);
		USaveTestParticipant* Gone = MakeParticipant(TEXT("Key_Gone"), 4);
		TestTrue(TEXT("UnregisterParticipant returns true for a registered participant"), Env.Save->UnregisterParticipant(Gone));
		TestFalse(TEXT("UnregisterParticipant returns false the second time"), Env.Save->UnregisterParticipant(Gone));
		MakeParticipant(TEXT("Key_NeverRegistered"), 5, false);

		TestTrue(TEXT("SaveGame returns true"), Env.Save->SaveGame(Slot1));
		const TSharedPtr<FJsonObject> Root = Env.ReadJson(Slot1);
		if (!TestTrue(TEXT("the file is JSON"), Root.IsValid())) { return; }
		TestEqual(TEXT("exactly the 3 registered sections"), SaveTest::SectionCount(Root), 3);
		TestTrue(TEXT("Key_Alpha is there"), SaveTest::SectionObject(Root, TEXT("Key_Alpha")).IsValid());
		TestTrue(TEXT("Key_Mid is there"), SaveTest::SectionObject(Root, TEXT("Key_Mid")).IsValid());
		TestTrue(TEXT("Key_Zeta is there"), SaveTest::SectionObject(Root, TEXT("Key_Zeta")).IsValid());
		TestFalse(TEXT("the unregistered participant is not written"), SaveTest::SectionObject(Root, TEXT("Key_Gone")).IsValid());
		TestFalse(TEXT("the never registered participant is not written"), SaveTest::SectionObject(Root, TEXT("Key_NeverRegistered")).IsValid());

		FString Text;
		TestTrue(TEXT("harness: the file is readable as text"), FFileHelper::LoadFileToString(Text, *Env.SlotFile(Slot1)));
		const int32 Alpha = Text.Find(TEXT("\"Key_Alpha\""));
		const int32 Mid = Text.Find(TEXT("\"Key_Mid\""));
		const int32 Zeta = Text.Find(TEXT("\"Key_Zeta\""));
		TestTrue(TEXT("the three keys are in the text"), Alpha != INDEX_NONE && Mid != INDEX_NONE && Zeta != INDEX_NONE);
		TestTrue(FString::Printf(TEXT("sorted by key: Alpha (%d) < Mid (%d) < Zeta (%d)"), Alpha, Mid, Zeta), Alpha < Mid && Mid < Zeta);
	});

	// Mutation: the registry keeps strong references or raw pointers (the destroyed participant is called, crash or garbage section) -> red;
	//           a stale entry still holds its key (the new participant is refused) -> the last lines turn red.
	It("Criterion 1 (edge): a destroyed participant is ignored and its key can be registered again", [this]()
	{
		if (!RequireEnv()) { return; }
		IgnoreLogs(); // purging a dead entry may log
		MakeParticipant(TEXT("Gc_Keeper"), 1);
		USaveTestParticipant* Doomed = MakeParticipant(TEXT("Gc_Doomed"), 2);
		const TWeakObjectPtr<USaveTestParticipant> WeakDoomed(Doomed);
		Participants.RemoveAll([Doomed](const TStrongObjectPtr<USaveTestParticipant>& Pointer) { return Pointer.Get() == Doomed; });
		Doomed = nullptr;
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		if (!TestFalse(TEXT("harness: the participant was garbage collected"), WeakDoomed.IsValid())) { return; }

		TestTrue(TEXT("SaveGame still returns true"), Env.Save->SaveGame(Slot1));
		TSharedPtr<FJsonObject> Root = Env.ReadJson(Slot1);
		if (!TestTrue(TEXT("the file is JSON"), Root.IsValid())) { return; }
		TestTrue(TEXT("the living participant is written"), SaveTest::SectionObject(Root, TEXT("Gc_Keeper")).IsValid());
		TestFalse(TEXT("the destroyed participant is not written"), SaveTest::SectionObject(Root, TEXT("Gc_Doomed")).IsValid());

		USaveTestParticipant* Reborn = MakeParticipant(TEXT("Gc_Doomed"), 3); // asserts that the registration is accepted
		TestTrue(TEXT("SaveGame returns true with the new owner of the key"), Env.Save->SaveGame(Slot1));
		Root = Env.ReadJson(Slot1);
		const TSharedPtr<FJsonObject> Data = SaveTest::SectionData(Root, TEXT("Gc_Doomed"));
		if (TestTrue(TEXT("the key has a section again"), Data.IsValid()))
		{
			TestEqual(TEXT("with the new participant's value"), static_cast<int32>(Data->GetNumberField(TEXT("Int"))), 3);
		}
		TestEqual(TEXT("the new participant was written once"), Reborn->WriteCalls, 1);
	});

	// Mutation: the write goes straight to the slot file and appends / does not truncate -> the reload is wrong, red;
	//           the temporary file is left behind after the Move -> the .tmp count line turns red.
	It("Criterion 1 (edge): overwriting a slot replaces its content and leaves no temporary file", [this]()
	{
		if (!RequireEnv()) { return; }
		USaveTestParticipant* P = MakeParticipant(TEXT("Over_P"), 1);
		TestTrue(TEXT("first SaveGame"), Env.Save->SaveGame(Slot1));
		P->IntValue = 2;
		TestTrue(TEXT("second SaveGame on the same slot"), Env.Save->SaveGame(Slot1));
		P->IntValue = 0;
		TestTrue(TEXT("LoadGame"), Env.Save->LoadGame(Slot1));
		TestEqual(TEXT("the second save won"), P->IntValue, 2);
		TestEqual(TEXT("no temporary file is left"), SaveTest::CountFilesRecursive(Env.RootDir, TEXT("*.tmp")), 0);
		TestEqual(TEXT("one file for the slot"), SaveTest::CountFilesRecursive(Env.SlotsDir), 1);
		TSharedPtr<FJsonObject> Root = Env.ReadJson(Slot1);
		TestTrue(TEXT("the file is a single valid JSON document"), Root.IsValid());
	});

	// Mutation: the folder is assumed to exist -> SaveGame fails on a first launch, red.
	It("Edge case: SaveGame creates the save folder when it does not exist", [this]()
	{
		if (!RequireEnv()) { return; }
		MakeParticipant(TEXT("Folder_P"), 1);
		IFileManager::Get().DeleteDirectory(*Env.SlotsDir, false, true);
		if (!TestFalse(TEXT("harness: the folder is gone"), IFileManager::Get().DirectoryExists(*Env.SlotsDir))) { return; }
		TestTrue(TEXT("SaveGame returns true"), Env.Save->SaveGame(Slot1));
		TestTrue(TEXT("the slot exists"), Env.Save->DoesSlotExist(Slot1));
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// C2: dependencies
	// ------------------------------------------------------------------------------------------------------------------------------

	// The dependent key sorts BEFORE its dependency alphabetically (Alpha_Dependent < Zulu_Base): a read in key order or registration order is wrong.
	// Mutation: no topological sort (registration order) -> the first scenario is red; sort by key only -> both orders of the pair are red;
	//           only direct dependencies are honoured (no transitive ordering) -> the chain scenario turns red.
	It("Criterion 2: a dependent participant is read after its dependency whatever the registration order", [this]()
	{
		if (!RequireEnv()) { return; }
		TestEqual(TEXT("dependent registered first"),
			ReadOrderFor({ { TEXT("Alpha_Dependent"), TEXT("Zulu_Base") }, { TEXT("Zulu_Base"), FString() } }), FString(TEXT("Zulu_Base,Alpha_Dependent")));
		TestEqual(TEXT("dependency registered first"),
			ReadOrderFor({ { TEXT("Zulu_Base"), FString() }, { TEXT("Alpha_Dependent"), TEXT("Zulu_Base") } }), FString(TEXT("Zulu_Base,Alpha_Dependent")));
		TestEqual(TEXT("a chain registered in the worst order"),
			ReadOrderFor({ { TEXT("Chain_C"), TEXT("Chain_B") }, { TEXT("Chain_A"), FString() }, { TEXT("Chain_B"), TEXT("Chain_A") } }),
			FString(TEXT("Chain_A,Chain_B,Chain_C")));
	});

	// Mutation: a cycle is read anyway (ReadCalls 1) -> red; the cycle makes the whole load fail or hang -> the free participant line turns red;
	//           the refusal is not logged as an Error -> the log line turns red; a member is counted Applied -> the counts turn red.
	It("Criterion 2: members of a dependency cycle are refused and logged as errors while the others load", [this]()
	{
		if (!RequireEnv()) { return; }
		IgnoreLogs();
		USaveTestParticipant* X = MakeParticipant(TEXT("Cyc_X"), 1, false);
		USaveTestParticipant* Y = MakeParticipant(TEXT("Cyc_Y"), 1, false);
		USaveTestParticipant* P = MakeParticipant(TEXT("Cyc_P"), 1, false);
		USaveTestParticipant* Q = MakeParticipant(TEXT("Cyc_Q"), 1, false);
		USaveTestParticipant* R = MakeParticipant(TEXT("Cyc_R"), 1, false);
		USaveTestParticipant* Free = MakeParticipant(TEXT("Cyc_Z"), 1, false);
		X->Dependencies = { FName(TEXT("Cyc_Y")) };
		Y->Dependencies = { FName(TEXT("Cyc_X")) };
		P->Dependencies = { FName(TEXT("Cyc_Q")) };
		Q->Dependencies = { FName(TEXT("Cyc_R")) };
		R->Dependencies = { FName(TEXT("Cyc_P")) };
		const TArray<USaveTestParticipant*> InCycle = { X, Y, P, Q, R };
		for (USaveTestParticipant* Participant : InCycle)
		{
			TestTrue(TEXT("harness: registers"), Env.Save->RegisterParticipant(Participant));
		}
		TestTrue(TEXT("harness: registers"), Env.Save->RegisterParticipant(Free));
		TestTrue(TEXT("SaveGame returns true"), Env.Save->SaveGame(Slot1));

		for (USaveTestParticipant* Participant : InCycle)
		{
			Participant->IntValue = 9;
		}
		Free->IntValue = 9;
		FSaveLoadReport Report;
		{
			SaveTest::FSaveLogCapture Capture;
			Env.Save->LoadGameWithReport(Slot1, Report);
			TestTrue(TEXT("an Error is logged for the cycle"), Capture.CountSave(ELogVerbosity::Error) >= 1);
		}
		TestEqual(TEXT("the 5 members of the two cycles are refused"), Report.Refused, 5);
		TestEqual(TEXT("the free participant is applied"), Report.Applied, 1);
		TestEqual(TEXT("the free participant is restored"), Free->IntValue, 1);
		for (const USaveTestParticipant* Participant : InCycle)
		{
			TestEqual(FString::Printf(TEXT("%s: ReadSave not called"), *Participant->Key.ToString()), Participant->ReadCalls, 0);
			TestEqual(FString::Printf(TEXT("%s: state untouched"), *Participant->Key.ToString()), Participant->IntValue, 9);
		}
	});

	// Mutation: a missing dependency refuses the participant (Refused 1, state untouched) -> red; it is loaded silently -> the Warning line turns red.
	It("Criterion 2: a missing dependency does not block the load and logs a warning", [this]()
	{
		if (!RequireEnv()) { return; }
		IgnoreLogs();
		USaveTestParticipant* D = MakeParticipant(TEXT("Dep_D"), 1, false);
		D->Dependencies = { FName(TEXT("Dep_Ghost_NotRegistered")) };
		TestTrue(TEXT("harness: registers"), Env.Save->RegisterParticipant(D));
		TestTrue(TEXT("SaveGame returns true"), Env.Save->SaveGame(Slot1));
		D->IntValue = 9;

		FSaveLoadReport Report;
		{
			SaveTest::FSaveLogCapture Capture;
			Env.Save->LoadGameWithReport(Slot1, Report);
			TestTrue(TEXT("a Warning (or worse) is logged"), Capture.CountSave(ELogVerbosity::Warning) >= 1);
		}
		TestEqual(TEXT("applied"), Report.Applied, 1);
		TestEqual(TEXT("not refused"), Report.Refused, 0);
		TestEqual(TEXT("restored"), D->IntValue, 1);
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// C3: versions, unknown and missing sections, refused sections
	// ------------------------------------------------------------------------------------------------------------------------------

	// Mutation: the version check is removed -> ReadSave is called with a newer section (ReadCalls 1) and A is overwritten, red;
	//           the refusal is applied to the whole file (B not restored) -> the B lines turn red.
	It("Criterion 3: a section with a version above the participant version is refused without calling ReadSave", [this]()
	{
		if (!RequireEnv()) { return; }
		IgnoreLogs();
		USaveTestParticipant* A = MakeParticipant(TEXT("Ver_A"), 5);
		USaveTestParticipant* B = MakeParticipant(TEXT("Ver_B"), 6);
		TestTrue(TEXT("SaveGame returns true"), Env.Save->SaveGame(Slot1));

		// Control: with the written versions (1 == 1) both sections are accepted.
		A->IntValue = 0;
		B->IntValue = 0;
		FSaveLoadReport Control;
		TestTrue(TEXT("control: LoadGame"), Env.Save->LoadGameWithReport(Slot1, Control));
		TestEqual(TEXT("control: both applied (a version equal to the participant's is accepted)"), Control.Applied, 2);

		if (!EditSlot(Slot1, [](const TSharedPtr<FJsonObject>& Root) { SetSectionField(Root, TEXT("Ver_A"), TEXT("Version"), SaveTest::JsonNumber(2.0)); })) { return; }
		A->IntValue = 100;
		B->IntValue = 100;
		A->ReadCalls = 0;
		FSaveLoadReport Report;
		Env.Save->LoadGameWithReport(Slot1, Report);
		TestEqual(TEXT("Refused"), Report.Refused, 1);
		TestEqual(TEXT("Applied"), Report.Applied, 1);
		TestEqual(TEXT("A: ReadSave not called"), A->ReadCalls, 0);
		TestEqual(TEXT("A: state untouched"), A->IntValue, 100);
		TestEqual(TEXT("B: restored"), B->IntValue, 6);
	});

	// Mutation: the saved version is not passed (current version passed instead, or 0) -> LastSavedVersion is 3 or 0, red;
	//           an older section is refused -> ReadCalls 0, red.
	It("Criterion 3: a section with a lower version is read and receives its saved version", [this]()
	{
		if (!RequireEnv()) { return; }
		USaveTestParticipant* A = MakeParticipant(TEXT("Old_A"), 5);
		TestTrue(TEXT("SaveGame returns true (version 1)"), Env.Save->SaveGame(Slot1));
		A->Version = 3; // the participant has since moved to version 3
		A->IntValue = 0;
		FSaveLoadReport Report;
		TestTrue(TEXT("LoadGame"), Env.Save->LoadGameWithReport(Slot1, Report));
		TestEqual(TEXT("ReadSave called once"), A->ReadCalls, 1);
		TestEqual(TEXT("with the SAVED version"), A->LastSavedVersion, 1);
		TestEqual(TEXT("applied"), Report.Applied, 1);
		TestEqual(TEXT("restored"), A->IntValue, 5);
	});

	// Mutation: the FormatVersion check is removed -> the file loads (Applied 1) and A is overwritten, red.
	It("Criterion 3: a file with a FormatVersion above the known one is refused as a whole", [this]()
	{
		if (!RequireEnv()) { return; }
		IgnoreLogs();
		USaveTestParticipant* A = MakeParticipant(TEXT("Fmt_A"), 5);
		TestTrue(TEXT("SaveGame returns true"), Env.Save->SaveGame(Slot1));
		const TSharedPtr<FJsonObject> Root = Env.ReadJson(Slot1);
		double Format = 0.0;
		if (!TestTrue(TEXT("the file has a numeric FormatVersion"), Root.IsValid() && Root->TryGetNumberField(TEXT("FormatVersion"), Format))) { return; }
		TestEqual(TEXT("FormatVersion is 1 (spec)"), Format, 1.0);

		if (!EditSlot(Slot1, [Format](const TSharedPtr<FJsonObject>& Edited) { Edited->SetNumberField(TEXT("FormatVersion"), Format + 1.0); })) { return; }
		A->IntValue = 100;
		A->ReadCalls = 0;
		FSaveLoadReport Report;
		TestFalse(TEXT("LoadGame returns false"), Env.Save->LoadGameWithReport(Slot1, Report));
		TestFalse(TEXT("bFileUsable is false"), Report.bFileUsable);
		TestEqual(TEXT("nothing applied"), Report.Applied, 0);
		TestEqual(TEXT("ReadSave not called"), A->ReadCalls, 0);
		TestEqual(TEXT("state untouched"), A->IntValue, 100);
	});

	// Mutation: unknown sections are counted as Missing or dropped silently -> the count line turns red; they are written back by the next save
	//           (carried over) -> the last file check turns red; a participant registered after the load is read by a late replay -> red.
	It("Criterion 3: an unknown section is counted and ignored and is not written back and a late participant receives nothing", [this]()
	{
		if (!RequireEnv()) { return; }
		IgnoreLogs(); // an unknown section may be logged
		USaveTestParticipant* A = MakeParticipant(TEXT("Unk_A"), 1);
		USaveTestParticipant* B = MakeParticipant(TEXT("Unk_B"), 2);
		TestTrue(TEXT("SaveGame returns true"), Env.Save->SaveGame(Slot1));
		TestTrue(TEXT("UnregisterParticipant"), Env.Save->UnregisterParticipant(B));
		A->IntValue = 9;

		FSaveLoadReport Report;
		TestTrue(TEXT("LoadGame"), Env.Save->LoadGameWithReport(Slot1, Report));
		TestEqual(TEXT("UnknownSections"), Report.UnknownSections, 1);
		TestEqual(TEXT("MissingSections"), Report.MissingSections, 0);
		TestEqual(TEXT("Applied"), Report.Applied, 1);
		TestEqual(TEXT("A restored"), A->IntValue, 1);
		TestEqual(TEXT("the unknown section's owner was not called"), B->ReadCalls, 0);

		TestTrue(TEXT("SaveGame again"), Env.Save->SaveGame(Slot1));
		const TSharedPtr<FJsonObject> Root = Env.ReadJson(Slot1);
		TestTrue(TEXT("the known section is written"), SaveTest::SectionObject(Root, TEXT("Unk_A")).IsValid());
		TestFalse(TEXT("the unknown section is not carried over"), SaveTest::SectionObject(Root, TEXT("Unk_B")).IsValid());

		// A participant that registers after the load receives nothing (and a participant registered later is simply new).
		USaveTestParticipant* Late = MakeParticipant(TEXT("Unk_Late"), 7);
		TestEqual(TEXT("the late participant was not read"), Late->ReadCalls, 0);
		TestEqual(TEXT("and kept its state"), Late->IntValue, 7);
	});

	// Mutation: a participant without section gets ReadSave with an empty section (ReadCalls 1) or is reset to defaults -> red;
	//           it is counted as Refused or Applied -> the counts turn red.
	It("Criterion 3: a participant without a section keeps its state and ReadSave is not called", [this]()
	{
		if (!RequireEnv()) { return; }
		IgnoreLogs(); // a missing section may be logged
		USaveTestParticipant* A = MakeParticipant(TEXT("Miss_A"), 1);
		TestTrue(TEXT("SaveGame returns true"), Env.Save->SaveGame(Slot1));
		USaveTestParticipant* B = MakeParticipant(TEXT("Miss_B"), 77); // registered after the save: no section in the file
		A->IntValue = 9;

		FSaveLoadReport Report;
		TestTrue(TEXT("LoadGame"), Env.Save->LoadGameWithReport(Slot1, Report));
		TestEqual(TEXT("MissingSections"), Report.MissingSections, 1);
		TestEqual(TEXT("Applied"), Report.Applied, 1);
		TestEqual(TEXT("Refused"), Report.Refused, 0);
		TestEqual(TEXT("B: ReadSave not called"), B->ReadCalls, 0);
		TestEqual(TEXT("B: state unchanged"), B->IntValue, 77);
		TestEqual(TEXT("A restored"), A->IntValue, 1);
	});

	// Mutation: a false ReadSave is ignored (counted Applied) -> the counts turn red; it aborts the whole load -> B not restored, red;
	//           ReadSave is not called for a participant whose section is valid -> A.ReadCalls is 0, red.
	It("Criterion 3: a ReadSave that returns false is counted refused and the other participants are applied", [this]()
	{
		if (!RequireEnv()) { return; }
		IgnoreLogs(); // a refused section may be logged
		USaveTestParticipant* A = MakeParticipant(TEXT("Refuse_A"), 5);
		USaveTestParticipant* B = MakeParticipant(TEXT("Refuse_B"), 6);
		TestTrue(TEXT("SaveGame returns true"), Env.Save->SaveGame(Slot1));
		A->bAcceptRead = false;
		A->IntValue = 100;
		B->IntValue = 100;

		FSaveLoadReport Report;
		Env.Save->LoadGameWithReport(Slot1, Report);
		TestEqual(TEXT("A was asked once"), A->ReadCalls, 1);
		TestEqual(TEXT("A kept its state"), A->IntValue, 100);
		TestEqual(TEXT("B was applied"), B->IntValue, 6);
		TestEqual(TEXT("Refused"), Report.Refused, 1);
		TestEqual(TEXT("Applied"), Report.Applied, 1);
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// C4: corrupted files
	// ------------------------------------------------------------------------------------------------------------------------------

	// Mutation: any of these reaches a participant (no validation before applying) or the engine asserts / crashes on the content -> red;
	//           a damaged slot can no longer be overwritten -> the "can be overwritten" line turns red.
	It("Criterion 4: files damaged as raw bytes or with a wrong root are refused (empty truncated binary non-object root)", [this]()
	{
		if (!RequireEnv()) { return; }
		IgnoreLogs();
		USaveTestParticipant* A = MakeParticipant(TEXT("Bad_A"), 5);

		ExpectFileRefused(TEXT("empty file"), A, [](const FString& Path) { return SaveTest::WriteFileBytes(Path, TArray<uint8>()); });
		ExpectFileRefused(TEXT("truncated JSON"), A, [](const FString& Path)
		{
			TArray<uint8> Bytes;
			if (!SaveTest::ReadFileBytes(Path, Bytes) || Bytes.Num() < 8) { return false; }
			Bytes.SetNum(Bytes.Num() / 2);
			return SaveTest::WriteFileBytes(Path, Bytes);
		});
		ExpectFileRefused(TEXT("11 aberrant bytes"), A, [](const FString& Path)
		{
			const TArray<uint8> Garbage = { 0x00, 0xFF, 0x13, 0x37, 0xDE, 0xAD, 0xBE, 0xEF, 0x01, 0x02, 0x03 };
			return SaveTest::WriteFileBytes(Path, Garbage);
		});
		ExpectFileRefused(TEXT("4 KB binary"), A, [](const FString& Path) { return SaveTest::WriteFileBytes(Path, LongBinary()); });
		ExpectFileRefused(TEXT("root is an array"), A, [](const FString& Path) { return SaveTest::WriteFileBytes(Path, SaveTest::ToBytes(TEXT("[1, 2, 3]"))); });
		ExpectFileRefused(TEXT("root is a number"), A, [](const FString& Path) { return SaveTest::WriteFileBytes(Path, SaveTest::ToBytes(TEXT("42"))); });
		ExpectFileRefused(TEXT("root is a string"), A, [](const FString& Path) { return SaveTest::WriteFileBytes(Path, SaveTest::ToBytes(TEXT("\"hello\""))); });
		ExpectFileRefused(TEXT("root is null"), A, [](const FString& Path) { return SaveTest::WriteFileBytes(Path, SaveTest::ToBytes(TEXT("null"))); });
	});

	// Mutation: one of the structural checks is missing (e.g. Data is used without checking it is an object, Version cast without a check)
	//           -> that case reaches ReadSave or crashes, red.
	It("Criterion 4: files with a wrong structure are refused (Sections Data Version Dynamic Metadata)", [this]()
	{
		if (!RequireEnv()) { return; }
		IgnoreLogs();
		USaveTestParticipant* A = MakeParticipant(TEXT("Bad_A"), 5);

		TArray<FMutation> Mutations;
		Mutations.Add({ TEXT("Sections is an array"), [](const TSharedPtr<FJsonObject>& Root) { Root->SetField(TEXT("Sections"), SaveTest::JsonArray()); } });
		Mutations.Add({ TEXT("Sections is a string"), [](const TSharedPtr<FJsonObject>& Root) { Root->SetField(TEXT("Sections"), SaveTest::JsonString(TEXT("x"))); } });
		Mutations.Add({ TEXT("Sections is a number"), [](const TSharedPtr<FJsonObject>& Root) { Root->SetField(TEXT("Sections"), SaveTest::JsonNumber(3.0)); } });
		Mutations.Add({ TEXT("Data is a number"), [](const TSharedPtr<FJsonObject>& Root) { SetSectionField(Root, TEXT("Bad_A"), TEXT("Data"), SaveTest::JsonNumber(5.0)); } });
		Mutations.Add({ TEXT("Data is a string"), [](const TSharedPtr<FJsonObject>& Root) { SetSectionField(Root, TEXT("Bad_A"), TEXT("Data"), SaveTest::JsonString(TEXT("x"))); } });
		Mutations.Add({ TEXT("Data is an array"), [](const TSharedPtr<FJsonObject>& Root) { SetSectionField(Root, TEXT("Bad_A"), TEXT("Data"), SaveTest::JsonArray()); } });
		Mutations.Add({ TEXT("Version is fractional"), [](const TSharedPtr<FJsonObject>& Root) { SetSectionField(Root, TEXT("Bad_A"), TEXT("Version"), SaveTest::JsonNumber(1.5)); } });
		Mutations.Add({ TEXT("Version is negative"), [](const TSharedPtr<FJsonObject>& Root) { SetSectionField(Root, TEXT("Bad_A"), TEXT("Version"), SaveTest::JsonNumber(-1.0)); } });
		Mutations.Add({ TEXT("Version is a string"), [](const TSharedPtr<FJsonObject>& Root) { SetSectionField(Root, TEXT("Bad_A"), TEXT("Version"), SaveTest::JsonString(TEXT("abc"))); } });
		Mutations.Add({ TEXT("Dynamic is an object"), [](const TSharedPtr<FJsonObject>& Root) { Root->SetField(TEXT("Dynamic"), SaveTest::JsonObject()); } });
		Mutations.Add({ TEXT("Dynamic is a number"), [](const TSharedPtr<FJsonObject>& Root) { Root->SetField(TEXT("Dynamic"), SaveTest::JsonNumber(1.0)); } });
		Mutations.Add({ TEXT("Metadata is an array"), [](const TSharedPtr<FJsonObject>& Root) { Root->SetField(TEXT("Metadata"), SaveTest::JsonArray()); } });
		Mutations.Add({ TEXT("Metadata is a string"), [](const TSharedPtr<FJsonObject>& Root) { Root->SetField(TEXT("Metadata"), SaveTest::JsonString(TEXT("x"))); } });

		for (const FMutation& Mutation : Mutations)
		{
			ExpectFileRefused(Mutation.Name, A, [&Mutation](const FString& Path)
			{
				const TSharedPtr<FJsonObject> Root = SaveTest::ReadJsonFile(Path);
				if (!Root.IsValid()) { return false; }
				Mutation.Apply(Root);
				return SaveTest::WriteJsonFile(Path, Root);
			});
		}
	});

	// The file is VALID JSON with a huge Metadata string: only the size check can refuse it. Control: the same file with a small string loads.
	// Mutation: the size check is removed -> the oversize file loads (valid JSON), red; the limit is applied after reading the whole file as
	//           a string (the loaded size is not the file size) -> still refused, so this one is not caught: noted in the report.
	It("Criterion 4: a valid file bigger than MaxFileBytes (8 MiB) is refused", [this]()
	{
		if (!RequireEnv()) { return; }
		IgnoreLogs();
		USaveTestParticipant* A = MakeParticipant(TEXT("Big_A"), 5);
		A->IntValue = 5;
		TestTrue(TEXT("harness: SaveGame"), Env.Save->SaveGame(Slot1));
		if (!EditSlot(Slot1, [](const TSharedPtr<FJsonObject>& Root) { AddMetadataPadding(Root, 1024); })) { return; }
		A->IntValue = 0;
		TestTrue(TEXT("control: the same file with 1 KiB of padding loads"), Env.Save->LoadGame(Slot1));
		TestEqual(TEXT("control: and restores"), A->IntValue, 5);

		ExpectFileRefused(TEXT("8 MiB + 4 KiB file"), A, [](const FString& Path)
		{
			const TSharedPtr<FJsonObject> Root = SaveTest::ReadJsonFile(Path);
			if (!Root.IsValid()) { return false; }
			AddMetadataPadding(Root, 8 * 1024 * 1024 + 4096);
			return SaveTest::WriteJsonFile(Path, Root) && IFileManager::Get().FileSize(*Path) > 8 * 1024 * 1024;
		});
	});

	// Mutation: LoadGame on a missing file crashes or returns true, or calls a participant -> red.
	It("Criterion 4 (edge): loading a slot that does not exist returns false and calls nothing", [this]()
	{
		if (!RequireEnv()) { return; }
		IgnoreLogs();
		USaveTestParticipant* A = MakeParticipant(TEXT("Nofile_A"), 5);
		FSaveLoadReport Report;
		TestFalse(TEXT("LoadGame returns false"), Env.Save->LoadGameWithReport(TEXT("NeverSaved"), Report));
		TestFalse(TEXT("bFileUsable is false"), Report.bFileUsable);
		TestEqual(TEXT("no participant called"), A->ReadCalls, 0);
		TestFalse(TEXT("DoesSlotExist is false"), Env.Save->DoesSlotExist(TEXT("NeverSaved")));
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// C7: identity of the participants
	// ------------------------------------------------------------------------------------------------------------------------------

	// Mutation: the key uses the display label or an index instead of GetName() -> the key line turns red; a stale entry keeps its key so the
	//           actor of the second world is refused -> bRegistered false and the value is not restored, red; the state is attached to
	//           the first actor found rather than to the key -> A and B swap or mix, red; a participant without section is reset -> C line red.
	It("Criterion 7: placed actors of the same name in two successive worlds each get their own state back", [this]()
	{
		if (!RequireEnv() || !StartWorld()) { return; }
		IgnoreLogs(); // a stale registration may log when it is purged
		const auto SpawnPlaced = [this](const TCHAR* Name, int32 Value) -> ASaveTestPlacedActor*
		{
			FActorSpawnParameters Params;
			Params.Name = FName(Name);
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			ASaveTestPlacedActor* Actor = World->SpawnActor<ASaveTestPlacedActor>(ASaveTestPlacedActor::StaticClass(), FTransform::Identity, Params);
			if (Actor != nullptr)
			{
				Actor->Value = Value;
			}
			return Actor;
		};

		ASaveTestPlacedActor* A1 = SpawnPlaced(TEXT("PlacedA"), 7);
		ASaveTestPlacedActor* B1 = SpawnPlaced(TEXT("PlacedB"), 9);
		if (!TestTrue(TEXT("harness: placed actors spawned"), A1 != nullptr && B1 != nullptr)) { return; }
		TestTrue(TEXT("both register themselves at BeginPlay"), A1->bRegistered && B1->bRegistered);
		TestEqual(TEXT("key of A is Family.<actor name>"), A1->GetSaveKey().ToString(), FString(TEXT("SaveTestPlaced.PlacedA")));
		TestEqual(TEXT("ForPlacedActor builds the same key"), SaveKeys::ForPlacedActor(FName(TEXT("SaveTestPlaced")), A1).ToString(), FString(TEXT("SaveTestPlaced.PlacedA")));
		TestTrue(TEXT("a null actor gives NAME_None"), SaveKeys::ForPlacedActor(FName(TEXT("SaveTestPlaced")), nullptr) == NAME_None);
		TestTrue(TEXT("an empty family gives NAME_None"), SaveKeys::ForPlacedActor(NAME_None, A1) == NAME_None);
		TestTrue(TEXT("SaveGame returns true"), Env.Save->SaveGame(Slot1));

		EndWorld(); // the actors of the first world are gone, the subsystem (on the GameInstance) stays
		if (!StartWorld()) { return; }
		ASaveTestPlacedActor* A2 = SpawnPlaced(TEXT("PlacedA"), 0);
		ASaveTestPlacedActor* B2 = SpawnPlaced(TEXT("PlacedB"), 0);
		ASaveTestPlacedActor* C2 = SpawnPlaced(TEXT("PlacedC"), 5); // not in the file
		if (!TestTrue(TEXT("harness: actors of the second world spawned"), A2 != nullptr && B2 != nullptr && C2 != nullptr)) { return; }
		TestTrue(TEXT("the same keys register again (the dead owners are purged)"), A2->bRegistered && B2->bRegistered && C2->bRegistered);

		FSaveLoadReport Report;
		TestTrue(TEXT("LoadGame"), Env.Save->LoadGameWithReport(Slot1, Report));
		TestEqual(TEXT("A found its state"), A2->Value, 7);
		TestEqual(TEXT("B found its own state"), B2->Value, 9);
		TestEqual(TEXT("C has no section: unchanged"), C2->Value, 5);
		TestEqual(TEXT("Applied"), Report.Applied, 2);
		TestEqual(TEXT("MissingSections"), Report.MissingSections, 1);
		TestEqual(TEXT("UnknownSections"), Report.UnknownSections, 0);
	});

	// Mutation: the key check is by last registration (the second replaces the first) -> the saved value is 2, red;
	//           UnregisterParticipant removes by key instead of by pointer -> the real owner disappears, red;
	//           a NAME_None key or a null pointer is accepted -> the false lines turn red.
	It("Criterion 7: a key registered twice refuses the second and the first keeps its section and invalid registrations are refused", [this]()
	{
		if (!RequireEnv()) { return; }
		IgnoreLogs();
		USaveTestParticipant* First = MakeParticipant(TEXT("Dup_K"), 1);
		USaveTestParticipant* Second = MakeParticipant(TEXT("Dup_K"), 2, false);
		USaveTestParticipant* NoKey = MakeParticipant(TEXT(""), 3, false);
		TestFalse(TEXT("the second registration of the key is refused"), Env.Save->RegisterParticipant(Second));
		TestFalse(TEXT("a null participant is refused"), Env.Save->RegisterParticipant(nullptr));
		TestTrue(TEXT("harness: the key of NoKey is NAME_None"), NoKey->GetSaveKey() == NAME_None);
		TestFalse(TEXT("a NAME_None key is refused"), Env.Save->RegisterParticipant(NoKey));
		TestFalse(TEXT("unregistering the refused one returns false"), Env.Save->UnregisterParticipant(Second));

		TestTrue(TEXT("SaveGame returns true"), Env.Save->SaveGame(Slot1));
		const TSharedPtr<FJsonObject> Root = Env.ReadJson(Slot1);
		const TSharedPtr<FJsonObject> Data = SaveTest::SectionData(Root, TEXT("Dup_K"));
		if (TestTrue(TEXT("the key has a section"), Data.IsValid()))
		{
			TestEqual(TEXT("it is the first participant's"), static_cast<int32>(Data->GetNumberField(TEXT("Int"))), 1);
		}
		TestEqual(TEXT("exactly one section"), SaveTest::SectionCount(Root), 1);
		TestEqual(TEXT("the refused participant was never prepared"), Second->PrepareCalls, 0);
		TestEqual(TEXT("nor written"), Second->WriteCalls, 0);
		TestEqual(TEXT("the NAME_None participant was never written"), NoKey->WriteCalls, 0);

		First->IntValue = 9;
		TestTrue(TEXT("LoadGame"), Env.Save->LoadGame(Slot1));
		TestEqual(TEXT("the first participant is restored"), First->IntValue, 1);
		TestEqual(TEXT("the refused one is never read"), Second->ReadCalls, 0);
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// C8: atomic write, slot names, non-finite values
	// ------------------------------------------------------------------------------------------------------------------------------

	// The temporary file cannot be written because a DIRECTORY sits at its path (both usual names are blocked: the spec does not give the name).
	// Mutation: the file is written in place without a .tmp -> SaveGame returns true or the old bytes change, red;
	//           a failure is ignored and true is returned -> red; the old file is deleted before the new one is in place -> bytes differ, red.
	It("Criterion 8: a temporary file that cannot be written makes SaveGame false and leaves the old file intact", [this]()
	{
		if (!RequireEnv()) { return; }
		IgnoreLogs();
		USaveTestParticipant* P = MakeParticipant(TEXT("Tmp_P"), 1);
		TestTrue(TEXT("harness: first SaveGame"), Env.Save->SaveGame(Slot1));
		const FString Path = Env.SlotFile(Slot1);
		TArray<uint8> Before;
		if (!TestTrue(TEXT("harness: the slot file is readable"), !Path.IsEmpty() && SaveTest::ReadFileBytes(Path, Before))) { return; }

		TArray<FString> Blockers = { Path + TEXT(".tmp"), FPaths::ChangeExtension(Path, TEXT("tmp")) };
		if (Blockers[0] == Blockers[1])
		{
			Blockers.RemoveAt(1);
		}
		for (const FString& Blocker : Blockers)
		{
			IFileManager::Get().MakeDirectory(*Blocker, true);
		}

		P->IntValue = 2;
		TestFalse(TEXT("SaveGame returns false"), Env.Save->SaveGame(Slot1));
		TArray<uint8> After;
		TestTrue(TEXT("the old file is still readable"), SaveTest::ReadFileBytes(Path, After));
		TestTrue(TEXT("and is byte for byte the same"), Before == After);
		TestTrue(TEXT("the slot still exists"), Env.Save->DoesSlotExist(Slot1));
		P->IntValue = 0;
		TestTrue(TEXT("the old content still loads"), Env.Save->LoadGame(Slot1));
		TestEqual(TEXT("with the old value"), P->IntValue, 1);

		for (const FString& Blocker : Blockers)
		{
			IFileManager::Get().DeleteDirectory(*Blocker, false, true);
		}
		P->IntValue = 2;
		TestTrue(TEXT("once the obstacle is gone SaveGame works again"), Env.Save->SaveGame(Slot1));
		P->IntValue = 0;
		TestTrue(TEXT("LoadGame"), Env.Save->LoadGame(Slot1));
		TestEqual(TEXT("with the new value"), P->IntValue, 2);
	});

	// Decoy files sit where "../escape" would resolve: they must survive DeleteSlot and must not be read.
	// Mutation: the name is not validated -> SaveGame("../escape") writes outside the folder (a file appears), DeleteSlot removes a decoy, red;
	//           the length limit is 33 or none -> the 33 character name is accepted, red; a valid boundary name is refused (31 or 32 off by one) -> red.
	It("Criterion 8: an invalid slot name is refused by every entry point and nothing is written outside the folder", [this]()
	{
		if (!RequireEnv()) { return; }
		IgnoreLogs();
		USaveTestParticipant* P = MakeParticipant(TEXT("Name_P"), 1);

		const TArray<FString> DecoySuffixes = { TEXT(".json"), TEXT(".sav"), TEXT(".txt"), FString() };
		TArray<FString> Decoys;
		for (const FString& Suffix : DecoySuffixes)
		{
			const FString Decoy = FPaths::Combine(Env.RootDir, TEXT("escape") + Suffix);
			FFileHelper::SaveStringToFile(TEXT("decoy"), *Decoy);
			Decoys.Add(Decoy);
		}
		const int32 DecoyCount = SaveTest::CountFilesRecursive(Env.RootDir);
		TestEqual(TEXT("harness: the decoys exist"), DecoyCount, Decoys.Num());

		const TArray<FString> InvalidNames = {
			FString(),
			FString(TEXT("../escape")),
			FString(TEXT("..\\escape")),
			FString(TEXT("sub/slot")),
			FString(TEXT("has space")),
			FString(TEXT("dots.in.name")),
			FString(TEXT("C:slot")),
			FString::ChrN(33, TEXT('a')),
			FString(TEXT("caf")) + FString::Chr(0x00E9),
			FString(TEXT("a*b"))
		};
		for (const FString& Name : InvalidNames)
		{
			FSaveSlotHeader Header;
			TestFalse(FString::Printf(TEXT("SaveGame refuses '%s'"), *Name), Env.Save->SaveGame(Name));
			TestFalse(FString::Printf(TEXT("DoesSlotExist is false for '%s'"), *Name), Env.Save->DoesSlotExist(Name));
			TestFalse(FString::Printf(TEXT("LoadGame refuses '%s'"), *Name), Env.Save->LoadGame(Name));
			TestFalse(FString::Printf(TEXT("DeleteSlot refuses '%s'"), *Name), Env.Save->DeleteSlot(Name));
			TestFalse(FString::Printf(TEXT("ReadSlotHeader refuses '%s'"), *Name), Env.Save->ReadSlotHeader(Name, Header));
		}
		TestEqual(TEXT("no file was created anywhere under the temporary root"), SaveTest::CountFilesRecursive(Env.RootDir), DecoyCount);
		for (const FString& Decoy : Decoys)
		{
			TestTrue(TEXT("a decoy outside the folder survived"), IFileManager::Get().FileExists(*Decoy));
		}
		TestEqual(TEXT("the participant was never read"), P->ReadCalls, 0);

		// Boundaries that must stay valid.
		const TArray<FString> ValidNames = { FString(TEXT("x")), FString(TEXT("Slot_1-b")), FString::ChrN(32, TEXT('a')), FString(TEXT("Auto")) };
		for (const FString& Name : ValidNames)
		{
			TestTrue(FString::Printf(TEXT("SaveGame accepts '%s'"), *Name), Env.Save->SaveGame(Name));
			TestTrue(FString::Printf(TEXT("DoesSlotExist for '%s'"), *Name), Env.Save->DoesSlotExist(Name));
		}
	});

	// Mutation: a NaN / infinity is written (as null or a string) and the file replaces the good one -> SaveGame true or the bytes differ, red;
	//           the check covers SetFloat only -> the vector case turns red; only the top-level section is checked -> the array entry case is red;
	//           the failure is not logged with the key -> the log line turns red; a failed save leaves the subsystem unusable -> the last lines red.
	It("Criterion 8: a participant that writes NaN or infinity makes SaveGame false and the old file stays intact", [this]()
	{
		if (!RequireEnv()) { return; }
		IgnoreLogs();
		USaveTestParticipant* P = MakeParticipant(TEXT("Nan_P"), 1);
		MakeParticipant(TEXT("Nan_Healthy"), 8);

		struct FCase { const TCHAR* Name; ESaveTestNonFinite Mode; };
		const TArray<FCase> Cases = {
			{ TEXT("NaN float"), ESaveTestNonFinite::NaNFloat },
			{ TEXT("infinite float"), ESaveTestNonFinite::InfiniteFloat },
			{ TEXT("infinite vector component"), ESaveTestNonFinite::InfiniteVector },
			{ TEXT("NaN inside an array entry"), ESaveTestNonFinite::NaNInArrayEntry }
		};
		for (const FCase& Case : Cases)
		{
			P->NonFinite = ESaveTestNonFinite::None;
			P->IntValue = 1;
			TestTrue(FString::Printf(TEXT("%s: harness, a clean save works"), Case.Name), Env.Save->SaveGame(Slot1));
			TArray<uint8> Before;
			TestTrue(FString::Printf(TEXT("%s: harness, bytes read"), Case.Name), Env.ReadBytes(Slot1, Before));

			P->NonFinite = Case.Mode;
			P->IntValue = 2;
			{
				SaveTest::FSaveLogCapture Capture;
				TestFalse(FString::Printf(TEXT("%s: SaveGame returns false"), Case.Name), Env.Save->SaveGame(Slot1));
				TestTrue(FString::Printf(TEXT("%s: the key of the participant is logged"), Case.Name), Capture.HasSaveLine(ELogVerbosity::Warning, TEXT("Nan_P")));
			}
			TArray<uint8> After;
			TestTrue(FString::Printf(TEXT("%s: bytes read again"), Case.Name), Env.ReadBytes(Slot1, After));
			TestTrue(FString::Printf(TEXT("%s: the old file is intact"), Case.Name), Before == After);
			TestFalse(FString::Printf(TEXT("%s: a failed save into a new slot creates nothing"), Case.Name), Env.Save->SaveGame(TEXT("Fresh")));
			TestFalse(FString::Printf(TEXT("%s: the new slot does not exist"), Case.Name), Env.Save->DoesSlotExist(TEXT("Fresh")));

			P->NonFinite = ESaveTestNonFinite::None;
			TestTrue(FString::Printf(TEXT("%s: once the participant is fixed SaveGame works again"), Case.Name), Env.Save->SaveGame(Slot1));
		}
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// C9: slots, header, pending load
	// ------------------------------------------------------------------------------------------------------------------------------

	// Mutation: Auto writes into every slot or a shared file -> Manual1 bytes change, red; the bytes comparison cannot see changes -> the
	//           control line (a real overwrite of Manual1 does change the bytes) turns red.
	It("Criterion 9: writing Auto leaves Manual1 identical byte for byte", [this]()
	{
		if (!RequireEnv()) { return; }
		USaveTestParticipant* P = MakeParticipant(TEXT("Slot_P"), 1);
		TestTrue(TEXT("SaveGame Manual1"), Env.Save->SaveGame(Slot1));
		TArray<uint8> Manual;
		TestTrue(TEXT("harness: Manual1 bytes read"), Env.ReadBytes(Slot1, Manual));

		P->IntValue = 2;
		TestTrue(TEXT("SaveGame Auto"), Env.Save->SaveGame(TEXT("Auto")));
		TArray<uint8> ManualAfter;
		TestTrue(TEXT("Manual1 bytes read again"), Env.ReadBytes(Slot1, ManualAfter));
		TestTrue(TEXT("Manual1 is byte for byte identical"), Manual == ManualAfter);
		TestTrue(TEXT("Auto exists"), Env.Save->DoesSlotExist(TEXT("Auto")));

		P->IntValue = 0;
		TestTrue(TEXT("LoadGame Manual1"), Env.Save->LoadGame(Slot1));
		TestEqual(TEXT("Manual1 holds the old value"), P->IntValue, 1);
		TestTrue(TEXT("LoadGame Auto"), Env.Save->LoadGame(TEXT("Auto")));
		TestEqual(TEXT("Auto holds the new value"), P->IntValue, 2);

		P->IntValue = 3;
		TestTrue(TEXT("control: overwriting Manual1"), Env.Save->SaveGame(Slot1));
		TArray<uint8> ManualOverwritten;
		TestTrue(TEXT("control: bytes read"), Env.ReadBytes(Slot1, ManualOverwritten));
		TestTrue(TEXT("control: an overwrite does change the bytes (the comparison can fail)"), Manual != ManualOverwritten);
	});

	// Mutation: the header is computed from the live participants instead of the file -> the unregistered case turns red;
	//           the header applies the sections (ReadSave called) -> ReadCalls is not 0, red; SavedAtUtc is local time instead of UTC (off by the time
	//           zone) -> the time window line turns red on any machine not at UTC; ListSlots lists .tmp files or misses a slot -> red;
	//           DeleteSlot keeps the file -> DoesSlotExist stays true, red.
	It("Criterion 9: ListSlots DeleteSlot and ReadSlotHeader (UTC date and participant metadata) work without applying anything", [this]()
	{
		if (!RequireEnv()) { return; }
		IgnoreLogs(); // reading the header of a deleted slot may log
		USaveTestParticipant* P1 = MakeParticipant(TEXT("Head_P1"), 1);
		USaveTestParticipant* P2 = MakeParticipant(TEXT("Head_P2"), 2);
		P1->Metadata.Add(FName(TEXT("Wave")), TEXT("3"));
		P1->Metadata.Add(FName(TEXT("Servants")), TEXT("2"));
		P2->Metadata.Add(FName(TEXT("PlayTime")), TEXT("125"));

		TestEqual(TEXT("no slot before the first save"), Env.Save->ListSlots().Num(), 0);
		const FDateTime Before = FDateTime::UtcNow();
		TestTrue(TEXT("SaveGame Manual2"), Env.Save->SaveGame(TEXT("Manual2")));
		TestTrue(TEXT("SaveGame Auto"), Env.Save->SaveGame(TEXT("Auto")));
		const FDateTime After = FDateTime::UtcNow();

		TArray<FString> Slots = Env.Save->ListSlots();
		Slots.Sort();
		TestEqual(TEXT("ListSlots lists both slots and nothing else"), FString::Join(Slots, TEXT("|")), FString(TEXT("Auto|Manual2")));

		P1->IntValue = 9;
		P1->ReadCalls = 0;
		P2->ReadCalls = 0;
		FSaveSlotHeader Header;
		if (TestTrue(TEXT("ReadSlotHeader returns true"), Env.Save->ReadSlotHeader(TEXT("Manual2"), Header)))
		{
			TestTrue(TEXT("SavedAtUtc is set"), Header.SavedAtUtc.GetTicks() > 0);
			TestTrue(FString::Printf(TEXT("SavedAtUtc %s is inside the UTC window of the save"), *Header.SavedAtUtc.ToString()),
				Header.SavedAtUtc >= Before - FTimespan::FromSeconds(5.0) && Header.SavedAtUtc <= After + FTimespan::FromSeconds(5.0));
			TestEqual(TEXT("metadata count"), Header.Metadata.Num(), 3);
			TestEqual(TEXT("Wave"), Header.Metadata.FindRef(FName(TEXT("Wave"))), FString(TEXT("3")));
			TestEqual(TEXT("Servants"), Header.Metadata.FindRef(FName(TEXT("Servants"))), FString(TEXT("2")));
			TestEqual(TEXT("PlayTime"), Header.Metadata.FindRef(FName(TEXT("PlayTime"))), FString(TEXT("125")));
		}
		TestEqual(TEXT("P1: ReadSave was not called by the header read"), P1->ReadCalls, 0);
		TestEqual(TEXT("P2: ReadSave was not called by the header read"), P2->ReadCalls, 0);
		TestEqual(TEXT("P1: state untouched by the header read"), P1->IntValue, 9);

		// The header comes from the file, not from the live participants.
		Env.Save->UnregisterParticipant(P1);
		Env.Save->UnregisterParticipant(P2);
		FSaveSlotHeader FromFile;
		if (TestTrue(TEXT("ReadSlotHeader works with no participant registered"), Env.Save->ReadSlotHeader(TEXT("Manual2"), FromFile)))
		{
			TestEqual(TEXT("metadata still there"), FromFile.Metadata.Num(), 3);
			TestEqual(TEXT("Wave still there"), FromFile.Metadata.FindRef(FName(TEXT("Wave"))), FString(TEXT("3")));
		}

		TestTrue(TEXT("DeleteSlot Auto returns true"), Env.Save->DeleteSlot(TEXT("Auto")));
		TestFalse(TEXT("Auto no longer exists"), Env.Save->DoesSlotExist(TEXT("Auto")));
		FSaveSlotHeader Missing;
		TestFalse(TEXT("ReadSlotHeader of the deleted slot is false"), Env.Save->ReadSlotHeader(TEXT("Auto"), Missing));
		TestTrue(TEXT("Manual2 is untouched"), Env.Save->DoesSlotExist(TEXT("Manual2")));
		Slots = Env.Save->ListSlots();
		TestEqual(TEXT("ListSlots now lists only Manual2"), FString::Join(Slots, TEXT("|")), FString(TEXT("Manual2")));
	});

	// Mutation: RequestLoad applies at once -> ReadCalls is 1 before ApplyPendingLoad, red; the pending slot is not cleared -> the second apply
	//           overwrites the later state, red; ApplyPendingLoad applies nothing -> the first state line turns red.
	It("Criterion 9: a requested slot is applied once through ApplyPendingLoad", [this]()
	{
		if (!RequireEnv()) { return; }
		IgnoreLogs(); // ApplyPendingLoad with nothing pending may log
		USaveTestParticipant* P = MakeParticipant(TEXT("Pend_P"), 1);
		TestTrue(TEXT("SaveGame"), Env.Save->SaveGame(Slot1));
		TestFalse(TEXT("nothing pending at first"), Env.Save->HasPendingLoad());
		TestFalse(TEXT("ApplyPendingLoad with nothing pending is false"), Env.Save->ApplyPendingLoad());

		Env.Save->RequestLoad(Slot1, NAME_None); // remembers the slot, reloads no level
		TestTrue(TEXT("a load is pending"), Env.Save->HasPendingLoad());
		P->IntValue = 9;
		TestEqual(TEXT("RequestLoad alone applies nothing"), P->ReadCalls, 0);
		TestEqual(TEXT("state untouched by RequestLoad"), P->IntValue, 9);

		TestTrue(TEXT("ApplyPendingLoad returns true"), Env.Save->ApplyPendingLoad());
		TestEqual(TEXT("the slot was applied"), P->IntValue, 1);
		TestEqual(TEXT("exactly one ReadSave"), P->ReadCalls, 1);
		TestFalse(TEXT("nothing pending anymore"), Env.Save->HasPendingLoad());

		P->IntValue = 9;
		TestFalse(TEXT("a second ApplyPendingLoad is false"), Env.Save->ApplyPendingLoad());
		TestEqual(TEXT("and applies nothing"), P->IntValue, 9);
		TestEqual(TEXT("still one ReadSave"), P->ReadCalls, 1);
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// Generic dynamic actors (the real drop is in SaveDemoParticipantsSpec)
	// ------------------------------------------------------------------------------------------------------------------------------

	// Mutation: SpawnActor + ReadSave after BeginPlay (no deferred spawn) -> bHadBegunPlayAtRead true and ValueAtBeginPlay 0, red;
	//           the old actors are not destroyed -> 4 live actors instead of 2, red; the transform is not saved or not applied -> red;
	//           dynamics are read before the keyed participants -> the order line turns red;
	//           the recreated actors register during the load and the loop iterates the live array -> a crash or a missing entry in the second save, red.
	It("Criterion 6 (core): dynamic actors are destroyed and recreated with state and transform and ReadSave precedes BeginPlay", [this]()
	{
		if (!RequireEnv() || !StartWorld()) { return; }
		SaveTest::GDynamicLog = &EventLog;
		ASaveTestDynamicActor* D1 = SpawnDynamic(11, FVector(100.5, -20.0, 300.0), FRotator(10.0, 20.0, 30.0));
		ASaveTestDynamicActor* D2 = SpawnDynamic(22, FVector(-5.0, 6.0, 7.0), FRotator(0.0, 90.0, 0.0));
		if (!TestTrue(TEXT("harness: dynamic actors spawned"), D1 != nullptr && D2 != nullptr)) { return; }
		TestTrue(TEXT("harness: both registered themselves at BeginPlay"), D1->bRegistered && D2->bRegistered);
		USaveTestParticipant* Keyed = MakeParticipant(TEXT("Dyn_Key"), 1); // registered AFTER the dynamic actors

		TestTrue(TEXT("SaveGame returns true"), Env.Save->SaveGame(Slot1));
		D1->Value = 0;
		Keyed->IntValue = 0;
		EventLog.Reset();

		FSaveLoadReport Report;
		TestTrue(TEXT("LoadGame"), Env.Save->LoadGameWithReport(Slot1, Report));
		TestEqual(TEXT("DynamicRecreated"), Report.DynamicRecreated, 2);
		TestEqual(TEXT("DynamicRejected"), Report.DynamicRejected, 0);
		TestFalse(TEXT("the first old actor is destroyed"), IsValid(D1));
		TestFalse(TEXT("the second old actor is destroyed"), IsValid(D2));
		TestEqual(TEXT("the keyed participant is restored"), Keyed->IntValue, 1);

		const TArray<ASaveTestDynamicActor*> Live = LiveDynamics();
		TestEqual(TEXT("exactly two live dynamic actors (no duplicate)"), Live.Num(), 2);
		TArray<int32> Values;
		for (const ASaveTestDynamicActor* Actor : Live)
		{
			Values.Add(Actor->Value);
			TestEqual(FString::Printf(TEXT("value %d: ReadSave called once"), Actor->Value), Actor->ReadCalls, 1);
			TestFalse(FString::Printf(TEXT("value %d: ReadSave ran before BeginPlay"), Actor->Value), Actor->bHadBegunPlayAtRead);
			TestEqual(FString::Printf(TEXT("value %d: the restored state was visible at BeginPlay"), Actor->Value), Actor->ValueAtBeginPlay, Actor->Value);
			TestTrue(FString::Printf(TEXT("value %d: it has begun play"), Actor->Value), Actor->HasActorBegunPlay());
			const bool bFirst = Actor->Value == 11;
			TestTrue(FString::Printf(TEXT("value %d: location restored"), Actor->Value),
				Actor->GetActorLocation().Equals(bFirst ? FVector(100.5, -20.0, 300.0) : FVector(-5.0, 6.0, 7.0), 0.01));
			TestTrue(FString::Printf(TEXT("value %d: rotation restored"), Actor->Value),
				Actor->GetActorRotation().Equals(bFirst ? FRotator(10.0, 20.0, 30.0) : FRotator(0.0, 90.0, 0.0), 0.01));
		}
		Values.Sort();
		TestEqual(TEXT("both states came back"), FString::Join(TArray<FString>{ FString::FromInt(Values.IsValidIndex(0) ? Values[0] : -1), FString::FromInt(Values.IsValidIndex(1) ? Values[1] : -1) }, TEXT(",")), FString(TEXT("11,22")));

		const int32 KeyedRead = EventLog.IndexOfByKey(FString(TEXT("Read:Dyn_Key")));
		const int32 FirstDynamicRead = EventLog.IndexOfByKey(FString(TEXT("Read:Dyn")));
		TestTrue(FString::Printf(TEXT("keyed participants are read first (%d) then dynamic actors (%d)"), KeyedRead, FirstDynamicRead),
			KeyedRead != INDEX_NONE && FirstDynamicRead != INDEX_NONE && KeyedRead < FirstDynamicRead);

		// The recreated actors registered themselves during the load: a new save holds each exactly once.
		TestTrue(TEXT("SaveGame after the load"), Env.Save->SaveGame(TEXT("After")));
		TestEqual(TEXT("the second save holds two dynamic entries"), SaveTest::DynamicCount(Env.ReadJson(TEXT("After"))), 2);
	});

	// Mutation: a class that cannot be used is spawned or crashes the load -> the counts or the live actor counts turn red;
	//           an entry that is rejected after SpawnActorDeferred is not destroyed (half-built actor left in the world) -> the plain actor count line;
	//           the rejection is not logged -> the log line turns red; the valid entry is dropped with the invalid ones -> red.
	It("Criterion 6 (core): dynamic entries with an unknown or non-actor or abstract or interface-less class are rejected and counted", [this]()
	{
		if (!RequireEnv() || !StartWorld()) { return; }
		IgnoreLogs();
		ASaveTestDynamicActor* Keeper = SpawnDynamic(5, FVector(10.0, 0.0, 0.0), FRotator::ZeroRotator);
		if (!TestNotNull(TEXT("harness: dynamic actor spawned"), Keeper)) { return; }
		TestTrue(TEXT("SaveGame returns true"), Env.Save->SaveGame(Slot1));

		const TArray<FString> BadClasses = {
			TEXT("/Script/Spooky_Spores.SaveTestClassThatDoesNotExist"),
			TEXT("/Script/Engine.ActorComponent"),
			ASaveTestAbstractActor::StaticClass()->GetPathName(),
			ASaveTestPlainActor::StaticClass()->GetPathName()
		};
		const bool bEdited = EditSlot(Slot1, [&BadClasses](const TSharedPtr<FJsonObject>& Root)
		{
			const TArray<TSharedPtr<FJsonValue>>* Dynamic = nullptr;
			if (!Root->TryGetArrayField(TEXT("Dynamic"), Dynamic) || Dynamic->Num() != 1) { return; }
			const TSharedPtr<FJsonObject> Template = (*Dynamic)[0]->AsObject();
			TArray<TSharedPtr<FJsonValue>> List;
			List.Add((*Dynamic)[0]);
			for (const FString& BadClass : BadClasses)
			{
				const TSharedPtr<FJsonObject> Clone = SaveTest::ShallowCopy(Template);
				Clone->SetStringField(TEXT("Class"), BadClass);
				List.Add(MakeShared<FJsonValueObject>(Clone));
			}
			Root->SetArrayField(TEXT("Dynamic"), List);
		});
		if (!bEdited) { return; }
		TestEqual(TEXT("harness: the file now holds 5 dynamic entries"), SaveTest::DynamicCount(Env.ReadJson(Slot1)), 5);

		FSaveLoadReport Report;
		{
			SaveTest::FSaveLogCapture Capture;
			TestTrue(TEXT("LoadGame"), Env.Save->LoadGameWithReport(Slot1, Report));
			TestTrue(TEXT("the rejections are logged"), Capture.CountSave(ELogVerbosity::Warning) >= 1);
		}
		TestEqual(TEXT("DynamicRecreated (the valid entry)"), Report.DynamicRecreated, 1);
		TestEqual(TEXT("DynamicRejected (the four invalid ones)"), Report.DynamicRejected, 4);
		const TArray<ASaveTestDynamicActor*> Live = LiveDynamics();
		TestEqual(TEXT("one live dynamic actor"), Live.Num(), 1);
		if (Live.Num() == 1)
		{
			TestEqual(TEXT("it is the valid one with its state"), Live[0]->Value, 5);
		}
		int32 PlainCount = 0;
		for (TActorIterator<ASaveTestPlainActor> Iter(World); Iter; ++Iter)
		{
			PlainCount += IsValid(*Iter) ? 1 : 0;
		}
		TestEqual(TEXT("no actor without the interface was left in the world"), PlainCount, 0);
	});

	// The cap is exact: 1000 entries are all recreated and a 1001st is the only one rejected (the spec gives the cap, not which entry is cut;
	// with identical entries the counts do not depend on it).
	// Mutation: the cap is removed -> 1001 are recreated, red; the cap is off by one low (999) -> the first phase has 1 rejected, red;
	//           off by one high (1001) -> the second phase has 0 rejected, red; a rejected entry is counted as recreated -> the sum lines turn red.
	It("Criterion 6 (core): exactly MaxDynamicActors (1000) entries are recreated and the 1001st is rejected", [this]()
	{
		if (!RequireEnv() || !StartWorld()) { return; }
		IgnoreLogs();
		ASaveTestDynamicActor* Keeper = SpawnDynamic(5, FVector::ZeroVector, FRotator::ZeroRotator);
		if (!TestNotNull(TEXT("harness: dynamic actor spawned"), Keeper)) { return; }
		TestTrue(TEXT("SaveGame returns true"), Env.Save->SaveGame(Slot1));
		const bool bEdited = EditSlot(Slot1, [](const TSharedPtr<FJsonObject>& Root)
		{
			RewriteDynamicList(Root, [](const TSharedPtr<FJsonObject>& Template, TArray<TSharedPtr<FJsonValue>>& List)
			{
				for (int32 Index = 0; Index < 1000; ++Index)
				{
					List.Add(CloneEntry(Template));
				}
			});
		});
		if (!bEdited) { return; }
		TestEqual(TEXT("harness: 1000 dynamic entries in the file"), SaveTest::DynamicCount(Env.ReadJson(Slot1)), 1000);

		FSaveLoadReport AtCap;
		TestTrue(TEXT("LoadGame with exactly the cap"), Env.Save->LoadGameWithReport(Slot1, AtCap));
		TestEqual(TEXT("at the cap: all 1000 recreated"), AtCap.DynamicRecreated, 1000);
		TestEqual(TEXT("at the cap: none rejected"), AtCap.DynamicRejected, 0);
		TestEqual(TEXT("at the cap: 1000 live actors"), LiveDynamics().Num(), 1000);

		const bool bExtended = EditSlot(Slot1, [](const TSharedPtr<FJsonObject>& Root)
		{
			const TArray<TSharedPtr<FJsonValue>>* Dynamic = nullptr;
			if (!Root->TryGetArrayField(TEXT("Dynamic"), Dynamic) || Dynamic->Num() != 1000) { return; }
			TArray<TSharedPtr<FJsonValue>> List = *Dynamic;
			// Copy the element first: adding an element of the array being modified is forbidden (reallocation).
			const TSharedPtr<FJsonValue> First = List[0];
			List.Add(First);
			Root->SetArrayField(TEXT("Dynamic"), List);
		});
		if (!bExtended) { return; }
		TestEqual(TEXT("harness: 1001 dynamic entries in the file"), SaveTest::DynamicCount(Env.ReadJson(Slot1)), 1001);

		FSaveLoadReport OverCap;
		Env.Save->LoadGameWithReport(Slot1, OverCap);
		TestEqual(TEXT("over the cap: exactly 1000 recreated"), OverCap.DynamicRecreated, 1000);
		TestEqual(TEXT("over the cap: exactly 1 rejected"), OverCap.DynamicRejected, 1);
		TestEqual(TEXT("over the cap: 1000 live actors"), LiveDynamics().Num(), 1000);
	});

	// Class paths longer than 512 characters would assert in the engine if they became an FName: the entry must be refused before.
	// 512 exactly cannot name a real class either, so it is rejected whatever the limit (the spec says "longer than 512 is rejected": the boundary
	// only has to be counted and not crash).
	// Mutation: the length check is removed and the string reaches FName / TryLoadClass -> assertion or crash on the 2000 character entry, red;
	//           the entry is dropped without being counted -> the DynamicRejected line turns red; the whole file is refused for one bad
	//           entry -> LoadGame false / the keyed participant is not restored, red.
	It("Criterion 6 (core): dynamic entries with a very long class path are rejected without crash and the file stays usable", [this]()
	{
		if (!RequireEnv() || !StartWorld()) { return; }
		IgnoreLogs();
		ASaveTestDynamicActor* Keeper = SpawnDynamic(5, FVector(10.0, 0.0, 0.0), FRotator::ZeroRotator);
		USaveTestParticipant* Keyed = MakeParticipant(TEXT("Long_K"), 7);
		if (!TestNotNull(TEXT("harness: dynamic actor spawned"), Keeper)) { return; }
		TestTrue(TEXT("SaveGame returns true"), Env.Save->SaveGame(Slot1));

		const FString Prefix(TEXT("/Script/Spooky_Spores."));
		const TArray<int32> Lengths = { 2000, 513, 512 };
		TArray<FString> LongClasses;
		for (const int32 Length : Lengths)
		{
			LongClasses.Add(Prefix + FString::ChrN(Length - Prefix.Len(), TEXT('A')));
			TestEqual(TEXT("harness: the class path has the intended length"), LongClasses.Last().Len(), Length);
		}
		const bool bEdited = EditSlot(Slot1, [&LongClasses](const TSharedPtr<FJsonObject>& Root)
		{
			RewriteDynamicList(Root, [&LongClasses](const TSharedPtr<FJsonObject>& Template, TArray<TSharedPtr<FJsonValue>>& List)
			{
				List.Add(CloneEntry(Template));
				for (const FString& LongClass : LongClasses)
				{
					const TSharedPtr<FJsonObject> Clone = SaveTest::ShallowCopy(Template);
					Clone->SetStringField(TEXT("Class"), LongClass);
					List.Add(MakeShared<FJsonValueObject>(Clone));
				}
			});
		});
		if (!bEdited) { return; }
		TestEqual(TEXT("harness: the file holds 4 dynamic entries"), SaveTest::DynamicCount(Env.ReadJson(Slot1)), 4);

		Keyed->IntValue = 0;
		FSaveLoadReport Report;
		TestTrue(TEXT("LoadGame still returns true"), Env.Save->LoadGameWithReport(Slot1, Report));
		TestTrue(TEXT("the file is usable"), Report.bFileUsable);
		TestEqual(TEXT("DynamicRecreated (the valid entry)"), Report.DynamicRecreated, 1);
		TestEqual(TEXT("DynamicRejected (the three long class paths)"), Report.DynamicRejected, 3);
		TestEqual(TEXT("the keyed participant was applied"), Keyed->IntValue, 7);
		TestEqual(TEXT("one live dynamic actor"), LiveDynamics().Num(), 1);

		Keyed->IntValue = 8;
		TestTrue(TEXT("the subsystem still saves"), Env.Save->SaveGame(Slot1));
		Keyed->IntValue = 0;
		TestTrue(TEXT("and still loads"), Env.Save->LoadGame(Slot1));
		TestEqual(TEXT("with the new state"), Keyed->IntValue, 8);
	});

	// A location component beyond HALF_WORLD_MAX is garbage (hand edited file): the entry is rejected (the engine destroys the actors beyond it
	// anyway). The pose at 1.1 * HALF_WORLD_MAX sits between the two engine limits, so only the HALF_WORLD_MAX bound rejects it; the control at
	// 0.9 * HALF_WORLD_MAX is accepted.
	// The JSON shape of Location is not in the spec: a list or an X / Y / Z object is detected at run time.
	// Mutation: the bound check is removed -> the 1e30 entry spawns an actor at 1e30, Recreated is 5 and Rejected 0, red;
	//           only X is checked -> the Y and Z cases turn the counts red; a magnitude test without the sign -> the -1e30 case, red;
	//           the bound is too strict (rejects normal positions) -> the control entry is not recreated, red;
	//           the bound goes back to WORLD_MAX -> the 1.1 * HALF_WORLD_MAX entry is recreated, Recreated is 3 and Rejected 3, red.
	It("Criterion 6 (core): a dynamic entry with a location beyond HALF_WORLD_MAX is rejected and counted", [this]()
	{
		if (!RequireEnv() || !StartWorld()) { return; }
		IgnoreLogs();
		ASaveTestDynamicActor* Keeper = SpawnDynamic(5, FVector(10.0, 0.0, 0.0), FRotator::ZeroRotator);
		if (!TestNotNull(TEXT("harness: dynamic actor spawned"), Keeper)) { return; }
		TestTrue(TEXT("SaveGame returns true"), Env.Save->SaveGame(Slot1));

		const double NearLimit = 0.9 * HALF_WORLD_MAX;
		struct FPose { int32 Axis; double Number; };
		const TArray<FPose> BadPoses = { { 0, 1e30 }, { 1, -1e30 }, { 2, 2.0 * WORLD_MAX }, { 0, 1.1 * HALF_WORLD_MAX }, { 1, -1.1 * HALF_WORLD_MAX } };
		bool bShapeKnown = true;
		const bool bEdited = EditSlot(Slot1, [&](const TSharedPtr<FJsonObject>& Root)
		{
			RewriteDynamicList(Root, [&](const TSharedPtr<FJsonObject>& Template, TArray<TSharedPtr<FJsonValue>>& List)
			{
				List.Add(CloneEntry(Template));
				for (const FPose& Pose : BadPoses)
				{
					const TSharedPtr<FJsonObject> Clone = SaveTest::ShallowCopy(Template);
					bShapeKnown &= SaveTest::SetLocationComponent(Clone, Pose.Axis, Pose.Number);
					List.Add(MakeShared<FJsonValueObject>(Clone));
				}
				const TSharedPtr<FJsonObject> Near = SaveTest::ShallowCopy(Template);
				bShapeKnown &= SaveTest::SetLocationComponent(Near, 2, NearLimit);
				List.Add(MakeShared<FJsonValueObject>(Near));
			});
		});
		if (!bEdited) { return; }
		if (!TestTrue(TEXT("harness: the Location of an entry is a list or an X / Y / Z object"), bShapeKnown)) { return; }
		TestEqual(TEXT("harness: the file holds 7 dynamic entries"), SaveTest::DynamicCount(Env.ReadJson(Slot1)), 7);

		FSaveLoadReport Report;
		TestTrue(TEXT("LoadGame"), Env.Save->LoadGameWithReport(Slot1, Report));
		TestEqual(TEXT("DynamicRecreated (the template and the one just below the limit)"), Report.DynamicRecreated, 2);
		TestEqual(TEXT("DynamicRejected (the five beyond the limit)"), Report.DynamicRejected, 5);
		const TArray<ASaveTestDynamicActor*> Live = LiveDynamics();
		TestEqual(TEXT("two live dynamic actors"), Live.Num(), 2);
		bool bNearFound = false;
		for (const ASaveTestDynamicActor* Actor : Live)
		{
			bNearFound |= FMath::Abs(Actor->GetActorLocation().Z - NearLimit) < 1.0;
			TestTrue(TEXT("no live actor sits beyond the limit"), Actor->GetActorLocation().GetAbsMax() < HALF_WORLD_MAX);
		}
		TestTrue(TEXT("the actor just below the limit was placed there"), bNearFound);
	});

	// A refused file must leave the world as it was: validation happens BEFORE the old dynamic actors are destroyed. The refusals cover the
	// header fields (FormatVersion, SavedAtUtc) as well as raw damage. Some of them are not stated by the spec (FormatVersion 0 or fractional
	// or absent, SavedAtUtc absent or invalid): they follow the coordinator's brief, see the report.
	// Mutation: the old dynamic actors are destroyed before the file is parsed / validated -> the actor is gone after the refused load, red;
	//           a refused file still calls a keyed participant -> the ReadCalls line, red; a header check is missing -> that case loads (true), red;
	//           the control at the end (a valid file replaces the actor) fails if dynamics are never destroyed, so the test cannot pass by
	//           doing nothing.
	It("Criterion 6 (core): a refused file leaves the live dynamic actors alive and untouched", [this]()
	{
		if (!RequireEnv() || !StartWorld()) { return; }
		IgnoreLogs();
		USaveTestParticipant* Keyed = MakeParticipant(TEXT("Refused_K"), 5);
		ASaveTestDynamicActor* Spawned = SpawnDynamic(11, FVector(1.0, 2.0, 3.0), FRotator::ZeroRotator);
		if (!TestNotNull(TEXT("harness: dynamic actor spawned"), Spawned)) { return; }
		const TWeakObjectPtr<ASaveTestDynamicActor> Weak(Spawned);

		struct FCase { const TCHAR* Name; TFunction<bool(const FString&)> Forge; };
		const auto JsonForge = [](TFunction<void(const TSharedPtr<FJsonObject>&)> Apply) -> TFunction<bool(const FString&)>
		{
			return [Apply](const FString& Path)
			{
				const TSharedPtr<FJsonObject> Root = SaveTest::ReadJsonFile(Path);
				if (!Root.IsValid()) { return false; }
				Apply(Root);
				return SaveTest::WriteJsonFile(Path, Root);
			};
		};
		TArray<FCase> Cases;
		Cases.Add({ TEXT("truncated JSON"), [](const FString& Path)
		{
			TArray<uint8> Bytes;
			if (!SaveTest::ReadFileBytes(Path, Bytes) || Bytes.Num() < 8) { return false; }
			Bytes.SetNum(Bytes.Num() / 2);
			return SaveTest::WriteFileBytes(Path, Bytes);
		} });
		Cases.Add({ TEXT("root is an array"), [](const FString& Path) { return SaveTest::WriteFileBytes(Path, SaveTest::ToBytes(TEXT("[1, 2]"))); } });
		Cases.Add({ TEXT("FormatVersion above the known one"), JsonForge([](const TSharedPtr<FJsonObject>& Root) { Root->SetNumberField(TEXT("FormatVersion"), 2.0); }) });
		Cases.Add({ TEXT("FormatVersion 0"), JsonForge([](const TSharedPtr<FJsonObject>& Root) { Root->SetNumberField(TEXT("FormatVersion"), 0.0); }) });
		Cases.Add({ TEXT("FormatVersion fractional"), JsonForge([](const TSharedPtr<FJsonObject>& Root) { Root->SetNumberField(TEXT("FormatVersion"), 1.5); }) });
		Cases.Add({ TEXT("FormatVersion is a string"), JsonForge([](const TSharedPtr<FJsonObject>& Root) { Root->SetField(TEXT("FormatVersion"), SaveTest::JsonString(TEXT("1"))); }) });
		Cases.Add({ TEXT("FormatVersion absent"), JsonForge([](const TSharedPtr<FJsonObject>& Root) { Root->RemoveField(TEXT("FormatVersion")); }) });
		Cases.Add({ TEXT("SavedAtUtc absent"), JsonForge([](const TSharedPtr<FJsonObject>& Root) { Root->RemoveField(TEXT("SavedAtUtc")); }) });
		Cases.Add({ TEXT("SavedAtUtc is not a date"), JsonForge([](const TSharedPtr<FJsonObject>& Root) { Root->SetField(TEXT("SavedAtUtc"), SaveTest::JsonString(TEXT("not a date"))); }) });
		Cases.Add({ TEXT("Sections is an array"), JsonForge([](const TSharedPtr<FJsonObject>& Root) { Root->SetField(TEXT("Sections"), SaveTest::JsonArray()); }) });

		for (const FCase& Case : Cases)
		{
			const FString What(Case.Name);
			if (!TestTrue(FString::Printf(TEXT("%s: harness, the dynamic actor is still there"), *What), Weak.IsValid())) { break; }
			ASaveTestDynamicActor* Live = Weak.Get();
			Live->Value = 11;
			Keyed->IntValue = 5;
			if (!TestTrue(FString::Printf(TEXT("%s: harness, a clean file is saved"), *What), Env.Save->SaveGame(Slot1))) { break; }
			const FString Path = Env.SlotFile(Slot1);
			if (!TestTrue(FString::Printf(TEXT("%s: harness, the damage is forged"), *What), !Path.IsEmpty() && Case.Forge(Path))) { break; }

			// Anything the load could wrongly do now shows: the state differs from the saved one.
			Live->Value = 77;
			Live->ReadCalls = 0;
			Keyed->IntValue = 123;
			Keyed->ReadCalls = 0;
			FSaveLoadReport Report;
			TestFalse(FString::Printf(TEXT("%s: LoadGame returns false"), *What), Env.Save->LoadGameWithReport(Slot1, Report));
			TestFalse(FString::Printf(TEXT("%s: the file is unusable"), *What), Report.bFileUsable);
			TestEqual(FString::Printf(TEXT("%s: no participant called"), *What), Keyed->ReadCalls, 0);
			TestEqual(FString::Printf(TEXT("%s: the keyed state is untouched"), *What), Keyed->IntValue, 123);
			TestEqual(FString::Printf(TEXT("%s: nothing recreated"), *What), Report.DynamicRecreated, 0);
			TestTrue(FString::Printf(TEXT("%s: the old dynamic actor is still alive"), *What), Weak.IsValid() && IsValid(Weak.Get()));
			TestEqual(FString::Printf(TEXT("%s: it was not read"), *What), Live->ReadCalls, 0);
			TestEqual(FString::Printf(TEXT("%s: it kept its state"), *What), Live->Value, 77);
			TestEqual(FString::Printf(TEXT("%s: it is the only dynamic actor"), *What), LiveDynamics().Num(), 1);
		}

		// Control: a valid file does replace the actor, so the test above could have failed.
		if (!Weak.IsValid()) { return; }
		Weak->Value = 11;
		Keyed->IntValue = 5;
		TestTrue(TEXT("control: a clean file is saved"), Env.Save->SaveGame(Slot1));
		Weak->Value = 77;
		TestTrue(TEXT("control: the clean file loads"), Env.Save->LoadGame(Slot1));
		TestFalse(TEXT("control: the old actor was destroyed by a valid load"), Weak.IsValid() && IsValid(Weak.Get()));
		const TArray<ASaveTestDynamicActor*> Recreated = LiveDynamics();
		if (TestEqual(TEXT("control: one recreated actor"), Recreated.Num(), 1))
		{
			TestEqual(TEXT("control: with the saved state"), Recreated[0]->Value, 11);
		}
	});

	// Order of a load: validate the file, destroy the old dynamic actors, apply the keyed sections, recreate the dynamic actors. A keyed ReadSave
	// that looks at the world must see the old actors gone (they would otherwise still react, e.g. credit an inventory that is being restored)
	// and the new ones not yet there.
	// Mutation: the keyed sections are applied before the old actors are destroyed -> OldAlive is 2, red;
	//           the dynamic actors are recreated before the keyed sections -> LiveAtRead is 2, red;
	//           the keyed participant is not read at all -> the probe flag line turns red.
	It("Criterion 6 (core): the old dynamic actors are gone and the new ones not yet created when a keyed ReadSave runs", [this]()
	{
		if (!RequireEnv() || !StartWorld()) { return; }
		ASaveTestDynamicActor* D1 = SpawnDynamic(11, FVector(1.0, 0.0, 0.0), FRotator::ZeroRotator);
		ASaveTestDynamicActor* D2 = SpawnDynamic(22, FVector(2.0, 0.0, 0.0), FRotator::ZeroRotator);
		USaveTestParticipant* Keyed = MakeParticipant(TEXT("Probe_K"), 1);
		if (!TestTrue(TEXT("harness: two dynamic actors spawned"), D1 != nullptr && D2 != nullptr)) { return; }
		const TWeakObjectPtr<ASaveTestDynamicActor> Weak1(D1);
		const TWeakObjectPtr<ASaveTestDynamicActor> Weak2(D2);
		TestTrue(TEXT("SaveGame returns true"), Env.Save->SaveGame(Slot1));
		Keyed->IntValue = 0;

		bool bProbeRan = false;
		int32 OldAlive = -1;
		int32 LiveAtRead = -1;
		Keyed->OnRead = [&]()
		{
			bProbeRan = true;
			OldAlive = (Weak1.IsValid() ? 1 : 0) + (Weak2.IsValid() ? 1 : 0);
			LiveAtRead = LiveDynamics().Num();
		};
		FSaveLoadReport Report;
		TestTrue(TEXT("LoadGame"), Env.Save->LoadGameWithReport(Slot1, Report));
		Keyed->OnRead = nullptr;

		TestTrue(TEXT("the keyed ReadSave ran"), bProbeRan);
		TestEqual(TEXT("no old dynamic actor was alive during the keyed ReadSave"), OldAlive, 0);
		TestEqual(TEXT("no dynamic actor at all existed during the keyed ReadSave"), LiveAtRead, 0);
		TestEqual(TEXT("the keyed state was applied"), Keyed->IntValue, 1);
		TestEqual(TEXT("both dynamic actors were recreated afterwards"), Report.DynamicRecreated, 2);
		TestEqual(TEXT("two live dynamic actors"), LiveDynamics().Num(), 2);
	});

	// A dynamic actor that writes a NaN fails the whole save, like a keyed participant (C8), and the log says whose fault it is.
	// Mutation: the dynamic path is not checked for non-finite values -> SaveGame returns true or the bytes change, red;
	//           the failure does not name the actor or its class -> the log line turns red; the old file is replaced before the check -> bytes differ, red.
	It("Criterion 8: a dynamic actor that writes NaN makes SaveGame false and the old file stays intact", [this]()
	{
		if (!RequireEnv() || !StartWorld()) { return; }
		IgnoreLogs();
		ASaveTestDynamicActor* D = SpawnDynamic(3, FVector(1.0, 0.0, 0.0), FRotator::ZeroRotator);
		if (!TestNotNull(TEXT("harness: dynamic actor spawned"), D)) { return; }
		TestTrue(TEXT("harness: a clean save works"), Env.Save->SaveGame(Slot1));
		TArray<uint8> Before;
		TestTrue(TEXT("harness: bytes read"), Env.ReadBytes(Slot1, Before));

		D->bWriteNaN = true;
		D->Value = 4;
		{
			SaveTest::FSaveLogCapture Capture;
			TestFalse(TEXT("SaveGame returns false"), Env.Save->SaveGame(Slot1));
			TestTrue(TEXT("the actor or its class is named in the log"),
				Capture.HasSaveLine(ELogVerbosity::Warning, D->GetName()) || Capture.HasSaveLine(ELogVerbosity::Warning, TEXT("SaveTestDynamicActor")));
		}
		TArray<uint8> After;
		TestTrue(TEXT("bytes read again"), Env.ReadBytes(Slot1, After));
		TestTrue(TEXT("the old file is intact"), Before == After);
		TestFalse(TEXT("a failed save into a new slot creates nothing"), Env.Save->SaveGame(TEXT("Fresh")));
		TestFalse(TEXT("the new slot does not exist"), Env.Save->DoesSlotExist(TEXT("Fresh")));

		D->bWriteNaN = false;
		TestTrue(TEXT("once the actor is fixed SaveGame works again"), Env.Save->SaveGame(Slot1));
		D->Value = 0;
		TestTrue(TEXT("and the file loads"), Env.Save->LoadGame(Slot1));
		const TArray<ASaveTestDynamicActor*> Live = LiveDynamics();
		if (TestEqual(TEXT("one recreated actor"), Live.Num(), 1))
		{
			TestEqual(TEXT("with the value of the last good save"), Live[0]->Value, 4);
		}
	});

	// A participant that depends on itself is a cycle of one: the spec says the members of a cycle are refused (Error). It does NOT say what
	// happens to a participant that depends on a member of a cycle without being in it: not tested, see the report.
	// Mutation: self-dependency is ignored (the participant is read, ReadCalls 1) -> red; it is taken for a missing dependency (Warning, loaded)
	//           -> the Error line and the counts turn red; it hangs or crashes the topological sort -> the free participant line turns red.
	It("Criterion 2: a participant that depends on itself is refused as a cycle and logged as an error", [this]()
	{
		if (!RequireEnv()) { return; }
		IgnoreLogs();
		USaveTestParticipant* Self = MakeParticipant(TEXT("Self_Dep"), 1, false);
		USaveTestParticipant* Free = MakeParticipant(TEXT("Self_Free"), 1, false);
		Self->Dependencies = { FName(TEXT("Self_Dep")) };
		TestTrue(TEXT("harness: registers"), Env.Save->RegisterParticipant(Self));
		TestTrue(TEXT("harness: registers"), Env.Save->RegisterParticipant(Free));
		TestTrue(TEXT("SaveGame returns true"), Env.Save->SaveGame(Slot1));

		Self->IntValue = 9;
		Free->IntValue = 9;
		FSaveLoadReport Report;
		{
			SaveTest::FSaveLogCapture Capture;
			Env.Save->LoadGameWithReport(Slot1, Report);
			TestTrue(TEXT("an Error is logged"), Capture.CountSave(ELogVerbosity::Error) >= 1);
		}
		TestEqual(TEXT("the self-dependent participant is refused"), Report.Refused, 1);
		TestEqual(TEXT("the free participant is applied"), Report.Applied, 1);
		TestEqual(TEXT("ReadSave not called on the self-dependent one"), Self->ReadCalls, 0);
		TestEqual(TEXT("its state is untouched"), Self->IntValue, 9);
		TestEqual(TEXT("the free participant is restored"), Free->IntValue, 1);
	});

	// Mutation: an actor without the interface is accepted (it would be saved as nothing and recreated as garbage) -> the false line turns red;
	//           EndPlay does not unregister (or the registry keeps the destroyed actor) -> the destroyed actor is still saved, the count line is red;
	//           registering twice duplicates the entry -> the count line turns red.
	It("Criterion 6 (core): RegisterDynamicActor needs the interface and an unregistered or destroyed actor is not saved", [this]()
	{
		if (!RequireEnv() || !StartWorld()) { return; }
		IgnoreLogs(); // the core logs an Error when an actor without the interface is registered
		AActor* Plain =World->SpawnActor<ASaveTestPlainActor>(ASaveTestPlainActor::StaticClass(), FTransform::Identity);
		if (!TestNotNull(TEXT("harness: plain actor spawned"), Plain)) { return; }
		TestFalse(TEXT("an actor without ISaveParticipant is refused"), Env.Save->RegisterDynamicActor(Plain));
		TestFalse(TEXT("a null actor is refused"), Env.Save->RegisterDynamicActor(nullptr));

		ASaveTestDynamicActor* A = SpawnDynamic(1, FVector(1.0, 0.0, 0.0), FRotator::ZeroRotator);
		ASaveTestDynamicActor* B = SpawnDynamic(2, FVector(2.0, 0.0, 0.0), FRotator::ZeroRotator);
		ASaveTestDynamicActor* C = SpawnDynamic(3, FVector(3.0, 0.0, 0.0), FRotator::ZeroRotator);
		ASaveTestDynamicActor* D = SpawnDynamic(4, FVector(4.0, 0.0, 0.0), FRotator::ZeroRotator);
		if (!TestTrue(TEXT("harness: four dynamic actors"), A && B && C && D)) { return; }
		Env.Save->RegisterDynamicActor(A); // already registered at BeginPlay: must not duplicate
		TestTrue(TEXT("SaveGame with 4 registered actors"), Env.Save->SaveGame(Slot1));
		TestEqual(TEXT("4 entries (a second registration does not duplicate)"), SaveTest::DynamicCount(Env.ReadJson(Slot1)), 4);

		B->Destroy(); // EndPlay unregisters it
		TestTrue(TEXT("UnregisterDynamicActor returns true for a registered actor"), Env.Save->UnregisterDynamicActor(C));
		TestFalse(TEXT("and false the second time"), Env.Save->UnregisterDynamicActor(C));
		TestTrue(TEXT("SaveGame again"), Env.Save->SaveGame(Slot1));
		TestEqual(TEXT("2 entries: the destroyed and the unregistered actors are not saved"), SaveTest::DynamicCount(Env.ReadJson(Slot1)), 2);
	});

	// The wrapper gives its world an Init-ed GameInstance that Attach replaces: if that one is not shut down, its subsystem collection is garbage
	// collected without being deinitialized and the engine logs a LogSubsystemCollection warning. The garbage is collected BEFORE the capture so that
	// leftovers of other tests are not counted; the world's end collects the garbage again inside the capture.
	// Mutation: Attach no longer shuts the replaced GameInstance down -> the engine warning is logged when EndWorld collects it, red.
	It("Harness: ending a world with an attached GameInstance leaves no LogSubsystemCollection warning", [this]()
	{
		if (!RequireEnv()) { return; }
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		SaveTest::FSaveLogCapture Capture;
		if (!StartWorld()) { return; }
		TestTrue(TEXT("harness: the save subsystem is reachable from the attached world"), USaveSubsystem::Get(World) == Env.Save);
		EndWorld();
		TestEqual(TEXT("no subsystem collection was garbage collected without being deinitialized"),
			Capture.CountCategory(TEXT("LogSubsystemCollection"), ELogVerbosity::Warning), 0);
	});

	// Mutation: Get returns a subsystem of another instance, or never null -> the detached line turns red.
	It("API: USaveSubsystem Get finds the subsystem from a world and from the instance and is null without a GameInstance", [this]()
	{
		if (!RequireEnv() || !StartWorld()) { return; }
		TestTrue(TEXT("from the world"), USaveSubsystem::Get(World) == Env.Save);
		TestTrue(TEXT("from the GameInstance itself"), USaveSubsystem::Get(Env.GameInstance.Get()) == Env.Save);
		Env.Detach(World);
		TestTrue(TEXT("a world without GameInstance gives null"), USaveSubsystem::Get(World) == nullptr);
		Env.Attach(World);
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
