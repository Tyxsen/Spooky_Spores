// Automation Spec for the three real save participants of pass 1 (docs/specs/save.md, removed at merge): the shared inventory, AStoryTrigger and
// AResourceDrop. Criteria C6 and C10 (and the real-class part of C7). Written from the spec and the public headers only (signatures), never from
// the implementation. The generic core (fake participants) is in SaveSubsystemSpec.
//
// World: FTestWorldWrapper Game world + a GameInstance of FSaveTestEnv attached AFTER the world is created. A world subsystem is initialized when
// the world is created, i.e. before the GameInstance can be attached: the inventory therefore cannot register itself in Initialize in this
// harness, and the tests register it by hand (RegisterParticipant). Initialize-time registration is covered by the PIE test of Timeo.
// AStoryTrigger and AResourceDrop register themselves at BeginPlay, so they are spawned after the attachment.
//
// Real classes only: the story triggers are spawned as ATestStoryTrigger (a subclass that exposes bHasTriggered and counts OnStoryTriggered),
// the drops as AResourceDrop (no mesh asset, no body: logic tests) or ASaveTestMeshDrop (engine sphere: the physics tests). A recreated drop is
// spawned from the SAVED class, so the physics tests save and recreate the mesh subclass.
// Landing is simulated by broadcasting the mesh's OnComponentHit with an upward normal (what a real hit broadcasts); the physics tests need
// the physics scene of the test world and fail loudly (harness lines) if it does not run.
// Every test lists its mutation: the change of behaviour that must turn it red.
//
// Not covered here (the spec does not say, or the harness cannot): the inventory registering itself in Initialize, the drop restored with a
// pose on a slope other than through the saved rotation, WaitingPawn itself (it is not saved; the load order that avoids a duplicate is tested).

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/SaveTestParticipants.h"
#include "Tests/InventoryTestListener.h"
#include "Tests/ServantFieldTestHelpers.h"
#include "Tests/ServantWanderTestHelpers.h"
#include "Tests/HotbarTestHelpers.h"
#include "Inventory/BaseInventorySubsystem.h"
#include "Inventory/HotbarSubsystem.h"
#include "Narrative/StoryTrigger.h"
#include "Resources/ResourceDrop.h"
#include "Resources/ResourceTypes.h"
#include "Save/SaveSubsystem.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "Engine/EngineTypes.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"
#include "UObject/Class.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"
#include "UObject/UObjectGlobals.h"
#include "Tests/AutomationCommon.h"

namespace SaveDemoSpecPrivate
{
	const FString Slot1(TEXT("Manual1"));

	FString TypeName(EResourceType Type)
	{
		return StaticEnum<EResourceType>()->GetNameStringByValue(static_cast<int64>(Type));
	}

	UStaticMeshComponent* ReadDropMesh(const AResourceDrop* Drop)
	{
		const FObjectProperty* Property = Drop != nullptr ? FindFProperty<FObjectProperty>(AResourceDrop::StaticClass(), TEXT("MeshComponent")) : nullptr;
		return Property != nullptr ? Cast<UStaticMeshComponent>(Property->GetObjectPropertyValue_InContainer(Drop)) : nullptr;
	}

	// One variant of a dynamic entry of the file: it receives the entry and its Data object (both are copies it may change).
	struct FDropVariant
	{
		const TCHAR* Name;
		TFunction<void(const TSharedPtr<FJsonObject>& Entry, const TSharedPtr<FJsonObject>& Data)> Apply;
	};
}

