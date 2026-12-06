// Independent acceptance Spec for the save UI (docs/specs/save-ui.md, criteria C2 C3 C5 C7 plus the unreadable-slot part of C4).
// Written from the spec and the public headers only: the implementation and the implementer's own Specs were not read.
// Complements, does not copy, SaveSlotsWidgetSpec / WaveAutosaveSpec: it targets the rules that are the easiest to break silently.
//
// World: FTestWorldWrapper (Game world, its GameInstance owns the real USaveSubsystem). The save folder of that subsystem is redirected to a
// temporary folder in BeforeEach (SaveIsolation, also guards the developer's real Auto.json). A fake participant ("Demo", one Int) makes the
// content of a slot observable: WriteCalls counts the saves, the Int in the file tells which save wrote it.
// Panel: USaveAcceptancePanel (Tests/SaveUiAcceptanceHelpers.h) is hosted as the "Settings" entry of an ATestUIPlayerController (bPausesGame),
// so the real controller drives open/close. Waves: a real AEnemyWaveSpawner with ATestEnemySoldier (modelled on EnemyWaveSpawnerSpec).
// Time advances only through TickTestWorld; the autosave runs at the first tick after the broadcast: SetTimerForNextTick queues the timer as
// active for the current time (TimerManager.GuaranteeEngineTickDelay is 0 by default, see InternalSetTimerForNextTick), and the kill happens
// between two ticks, so "next frame" is asserted as "not during the broadcast, written after exactly one tick".
// Every test lists its mutation.

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/SaveUiAcceptanceHelpers.h"
#include "Tests/SaveIsolationHelpers.h"
#include "Tests/SaveTestParticipants.h"
#include "Tests/PlayerUITestHelpers.h"
#include "Tests/EnemyTestHelpers.h"
#include "Tests/EnemyTestActors.h"
#include "Core/Controller/Spooky_SporesPlayerController.h"
#include "Enemies/EnemySoldier.h"
#include "Enemies/EnemyWaveSpawner.h"
#include "Enemies/WaveSpawnerSubsystem.h"
#include "GameSave/SaveSlotNames.h"
#include "Save/SaveSubsystem.h"
#include "Settings/SaveSlotsPanelWidget.h"
#include "UI/UIWidgetEntry.h"
#include "Dom/JsonObject.h"
#include "EngineUtils.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Misc/FileHelper.h"
#include "Templates/Function.h"
#include "Tests/AutomationCommon.h"
#include "UObject/StrongObjectPtr.h"

using SaveUiAcceptance::EPanelEventKind;

