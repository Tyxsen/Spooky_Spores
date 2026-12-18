// Automation Spec for block 6 of docs/specs/save-5b2.md (removed at merge): the slot header (Wave, Servants, PlayTime) and the completeness of the
// Auto slot. Criterion C12. Written from the spec and the public headers only: no .cpp of Source/ was read.
//
// World: SaveSpec::FFixture (real USaveSubsystem on a temporary folder: the real wave autosave writes its Auto slot THERE, and the real Auto.json of
// the developer is guarded). The "real world" of the spec: the REAL actors (player pawn, servants, field, cauldron, grabbable, wave spawner) and the
// real wave autosave. The three world subsystems that are participants (servant registry, inventory, harvested nodes) cannot register themselves in
// Initialize in this harness (the world creates its GameInstance afterwards): they are registered by hand, so these tests prove that each
// participant writes under the key of the spec, not that it registers in Initialize (PIE test of Timeo).
// The slot panel is the test subclass UTestSaveSlotsPanel (the Blueprint events are intercepted, no level is reloaded).
// Every test lists its mutation: the change of behaviour that must turn it red.
//
// Not covered here: the real WBP_SaveSlotRow (the only editor step of the block: it must show the three texts), the real Lvl_Principal.

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/SaveSpecHelpers.h"
#include "Tests/SaveSpecTestActors.h"
#include "Tests/FieldPlotTestHelpers.h"
#include "Tests/ServantFieldTestHelpers.h"
#include "AIController.h"
#include "Enemies/WaveSpawnerSubsystem.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameSave/SaveSlotNames.h"
#include "Inventory/BaseInventorySubsystem.h"
#include "Resources/Cauldron.h"
#include "Resources/FieldPlot.h"
#include "Resources/HarvestedNodesSubsystem.h"
#include "Save/SaveSubsystem.h"
#include "Servants/Servant.h"
#include "Servants/ServantSubsystem.h"
#include "Settings/SaveSlotsPanelWidget.h"
#include "UObject/StrongObjectPtr.h"

namespace SaveHeaderAutoSpecPrivate
{
	// The dash the panel shows for what it does not know (the same character as the date of an empty slot).
	FString DashString()
	{
		return FString::ChrN(1, TCHAR(0x2014));
	}
}