BEGIN_DEFINE_SPEC(FSaveDemoParticipantsSpec, "SpookySpores.Save.Demos",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

	SaveTest::FSaveTestEnv Env;
	bool bEnvReady = false;
	TUniquePtr<FTestWorldWrapper> Wrapper;
	UWorld* World = nullptr;
	TStrongObjectPtr<UInventoryTestListener> Listener;

	bool RequireEnv();
	bool StartWorld();
	void EndWorld();
	void IgnoreLogs();
	bool EditSlot(const FString& Slot, TFunctionRef<void(const TSharedPtr<FJsonObject>&)> Edit);

	// Configure (EMPTIES) the world's inventory with SlotCount slots of 64 and registers it as a save participant.
	UBaseInventorySubsystem* UseInventory(int32 SlotCount);
	ATestStoryTrigger* SpawnTrigger(const TCHAR* Name);
	AResourceDrop* SpawnDrop(UClass* DropClass, EResourceType Type, int32 Amount, const FTransform& Transform, double Lifetime = -1.0);
	TArray<AResourceDrop*> LiveDrops() const;
	// What a real overlap of the pawn with the drop broadcasts.
	void SimulateOverlap(AResourceDrop* Drop, AActor* Other);

END_DEFINE_SPEC(FSaveDemoParticipantsSpec)

bool FSaveDemoParticipantsSpec::RequireEnv()
{
	if (!bEnvReady)
	{
		AddError(TEXT("Save test environment unavailable: harness problem, the assertions of this test did not run."));
	}
	return bEnvReady;
}

bool FSaveDemoParticipantsSpec::StartWorld()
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

void FSaveDemoParticipantsSpec::EndWorld()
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

void FSaveDemoParticipantsSpec::IgnoreLogs()
{
	AddExpectedMessage(TEXT(".*"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
}

bool FSaveDemoParticipantsSpec::EditSlot(const FString& Slot, TFunctionRef<void(const TSharedPtr<FJsonObject>&)> Edit)
{
	const TSharedPtr<FJsonObject> Root = Env.ReadJson(Slot);
	if (!TestTrue(TEXT("harness: the slot file is readable JSON"), Root.IsValid()))
	{
		return false;
	}
	Edit(Root);
	return TestTrue(TEXT("harness: the edited file is written"), Env.WriteJson(Slot, Root));
}

UBaseInventorySubsystem* FSaveDemoParticipantsSpec::UseInventory(int32 SlotCount)
{
	UBaseInventorySubsystem* Inventory = World != nullptr ? World->GetSubsystem<UBaseInventorySubsystem>() : nullptr;
	if (!TestNotNull(TEXT("harness: the world has a UBaseInventorySubsystem"), Inventory))
	{
		return nullptr;
	}
	Inventory->Configure(SlotCount, 64, TMap<EResourceType, int32>());
	TestTrue(TEXT("harness: the inventory registers as a save participant"), Env.Save->RegisterParticipant(Inventory));
	return Inventory;
}

ATestStoryTrigger* FSaveDemoParticipantsSpec::SpawnTrigger(const TCHAR* Name)
{
	FActorSpawnParameters Params;
	Params.Name = FName(Name);
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	return World->SpawnActor<ATestStoryTrigger>(ATestStoryTrigger::StaticClass(), FTransform::Identity, Params);
}

AResourceDrop* FSaveDemoParticipantsSpec::SpawnDrop(UClass* DropClass, EResourceType Type, int32 Amount, const FTransform& Transform, double Lifetime)
{
	AResourceDrop* Drop = World->SpawnActorDeferred<AResourceDrop>(DropClass, Transform, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (Drop == nullptr)
	{
		return nullptr;
	}
	if (Lifetime >= 0.0 && !ServantWanderTest::WriteNumber(Drop, TEXT("DropLifetime"), Lifetime))
	{
		AddError(TEXT("Harness: DropLifetime property not found by reflection."));
	}
	Drop->InitializeDrop(Type, Amount);
	Drop->FinishSpawning(Transform);
	return Drop;
}

TArray<AResourceDrop*> FSaveDemoParticipantsSpec::LiveDrops() const
{
	TArray<AResourceDrop*> Result;
	for (TActorIterator<AResourceDrop> Iter(World); Iter; ++Iter)
	{
		if (IsValid(*Iter))
		{
			Result.Add(*Iter);
		}
	}
	return Result;
}

void FSaveDemoParticipantsSpec::SimulateOverlap(AResourceDrop* Drop, AActor* Other)
{
	UStaticMeshComponent* Mesh = SaveDemoSpecPrivate::ReadDropMesh(Drop);
	if (!TestNotNull(TEXT("harness: the drop's MeshComponent is readable"), Mesh) || Other == nullptr)
	{
		return;
	}
	Mesh->OnComponentBeginOverlap.Broadcast(Mesh, Other, Cast<UPrimitiveComponent>(Other->GetRootComponent()), 0, false, FHitResult());
}

void FSaveDemoParticipantsSpec::Define()
{
	using namespace SaveDemoSpecPrivate;

	BeforeEach([this]()
	{
		bEnvReady = Env.Setup();
		Wrapper.Reset();
		World = nullptr;
		Listener.Reset();
	});

	AfterEach([this]()
	{
		Listener.Reset();
		EndWorld();
		Env.Teardown();
		bEnvReady = false;
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// C10: inventory
	// ------------------------------------------------------------------------------------------------------------------------------

	// Wheat 70 spans two slots (64 + 6): one broadcast per TYPE, not per slot, and a listener reading the inventory in the callback sees the
	// final state. A hole (a removed stack between used slots) must come back as a hole. The inventory held other things before the load.
	// Mutation: the holes are compacted -> a slot line turns red; empty slots are written -> the entry count line turns red; one broadcast per
	//           slot (Wheat twice) -> the Wheat count line turns red; broadcasts before the slots are fully updated -> WheatWhenHeard is not 70, red;
	//           the previous content is merged instead of replaced -> the Bone line turns red; the type is written as a number -> the name line is red.
	It("Criterion 10: the inventory is restored identically (holes and one broadcast per touched type)", [this]()
	{
		if (!RequireEnv() || !StartWorld()) { return; }
		UBaseInventorySubsystem* Inventory = UseInventory(8);
		if (Inventory == nullptr) { return; }
		TestTrue(TEXT("add Wheat"), Inventory->TryAddResource(EResourceType::Wheat, 70));
		TestTrue(TEXT("add Wood"), Inventory->TryAddResource(EResourceType::Wood, 5));
		TestTrue(TEXT("add Stone"), Inventory->TryAddResource(EResourceType::Stone, 3));
		TestTrue(TEXT("add Seed"), Inventory->TryAddResource(EResourceType::Seed, 3));
		int32 WoodSlot = INDEX_NONE;
		for (int32 Index = 0; Index < Inventory->GetSlots().Num(); ++Index)
		{
			if (Inventory->GetSlots()[Index].Amount > 0 && Inventory->GetSlots()[Index].Type == EResourceType::Wood)
			{
				WoodSlot = Index;
			}
		}
		FInventorySlot Removed;
		TestTrue(TEXT("harness: the Wood stack is taken out to leave a hole"), WoodSlot != INDEX_NONE && Inventory->TryRemoveFromSlot(WoodSlot, 5, Removed));
		const TArray<FInventorySlot> Expected = Inventory->GetSlots();
		bool bHole = false;
		int32 UsedCount = 0;
		for (int32 Index = 0; Index < Expected.Num(); ++Index)
		{
			UsedCount += Expected[Index].Amount > 0 ? 1 : 0;
			for (int32 Later = Index + 1; Expected[Index].Amount == 0 && Later < Expected.Num(); ++Later)
			{
				bHole = bHole || Expected[Later].Amount > 0;
			}
		}
		TestTrue(TEXT("harness: the layout has an empty slot before a used one"), bHole);
		TestTrue(TEXT("SaveGame returns true"), Env.Save->SaveGame(Slot1));

		// What the file says: only the non-empty slots, with their index and the type NAME.
		const TSharedPtr<FJsonObject> Root = Env.ReadJson(Slot1);
		const TSharedPtr<FJsonObject> Data = SaveTest::SectionData(Root, TEXT("Inventory"));
		const TArray<TSharedPtr<FJsonValue>>* Entries = nullptr;
		if (TestTrue(TEXT("the Inventory section has a Slots list"), Data.IsValid() && Data->TryGetArrayField(TEXT("Slots"), Entries)))
		{
			TestEqual(TEXT("only the non-empty slots are written"), Entries->Num(), UsedCount);
			for (const TSharedPtr<FJsonValue>& EntryValue : *Entries)
			{
				const TSharedPtr<FJsonObject> Entry = EntryValue->AsObject();
				int32 SlotIndex = INDEX_NONE;
				int32 Amount = 0;
				FString Type;
				if (!TestTrue(TEXT("an entry has Slot Type Amount"), Entry.IsValid() && Entry->TryGetNumberField(TEXT("Slot"), SlotIndex)
					&& Entry->TryGetNumberField(TEXT("Amount"), Amount) && Entry->TryGetStringField(TEXT("Type"), Type))) { continue; }
				if (TestTrue(TEXT("Slot is an index of the inventory"), Expected.IsValidIndex(SlotIndex)))
				{
					TestEqual(TEXT("Amount matches the slot"), Amount, Expected[SlotIndex].Amount);
					TestTrue(FString::Printf(TEXT("Type '%s' is the enum name"), *Type), Type.EndsWith(TypeName(Expected[SlotIndex].Type)));
				}
			}
		}

		// Another content, then load.
		Inventory->Configure(8, 64, TMap<EResourceType, int32>());
		TestTrue(TEXT("add Bone"), Inventory->TryAddResource(EResourceType::Bone, 2));
		TestTrue(TEXT("add Wheat"), Inventory->TryAddResource(EResourceType::Wheat, 4));
		Listener.Reset(NewObject<UInventoryTestListener>());
		Listener->Watched = Inventory;
		Inventory->OnResourceChanged.AddDynamic(Listener.Get(), &UInventoryTestListener::HandleChanged);

		FSaveLoadReport Report;
		TestTrue(TEXT("LoadGame"), Env.Save->LoadGameWithReport(Slot1, Report));
		TestEqual(TEXT("the Inventory section was applied"), Report.Applied, 1);
		const TArray<FInventorySlot>& Now = Inventory->GetSlots();
		if (TestEqual(TEXT("same slot count"), Now.Num(), Expected.Num()))
		{
			for (int32 Index = 0; Index < Now.Num(); ++Index)
			{
				TestEqual(FString::Printf(TEXT("slot %d amount"), Index), Now[Index].Amount, Expected[Index].Amount);
				if (Expected[Index].Amount > 0)
				{
					TestTrue(FString::Printf(TEXT("slot %d type"), Index), Now[Index].Type == Expected[Index].Type);
				}
			}
		}
		TestEqual(TEXT("the previous content is replaced (Bone)"), Inventory->GetResourceCount(EResourceType::Bone), 0);

		TestEqual(TEXT("Wheat broadcast once (two slots)"), Listener->CountOf(EResourceType::Wheat), 1);
		TestEqual(TEXT("Wheat total announced"), Listener->LastCountOf(EResourceType::Wheat), 70);
		TestEqual(TEXT("Bone broadcast once (present before)"), Listener->CountOf(EResourceType::Bone), 1);
		TestEqual(TEXT("Bone total announced"), Listener->LastCountOf(EResourceType::Bone), 0);
		TestEqual(TEXT("Stone broadcast once"), Listener->CountOf(EResourceType::Stone), 1);
		TestEqual(TEXT("Seed broadcast once"), Listener->CountOf(EResourceType::Seed), 1);
		TestEqual(TEXT("Wood (neither before nor after) not broadcast"), Listener->CountOf(EResourceType::Wood), 0);
		TestEqual(TEXT("Potion not broadcast"), Listener->CountOf(EResourceType::Potion), 0);
		TestEqual(TEXT("Necrospore not broadcast"), Listener->CountOf(EResourceType::Necrospore), 0);
		for (const InventoryTest::FChange& Change : Listener->Changes)
		{
			if (Change.Type == EResourceType::Wheat)
			{
				TestEqual(TEXT("the slots were fully updated when Wheat was announced"), Change.WheatWhenHeard, 70);
			}
		}
	});

	// Entries are forged into a real file. Valid ones: (0 Wheat 10) and (6 Potion 4). Invalid ones are ignored, never clamped, and do not stop
	// the valid ones. Duplicate slot: the spec says "ignored" without saying whether the first one stays: slot 5 may hold the first entry or nothing.
	// Mutation: Amount above the stack is clamped to 64 -> slot 3 holds Wood 64, red; Amount 0 or negative accepted -> red; an unknown type
	//           aborts the whole section -> the valid entries are missing, red; an out-of-bounds Slot writes somewhere or crashes -> red;
	//           duplicate slots are summed or the last wins -> the slot 5 line turns red; an entry without Amount counts as 0 or 1 -> red.
	It("Criterion 10: invalid inventory entries are ignored and valid ones applied", [this]()
	{
		if (!RequireEnv() || !StartWorld()) { return; }
		IgnoreLogs();
		UBaseInventorySubsystem* Inventory = UseInventory(10);
		if (Inventory == nullptr) { return; }
		TestTrue(TEXT("add Wheat"), Inventory->TryAddResource(EResourceType::Wheat, 1));
		TestTrue(TEXT("SaveGame returns true"), Env.Save->SaveGame(Slot1));

		// The way the file names a type (with or without an enum prefix) is read from a real entry.
		FString Prefix;
		{
			const TSharedPtr<FJsonObject> Data = SaveTest::SectionData(Env.ReadJson(Slot1), TEXT("Inventory"));
			const TArray<TSharedPtr<FJsonValue>>* Entries = nullptr;
			FString WheatName;
			if (!TestTrue(TEXT("harness: a real entry exists"), Data.IsValid() && Data->TryGetArrayField(TEXT("Slots"), Entries) && Entries->Num() == 1
				&& Entries->Last()->AsObject().IsValid() && Entries->Last()->AsObject()->TryGetStringField(TEXT("Type"), WheatName)
				&& WheatName.EndsWith(TEXT("Wheat")))) { return; }
			Prefix = WheatName.LeftChop(5);
		}
		const auto MakeEntry = [&Prefix](int32 SlotIndex, const TCHAR* Type, double Amount, bool bWithAmount) -> TSharedPtr<FJsonValue>
		{
			const TSharedPtr<FJsonObject> Entry = MakeShared<FJsonObject>();
			Entry->SetNumberField(TEXT("Slot"), SlotIndex);
			Entry->SetStringField(TEXT("Type"), Prefix + Type);
			if (bWithAmount)
			{
				Entry->SetNumberField(TEXT("Amount"), Amount);
			}
			return MakeShared<FJsonValueObject>(Entry);
		};
		const bool bEdited = EditSlot(Slot1, [&MakeEntry](const TSharedPtr<FJsonObject>& Root)
		{
			const TSharedPtr<FJsonObject> Data = SaveTest::SectionData(Root, TEXT("Inventory"));
			if (!Data.IsValid()) { return; }
			TArray<TSharedPtr<FJsonValue>> List;
			List.Add(MakeEntry(0, TEXT("Wheat"), 10, true));    // valid
			List.Add(MakeEntry(6, TEXT("Potion"), 4, true));    // valid
			List.Add(MakeEntry(1, TEXT("Bogus"), 5, true));     // unknown type
			List.Add(MakeEntry(2, TEXT("Wood"), 0, true));      // Amount 0
			List.Add(MakeEntry(3, TEXT("Wood"), 65, true));     // above the stack of 64: ignored, never clamped
			List.Add(MakeEntry(4, TEXT("Stone"), -3, true));    // negative
			List.Add(MakeEntry(7, TEXT("Wood"), 0, false));     // no Amount
			List.Add(MakeEntry(10, TEXT("Seed"), 1, true));     // slot out of bounds (10 slots: 0..9)
			List.Add(MakeEntry(-1, TEXT("Seed"), 1, true));     // negative slot
			List.Add(MakeEntry(99, TEXT("Seed"), 1, true));     // far out of bounds
			List.Add(MakeEntry(5, TEXT("Seed"), 2, true));      // duplicated slot (first)
			List.Add(MakeEntry(5, TEXT("Seed"), 3, true));      // duplicated slot (second)
			const TSharedPtr<FJsonObject> NumericType = MakeShared<FJsonObject>(); // Type is a number, not a name
			NumericType->SetNumberField(TEXT("Slot"), 8);
			NumericType->SetNumberField(TEXT("Type"), 3);
			NumericType->SetNumberField(TEXT("Amount"), 4);
			List.Add(MakeShared<FJsonValueObject>(NumericType));
			Data->SetArrayField(TEXT("Slots"), List);
		});
		if (!bEdited) { return; }
		TestTrue(TEXT("Bone added before the load: it must disappear"), Inventory->TryAddResource(EResourceType::Bone, 5));

		FSaveLoadReport Report;
		TestTrue(TEXT("LoadGame"), Env.Save->LoadGameWithReport(Slot1, Report));
		TestEqual(TEXT("the section itself is accepted"), Report.Applied, 1);
		TestEqual(TEXT("and not refused"), Report.Refused, 0);
		const TArray<FInventorySlot>& Now = Inventory->GetSlots();
		if (!TestEqual(TEXT("the slot count is unchanged"), Now.Num(), 10)) { return; }
		TestEqual(TEXT("slot 0 amount (valid)"), Now[0].Amount, 10);
		TestTrue(TEXT("slot 0 type"), Now[0].Type == EResourceType::Wheat);
		TestEqual(TEXT("slot 6 amount (valid)"), Now[6].Amount, 4);
		TestTrue(TEXT("slot 6 type"), Now[6].Type == EResourceType::Potion);
		for (const int32 EmptySlot : { 1, 2, 3, 4, 7, 8, 9 })
		{
			TestEqual(FString::Printf(TEXT("slot %d is empty (invalid entry ignored, never clamped)"), EmptySlot), Now[EmptySlot].Amount, 0);
		}
		TestTrue(FString::Printf(TEXT("slot 5 holds the first duplicate or nothing (amount %d)"), Now[5].Amount), Now[5].Amount == 0 || (Now[5].Amount == 2 && Now[5].Type == EResourceType::Seed));
		TestEqual(TEXT("Wheat total"), Inventory->GetResourceCount(EResourceType::Wheat), 10);
		TestEqual(TEXT("Potion total"), Inventory->GetResourceCount(EResourceType::Potion), 4);
		TestEqual(TEXT("Wood total (the 65 was not clamped)"), Inventory->GetResourceCount(EResourceType::Wood), 0);
		TestEqual(TEXT("Stone total"), Inventory->GetResourceCount(EResourceType::Stone), 0);
		TestEqual(TEXT("Bone total (previous content replaced)"), Inventory->GetResourceCount(EResourceType::Bone), 0);
		const int32 Seeds = Inventory->GetResourceCount(EResourceType::Seed);
		TestTrue(FString::Printf(TEXT("Seed total is not a sum of the duplicates or of the out-of-bounds entries (%d)"), Seeds), Seeds == 0 || Seeds == 2);
	});

	// A participant registered in a world that is then destroyed is not called any more (and nothing crashes).
	// Mutation: the registry holds the inventory strongly or by raw pointer -> the next SaveGame calls a dead object (crash or a stale section), red;
	//           the file written after the world is gone still holds an Inventory section -> red.
	It("Criterion 10: an inventory whose world was destroyed is no longer called", [this]()
	{
		if (!RequireEnv() || !StartWorld()) { return; }
		IgnoreLogs(); // an unknown section may be logged
		UBaseInventorySubsystem* Inventory = UseInventory(8);
		if (Inventory == nullptr) { return; }
		TestTrue(TEXT("add Wheat"), Inventory->TryAddResource(EResourceType::Wheat, 4));
		TestTrue(TEXT("SaveGame while the world lives"), Env.Save->SaveGame(Slot1));
		TestTrue(TEXT("harness: the Inventory section is in that file"), SaveTest::SectionObject(Env.ReadJson(Slot1), TEXT("Inventory")).IsValid());

		EndWorld();
		TestTrue(TEXT("SaveGame after the world was destroyed"), Env.Save->SaveGame(TEXT("Post")));
		TestFalse(TEXT("no Inventory section: the destroyed participant is gone"), SaveTest::SectionObject(Env.ReadJson(TEXT("Post")), TEXT("Inventory")).IsValid());

		FSaveLoadReport Report;
		Env.Save->LoadGameWithReport(Slot1, Report);
		TestTrue(TEXT("the older file is still usable"), Report.bFileUsable);
		TestEqual(TEXT("its Inventory section is now unknown (nobody to read it)"), Report.UnknownSections, 1);
		TestEqual(TEXT("and nothing is applied"), Report.Applied, 0);
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// C10 and C7: AStoryTrigger
	// ------------------------------------------------------------------------------------------------------------------------------

	// Two successive worlds, same actor names. The load restores a triggered trigger, restores "false" over a "true", leaves a trigger without a
	// section at false, and never replays OnStoryTriggered (counted through ProcessEvent; the control proves the hook counts).
	// Mutation: the flag is not saved or not restored -> A stays false, red; a saved false is not applied -> B stays true, red;
	//           ReadSave calls OnStoryTriggered -> the count is not 0, red; one global flag for every trigger -> C or B becomes true, red;
	//           the key ignores the actor name -> the key line or the world-2 restore turns red.
	It("Criterion 10: a triggered story trigger is restored across worlds and another without a section stays false", [this]()
	{
		if (!RequireEnv() || !StartWorld()) { return; }
		IgnoreLogs(); // stale registrations of the first world may be purged with a log
		ATestStoryTrigger* A1 = SpawnTrigger(TEXT("SaveTrigA"));
		ATestStoryTrigger* B1 = SpawnTrigger(TEXT("SaveTrigB"));
		if (!TestTrue(TEXT("harness: triggers spawned"), A1 != nullptr && B1 != nullptr)) { return; }
		TestEqual(TEXT("key is StoryTrigger.<actor name>"), A1->GetSaveKey().ToString(), FString(TEXT("StoryTrigger.SaveTrigA")));
		A1->SetTriggeredForTest(true);
		TestTrue(TEXT("SaveGame returns true"), Env.Save->SaveGame(Slot1));
		const TSharedPtr<FJsonObject> Root = Env.ReadJson(Slot1);
		TestTrue(TEXT("A registered itself at BeginPlay"), SaveTest::SectionObject(Root, TEXT("StoryTrigger.SaveTrigA")).IsValid());
		TestTrue(TEXT("B registered itself at BeginPlay"), SaveTest::SectionObject(Root, TEXT("StoryTrigger.SaveTrigB")).IsValid());

		EndWorld();
		if (!StartWorld()) { return; }
		ATestStoryTrigger* A2 = SpawnTrigger(TEXT("SaveTrigA"));
		ATestStoryTrigger* B2 = SpawnTrigger(TEXT("SaveTrigB"));
		ATestStoryTrigger* C2 = SpawnTrigger(TEXT("SaveTrigC")); // not in the file
		if (!TestTrue(TEXT("harness: triggers of the second world spawned"), A2 != nullptr && B2 != nullptr && C2 != nullptr)) { return; }
		TestFalse(TEXT("harness: A starts untriggered"), A2->IsTriggeredForTest());
		B2->SetTriggeredForTest(true); // the file says false: the load must put it back

		FSaveLoadReport Report;
		TestTrue(TEXT("LoadGame"), Env.Save->LoadGameWithReport(Slot1, Report));
		TestTrue(TEXT("A is restored as triggered"), A2->IsTriggeredForTest());
		TestFalse(TEXT("B is restored as NOT triggered (saved false overrides true)"), B2->IsTriggeredForTest());
		TestFalse(TEXT("C has no section and stays false"), C2->IsTriggeredForTest());
		TestEqual(TEXT("Applied (A and B)"), Report.Applied, 2);
		TestEqual(TEXT("MissingSections (C)"), Report.MissingSections, 1);
		TestEqual(TEXT("OnStoryTriggered was not replayed on A"), A2->StoryEventCount, 0);
		TestEqual(TEXT("nor on B"), B2->StoryEventCount, 0);
		A2->CallStoryEventForTest();
		TestEqual(TEXT("control: a call made on purpose is counted by the hook"), A2->StoryEventCount, 1);
	});

	// "Each state carries its class, verified at read time (never a state on the wrong target)": the saved Data.Class is replaced by another class.
	// Mutation: the class is not written or not compared -> the forged section is applied (A triggered), red.
	It("Criterion 7: a story trigger section saved under another class is refused", [this]()
	{
		if (!RequireEnv() || !StartWorld()) { return; }
		IgnoreLogs();
		ATestStoryTrigger* A = SpawnTrigger(TEXT("SaveTrigA"));
		if (!TestNotNull(TEXT("harness: trigger spawned"), A)) { return; }
		A->SetTriggeredForTest(true);
		TestTrue(TEXT("SaveGame returns true"), Env.Save->SaveGame(Slot1));

		// Control: the unforged file restores the trigger (so the refusal below comes from the class).
		A->SetTriggeredForTest(false);
		FSaveLoadReport Control;
		TestTrue(TEXT("control: LoadGame"), Env.Save->LoadGameWithReport(Slot1, Control));
		TestTrue(TEXT("control: the trigger is restored"), A->IsTriggeredForTest());

		bool bHadClass = false;
		const bool bEdited = EditSlot(Slot1, [&bHadClass](const TSharedPtr<FJsonObject>& Root)
		{
			const TSharedPtr<FJsonObject> Data = SaveTest::SectionData(Root, TEXT("StoryTrigger.SaveTrigA"));
			bHadClass = Data.IsValid() && Data->HasField(TEXT("Class"));
			if (bHadClass)
			{
				Data->SetStringField(TEXT("Class"), TEXT("/Script/Engine.StaticMeshActor"));
			}
		});
		if (!bEdited || !TestTrue(TEXT("harness: the section carries a Class field"), bHadClass)) { return; }

		A->SetTriggeredForTest(false);
		FSaveLoadReport Report;
		Env.Save->LoadGameWithReport(Slot1, Report);
		TestEqual(TEXT("the section is refused"), Report.Refused, 1);
		TestEqual(TEXT("nothing applied"), Report.Applied, 0);
		TestFalse(TEXT("the trigger was not changed by the wrong-class state"), A->IsTriggeredForTest());
	});

	// Mutation: EndPlay does not unregister (and the weak registry keeps a destroyed-but-not-collected actor) -> B is still saved, red.
	It("Criterion 10 (edge): a destroyed story trigger is not saved any more", [this]()
	{
		if (!RequireEnv() || !StartWorld()) { return; }
		ATestStoryTrigger* A = SpawnTrigger(TEXT("SaveTrigA"));
		ATestStoryTrigger* B = SpawnTrigger(TEXT("SaveTrigB"));
		if (!TestTrue(TEXT("harness: triggers spawned"), A != nullptr && B != nullptr)) { return; }
		B->Destroy();
		TestTrue(TEXT("SaveGame returns true"), Env.Save->SaveGame(Slot1));
		const TSharedPtr<FJsonObject> Root = Env.ReadJson(Slot1);
		TestTrue(TEXT("the living trigger is saved"), SaveTest::SectionObject(Root, TEXT("StoryTrigger.SaveTrigA")).IsValid());
		TestFalse(TEXT("the destroyed trigger is not"), SaveTest::SectionObject(Root, TEXT("StoryTrigger.SaveTrigB")).IsValid());
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// AStoryTrigger::OnBoxOverlap: single guard "bTriggerOnce && bHasTriggered". The overlap is broadcast on the volume (binding included).
	// The old code had two guards (a trigger with bTriggerOnce true never fired, and bHasTriggered blocked even with bTriggerOnce false).
	// ------------------------------------------------------------------------------------------------------------------------------

	// Mutation: the old double guard (bTriggerOnce true returns at once) -> the first overlap does nothing, count 0, red;
	//           no guard at all -> the second overlap counts, red; the default of bTriggerOnce becomes false -> the default line turns red.
	It("StoryTrigger: a new trigger fires once on the first pawn overlap and not on the second", [this]()
	{
		if (!RequireEnv() || !StartWorld()) { return; }
		ATestStoryTrigger* Trigger = SpawnTrigger(TEXT("OnceTrigger"));
		APawn* Pawn = World->SpawnActor<APawn>(APawn::StaticClass(), FTransform::Identity);
		if (!TestTrue(TEXT("harness: trigger and pawn spawned"), Trigger != nullptr && Pawn != nullptr)) { return; }
		TestTrue(TEXT("bTriggerOnce is true by default"), Trigger->GetTriggerOnceForTest());
		TestEqual(TEXT("nothing fired before any overlap"), Trigger->StoryEventCount, 0);

		Trigger->SimulateOverlapForTest(Pawn);
		TestEqual(TEXT("the first pawn overlap fires OnStoryTriggered once"), Trigger->StoryEventCount, 1);
		TestTrue(TEXT("the trigger is marked as triggered"), Trigger->IsTriggeredForTest());
		Trigger->SimulateOverlapForTest(Pawn);
		TestEqual(TEXT("the second overlap does nothing"), Trigger->StoryEventCount, 1);
	});

	// Mutation: bHasTriggered blocks even when bTriggerOnce is false (old second guard) -> the count stays 1, red;
	//           bTriggerOnce is ignored and the trigger fires once only -> same, red.
	It("StoryTrigger: with bTriggerOnce false every pawn overlap fires", [this]()
	{
		if (!RequireEnv() || !StartWorld()) { return; }
		ATestStoryTrigger* Trigger = SpawnTrigger(TEXT("RepeatTrigger"));
		APawn* Pawn = World->SpawnActor<APawn>(APawn::StaticClass(), FTransform::Identity);
		if (!TestTrue(TEXT("harness: trigger and pawn spawned"), Trigger != nullptr && Pawn != nullptr)) { return; }
		Trigger->SetTriggerOnceForTest(false);
		for (int32 Index = 1; Index <= 3; ++Index)
		{
			Trigger->SimulateOverlapForTest(Pawn);
			TestEqual(FString::Printf(TEXT("overlap %d fires again"), Index), Trigger->StoryEventCount, Index);
		}
	});

	// A restored "already triggered" blocks a once-only trigger but not a repeatable one (the flag alone is not the guard).
	// Mutation: bHasTriggered is not consulted -> the once-only trigger fires after the load, red;
	//           the old second guard (bHasTriggered blocks regardless of bTriggerOnce) -> the repeatable trigger stays silent, red.
	It("StoryTrigger: a restored triggered flag blocks a once-only trigger and not a repeatable one", [this]()
	{
		if (!RequireEnv() || !StartWorld()) { return; }
		IgnoreLogs();
		ATestStoryTrigger* Once = SpawnTrigger(TEXT("RestoredOnce"));
		ATestStoryTrigger* Repeat = SpawnTrigger(TEXT("RestoredRepeat"));
		APawn* Pawn = World->SpawnActor<APawn>(APawn::StaticClass(), FTransform::Identity);
		if (!TestTrue(TEXT("harness: triggers and pawn spawned"), Once != nullptr && Repeat != nullptr && Pawn != nullptr)) { return; }
		Repeat->SetTriggerOnceForTest(false);
		Once->SetTriggeredForTest(true);
		Repeat->SetTriggeredForTest(true);
		TestTrue(TEXT("SaveGame returns true"), Env.Save->SaveGame(Slot1));
		Once->SetTriggeredForTest(false);
		Repeat->SetTriggeredForTest(false);

		TestTrue(TEXT("LoadGame"), Env.Save->LoadGame(Slot1));
		TestTrue(TEXT("harness: the once-only trigger was restored as triggered"), Once->IsTriggeredForTest());
		TestTrue(TEXT("harness: the repeatable trigger was restored as triggered"), Repeat->IsTriggeredForTest());
		Once->SimulateOverlapForTest(Pawn);
		Repeat->SimulateOverlapForTest(Pawn);
		TestEqual(TEXT("the restored once-only trigger stays blocked"), Once->StoryEventCount, 0);
		TestEqual(TEXT("the restored repeatable trigger still fires"), Repeat->StoryEventCount, 1);
	});

	// Mutation: the pawn test is removed -> the plain actor fires, red; the pawn test blocks everything -> the control line turns red.
	It("StoryTrigger: an overlap by something that is not a pawn does not fire", [this]()
	{
		if (!RequireEnv() || !StartWorld()) { return; }
		ATestStoryTrigger* Trigger = SpawnTrigger(TEXT("PawnOnlyTrigger"));
		AActor* Prop = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity);
		APawn* Pawn = World->SpawnActor<APawn>(APawn::StaticClass(), FTransform::Identity);
		if (!TestTrue(TEXT("harness: trigger prop and pawn spawned"), Trigger != nullptr && Prop != nullptr && Pawn != nullptr)) { return; }

		Trigger->SimulateOverlapForTest(Prop);
		TestEqual(TEXT("a non-pawn does not fire"), Trigger->StoryEventCount, 0);
		TestFalse(TEXT("and does not mark the trigger"), Trigger->IsTriggeredForTest());
		Trigger->SimulateOverlapForTest(Pawn);
		TestEqual(TEXT("control: the same trigger fires for a pawn"), Trigger->StoryEventCount, 1);
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// C6: AResourceDrop (logic, no mesh asset)
	// ------------------------------------------------------------------------------------------------------------------------------

	// Mutation: the old drops are not destroyed -> 6 live drops, red; the class, type or amount is not restored -> the sorted list line turns red;
	//           the position is not restored -> a location line turns red; the load recreates the drops but they are not registered again
	//           (BeginPlay registration missing) -> the second save holds fewer than 3 entries, red.
	It("Criterion 6: saved drops are destroyed and recreated with the same class type amount and position and without duplicates", [this]()
	{
		if (!RequireEnv() || !StartWorld()) { return; }
		struct FSpec { EResourceType Type; int32 Amount; FVector Location; };
		const TArray<FSpec> Specs = {
			{ EResourceType::Wheat, 4, FVector(100.0, 0.0, 50.0) },
			{ EResourceType::Seed, 2, FVector(300.0, 0.0, 50.0) },
			{ EResourceType::Bone, 9, FVector(500.0, 0.0, 50.0) }
		};
		TArray<AResourceDrop*> Old;
		TArray<FString> Expected;
		for (const FSpec& Spec : Specs)
		{
			AResourceDrop* Drop = SpawnDrop(AResourceDrop::StaticClass(), Spec.Type, Spec.Amount, FTransform(Spec.Location));
			if (!TestNotNull(TEXT("harness: drop spawned"), Drop)) { return; }
			Old.Add(Drop);
			Expected.Add(FString::Printf(TEXT("%s:%d"), *TypeName(Spec.Type), Spec.Amount));
		}
		Expected.Sort();
		TestEqual(TEXT("harness: three live drops"), LiveDrops().Num(), 3);
		TestTrue(TEXT("SaveGame returns true"), Env.Save->SaveGame(Slot1));
		TestEqual(TEXT("the file holds three dynamic entries"), SaveTest::DynamicCount(Env.ReadJson(Slot1)), 3);

		FSaveLoadReport Report;
		TestTrue(TEXT("LoadGame"), Env.Save->LoadGameWithReport(Slot1, Report));
		TestEqual(TEXT("DynamicRecreated"), Report.DynamicRecreated, 3);
		TestEqual(TEXT("DynamicRejected"), Report.DynamicRejected, 0);
		for (const AResourceDrop* OldDrop : Old)
		{
			TestFalse(TEXT("an old drop is destroyed"), IsValid(OldDrop));
		}
		const TArray<AResourceDrop*> Live = LiveDrops();
		TestEqual(TEXT("exactly three live drops (no duplicate)"), Live.Num(), 3);
		TArray<FString> Actual;
		for (const AResourceDrop* Drop : Live)
		{
			TestTrue(TEXT("same class"), Drop->GetClass() == AResourceDrop::StaticClass());
			Actual.Add(FString::Printf(TEXT("%s:%d"), *TypeName(Drop->GetDropType()), Drop->GetAmount()));
			for (const FSpec& Spec : Specs)
			{
				if (Spec.Amount == Drop->GetAmount())
				{
					TestTrue(FString::Printf(TEXT("drop of %d: location restored"), Spec.Amount), Drop->GetActorLocation().Equals(Spec.Location, 0.01));
				}
			}
		}
		Actual.Sort();
		TestEqual(TEXT("types and amounts"), FString::Join(Actual, TEXT("|")), FString::Join(Expected, TEXT("|")));
		TestTrue(TEXT("SaveGame after the load"), Env.Save->SaveGame(TEXT("After")));
		TestEqual(TEXT("the recreated drops registered themselves: the second save holds three entries"), SaveTest::DynamicCount(Env.ReadJson(TEXT("After"))), 3);
	});

	// DropLifetime 10, 4 s elapsed: 6 s remain. The recreated drop is a fresh spawn (class default 300 s): only LifeRemaining can give 6.
	// Mutation: LifeRemaining is replaced by DropLifetime (the full duration) -> the restored life is 300 (or 10), red;
	//           LifeRemaining is not written or not applied -> same; the restored timer is armed twice or never -> the expiry lines turn red.
	It("Criterion 6: a drop keeps its remaining life and expires at the saved time and not after a full DropLifetime", [this]()
	{
		if (!RequireEnv() || !StartWorld()) { return; }
		AResourceDrop* Drop = SpawnDrop(AResourceDrop::StaticClass(), EResourceType::Wheat, 3, FTransform(FVector(0.0, 0.0, 50.0)), 10.0);
		if (!TestNotNull(TEXT("harness: drop spawned"), Drop)) { return; }
		ServantFieldTest::TickFor(*Wrapper, 4.0);
		const float Remaining = Drop->GetLifeSpan();
		if (!TestTrue(FString::Printf(TEXT("harness: about 6 s remain (got %f)"), Remaining), Remaining > 5.5f && Remaining < 6.1f)) { return; }
		TestTrue(TEXT("SaveGame returns true"), Env.Save->SaveGame(Slot1));

		const TArray<TSharedPtr<FJsonValue>>* Dynamic = nullptr;
		const TSharedPtr<FJsonObject> Root = Env.ReadJson(Slot1);
		if (TestTrue(TEXT("the file has a dynamic entry"), Root.IsValid() && Root->TryGetArrayField(TEXT("Dynamic"), Dynamic) && Dynamic->Num() == 1))
		{
			const TSharedPtr<FJsonObject>* Data = nullptr;
			double Written = 0.0;
			if (TestTrue(TEXT("the entry has a Data object with LifeRemaining"), (*Dynamic)[0]->AsObject()->TryGetObjectField(TEXT("Data"), Data)
				&& (*Data)->TryGetNumberField(TEXT("LifeRemaining"), Written)))
			{
				TestTrue(FString::Printf(TEXT("LifeRemaining written is the remaining time (%f)"), Written), FMath::Abs(Written - Remaining) < 0.1);
			}
		}

		FSaveLoadReport Report;
		TestTrue(TEXT("LoadGame"), Env.Save->LoadGameWithReport(Slot1, Report));
		const TArray<AResourceDrop*> Live = LiveDrops();
		if (!TestEqual(TEXT("one live drop"), Live.Num(), 1)) { return; }
		const float Restored = Live[0]->GetLifeSpan();
		TestTrue(FString::Printf(TEXT("the restored life is the saved remainder (%f vs %f), not DropLifetime (10) nor the class default (300)"), Restored, Remaining),
			FMath::Abs(Restored - Remaining) < 0.1f);
		const TWeakObjectPtr<AResourceDrop> Weak(Live[0]);
		ServantFieldTest::TickFor(*Wrapper, 5.0);
		TestTrue(TEXT("still alive after 5 s (1 s remains)"), Weak.IsValid());
		ServantFieldTest::TickFor(*Wrapper, 1.5);
		TestFalse(TEXT("expired at the saved time"), Weak.IsValid());
	});

	// Mutation: LifeRemaining is written as 0 and restored with SetLifeSpan(0) or the class default is armed -> GetLifeSpan is not 0, red;
	//           a drop with no expiry is given the full DropLifetime when restored -> red.
	It("Criterion 6: a drop with DropLifetime 0 writes no LifeRemaining and stays without expiry after a load", [this]()
	{
		if (!RequireEnv() || !StartWorld()) { return; }
		AResourceDrop* Drop = SpawnDrop(AResourceDrop::StaticClass(), EResourceType::Wheat, 3, FTransform(FVector(0.0, 0.0, 50.0)), 0.0);
		if (!TestNotNull(TEXT("harness: drop spawned"), Drop)) { return; }
		TestEqual(TEXT("harness: no timer on the original"), Drop->GetLifeSpan(), 0.0f);
		TestTrue(TEXT("SaveGame returns true"), Env.Save->SaveGame(Slot1));

		const TArray<TSharedPtr<FJsonValue>>* Dynamic = nullptr;
		const TSharedPtr<FJsonObject> Root = Env.ReadJson(Slot1);
		if (TestTrue(TEXT("the file has a dynamic entry"), Root.IsValid() && Root->TryGetArrayField(TEXT("Dynamic"), Dynamic) && Dynamic->Num() == 1))
		{
			const TSharedPtr<FJsonObject>* Data = nullptr;
			if (TestTrue(TEXT("the entry has a Data object"), (*Dynamic)[0]->AsObject()->TryGetObjectField(TEXT("Data"), Data)))
			{
				TestFalse(TEXT("LifeRemaining is not written without a lifetime"), (*Data)->HasField(TEXT("LifeRemaining")));
			}
		}

		TestTrue(TEXT("LoadGame"), Env.Save->LoadGame(Slot1));
		const TArray<AResourceDrop*> Live = LiveDrops();
		if (!TestEqual(TEXT("one live drop"), Live.Num(), 1)) { return; }
		TestEqual(TEXT("the restored drop has no expiry timer"), Live[0]->GetLifeSpan(), 0.0f);
		const TWeakObjectPtr<AResourceDrop> Weak(Live[0]);
		ServantFieldTest::TickFor(*Wrapper, 30.0);
		TestTrue(TEXT("and is still there after 30 s"), Weak.IsValid());
	});

	// Entries forged into a real file, one variant each. Rejected: Amount 0 / 10001 / missing, unknown or missing Type, LifeRemaining 0 / negative /
	// above 86400, unknown class. Accepted: Amount 1, Amount 10000, LifeRemaining 86400 (boundaries). A rejected entry must leave no drop behind
	// (a drop spawned deferred and never finished is still an actor of the world).
	// Type EResourceType_MAX (three spellings) is rejected too: if the type is read with GetValueByNameString and only cast, the sentinel (7)
	// becomes a drop of an invalid type -> Recreated is higher than expected, red.
	// Mutation: a bound of ReadSave is missing or off by one -> the counts turn red; a rejected entry is not destroyed -> the live count line
	//           turns red; a rejection stops the loop -> the recreated count turns red.
	It("Criterion 6: drop entries that fail validation are rejected and counted and their boundaries are accepted", [this]()
	{
		if (!RequireEnv() || !StartWorld()) { return; }
		IgnoreLogs();
		AResourceDrop* Drop = SpawnDrop(AResourceDrop::StaticClass(), EResourceType::Wheat, 5, FTransform(FVector(0.0, 0.0, 50.0)));
		if (!TestNotNull(TEXT("harness: drop spawned"), Drop)) { return; }
		TestTrue(TEXT("SaveGame returns true"), Env.Save->SaveGame(Slot1));

		TArray<FDropVariant> Variants;
		Variants.Add({ TEXT("Amount 0"), [](const TSharedPtr<FJsonObject>&, const TSharedPtr<FJsonObject>& Data) { Data->SetNumberField(TEXT("Amount"), 0.0); } });
		Variants.Add({ TEXT("Amount 10001"), [](const TSharedPtr<FJsonObject>&, const TSharedPtr<FJsonObject>& Data) { Data->SetNumberField(TEXT("Amount"), 10001.0); } });
		Variants.Add({ TEXT("Amount missing"), [](const TSharedPtr<FJsonObject>&, const TSharedPtr<FJsonObject>& Data) { Data->RemoveField(TEXT("Amount")); } });
		Variants.Add({ TEXT("unknown Type"), [](const TSharedPtr<FJsonObject>&, const TSharedPtr<FJsonObject>& Data) { Data->SetStringField(TEXT("Type"), TEXT("NotAResourceType")); } });
		Variants.Add({ TEXT("Type missing"), [](const TSharedPtr<FJsonObject>&, const TSharedPtr<FJsonObject>& Data) { Data->RemoveField(TEXT("Type")); } });
		Variants.Add({ TEXT("LifeRemaining 0"), [](const TSharedPtr<FJsonObject>&, const TSharedPtr<FJsonObject>& Data) { Data->SetNumberField(TEXT("LifeRemaining"), 0.0); } });
		Variants.Add({ TEXT("LifeRemaining negative"), [](const TSharedPtr<FJsonObject>&, const TSharedPtr<FJsonObject>& Data) { Data->SetNumberField(TEXT("LifeRemaining"), -5.0); } });
		Variants.Add({ TEXT("LifeRemaining 86401"), [](const TSharedPtr<FJsonObject>&, const TSharedPtr<FJsonObject>& Data) { Data->SetNumberField(TEXT("LifeRemaining"), 86401.0); } });
		Variants.Add({ TEXT("unknown class"), [](const TSharedPtr<FJsonObject>& Entry, const TSharedPtr<FJsonObject>&) { Entry->SetStringField(TEXT("Class"), TEXT("/Script/Spooky_Spores.NoSuchDropClass")); } });
		// The sentinel value of the enum (EResourceType_MAX, the 8th value that UHT adds) is not a resource: it is named the way the file names a
		// real type (the prefix is read from the pristine entry, a Wheat) and in the two other usual spellings, so that the refusal cannot come
		// from a spelling the parser would not recognise anyway.
		Variants.Add({ TEXT("Type is the enum sentinel with the file prefix"), [](const TSharedPtr<FJsonObject>&, const TSharedPtr<FJsonObject>& Data)
		{
			FString Current;
			Data->TryGetStringField(TEXT("Type"), Current);
			Data->SetStringField(TEXT("Type"), Current.LeftChop(5) + TEXT("EResourceType_MAX"));
		} });
		Variants.Add({ TEXT("Type is EResourceType_MAX"), [](const TSharedPtr<FJsonObject>&, const TSharedPtr<FJsonObject>& Data) { Data->SetStringField(TEXT("Type"), TEXT("EResourceType_MAX")); } });
		Variants.Add({ TEXT("Type is EResourceType::EResourceType_MAX"), [](const TSharedPtr<FJsonObject>&, const TSharedPtr<FJsonObject>& Data) { Data->SetStringField(TEXT("Type"), TEXT("EResourceType::EResourceType_MAX")); } });
		const int32 RejectedCount = Variants.Num();
		Variants.Add({ TEXT("Amount 1"), [](const TSharedPtr<FJsonObject>&, const TSharedPtr<FJsonObject>& Data) { Data->SetNumberField(TEXT("Amount"), 1.0); } });
		Variants.Add({ TEXT("Amount 10000"), [](const TSharedPtr<FJsonObject>&, const TSharedPtr<FJsonObject>& Data) { Data->SetNumberField(TEXT("Amount"), 10000.0); } });
		Variants.Add({ TEXT("LifeRemaining 86400"), [](const TSharedPtr<FJsonObject>&, const TSharedPtr<FJsonObject>& Data) { Data->SetNumberField(TEXT("LifeRemaining"), 86400.0); } });
		const int32 AcceptedCount = Variants.Num() - RejectedCount + 1; // plus the pristine entry

		bool bHadShape = false;
		const bool bEdited = EditSlot(Slot1, [&Variants, &bHadShape](const TSharedPtr<FJsonObject>& Root)
		{
			const TArray<TSharedPtr<FJsonValue>>* Dynamic = nullptr;
			if (!Root->TryGetArrayField(TEXT("Dynamic"), Dynamic) || Dynamic->Num() != 1) { return; }
			const TSharedPtr<FJsonObject> Template = (*Dynamic)[0]->AsObject();
			const TSharedPtr<FJsonObject>* TemplateData = nullptr;
			if (!Template.IsValid() || !Template->TryGetObjectField(TEXT("Data"), TemplateData)) { return; }
			bHadShape = true;
			TArray<TSharedPtr<FJsonValue>> List;
			List.Add((*Dynamic)[0]);
			for (const FDropVariant& Variant : Variants)
			{
				const TSharedPtr<FJsonObject> Entry = SaveTest::ShallowCopy(Template);
				const TSharedPtr<FJsonObject> Data = SaveTest::ShallowCopy(*TemplateData);
				Entry->SetObjectField(TEXT("Data"), Data);
				Variant.Apply(Entry, Data);
				List.Add(MakeShared<FJsonValueObject>(Entry));
			}
			Root->SetArrayField(TEXT("Dynamic"), List);
		});
		if (!bEdited || !TestTrue(TEXT("harness: the entry has the Data object of the spec"), bHadShape)) { return; }

		FSaveLoadReport Report;
		TestTrue(TEXT("LoadGame"), Env.Save->LoadGameWithReport(Slot1, Report));
		TestEqual(TEXT("DynamicRecreated (pristine + three boundaries)"), Report.DynamicRecreated, AcceptedCount);
		TestEqual(TEXT("DynamicRejected"), Report.DynamicRejected, RejectedCount);
		const TArray<AResourceDrop*> Live = LiveDrops();
		TestEqual(TEXT("no half-built drop is left in the world"), Live.Num(), AcceptedCount);
		TArray<int32> Amounts;
		bool bFoundLongLife = false;
		for (const AResourceDrop* Restored : Live)
		{
			Amounts.Add(Restored->GetAmount());
			bFoundLongLife = bFoundLongLife || (Restored->GetLifeSpan() > 86300.0f && Restored->GetLifeSpan() <= 86400.5f);
		}
		Amounts.Sort();
		TArray<FString> AmountText;
		for (const int32 Amount : Amounts)
		{
			AmountText.Add(FString::FromInt(Amount));
		}
		TestEqual(TEXT("the accepted drops are the pristine one and the boundaries"), FString::Join(AmountText, TEXT(",")), FString(TEXT("1,5,5,10000")));
		TestTrue(TEXT("LifeRemaining 86400 is applied"), bFoundLongLife);
	});

	// Every real resource type survives the file, for the inventory and for the drops: a type that the (de)serialisation of the enum would drop
	// or confuse shows up as a wrong total or a wrong "type:amount" pair. The amounts are distinct per type so that two swapped types cannot pass.
	// The harness line fails when a type is added to EResourceType: this list has to follow (the hole would otherwise go unnoticed).
	// Mutation: the type is written or read through its integer index of an older enum order, or one type is missing from the parser -> that type's
	//           total (or its drop pair) is wrong, red; the load does nothing -> every total is orig + 1 instead of orig, red.
	It("Criterion 10: every resource type round trips through the inventory and through a drop", [this]()
	{
		if (!RequireEnv() || !StartWorld()) { return; }
		const TArray<EResourceType> Types = {
			EResourceType::Seed, EResourceType::Wheat, EResourceType::Wood, EResourceType::Stone,
			EResourceType::Potion, EResourceType::Bone, EResourceType::Necrospore
		};
		const UEnum* TypeEnum = StaticEnum<EResourceType>();
		if (!TestNotNull(TEXT("harness: the enum is reflected"), TypeEnum)) { return; }
		TestEqual(TEXT("harness: the list covers every EResourceType value (update this test when a type is added)"), Types.Num(), TypeEnum->NumEnums() - 1);

		UBaseInventorySubsystem* Inventory = UseInventory(16);
		if (Inventory == nullptr) { return; }
		TArray<FString> Expected;
		for (int32 Index = 0; Index < Types.Num(); ++Index)
		{
			const int32 Amount = 10 + 3 * Index;
			TestTrue(FString::Printf(TEXT("harness: add %s"), *TypeName(Types[Index])), Inventory->TryAddResource(Types[Index], Amount));
			AResourceDrop* Drop = SpawnDrop(AResourceDrop::StaticClass(), Types[Index], 20 + Index, FTransform(FVector(200.0 * Index, 0.0, 50.0)));
			if (!TestNotNull(TEXT("harness: drop spawned"), Drop)) { return; }
			Expected.Add(FString::Printf(TEXT("%s:%d"), *TypeName(Types[Index]), 20 + Index));
		}
		Expected.Sort();
		TestTrue(TEXT("SaveGame returns true"), Env.Save->SaveGame(Slot1));

		// Change the inventory so that a load that does nothing cannot pass.
		for (const EResourceType Type : Types)
		{
			TestTrue(TEXT("harness: one more of each"), Inventory->TryAddResource(Type, 1));
		}
		FSaveLoadReport Report;
		TestTrue(TEXT("LoadGame"), Env.Save->LoadGameWithReport(Slot1, Report));
		TestEqual(TEXT("DynamicRecreated (one drop per type)"), Report.DynamicRecreated, Types.Num());
		TestEqual(TEXT("DynamicRejected"), Report.DynamicRejected, 0);
		for (int32 Index = 0; Index < Types.Num(); ++Index)
		{
			TestEqual(FString::Printf(TEXT("inventory total of %s"), *TypeName(Types[Index])), Inventory->GetResourceCount(Types[Index]), 10 + 3 * Index);
		}
		TArray<FString> Actual;
		for (const AResourceDrop* Drop : LiveDrops())
		{
			Actual.Add(FString::Printf(TEXT("%s:%d"), *TypeName(Drop->GetDropType()), Drop->GetAmount()));
		}
		Actual.Sort();
		TestEqual(TEXT("the drops keep their type and amount"), FString::Join(Actual, TEXT("|")), FString::Join(Expected, TEXT("|")));
	});

	// The enum sentinel (EResourceType_MAX) in an inventory entry must be ignored like any unknown type, never stored in a slot. Three spellings,
	// the first one built like the real entries (prefix read from a real Wheat entry). The control entries prove the load itself works.
	// Mutation: the type is parsed with a cast of GetValueByNameString without checking the sentinel -> a slot holds Amount > 0 with the invalid
	//           type 7, the "empty slot" lines turn red; an invalid entry aborts the section -> the Wheat control line turns red.
	It("Criterion 10: an inventory entry with the enum sentinel type is ignored", [this]()
	{
		if (!RequireEnv() || !StartWorld()) { return; }
		IgnoreLogs();
		UBaseInventorySubsystem* Inventory = UseInventory(10);
		if (Inventory == nullptr) { return; }
		TestTrue(TEXT("add Wheat"), Inventory->TryAddResource(EResourceType::Wheat, 1));
		TestTrue(TEXT("SaveGame returns true"), Env.Save->SaveGame(Slot1));

		FString WheatName;
		{
			const TSharedPtr<FJsonObject> Data = SaveTest::SectionData(Env.ReadJson(Slot1), TEXT("Inventory"));
			const TArray<TSharedPtr<FJsonValue>>* Entries = nullptr;
			if (!TestTrue(TEXT("harness: a real entry exists"), Data.IsValid() && Data->TryGetArrayField(TEXT("Slots"), Entries) && Entries->Num() == 1
				&& Entries->Last()->AsObject().IsValid() && Entries->Last()->AsObject()->TryGetStringField(TEXT("Type"), WheatName)
				&& WheatName.EndsWith(TEXT("Wheat")))) { return; }
		}
		const FString Prefix = WheatName.LeftChop(5);
		const TArray<FString> SentinelNames = { Prefix + TEXT("EResourceType_MAX"), TEXT("EResourceType_MAX"), TEXT("EResourceType::EResourceType_MAX") };
		const bool bEdited = EditSlot(Slot1, [&SentinelNames, &WheatName](const TSharedPtr<FJsonObject>& Root)
		{
			const TSharedPtr<FJsonObject> Data = SaveTest::SectionData(Root, TEXT("Inventory"));
			if (!Data.IsValid()) { return; }
			TArray<TSharedPtr<FJsonValue>> List;
			const auto AddEntry = [&List](int32 SlotIndex, const FString& Type, double Amount)
			{
				const TSharedPtr<FJsonObject> Entry = MakeShared<FJsonObject>();
				Entry->SetNumberField(TEXT("Slot"), SlotIndex);
				Entry->SetStringField(TEXT("Type"), Type);
				Entry->SetNumberField(TEXT("Amount"), Amount);
				List.Add(MakeShared<FJsonValueObject>(Entry));
			};
			AddEntry(0, WheatName, 10.0); // control: spelled exactly like a real entry
			for (int32 Index = 0; Index < SentinelNames.Num(); ++Index)
			{
				AddEntry(1 + Index, SentinelNames[Index], 3.0);
			}
			Data->SetArrayField(TEXT("Slots"), List);
		});
		if (!bEdited) { return; }

		Inventory->TryAddResource(EResourceType::Bone, 5); // must disappear: the section replaces the content
		FSaveLoadReport Report;
		TestTrue(TEXT("LoadGame"), Env.Save->LoadGameWithReport(Slot1, Report));
		TestEqual(TEXT("the section is accepted"), Report.Applied, 1);
		const TArray<FInventorySlot>& Now = Inventory->GetSlots();
		if (!TestEqual(TEXT("the slot count is unchanged"), Now.Num(), 10)) { return; }
		TestEqual(TEXT("control: the valid entry (slot 0) is applied"), Now[0].Amount, 10);
		TestTrue(TEXT("control: with its type"), Now[0].Type == EResourceType::Wheat);
		for (int32 Index = 0; Index < SentinelNames.Num(); ++Index)
		{
			TestEqual(FString::Printf(TEXT("the sentinel entry %d left its slot empty"), Index), Now[1 + Index].Amount, 0);
		}
		TestEqual(TEXT("Bone (previous content) is gone"), Inventory->GetResourceCount(EResourceType::Bone), 0);
	});

	// A restored drop is pickable at once (no PickupDelay), a fresh one is not: the control proves the delay exists in this world.
	// Mutation: the restored drop goes through the normal BeginPlay (delay armed) -> not collected, red (also the effect of a non deferred spawn);
	//           the delay is removed for every drop -> the control line turns red.
	It("Criterion 6: a restored drop can be picked up at once and a fresh one cannot", [this]()
	{
		if (!RequireEnv() || !StartWorld()) { return; }
		ServantFieldTest::SpawnPlayer(World, false, 0, 0);
		AActor* Pawn = UGameplayStatics::GetPlayerPawn(World, 0);
		UBaseInventorySubsystem* Inventory = World->GetSubsystem<UBaseInventorySubsystem>();
		// Item 8a: a player pickup lands in the first empty bar slot, so the credit is read on the player's stock (bar + inventory), not on the inventory.
		UHotbarSubsystem* Hotbar = World->GetSubsystem<UHotbarSubsystem>();
		if (!TestTrue(TEXT("harness: player pawn, inventory and hotbar"), Pawn != nullptr && Inventory != nullptr && Hotbar != nullptr)) { return; }
		Inventory->Configure(27, 64, TMap<EResourceType, int32>());

		AResourceDrop* Fresh = SpawnDrop(AResourceDrop::StaticClass(), EResourceType::Wheat, 4, FTransform(FVector(0.0, 0.0, 50.0)));
		if (!TestNotNull(TEXT("harness: fresh drop spawned"), Fresh)) { return; }
		SimulateOverlap(Fresh, Pawn);
		TestEqual(TEXT("control: a fresh drop is not collected before its PickupDelay"), Hotbar->GetPlayerResourceCount(EResourceType::Wheat), 0);
		TestTrue(TEXT("control: it is still there"), IsValid(Fresh));
		Fresh->Destroy();

		AResourceDrop* Saved = SpawnDrop(AResourceDrop::StaticClass(), EResourceType::Wheat, 4, FTransform(FVector(0.0, 0.0, 50.0)));
		if (!TestNotNull(TEXT("harness: drop to save spawned"), Saved)) { return; }
		TestTrue(TEXT("SaveGame returns true"), Env.Save->SaveGame(Slot1));
		TestTrue(TEXT("LoadGame"), Env.Save->LoadGame(Slot1));
		const TArray<AResourceDrop*> Live = LiveDrops();
		if (!TestEqual(TEXT("one live drop"), Live.Num(), 1)) { return; }
		const TWeakObjectPtr<AResourceDrop> Weak(Live[0]);
		SimulateOverlap(Live[0], Pawn); // no tick in between: the restored drop must not wait
		TestEqual(TEXT("the restored drop credited its 4 Wheat at once"), Hotbar->GetPlayerResourceCount(EResourceType::Wheat), 4);
		TestFalse(TEXT("and was destroyed by the pickup"), Weak.IsValid() && IsValid(Weak.Get()));
	});

	// A drop that a player waits on (pickup refused: the inventory was full) is subscribed to the inventory. A load restores the inventory, which
	// broadcasts; if that old drop were still alive it would pick itself up into the restored inventory and the file would recreate it: the
	// resources would exist twice. The pawn is player controlled for the drop (ServantFieldTest::SpawnPlayer gives it a player state).
	// The file is saved with an empty inventory and one drop (Wheat 4); then the live inventory is filled, the drop becomes pickable (PickupDelay
	// elapsed) and the pawn overlaps it: it waits. The load must leave Wheat in exactly one place.
	// Mutation: the old dynamic actors are destroyed after the keyed sections instead of before (the order in LoadGameWithReport) -> the waiting
	//           drop collects its 4 Wheat during the inventory restore and the file recreates it: Wheat is 4 and a drop exists, red;
	//           the load does not destroy the old drop at all -> two live drops, red; the load does not recreate the drop -> no live drop, red.
	It("Criterion 6: a load does not duplicate a drop that a player was waiting on", [this]()
	{
		if (!RequireEnv() || !StartWorld()) { return; }
		ServantFieldTest::SpawnPlayer(World, false, 0, 0);
		AActor* Pawn = UGameplayStatics::GetPlayerPawn(World, 0);
		UBaseInventorySubsystem* Inventory = UseInventory(1);
		if (!TestTrue(TEXT("harness: player pawn and inventory"), Pawn != nullptr && Inventory != nullptr)) { return; }
		// Item 8a: the player's pickup tries the hotbar first, so "no room" needs a full bar as well as a full inventory. The hotbar is not a save
		// participant of this harness (no GameInstance at world creation): the full bar survives the load, like the premise needs.
		if (!HotbarTest::FillBar(*this, World, EResourceType::Stone)) { return; }

		AResourceDrop* Drop = SpawnDrop(AResourceDrop::StaticClass(), EResourceType::Wheat, 4, FTransform(FVector(0.0, 0.0, 50.0)));
		if (!TestNotNull(TEXT("harness: drop spawned"), Drop)) { return; }
		TestTrue(TEXT("SaveGame returns true (empty inventory, one drop)"), Env.Save->SaveGame(Slot1));

		// The live inventory is now full, so the drop cannot be collected
		TestTrue(TEXT("harness: the only slot is filled with Bone"), Inventory->TryAddResource(EResourceType::Bone, 64));
		ServantFieldTest::TickFor(*Wrapper, 1.0); // PickupDelay (0.5 s) elapses: the drop can be picked up
		SimulateOverlap(Drop, Pawn);
		TestEqual(TEXT("control: the drop was refused for lack of room, nothing credited"), Inventory->GetResourceCount(EResourceType::Wheat), 0);
		TestTrue(TEXT("control: the waiting drop is still there"), IsValid(Drop));
		TestEqual(TEXT("control: the inventory still holds its Bone"), Inventory->GetResourceCount(EResourceType::Bone), 64);

		FSaveLoadReport Report;
		TestTrue(TEXT("LoadGame"), Env.Save->LoadGameWithReport(Slot1, Report));
		TestEqual(TEXT("the inventory is the saved empty one: no Bone"), Inventory->GetResourceCount(EResourceType::Bone), 0);
		TestEqual(TEXT("the waiting drop did not credit itself into the restored inventory"), Inventory->GetResourceCount(EResourceType::Wheat), 0);
		TestEqual(TEXT("one drop was recreated"), Report.DynamicRecreated, 1);
		const TArray<AResourceDrop*> Live = LiveDrops();
		if (TestEqual(TEXT("exactly one live drop (the old one is gone)"), Live.Num(), 1))
		{
			TestEqual(TEXT("the recreated drop holds the 4 Wheat"), Live[0]->GetAmount(), 4);
			TestTrue(TEXT("and is a Wheat drop"), Live[0]->GetDropType() == EResourceType::Wheat);
		}
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// C6: physics (a drop with an engine sphere mesh; needs the physics scene of the test world)
	// ------------------------------------------------------------------------------------------------------------------------------

	// One save holds a landed drop and an airborne drop. Control: a fresh drop of the same class pops upward after spawn, so a missing impulse
	// is observable. The restored landed drop must not move (its physics is off and no pop is replayed), the restored airborne drop must have
	// physics, no sideways velocity and no upward velocity, and must fall.
	// Mutation: bRestoredFromSave is ignored by BeginPlay -> the pop is replayed: the airborne drop has sideways / upward velocity and the
	//           landed drop jumps away from its pose, red; the landed flag is not restored -> the landed drop is simulating and falls, red;
	//           the airborne drop is frozen in the air -> IsSimulatingPhysics is false and it does not fall, red;
	//           the pose of the landed drop is recomputed or snapped -> its location line turns red.
	It("Criterion 6: a landed drop is restored at rest on its exact pose and an airborne drop falls without any impulse", [this]()
	{
		if (!RequireEnv() || !StartWorld()) { return; }
		UClass* const MeshDropClass = ASaveTestMeshDrop::StaticClass();
		AActor* Ground = World->SpawnActor<ASaveTestPlainActor>(ASaveTestPlainActor::StaticClass(), FTransform(FVector(0.0, 0.0, -100000.0)));
		AResourceDrop* Landed = SpawnDrop(MeshDropClass, EResourceType::Wheat, 3, FTransform(FRotator(5.0, 33.0, -12.0), FVector(123.456, -78.9, 1500.25)));
		AResourceDrop* Aerial = SpawnDrop(MeshDropClass, EResourceType::Seed, 2, FTransform(FRotator::ZeroRotator, FVector(1000.0, 0.0, 2000.0)));
		if (!TestTrue(TEXT("harness: ground and drops spawned"), Ground != nullptr && Landed != nullptr && Aerial != nullptr)) { return; }

		UStaticMeshComponent* LandedMesh = ReadDropMesh(Landed);
		if (!TestNotNull(TEXT("harness: the landed drop's mesh component"), LandedMesh)) { return; }
		FHitResult Hit;
		Hit.bBlockingHit = true;
		Hit.Normal = FVector::UpVector;
		Hit.ImpactNormal = FVector::UpVector;
		Hit.Location = Landed->GetActorLocation();
		Hit.ImpactPoint = Landed->GetActorLocation();
		LandedMesh->OnComponentHit.Broadcast(LandedMesh, Ground, nullptr, FVector::ZeroVector, Hit);
		if (!TestTrue(TEXT("harness: a simulated upward hit lands the drop (OnMeshHit bound to OnComponentHit?)"), Landed->HasLanded())) { return; }
		TestFalse(TEXT("harness: the airborne drop has not landed"), Aerial->HasLanded());
		const FVector LandedLocation = Landed->GetActorLocation();
		const FRotator LandedRotation = Landed->GetActorRotation();
		const FVector AerialLocation = Aerial->GetActorLocation();
		TestTrue(TEXT("SaveGame returns true"), Env.Save->SaveGame(Slot1));

		FSaveLoadReport Report;
		TestTrue(TEXT("LoadGame"), Env.Save->LoadGameWithReport(Slot1, Report));
		TestEqual(TEXT("DynamicRecreated"), Report.DynamicRecreated, 2);
		AResourceDrop* RestoredLanded = nullptr;
		AResourceDrop* RestoredAerial = nullptr;
		for (AResourceDrop* Drop : LiveDrops())
		{
			(Drop->GetAmount() == 3 ? RestoredLanded : RestoredAerial) = Drop;
		}
		if (!TestTrue(TEXT("both drops were recreated"), RestoredLanded != nullptr && RestoredAerial != nullptr && RestoredLanded != RestoredAerial)) { return; }
		TestTrue(TEXT("landed: same class"), RestoredLanded->GetClass() == MeshDropClass);
		TestTrue(TEXT("landed: type"), RestoredLanded->GetDropType() == EResourceType::Wheat);
		TestTrue(TEXT("aerial: type"), RestoredAerial->GetDropType() == EResourceType::Seed);
		TestEqual(TEXT("aerial: amount"), RestoredAerial->GetAmount(), 2);
		TestTrue(TEXT("landed: HasLanded is restored"), RestoredLanded->HasLanded());
		TestFalse(TEXT("aerial: HasLanded stays false"), RestoredAerial->HasLanded());
		TestTrue(TEXT("landed: exact location right after the load"), RestoredLanded->GetActorLocation().Equals(LandedLocation, 0.01));
		TestTrue(TEXT("landed: exact rotation (slope kept)"), RestoredLanded->GetActorRotation().Equals(LandedRotation, 0.01));
		TestTrue(TEXT("aerial: saved location"), RestoredAerial->GetActorLocation().Equals(AerialLocation, 0.01));

		// A fresh drop of the same class: its pop must be visible, or the "no impulse" lines below would be vacuous.
		AResourceDrop* Control = SpawnDrop(MeshDropClass, EResourceType::Wood, 1, FTransform(FVector(0.0, 4000.0, 2000.0)));
		if (!TestNotNull(TEXT("harness: control drop spawned"), Control)) { return; }
		ServantFieldTest::TickFor(*Wrapper, 0.1);

		UStaticMeshComponent* ControlMesh = ReadDropMesh(Control);
		UStaticMeshComponent* LandedRestoredMesh = ReadDropMesh(RestoredLanded);
		UStaticMeshComponent* AerialRestoredMesh = ReadDropMesh(RestoredAerial);
		if (!TestTrue(TEXT("harness: the three meshes are readable"), ControlMesh && LandedRestoredMesh && AerialRestoredMesh)) { return; }
		if (!TestTrue(TEXT("harness: a fresh drop simulates physics in the test world"), ControlMesh->IsSimulatingPhysics())) { return; }
		const FVector ControlVelocity = ControlMesh->GetPhysicsLinearVelocity();
		if (!TestTrue(FString::Printf(TEXT("harness: a fresh drop pops upward (Z velocity %f)"), ControlVelocity.Z), ControlVelocity.Z > 50.0)) { return; }

		TestFalse(TEXT("landed: physics is off"), LandedRestoredMesh->IsSimulatingPhysics());
		TestTrue(TEXT("landed: did not move (no jump)"), RestoredLanded->GetActorLocation().Equals(LandedLocation, 0.01));
		TestTrue(TEXT("aerial: physics is on (it must fall)"), AerialRestoredMesh->IsSimulatingPhysics());
		const FVector AerialVelocity = AerialRestoredMesh->GetPhysicsLinearVelocity();
		TestTrue(FString::Printf(TEXT("aerial: no sideways velocity (%f %f)"), AerialVelocity.X, AerialVelocity.Y), FMath::Abs(AerialVelocity.X) < 5.0 && FMath::Abs(AerialVelocity.Y) < 5.0);
		TestTrue(FString::Printf(TEXT("aerial: no upward velocity (Z %f)"), AerialVelocity.Z), AerialVelocity.Z <= 1.0);

		ServantFieldTest::TickFor(*Wrapper, 0.4);
		TestTrue(TEXT("landed: still exactly on its pose after 0.5 s"), RestoredLanded->GetActorLocation().Equals(LandedLocation, 0.01));
		TestTrue(FString::Printf(TEXT("aerial: it fell (Z %f from %f)"), RestoredAerial->GetActorLocation().Z, AerialLocation.Z), RestoredAerial->GetActorLocation().Z < AerialLocation.Z - 10.0);
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