BEGIN_DEFINE_SPEC(FSaveUiAcceptanceSpec, "SpookySpores.SaveUi.Acceptance",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

	static constexpr float TickStep = 0.05f;

	const FName SettingsId = FName(TEXT("Settings"));
	const FName Auto = SaveSlotNames::Auto;
	const FName Manual1 = SaveSlotNames::Manual1;
	const FName Manual2 = SaveSlotNames::Manual2;
	const FName Manual3 = SaveSlotNames::Manual3;

	TUniquePtr<FTestWorldWrapper> Wrapper;
	UWorld* World = nullptr;
	bool bWorldReady = false;
	USaveSubsystem* Save = nullptr;
	SaveIsolation::FTempSaveFolder TempSaves;
	SaveIsolation::FRealSlotGuard RealAutoGuard;
	TStrongObjectPtr<USaveTestParticipant> Participant;
	ATestUIPlayerController* Controller = nullptr;
	USaveAcceptancePanel* Panel = nullptr;
	AEnemyWaveSpawner* Spawner = nullptr;

	bool RequireHarness();
	// Writes the slot through the save core with the participant's Int set to Value.
	bool WriteSlot(FName Slot, int32 Value);
	bool Exists(FName Slot) const { return TempSaves.SlotExists(Slot.ToString()); }
	TArray<uint8> ReadBytes(FName Slot) const;
	bool ReadInt(FName Slot, int32& OutValue) const;
	// Controller + panel hosted as the opened "Settings" entry (the menu is open, the game is "paused").
	bool MakePanel();
	bool MakeSpawner(int32 NumWaves, double Interval);
	// StartWaves and checks that a wave is really active (the precondition of every locked test).
	bool StartWave();
	TArray<AEnemySoldier*> Soldiers() const;
	void KillAllSoldiers();
	const FSaveSlotView* FindView(FName Slot) const;
	void TickFor(double Seconds);
	bool TickUntil(TFunctionRef<bool()> Condition, double MaxSeconds);

END_DEFINE_SPEC(FSaveUiAcceptanceSpec)

bool FSaveUiAcceptanceSpec::RequireHarness()
{
	if (!bWorldReady || Save == nullptr || !Participant.IsValid())
	{
		AddError(TEXT("Harness problem (test world, redirected save subsystem or fake participant unavailable): the assertions of this test did not run."));
		return false;
	}
	return true;
}

bool FSaveUiAcceptanceSpec::WriteSlot(FName Slot, int32 Value)
{
	Participant->IntValue = Value;
	return TestTrue(*FString::Printf(TEXT("harness: slot %s written"), *Slot.ToString()), Save->SaveGame(Slot.ToString()));
}

TArray<uint8> FSaveUiAcceptanceSpec::ReadBytes(FName Slot) const
{
	TArray<uint8> Bytes;
	SaveTest::ReadFileBytes(TempSaves.SlotPath(Slot.ToString()), Bytes);
	return Bytes;
}

bool FSaveUiAcceptanceSpec::ReadInt(FName Slot, int32& OutValue) const
{
	const TSharedPtr<FJsonObject> Root = SaveTest::ReadJsonFile(TempSaves.SlotPath(Slot.ToString()));
	const TSharedPtr<FJsonObject> Data = SaveTest::SectionData(Root, TEXT("Demo"));
	double Number = 0.0;
	if (!Data.IsValid() || !Data->TryGetNumberField(TEXT("Int"), Number))
	{
		return false;
	}
	OutValue = static_cast<int32>(Number);
	return true;
}

bool FSaveUiAcceptanceSpec::MakePanel()
{
	Controller = World->SpawnActorDeferred<ATestUIPlayerController>(
		ATestUIPlayerController::StaticClass(), FTransform::Identity, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!TestNotNull(TEXT("harness: controller spawned"), Controller)) { return false; }
	FUIWidgetEntry Entry;
	Entry.Id = SettingsId;
	Entry.WidgetClass = USaveAcceptancePanel::StaticClass();
	Entry.bPausesGame = true;
	Controller->SetEntries({ Entry });
	Controller->FinishSpawning(FTransform::Identity);

	Panel = Cast<USaveAcceptancePanel>(Controller->GetUIWidget(SettingsId));
	if (!TestNotNull(TEXT("harness: the controller created the panel for the Settings entry"), Panel)) { return false; }
	Panel->Watch(Controller, SettingsId);
	UWaveSpawnerSubsystem* WaveRegistry = World->GetSubsystem<UWaveSpawnerSubsystem>();
	if (!TestNotNull(TEXT("harness: the world has a wave spawner registry"), WaveRegistry)) { return false; }
	Panel->SetupForTest(Save, WaveRegistry);
	if (!TestTrue(TEXT("harness: the menu is opened"), Controller->OpenUI(SettingsId))) { return false; }
	Panel->Refresh();
	Panel->ClearRecords();
	return true;
}

bool FSaveUiAcceptanceSpec::MakeSpawner(int32 NumWaves, double Interval)
{
	FEnemyWaveEntry Wave;
	Wave.EnemyClass = ATestEnemySoldier::StaticClass();
	Wave.Count = 1;
	TArray<FEnemyWaveEntry> Waves;
	for (int32 Index = 0; Index < NumWaves; ++Index) { Waves.Add(Wave); }

	AEnemyPathSpline* Spline = EnemyTest::SpawnSpline(World, FVector(1000.0, 2000.0, 300.0), FVector(0.0, 1.0, 0.0), 100000.0);
	// Deferred spawn: the tunables are written by reflection before BeginPlay, where the spawner registers itself.
	Spawner = World->SpawnActorDeferred<AEnemyWaveSpawner>(AEnemyWaveSpawner::StaticClass(), FTransform::Identity, nullptr, nullptr,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!TestNotNull(TEXT("harness: spawner spawned"), Spawner)) { return false; }
	const bool bWritten = EnemyTest::WriteWaves(Spawner, Waves)
		&& EnemyTest::WriteNumber(Spawner, TEXT("WaveInterval"), Interval)
		&& EnemyTest::WriteNumber(Spawner, TEXT("SpawnStagger"), 1.0)
		&& EnemyTest::WriteBool(Spawner, TEXT("bAutoStart"), false)
		&& EnemyTest::WriteObject(Spawner, TEXT("PathSplineActor"), Spline);
	if (!TestTrue(TEXT("harness: spawner properties written by reflection"), bWritten)) { return false; }
	Spawner->FinishSpawning(FTransform::Identity);
	return true;
}

bool FSaveUiAcceptanceSpec::StartWave()
{
	Spawner->StartWaves();
	return TestTrue(TEXT("precondition: a wave is active"), Spawner->IsWaveActive());
}

TArray<AEnemySoldier*> FSaveUiAcceptanceSpec::Soldiers() const
{
	TArray<AEnemySoldier*> Result;
	for (TActorIterator<AEnemySoldier> It(World); It; ++It) { Result.Add(*It); }
	return Result;
}

void FSaveUiAcceptanceSpec::KillAllSoldiers()
{
	// Collected first: a death destroys the actor, which must not happen while iterating.
	for (AEnemySoldier* Soldier : Soldiers()) { EnemyTest::KillActor(Soldier); }
}

const FSaveSlotView* FSaveUiAcceptanceSpec::FindView(FName Slot) const
{
	for (const FSaveSlotView& View : Panel->GetSlotViews())
	{
		if (View.SlotName == Slot) { return &View; }
	}
	return nullptr;
}

void FSaveUiAcceptanceSpec::TickFor(double Seconds)
{
	const int32 Steps = FMath::Max(1, FMath::CeilToInt32(Seconds / TickStep - 0.001));
	for (int32 Index = 0; Index < Steps; ++Index) { Wrapper->TickTestWorld(TickStep); }
}

bool FSaveUiAcceptanceSpec::TickUntil(TFunctionRef<bool()> Condition, double MaxSeconds)
{
	const int32 MaxSteps = FMath::Max(1, FMath::CeilToInt32(MaxSeconds / TickStep));
	for (int32 Index = 0; Index < MaxSteps; ++Index)
	{
		if (Condition()) { return true; }
		Wrapper->TickTestWorld(TickStep);
	}
	return Condition();
}

void FSaveUiAcceptanceSpec::Define()
{
	BeforeEach([this]()
	{
		RealAutoGuard.Capture(TEXT("Auto"));
		Controller = nullptr;
		Panel = nullptr;
		Spawner = nullptr;
		Save = nullptr;
		Wrapper = MakeUnique<FTestWorldWrapper>();
		bWorldReady = Wrapper->CreateTestWorld(EWorldType::Game) && Wrapper->BeginPlayInTestWorld();
		World = Wrapper->GetTestWorld();
		if (!bWorldReady)
		{
			TArray<FString> Messages;
			Wrapper->AppendErrorMessages(Messages);
			for (const FString& Message : Messages) { AddError(FString::Printf(TEXT("FTestWorldWrapper: %s"), *Message)); }
			return;
		}
		const UGameInstance* GameInstance = World->GetGameInstance();
		Save = (GameInstance != nullptr) ? GameInstance->GetSubsystem<USaveSubsystem>() : nullptr;
		if (!TempSaves.Redirect(Save))
		{
			return; // RequireHarness reports it; nothing is written anywhere without a subsystem
		}
		Participant.Reset(NewObject<USaveTestParticipant>());
		Participant->Key = FName(TEXT("Demo"));
		Save->RegisterParticipant(Participant.Get());
	});

	AfterEach([this]()
	{
		Panel = nullptr;
		Controller = nullptr;
		Spawner = nullptr;
		if (Save != nullptr && Participant.IsValid()) { Save->UnregisterParticipant(Participant.Get()); }
		Participant.Reset();
		Save = nullptr;
		Wrapper.Reset();
		World = nullptr;
		bWorldReady = false;
		RealAutoGuard.Verify(*this);
		TempSaves.Cleanup();
	});

	Describe("C2 write lock during a wave", [this]()
	{
		// Mutation: the lock is only a greying of the views (bCanSave) and RequestAction/ConfirmPending do not re-check the wave -> the forced
		//           Create/Overwrite writes the file, red. Mutation: the logic reads a lock cached at the last Refresh -> the wave started after
		//           the Refresh is ignored, red (no Refresh happens between StartWave and the forced actions on purpose).
		It("C2: Create and Overwrite forced during a wave are refused with LockedByWave and touch no file", [this]()
		{
			if (!RequireHarness()) { return; }
			if (!WriteSlot(Manual2, 1) || !MakePanel() || !MakeSpawner(2, 100.0)) { return; }
			const TArray<uint8> Before = ReadBytes(Manual2);
			const int32 WritesBefore = Participant->WriteCalls;
			Participant->IntValue = 2;
			if (!StartWave()) { return; }

			Panel->RequestAction(ESaveSlotAction::Save, Manual1); // empty slot: Create
			TestTrue(TEXT("C2: Create on an empty slot answers LockedByWave"), Panel->HasStatus(ESaveStatus::LockedByWave, Manual1));
			TestFalse(TEXT("C2: no Manual1 file was created"), Exists(Manual1));
			TestFalse(TEXT("C2: a refused Create leaves nothing pending"), Panel->HasPendingConfirmation());

			Panel->RequestAction(ESaveSlotAction::Save, Manual2); // occupied slot: Overwrite
			TestTrue(TEXT("C2: Overwrite answers LockedByWave"), Panel->HasStatus(ESaveStatus::LockedByWave, Manual2));
			TestFalse(TEXT("C2: a refused Overwrite asks for no confirmation"), Panel->HasPendingConfirmation());
			Panel->ConfirmPending(); // must be a no-op: nothing may be pending
			TestTrue(TEXT("C2: Manual2 is byte for byte unchanged"), ReadBytes(Manual2) == Before);
			TestEqual(TEXT("C2: the save core was not asked to write"), Participant->WriteCalls, WritesBefore);
			TestFalse(TEXT("C2: no Saved status was announced"), Panel->HasAnyStatus(ESaveStatus::Saved));

			Panel->Refresh();
			const FSaveSlotView* View2 = FindView(Manual2);
			const FSaveSlotView* View1 = FindView(Manual1);
			if (!TestTrue(TEXT("harness: views of Manual1 and Manual2 exist"), View1 != nullptr && View2 != nullptr)) { return; }
			TestTrue(TEXT("C2: IsWriteLocked during the wave"), Panel->IsWriteLocked());
			TestFalse(TEXT("C2: occupied slot, Overwrite greyed"), View2->bCanSave);
			TestTrue(TEXT("C2: occupied slot, Delete stays active"), View2->bCanDelete);
			TestTrue(TEXT("C2: occupied slot, Load stays active"), View2->bCanLoad);
			TestFalse(TEXT("C2: empty slot, Create greyed"), View1->bCanSave);
		});

		// Mutation: the lock is applied to every action (Delete or Load refused in a wave) -> red.
		It("C2: Delete and Load stay permitted during a wave", [this]()
		{
			if (!RequireHarness()) { return; }
			if (!WriteSlot(Manual2, 1) || !WriteSlot(Manual3, 1) || !MakePanel() || !MakeSpawner(2, 100.0) || !StartWave()) { return; }

			Panel->RequestAction(ESaveSlotAction::Delete, Manual2);
			TestTrue(TEXT("C2: Delete asks for its confirmation in a wave"), Panel->HasPendingConfirmation());
			Panel->ConfirmPending();
			TestFalse(TEXT("C2: Manual2 was deleted during the wave"), Exists(Manual2));
			TestTrue(TEXT("C2: status Deleted"), Panel->HasStatus(ESaveStatus::Deleted, Manual2));

			Panel->RequestAction(ESaveSlotAction::Load, Manual3);
			TestTrue(TEXT("C2: Load asks for its confirmation in a wave"), Panel->HasPendingConfirmation());
			Panel->ConfirmPending();
			if (!TestEqual(TEXT("C2: Load went through during the wave"), Panel->LoadCalls.Num(), 1)) { return; }
			TestEqual(TEXT("C2: and it loads the requested slot"), Panel->LoadCalls[0].Slot, Manual3.ToString());
			TestFalse(TEXT("C2: no LockedByWave status for Delete or Load"), Panel->HasAnyStatus(ESaveStatus::LockedByWave));
		});

		// Mutation: a spawner that is registered but idle already locks -> step 2 red. Mutation: the lock never lifts once a wave started
		//           (flag not reset at wave end) -> step 4 red. Mutation: no spawner treated as locked -> step 1 red.
		It("C2: with no spawner or no active wave every write is permitted and the lock lifts when the wave is cleared", [this]()
		{
			if (!RequireHarness()) { return; }
			if (!WriteSlot(Manual1, 1) || !MakePanel()) { return; }

			// 1. no spawner in the world
			TestFalse(TEXT("C2: no spawner, not locked"), Panel->IsWriteLocked());
			Participant->IntValue = 2;
			Panel->RequestAction(ESaveSlotAction::Save, Manual1);
			Panel->ConfirmPending();
			int32 Stored = 0;
			TestTrue(TEXT("C2: no spawner, Overwrite wrote the slot"), ReadInt(Manual1, Stored) && Stored == 2);

			// 2. a spawner that never started a wave
			if (!MakeSpawner(1, 100.0)) { return; }
			TestFalse(TEXT("C2: idle spawner, not locked"), Panel->IsWriteLocked());
			Participant->IntValue = 3;
			Panel->RequestAction(ESaveSlotAction::Save, Manual1);
			Panel->ConfirmPending();
			TestTrue(TEXT("C2: idle spawner, Overwrite wrote the slot"), ReadInt(Manual1, Stored) && Stored == 3);

			// 3. wave active
			if (!StartWave()) { return; }
			TestTrue(TEXT("C2: wave active, locked"), Panel->IsWriteLocked());

			// 4. wave cleared (last wave: the sequence ends)
			KillAllSoldiers();
			TickFor(0.2);
			if (!TestFalse(TEXT("precondition: the wave is over"), Spawner->IsWaveActive())) { return; }
			TestFalse(TEXT("C2: wave over, lock lifted"), Panel->IsWriteLocked());
			Participant->IntValue = 4;
			Panel->RequestAction(ESaveSlotAction::Save, Manual1);
			Panel->ConfirmPending();
			TestTrue(TEXT("C2: wave over, Overwrite wrote the slot"), ReadInt(Manual1, Stored) && Stored == 4);
		});

		// Mutation: Auto is offered like a manual slot (Save or Delete goes through) -> the autosave slot is lost to a stray click, red.
		It("C2: the Auto slot can neither be overwritten nor deleted by hand even when forced", [this]()
		{
			if (!RequireHarness()) { return; }
			if (!WriteSlot(Auto, 1) || !MakePanel()) { return; }
			const TArray<uint8> Before = ReadBytes(Auto);
			const int32 WritesBefore = Participant->WriteCalls;
			Participant->IntValue = 9;

			Panel->RequestAction(ESaveSlotAction::Save, Auto);
			Panel->ConfirmPending();
			Panel->RequestAction(ESaveSlotAction::Delete, Auto);
			Panel->ConfirmPending();

			TestTrue(TEXT("Auto still exists"), Exists(Auto));
			TestTrue(TEXT("Auto is byte for byte unchanged"), ReadBytes(Auto) == Before);
			TestEqual(TEXT("the save core was not asked to write"), Participant->WriteCalls, WritesBefore);
			TestFalse(TEXT("no Saved status"), Panel->HasAnyStatus(ESaveStatus::Saved));
			TestFalse(TEXT("no Deleted status"), Panel->HasAnyStatus(ESaveStatus::Deleted));
			Panel->Refresh();
			const FSaveSlotView* View = FindView(Auto);
			if (!TestNotNull(TEXT("harness: Auto view"), View)) { return; }
			TestTrue(TEXT("Auto is flagged automatic"), View->bIsAuto);
			TestTrue(TEXT("Auto can be loaded"), View->bCanLoad);
			TestFalse(TEXT("Auto can not be saved"), View->bCanSave);
			TestFalse(TEXT("Auto can not be deleted"), View->bCanDelete);
		});
	});

	Describe("C3 confirmations", [this]()
	{
		// Mutation: Overwrite, Delete or Load runs at once without waiting for ConfirmPending -> the file or the load call shows it, red.
		//           Mutation: CancelPending does not clear the pending action -> the ConfirmPending that follows runs it, red.
		It("C3: Overwrite Delete and Load (Auto included) touch nothing before ConfirmPending and CancelPending abandons them", [this]()
		{
			if (!RequireHarness()) { return; }
			if (!WriteSlot(Auto, 1) || !WriteSlot(Manual1, 1) || !MakePanel()) { return; }
			const TArray<uint8> Manual1Before = ReadBytes(Manual1);
			const TArray<uint8> AutoBefore = ReadBytes(Auto);
			const int32 WritesBefore = Participant->WriteCalls;
			Participant->IntValue = 2;

			struct FCase { ESaveSlotAction Action; FName Slot; const TCHAR* Label; };
			const FCase Cases[] = {
				{ ESaveSlotAction::Save, Manual1, TEXT("Overwrite Manual1") },
				{ ESaveSlotAction::Delete, Manual1, TEXT("Delete Manual1") },
				{ ESaveSlotAction::Load, Manual1, TEXT("Load Manual1") },
				{ ESaveSlotAction::Load, Auto, TEXT("Load Auto") },
			};
			auto NothingTouched = [&](const FString& When)
			{
				TestTrue(*FString::Printf(TEXT("C3: %s: Manual1 intact"), *When), Exists(Manual1) && ReadBytes(Manual1) == Manual1Before);
				TestTrue(*FString::Printf(TEXT("C3: %s: Auto intact"), *When), Exists(Auto) && ReadBytes(Auto) == AutoBefore);
				TestEqual(*FString::Printf(TEXT("C3: %s: no save written"), *When), Participant->WriteCalls, WritesBefore);
				TestEqual(*FString::Printf(TEXT("C3: %s: no load requested"), *When), Panel->LoadCalls.Num(), 0);
				TestTrue(*FString::Printf(TEXT("C3: %s: the menu is still open"), *When), Controller->IsUIOpen(SettingsId));
				TestFalse(*FString::Printf(TEXT("C3: %s: no Saved status"), *When), Panel->HasAnyStatus(ESaveStatus::Saved));
				TestFalse(*FString::Printf(TEXT("C3: %s: no Deleted status"), *When), Panel->HasAnyStatus(ESaveStatus::Deleted));
				TestFalse(*FString::Printf(TEXT("C3: %s: no LoadRequested status"), *When), Panel->HasAnyStatus(ESaveStatus::LoadRequested));
			};

			for (const FCase& Case : Cases)
			{
				Panel->ClearRecords();
				Panel->RequestAction(Case.Action, Case.Slot);
				TestTrue(*FString::Printf(TEXT("C3: %s: waits for a confirmation"), Case.Label), Panel->HasPendingConfirmation());
				TestTrue(*FString::Printf(TEXT("C3: %s: the dialog is requested for this action and slot"), Case.Label),
					Panel->HasConfirmation(Case.Action, Case.Slot));
				NothingTouched(FString::Printf(TEXT("%s before confirmation"), Case.Label));

				Panel->CancelPending();
				TestFalse(*FString::Printf(TEXT("C3: %s: cancelled, nothing pending"), Case.Label), Panel->HasPendingConfirmation());
				Panel->ConfirmPending(); // after a cancel there is nothing to confirm
				NothingTouched(FString::Printf(TEXT("%s after cancel"), Case.Label));
			}
		});

		// Mutation: ConfirmPending does not clear the pending action (a double click writes twice) -> WriteCalls is 2, red.
		//           Mutation: Delete does not delete or Overwrite does not write -> red.
		It("C3: ConfirmPending runs the action once and answers with its status", [this]()
		{
			if (!RequireHarness()) { return; }
			if (!WriteSlot(Manual1, 1) || !MakePanel()) { return; }
			const int32 WritesBefore = Participant->WriteCalls;
			Participant->IntValue = 2;

			Panel->RequestAction(ESaveSlotAction::Save, Manual1);
			Panel->ConfirmPending();
			int32 Stored = 0;
			TestTrue(TEXT("C3: Overwrite wrote the new value after the confirmation"), ReadInt(Manual1, Stored) && Stored == 2);
			TestTrue(TEXT("C3: status Saved for the slot"), Panel->HasStatus(ESaveStatus::Saved, Manual1));
			TestFalse(TEXT("C3: nothing pending any more"), Panel->HasPendingConfirmation());
			Panel->ConfirmPending();
			TestEqual(TEXT("C3: a second ConfirmPending writes nothing more"), Participant->WriteCalls, WritesBefore + 1);

			Panel->RequestAction(ESaveSlotAction::Delete, Manual1);
			Panel->ConfirmPending();
			TestFalse(TEXT("C3: Delete removed the file after the confirmation"), Exists(Manual1));
			TestTrue(TEXT("C3: status Deleted for the slot"), Panel->HasStatus(ESaveStatus::Deleted, Manual1));
		});

		// Mutation: Create on an empty slot also asks for a confirmation (the file does not exist yet) -> red.
		It("C3: Create on an empty slot runs at once without confirmation", [this]()
		{
			if (!RequireHarness()) { return; }
			if (!MakePanel()) { return; }
			Participant->IntValue = 5;

			Panel->RequestAction(ESaveSlotAction::Save, Manual2);
			int32 Stored = 0;
			TestTrue(TEXT("C3: the slot was written without ConfirmPending"), Exists(Manual2) && ReadInt(Manual2, Stored) && Stored == 5);
			TestFalse(TEXT("C3: no confirmation was requested"), Panel->CountKind(EPanelEventKind::Confirmation) > 0);
			TestFalse(TEXT("C3: nothing pending"), Panel->HasPendingConfirmation());
			TestTrue(TEXT("C3: status Saved for the slot"), Panel->HasStatus(ESaveStatus::Saved, Manual2));
		});

		// Mutation: any difference in the sentence (missing accent, double space, other punctuation) -> red.
		It("C3: GetLoadConfirmationText is exactly the sentence of the spec", [this]()
		{
			// The accent of "sauvegardee" is built from its code point (0x00E9) so the verdict does not depend on the encoding of this source file.
			const FString Expected = FString(TEXT("En chargeant cette sauvegarde vous perdrez votre progression non sauvegard"))
				+ FString::ChrN(1, TCHAR(0x00E9)) + TEXT("e.");
			TestEqual(TEXT("C3: load confirmation text"), USaveSlotsPanelWidget::GetLoadConfirmationText().ToString(), Expected);
		});
	});

	Describe("C5 load", [this]()
	{
		// Mutation: CloseUI after RequestLoad (or never) -> the menu is still open when the load seam is reached, red.
		//           Mutation: the load runs before ConfirmPending, or still runs after CancelPending -> red.
		//           Mutation: wrong slot or a hard-coded level name -> red.
		It("C5: Load closes the Settings entry then loads the right slot of the current level and only after confirmation", [this]()
		{
			if (!RequireHarness()) { return; }
			if (!WriteSlot(Manual2, 1) || !MakePanel()) { return; }
			Panel->LevelNameForLoad = FName(TEXT("AcceptanceLevel"));
			if (!TestTrue(TEXT("precondition: the opened menu switched the modal state on"), Controller->ModalCalls.Num() > 0 && Controller->ModalCalls.Last())) { return; }

			Panel->RequestAction(ESaveSlotAction::Load, Manual2);
			TestEqual(TEXT("C5: no load before confirmation"), Panel->LoadCalls.Num(), 0);
			TestTrue(TEXT("C5: the menu is not closed before confirmation"), Controller->IsUIOpen(SettingsId));
			Panel->CancelPending();
			Panel->ConfirmPending();
			TestEqual(TEXT("C5: no load after CancelPending"), Panel->LoadCalls.Num(), 0);
			TestTrue(TEXT("C5: the menu is not closed after CancelPending"), Controller->IsUIOpen(SettingsId));

			Panel->RequestAction(ESaveSlotAction::Load, Manual2);
			Panel->ConfirmPending();
			if (!TestEqual(TEXT("C5: exactly one load after the confirmation"), Panel->LoadCalls.Num(), 1)) { return; }
			const SaveUiAcceptance::FPanelLoadCall& Call = Panel->LoadCalls[0];
			TestEqual(TEXT("C5: the requested slot"), Call.Slot, Manual2.ToString());
			TestEqual(TEXT("C5: the current level"), Call.Level, FName(TEXT("AcceptanceLevel")));
			TestFalse(TEXT("C5: the Settings entry was already closed when the load was requested"), Call.bSettingsOpen);
			TestEqual(TEXT("C5: and the modal state was already released (pause and input mode restored)"), Call.LastModal, 0);
			TestTrue(TEXT("C5: status LoadRequested for the slot"), Panel->HasStatus(ESaveStatus::LoadRequested, Manual2));
		});

		// Mutation: an unreadable slot is loadable (Load not refused) -> the seam is reached, red.
		//           Mutation: an unreadable slot can not be overwritten (no repair) -> red.
		It("C5: an unreadable slot can not be loaded but can be overwritten to repair it", [this]()
		{
			if (!RequireHarness()) { return; }
			if (!MakePanel()) { return; }
			// The core logs an Error each time it reads the forged header (every Refresh and action check): at least once, count not pinned.
			AddExpectedMessagePlain(TEXT("refused: not a JSON object"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 0);
			if (!TestTrue(TEXT("harness: an unusable file forged in Manual3"),
				FFileHelper::SaveStringToFile(TEXT("this is { not json"), *TempSaves.SlotPath(Manual3.ToString())))) { return; }
			Panel->Refresh();
			const FSaveSlotView* View = FindView(Manual3);
			if (!TestNotNull(TEXT("harness: Manual3 view"), View)) { return; }
			TestTrue(TEXT("C4: the slot exists"), View->bExists);
			TestFalse(TEXT("C4: its header is not readable"), View->bHeaderReadable);
			TestFalse(TEXT("C4: Load greyed"), View->bCanLoad);
			TestTrue(TEXT("C4: Overwrite stays active"), View->bCanSave);
			TestTrue(TEXT("C4: Delete stays active"), View->bCanDelete);

			Panel->RequestAction(ESaveSlotAction::Load, Manual3);
			Panel->ConfirmPending(); // whatever happens at request time, a confirmation must not make it load
			TestEqual(TEXT("C5: no load of an unreadable slot"), Panel->LoadCalls.Num(), 0);
			TestTrue(TEXT("C5: the menu stays open"), Controller->IsUIOpen(SettingsId));
			TestFalse(TEXT("C5: no LoadRequested status"), Panel->HasAnyStatus(ESaveStatus::LoadRequested));

			Participant->IntValue = 7;
			Panel->RequestAction(ESaveSlotAction::Save, Manual3);
			Panel->ConfirmPending();
			FSaveSlotHeader Header;
			int32 Stored = 0;
			TestTrue(TEXT("C4: after the overwrite the slot is readable again with the new content"),
				Save->ReadSlotHeader(Manual3.ToString(), Header) && ReadInt(Manual3, Stored) && Stored == 7);
		});
	});

	Describe("C7 wave autosave", [this]()
	{
		// Mutation: the write happens synchronously inside OnWaveCleared (the "not during the broadcast" check fails) -> red.
		//           Mutation: written later than the next frame (e.g. at the next wave start) -> the 1-tick check fails, red.
		//           Mutation: OnWaveStarted also writes -> WriteCalls moves before the kill, red.
		//           Mutation: the autosave writes a manual slot instead of or besides Auto -> Manual1 changes or Manual2 appears, red.
		It("C7: a cleared wave writes Auto on the next frame only and never a manual slot while OnWaveStarted writes nothing", [this]()
		{
			if (!RequireHarness()) { return; }
			if (!WriteSlot(Manual1, 1) || !MakeSpawner(2, 3.0)) { return; }
			const TArray<uint8> Manual1Before = ReadBytes(Manual1);
			const int32 WritesBefore = Participant->WriteCalls;
			Participant->IntValue = 5; // the value the autosave must capture
			if (!StartWave()) { return; }

			TickFor(1.0);
			TestEqual(TEXT("C7: OnWaveStarted wrote nothing"), Participant->WriteCalls, WritesBefore);
			TestFalse(TEXT("C7: no Auto file while the wave runs"), Exists(Auto));

			KillAllSoldiers(); // OnWaveCleared is broadcast synchronously by the last death
			TestEqual(TEXT("C7: nothing written during the OnWaveCleared broadcast"), Participant->WriteCalls, WritesBefore);
			TestFalse(TEXT("C7: no Auto file yet in the frame of the broadcast"), Exists(Auto));

			TickFor(TickStep); // exactly one tick: TickFor(TickStep) is one step
			TestEqual(TEXT("C7: exactly one write at the first tick after the broadcast"), Participant->WriteCalls, WritesBefore + 1);
			int32 Stored = 0;
			TestTrue(TEXT("C7: the Auto slot holds the state read at the write"), Exists(Auto) && ReadInt(Auto, Stored) && Stored == 5);

			TickFor(1.0); // still inside the 3 s interval
			TestEqual(TEXT("C7: no second write for the same wave"), Participant->WriteCalls, WritesBefore + 1);
			TestTrue(TEXT("C7: Manual1 is byte for byte unchanged"), ReadBytes(Manual1) == Manual1Before);
			TestFalse(TEXT("C7: no Manual2 created"), Exists(Manual2));
			TestFalse(TEXT("C7: no Manual3 created"), Exists(Manual3));
		});

		// Mutation: the autosave also listens to OnAllWavesCleared -> the last wave writes twice, total 3, red.
		//           Mutation: no write on the last wave (only OnWaveCleared of non-final waves) -> total 1, red.
		//           Mutation: the next wave start writes -> total grows before the second kill, red.
		It("C7: one write per cleared wave and a single write for the last wave", [this]()
		{
			if (!RequireHarness()) { return; }
			if (!MakeSpawner(2, 2.0)) { return; }
			const int32 WritesBefore = Participant->WriteCalls;
			if (!StartWave()) { return; }

			KillAllSoldiers();
			TickFor(0.2);
			TestEqual(TEXT("C7: wave 0 cleared: one write"), Participant->WriteCalls, WritesBefore + 1);

			const bool bWave1Active = TickUntil([this]() { return Spawner->GetWaveIndex() == 1 && Spawner->IsWaveActive(); }, 2.0 + 0.5);
			if (!TestTrue(TEXT("precondition: wave 1 started after the interval"), bWave1Active)) { return; }
			TickFor(1.0);
			TestEqual(TEXT("C7: OnWaveStarted of wave 1 wrote nothing"), Participant->WriteCalls, WritesBefore + 1);

			KillAllSoldiers(); // last wave: OnWaveCleared then OnAllWavesCleared
			TickFor(0.2);
			TestEqual(TEXT("C7: last wave cleared: one more write"), Participant->WriteCalls, WritesBefore + 2);
			TickFor(5.0);
			TestEqual(TEXT("C7: the end of the sequence adds no write"), Participant->WriteCalls, WritesBefore + 2);
			TestTrue(TEXT("C7: the writes went to Auto"), Exists(Auto));
			TestFalse(TEXT("C7: and to no manual slot"), Exists(Manual1) || Exists(Manual2) || Exists(Manual3));
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