BEGIN_DEFINE_SPEC(FSaveHeaderAutoSpec, "SpookySpores.Save.HeaderAuto",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

	SaveSpec::FFixture Fx;
	TStrongObjectPtr<USaveTestParticipant> Demo;
	TStrongObjectPtr<UTestSaveSlotsPanel> Panel;

	bool Open();
	void IgnoreLogs();
	ATestSavePlayer* SpawnPlayer();
	AServant* SpawnServant(const TCHAR* Name, const FVector& Where);
	FString Metadata(const FString& Slot, const TCHAR* Key) const;
	FSaveSlotView ViewOf(FName Slot) const;
	bool MakePanel();

END_DEFINE_SPEC(FSaveHeaderAutoSpec)

bool FSaveHeaderAutoSpec::Open()
{
	return Fx.StartWorld(*this);
}

void FSaveHeaderAutoSpec::IgnoreLogs()
{
	AddExpectedMessage(TEXT(".*"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
}

ATestSavePlayer* FSaveHeaderAutoSpec::SpawnPlayer()
{
	FActorSpawnParameters Params;
	Params.Name = FName(TEXT("SavePawn"));
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ATestSavePlayer* Pawn = Fx.World->SpawnActor<ATestSavePlayer>(ATestSavePlayer::StaticClass(), FTransform(FVector(0.0, 0.0, 5000.0)), Params);
	if (Pawn != nullptr && Pawn->GetCharacterMovement() != nullptr)
	{
		Pawn->GetCharacterMovement()->SetComponentTickEnabled(false);
	}
	return Pawn;
}

AServant* FSaveHeaderAutoSpec::SpawnServant(const TCHAR* Name, const FVector& Where)
{
	return ServantFieldTest::SpawnServant(Fx.World, Name, Where);
}

FString FSaveHeaderAutoSpec::Metadata(const FString& Slot, const TCHAR* Key) const
{
	FSaveSlotHeader Header;
	if (!Fx.Env.Save->ReadSlotHeader(Slot, Header))
	{
		return TEXT("<header unreadable>");
	}
	const FString* Text = Header.Metadata.Find(FName(Key));
	return Text != nullptr ? *Text : FString(TEXT("<absent>"));
}

bool FSaveHeaderAutoSpec::MakePanel()
{
	UWaveSpawnerSubsystem* Registry = Fx.World->GetSubsystem<UWaveSpawnerSubsystem>();
	Panel.Reset(NewObject<UTestSaveSlotsPanel>(Fx.Env.GameInstance.Get(), UTestSaveSlotsPanel::StaticClass(), NAME_None, RF_Transient));
	if (!TestTrue(TEXT("harness: the wave registry and the panel exist"), Registry != nullptr && Panel.IsValid())) { return false; }
	Panel->SetupForTest(Fx.Env.Save, Registry);
	Panel->Refresh();
	return true;
}

FSaveSlotView FSaveHeaderAutoSpec::ViewOf(FName Slot) const
{
	for (const FSaveSlotView& View : Panel->GetSlotViews())
	{
		if (View.SlotName == Slot) { return View; }
	}
	return FSaveSlotView();
}

void FSaveHeaderAutoSpec::Define()
{
	using namespace SaveHeaderAutoSpecPrivate;

	BeforeEach([this]()
	{
		Demo.Reset();
		Panel.Reset();
		Fx.Begin();
	});

	AfterEach([this]()
	{
		Panel.Reset();
		Demo.Reset();
		Fx.End(*this);
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// C12: the Auto slot is complete
	// ------------------------------------------------------------------------------------------------------------------------------

	// The regression guard of the spec ("Auto written after a wave contains every family"): a real wave is cleared, the real autosave writes Auto,
	// and the file holds the player, the servant counter, the inventory, the harvested nodes, one of each placed family and the servant as a
	// dynamic actor. The keys are the ones of the spec.
	// Mutation: any of the eight participants is not registered or writes under another key -> its line turns red (this is exactly the "Auto loads
	//           a partial state" defect); the servant is not a dynamic actor -> the dynamic count turns red; the autosave runs before the wave is
	//           cleared -> no Auto at all, red.
	It("C12 the Auto slot written after a cleared wave holds every family of the spec", [this]()
	{
		if (!Open()) { return; }
		IgnoreLogs();
		ATestSavePlayer* Pawn = SpawnPlayer();
		UServantSubsystem* Servants = Fx.World->GetSubsystem<UServantSubsystem>();
		UBaseInventorySubsystem* Inventory = Fx.World->GetSubsystem<UBaseInventorySubsystem>();
		UHarvestedNodesSubsystem* Nodes = Fx.World->GetSubsystem<UHarvestedNodesSubsystem>();
		if (!TestTrue(TEXT("harness: the pawn and the three world participants exist"), Pawn != nullptr && Servants != nullptr && Inventory != nullptr && Nodes != nullptr)) { return; }
		TestTrue(TEXT("harness: the servant registry registers"), Fx.RegisterByHand(Servants));
		TestTrue(TEXT("harness: the inventory registers"), Fx.RegisterByHand(Inventory));
		TestTrue(TEXT("harness: the nodes registry registers"), Fx.RegisterByHand(Nodes));
		AServant* Servant = SpawnServant(TEXT("Srv1"), FVector(100.0, 0.0, 5000.0));
		AFieldPlot* Field = FieldPlotTest::SpawnField(Fx.World, TEXT("FieldE"), FVector(0.0, 0.0, 0.0), EFieldState::Empty);
		FActorSpawnParameters Params;
		Params.Name = FName(TEXT("Cauldron1"));
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		ACauldron* Cauldron = Fx.World->SpawnActor<ACauldron>(ACauldron::StaticClass(), FTransform(FVector(0.0, 500.0, 0.0)), Params);
		if (Cauldron != nullptr) { EnemyTest::WriteBool(Cauldron, TEXT("bShowDebug"), false); }
		Params.Name = FName(TEXT("GrabA"));
		ATestSaveGrabbable* Grabbable = Fx.World->SpawnActor<ATestSaveGrabbable>(ATestSaveGrabbable::StaticClass(), FTransform(FVector(0.0, 900.0, 5000.0)), Params);
		AEnemyWaveSpawner* Spawner = SaveSpec::SpawnSpawner(Fx.World, 2, 12.0);
		if (!TestTrue(TEXT("harness: a servant a field a cauldron a grabbable and a spawner"),
			Servant != nullptr && Field != nullptr && Cauldron != nullptr && Grabbable != nullptr && Spawner != nullptr)) { return; }

		TestFalse(TEXT("harness: no Auto file before the wave"), Fx.Env.Save->DoesSlotExist(SaveSlotNames::Auto.ToString()));
		Spawner->StartWaves();
		SaveUITest::DestroySoldiers(Fx.World);
		Fx.Tick(1.0);
		if (!TestTrue(TEXT("the wave autosave wrote Auto"), Fx.Env.Save->DoesSlotExist(SaveSlotNames::Auto.ToString()))) { return; }

		const TSharedPtr<FJsonObject> Root = Fx.Env.ReadJson(SaveSlotNames::Auto.ToString());
		const TArray<FString> Keys = SaveSpec::SectionKeys(Root);
		const auto HasKey = [&Keys](const FString& Key) { return Keys.Contains(Key); };
		TestTrue(TEXT("key Player"), HasKey(TEXT("Player")));
		TestTrue(TEXT("key Servants"), HasKey(TEXT("Servants")));
		TestTrue(TEXT("key Inventory"), HasKey(TEXT("Inventory")));
		TestTrue(TEXT("key HarvestedNodes"), HasKey(TEXT("HarvestedNodes")));
		TestTrue(TEXT("a WaveSpawner.* key"), HasKey(Spawner->GetSaveKey().ToString()) && Spawner->GetSaveKey().ToString().StartsWith(TEXT("WaveSpawner.")));
		TestTrue(TEXT("a Field.* key"), HasKey(Field->GetSaveKey().ToString()) && Field->GetSaveKey().ToString().StartsWith(TEXT("Field.")));
		TestTrue(TEXT("a Cauldron.* key"), HasKey(Cauldron->GetSaveKey().ToString()) && Cauldron->GetSaveKey().ToString().StartsWith(TEXT("Cauldron.")));
		TestTrue(TEXT("a Grabbable.* key"), HasKey(Grabbable->GetSaveKey().ToString()) && Grabbable->GetSaveKey().ToString().StartsWith(TEXT("Grabbable.")));
		TestEqual(TEXT("the servant is a dynamic actor of the file"), SaveTest::DynamicCount(Root), 1);
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// C12: the header
	// ------------------------------------------------------------------------------------------------------------------------------

	// The player's time is loaded (3720.2 s) so that the three header values are all known: 5 s pass, then two of the four waves are cleared
	// (the second one 3.2 s later) and the slot is saved: Wave 2/4, Servants 2, PlayTime 3720.2 + 8.2 = 3728.4 s = 1:02:08. The header is read WITHOUT
	// reading the slot (the fake participant counts its ReadSave calls), and the slot panel shows the three texts instead of a dash. An empty slot
	// shows the dash everywhere (it gives the dash character of the panel).
	// Mutation: a value is missing from the header -> its line (and the panel line) turns red; the wave count is index instead of index + 1
	//           ("1/4") or the total is wrong -> the Wave line turns red; the servant count is the highest number or the counter -> red;
	//           the play time is not the total time -> red; ReadSlotHeader calls ReadSave -> the call count changes, red; the panel does not
	//           pick the new keys up -> a dash is shown, red.
	It("C12 the header gives Wave Servants and PlayTime without reading the slot and the panel shows them", [this]()
	{
		if (!Open()) { return; }
		IgnoreLogs();
		Demo.Reset(NewObject<USaveTestParticipant>(GetTransientPackage()));
		Demo->Key = FName(TEXT("Demo"));
		TestTrue(TEXT("harness: the fake participant registers"), Fx.Env.Save->RegisterParticipant(Demo.Get()));
		ATestSavePlayer* Pawn = SpawnPlayer();
		if (!TestNotNull(TEXT("harness: pawn"), Pawn)) { return; }
		Fx.Tick(2.0);
		TestTrue(TEXT("SaveGame returns true"), Fx.Env.Save->SaveGame(SaveSlotNames::Manual3.ToString()));
		FSaveLoadReport Seed;
		const bool bSeeded = Fx.LoadForged(*this, SaveSlotNames::Manual3.ToString(), Fx.Env.ReadJson(SaveSlotNames::Manual3.ToString()),
			[](const TSharedPtr<FJsonObject>& Root)
			{
				const TSharedPtr<FJsonObject> Data = SaveTest::SectionData(Root, TEXT("Player"));
				if (Data.IsValid()) { Data->SetNumberField(TEXT("PlayTime"), 3720.2); }
			}, Seed);
		if (!TestTrue(TEXT("harness: the play time is loaded"), bSeeded && Seed.Refused == 0)) { return; }
		Fx.Tick(5.0);

		UServantSubsystem* Servants = Fx.World->GetSubsystem<UServantSubsystem>();
		if (!TestNotNull(TEXT("harness: the servant registry"), Servants)) { return; }
		TestTrue(TEXT("harness: the servant registry registers"), Fx.RegisterByHand(Servants));
		AServant* First = SpawnServant(TEXT("Srv1"), FVector(100.0, 0.0, 5000.0));
		AServant* Second = SpawnServant(TEXT("Srv2"), FVector(300.0, 0.0, 5000.0));
		AEnemyWaveSpawner* Spawner = SaveSpec::SpawnSpawner(Fx.World, 4, 3.0);
		if (!TestTrue(TEXT("harness: two servants and a spawner"), First != nullptr && Second != nullptr && Spawner != nullptr)) { return; }
		Spawner->StartWaves();
		SaveUITest::DestroySoldiers(Fx.World);
		Fx.Tick(3.2);
		if (!TestTrue(TEXT("harness: wave 1 started and is in progress"), Spawner->IsWaveActive() && Spawner->GetWaveIndex() == 1)) { return; }
		SaveUITest::DestroySoldiers(Fx.World);
		if (!TestTrue(TEXT("harness: two waves cleared, waiting"), !Spawner->IsWaveActive() && Spawner->GetWaveIndex() == 1)) { return; }

		TestTrue(TEXT("SaveGame returns true"), Fx.Env.Save->SaveGame(SaveSlotNames::Manual1.ToString()));
		const int32 ReadsBefore = Demo->ReadCalls;
		const FString Slot = SaveSlotNames::Manual1.ToString();
		TestEqual(TEXT("header Wave"), Metadata(Slot, TEXT("Wave")), FString(TEXT("2/4")));
		TestEqual(TEXT("header Servants"), Metadata(Slot, TEXT("Servants")), FString(TEXT("2")));
		TestEqual(TEXT("header PlayTime (H:MM:SS)"), Metadata(Slot, TEXT("PlayTime")), FString(TEXT("1:02:08")));
		TestEqual(TEXT("the header was read without calling ReadSave"), Demo->ReadCalls, ReadsBefore);

		if (!MakePanel()) { return; }
		const FSaveSlotView Row = ViewOf(SaveSlotNames::Manual1);
		const FSaveSlotView Empty = ViewOf(SaveSlotNames::Manual2);
		if (!TestTrue(TEXT("harness: the panel has both rows"), Row.SlotName == SaveSlotNames::Manual1 && Empty.SlotName == SaveSlotNames::Manual2)) { return; }
		TestEqual(TEXT("harness: an empty slot shows the dash"), Empty.WaveText.ToString(), DashString());
		TestEqual(TEXT("panel: Wave"), Row.WaveText.ToString(), FString(TEXT("2/4")));
		TestEqual(TEXT("panel: Servants"), Row.ServantsText.ToString(), FString(TEXT("2")));
		TestEqual(TEXT("panel: PlayTime"), Row.PlayTimeText.ToString(), FString(TEXT("1:02:08")));
		TestTrue(TEXT("panel: none of the three is a dash"),
			Row.WaveText.ToString() != DashString() && Row.ServantsText.ToString() != DashString() && Row.PlayTimeText.ToString() != DashString());
		TestEqual(TEXT("the panel did not read the slot either"), Demo->ReadCalls, ReadsBefore);
	});

	// A world without a wave spawner: the Wave key stays absent (no invented "0/0") and the panel shows the dash for it only. Servants and PlayTime
	// are there. The play time of a world that did not load anything is the world time: only its format is asserted.
	// Mutation: Wave is written as "0/0" or an empty string by something other than a spawner -> the absent line turns red; the panel shows a dash
	//           for Servants or PlayTime when only Wave is missing -> red.
	It("C12 a world without a wave spawner leaves the Wave key absent and the panel shows a dash for it only", [this]()
	{
		if (!Open()) { return; }
		IgnoreLogs();
		ATestSavePlayer* Pawn = SpawnPlayer();
		UServantSubsystem* Servants = Fx.World->GetSubsystem<UServantSubsystem>();
		if (!TestTrue(TEXT("harness: pawn and servant registry"), Pawn != nullptr && Servants != nullptr)) { return; }
		TestTrue(TEXT("harness: the servant registry registers"), Fx.RegisterByHand(Servants));
		TestNotNull(TEXT("harness: a servant"), SpawnServant(TEXT("Srv1"), FVector(100.0, 0.0, 5000.0)));
		Fx.Tick(3.0);
		const FString Slot = SaveSlotNames::Manual1.ToString();
		TestTrue(TEXT("SaveGame returns true"), Fx.Env.Save->SaveGame(Slot));

		FSaveSlotHeader Header;
		if (!TestTrue(TEXT("ReadSlotHeader"), Fx.Env.Save->ReadSlotHeader(Slot, Header))) { return; }
		TestFalse(TEXT("no Wave key without a spawner"), Header.Metadata.Contains(FName(TEXT("Wave"))));
		TestEqual(TEXT("Servants is there"), Metadata(Slot, TEXT("Servants")), FString(TEXT("1")));
		const FString PlayTime = Metadata(Slot, TEXT("PlayTime"));
		TestTrue(FString::Printf(TEXT("PlayTime is H:MM:SS (got %s)"), *PlayTime),
			PlayTime.Len() >= 7 && PlayTime.Mid(PlayTime.Len() - 6, 1) == TEXT(":") && PlayTime.Mid(PlayTime.Len() - 3, 1) == TEXT(":"));

		if (!MakePanel()) { return; }
		const FSaveSlotView Row = ViewOf(SaveSlotNames::Manual1);
		TestEqual(TEXT("panel: Wave is a dash"), Row.WaveText.ToString(), DashString());
		TestTrue(TEXT("panel: Servants is not a dash"), Row.ServantsText.ToString() == TEXT("1"));
		TestTrue(TEXT("panel: PlayTime is the header text"), Row.PlayTimeText.ToString() == PlayTime);
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
