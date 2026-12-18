// Automation Spec for USaveSlotsPanelWidget (rows, wave lock, confirmations, load flow, statuses) and for the Saves tab of USettingsMenuWidget.
// Source of truth: docs/specs/save-ui.md (removed at merge), acceptance criteria C1 to C6, C9 and C10 (C7 and C8 are in WaveAutosaveSpec).
//
// Real objects only: the real USaveSubsystem on a temporary folder (FSaveUIWorld, shared with the save specs), a real test world, a real controller
// (ATestUIPlayerController, the pause is recorded not applied), the real AEnemyWaveSpawner driven with test soldiers for the wave lock, and fake
// participants (USaveTestParticipant) so that a file's content tells what was written and when.
// The panel and the menu are concrete test subclasses (Tests/SaveUITestHelpers.h): the Blueprint events are intercepted by name, the load seam
// records the request instead of reloading a level (and samples whether the Settings UI was already closed at that moment).
// Every test lists its mutation: the change of behaviour that must turn it red.
//
// Not automated (PIE by Timeo): the real WBP layout, the buttons and their greying, the real pause, the real level reload and the default
// GetCurrentLevelNameForLoad (seam overridden here), the dialog widget.

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/SaveUITestHelpers.h"
#include "Tests/MainMenuTestHelpers.h"
#include "Enemies/EnemyWaveSpawner.h"
#include "GameSave/SaveSlotNames.h"
#include "GenericPlatform/GenericPlatformFile.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "Save/SaveSubsystem.h"
#include "Settings/SaveSlotsPanelWidget.h"
#include "Settings/SettingsMenuWidget.h"
#include "Settings/SettingsSubsystem.h"
#include "Dom/JsonObject.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

namespace SaveSlotsSpecPrivate
{
	// The exact sentence of the spec (accent written as a code point: independent of the encoding of this file).
	FString LoadPhrase()
	{
		return FString(TEXT("En chargeant cette sauvegarde vous perdrez votre progression non sauvegard")) + FString::ChrN(1, TCHAR(0x00E9)) + TEXT("e.");
	}

	FString DashString()
	{
		return FString::ChrN(1, TCHAR(0x2014));
	}

	bool SameViews(const TArray<FSaveSlotView>& A, const TArray<FSaveSlotView>& B)
	{
		if (A.Num() != B.Num())
		{
			return false;
		}
		for (int32 Index = 0; Index < A.Num(); ++Index)
		{
			const FSaveSlotView& X = A[Index];
			const FSaveSlotView& Y = B[Index];
			if (X.SlotName != Y.SlotName || X.bExists != Y.bExists || X.bHeaderReadable != Y.bHeaderReadable || X.bIsAuto != Y.bIsAuto
				|| X.bCanSave != Y.bCanSave || X.bCanDelete != Y.bCanDelete || X.bCanLoad != Y.bCanLoad
				|| X.DateText.ToString() != Y.DateText.ToString() || X.WaveText.ToString() != Y.WaveText.ToString()
				|| X.ServantsText.ToString() != Y.ServantsText.ToString() || X.PlayTimeText.ToString() != Y.PlayTimeText.ToString())
			{
				return false;
			}
		}
		return true;
	}
}

BEGIN_DEFINE_SPEC(FSaveSlotsPanelSpec, "SpookySpores.Save.SlotsPanel",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

	SaveUITest::FSaveUIWorld Ctx;
	bool bReady = false;
	ATestUIPlayerController* Controller = nullptr;
	TStrongObjectPtr<UTestSaveSlotsPanel> Panel;
	TStrongObjectPtr<USaveTestParticipant> Participant;

	bool RequireHarness();
	// The core writes the slot with the current state of the participant (no UI rule involved).
	bool WriteSlot(FName SlotName);
	bool ReadBytes(FName SlotName, TArray<uint8>& OutBytes) const;
	bool SlotExists(FName SlotName) const;
	bool ReadDemoInt(FName SlotName, int32& OutValue) const;
	// A copy of the row of the slot (empty SlotName if the panel has no such row).
	FSaveSlotView GetView(FName SlotName) const;
	void ExpectView(const TCHAR* Label, FName SlotName, bool bExists, bool bReadable, bool bCanSave, bool bCanDelete, bool bCanLoad);
	bool LastStatusIs(ESaveStatus Expected, FName SlotName);
	// A started wave: the lock is on until its soldier is destroyed.
	AEnemyWaveSpawner* StartWave();

END_DEFINE_SPEC(FSaveSlotsPanelSpec)

bool FSaveSlotsPanelSpec::RequireHarness()
{
	if (!bReady)
	{
		AddError(TEXT("Harness problem (save environment, world, controller, panel or participant unavailable): the assertions of this test did not run."));
	}
	return bReady;
}

bool FSaveSlotsPanelSpec::WriteSlot(FName SlotName)
{
	return Ctx.Env.Save->SaveGame(SlotName.ToString());
}

bool FSaveSlotsPanelSpec::ReadBytes(FName SlotName, TArray<uint8>& OutBytes) const
{
	return Ctx.Env.ReadBytes(SlotName.ToString(), OutBytes);
}

bool FSaveSlotsPanelSpec::SlotExists(FName SlotName) const
{
	return Ctx.Env.Save->DoesSlotExist(SlotName.ToString());
}

bool FSaveSlotsPanelSpec::ReadDemoInt(FName SlotName, int32& OutValue) const
{
	const TSharedPtr<FJsonObject> Root = Ctx.Env.ReadJson(SlotName.ToString());
	const TSharedPtr<FJsonObject> Data = SaveTest::SectionData(Root, TEXT("Demo"));
	return Data.IsValid() && Data->TryGetNumberField(TEXT("Int"), OutValue);
}

FSaveSlotView FSaveSlotsPanelSpec::GetView(FName SlotName) const
{
	for (const FSaveSlotView& View : Panel->GetSlotViews())
	{
		if (View.SlotName == SlotName)
		{
			return View;
		}
	}
	return FSaveSlotView();
}

void FSaveSlotsPanelSpec::ExpectView(const TCHAR* Label, FName SlotName, bool bExists, bool bReadable, bool bCanSave, bool bCanDelete, bool bCanLoad)
{
	const FSaveSlotView View = GetView(SlotName);
	if (!TestTrue(FString::Printf(TEXT("%s: the row exists"), Label), View.SlotName == SlotName)) { return; }
	TestTrue(FString::Printf(TEXT("%s: bExists is %d"), Label, bExists ? 1 : 0), View.bExists == bExists);
	TestTrue(FString::Printf(TEXT("%s: bHeaderReadable is %d"), Label, bReadable ? 1 : 0), View.bHeaderReadable == bReadable);
	TestTrue(FString::Printf(TEXT("%s: bCanSave is %d"), Label, bCanSave ? 1 : 0), View.bCanSave == bCanSave);
	TestTrue(FString::Printf(TEXT("%s: bCanDelete is %d"), Label, bCanDelete ? 1 : 0), View.bCanDelete == bCanDelete);
	TestTrue(FString::Printf(TEXT("%s: bCanLoad is %d"), Label, bCanLoad ? 1 : 0), View.bCanLoad == bCanLoad);
}

bool FSaveSlotsPanelSpec::LastStatusIs(ESaveStatus Expected, FName SlotName)
{
	ESaveStatus Status = ESaveStatus::Saved;
	FName StatusSlot = NAME_None;
	if (!Panel->GetLastStatus(Status, StatusSlot))
	{
		return false;
	}
	return Status == Expected && StatusSlot == SlotName;
}

AEnemyWaveSpawner* FSaveSlotsPanelSpec::StartWave()
{
	AEnemyWaveSpawner* Spawner = SaveUITest::SpawnWaveSpawner(Ctx.World, { SaveUITest::MakeWaveEntry(1), SaveUITest::MakeWaveEntry(1) }, 5.0);
	if (Spawner == nullptr)
	{
		AddError(TEXT("Harness problem: the wave spawner could not be built."));
		return nullptr;
	}
	Spawner->StartWaves();
	return Spawner;
}

void FSaveSlotsPanelSpec::Define()
{
	using namespace SaveSlotsSpecPrivate;

	BeforeEach([this]()
	{
		bReady = false;
		Controller = nullptr;
		if (!Ctx.Start(*this))
		{
			return;
		}
		Controller = SaveUITest::SpawnSettingsController(Ctx.World);
		if (Controller == nullptr)
		{
			return;
		}
		Panel.Reset(NewObject<UTestSaveSlotsPanel>(Ctx.Env.GameInstance.Get(), UTestSaveSlotsPanel::StaticClass(), NAME_None, RF_Transient));
		if (!Panel.IsValid())
		{
			return;
		}
		Panel->ProbeController = Controller;
		IPlayerUIWidget::Execute_InitializeForPlayer(Panel.Get(), Controller, nullptr);

		Participant.Reset(NewObject<USaveTestParticipant>(GetTransientPackage()));
		Participant->Key = FName(TEXT("Demo"));
		Participant->IntValue = 1;
		bReady = Ctx.Env.Save->RegisterParticipant(Participant.Get());
	});

	AfterEach([this]()
	{
		Panel.Reset();
		Participant.Reset();
		Controller = nullptr;
		Ctx.Stop();
		bReady = false;
	});

	// ---------------------------------------------------------------------------------------------------------------------
	// C1 rows
	// ---------------------------------------------------------------------------------------------------------------------

	// Mutation: Auto offered Save or Delete -> red; an empty manual slot offered Delete or Load -> red; the order of the rows changed -> red;
	//           an occupied manual slot without Delete -> red; Refresh not announcing OnSlotsRefreshed -> RefreshCount 0, red.
	It("C1 Refresh builds four rows in order and each offers the right actions", [this]()
	{
		if (!RequireHarness()) { return; }

		Panel->Refresh();
		const TArray<FSaveSlotView>& Views = Panel->GetSlotViews();
		if (!TestEqual(TEXT("four rows"), Views.Num(), 4)) { return; }
		TestTrue(TEXT("row 0 is Auto"), Views[0].SlotName == SaveSlotNames::Auto && Views[0].bIsAuto);
		TestTrue(TEXT("row 1 is Manual1"), Views[1].SlotName == SaveSlotNames::Manual1 && !Views[1].bIsAuto);
		TestTrue(TEXT("row 2 is Manual2"), Views[2].SlotName == SaveSlotNames::Manual2 && !Views[2].bIsAuto);
		TestTrue(TEXT("row 3 is Manual3"), Views[3].SlotName == SaveSlotNames::Manual3 && !Views[3].bIsAuto);

		// Nothing saved yet: Auto has nothing to offer, a manual slot offers Create only
		ExpectView(TEXT("empty Auto"), SaveSlotNames::Auto, false, false, false, false, false);
		ExpectView(TEXT("empty Manual1"), SaveSlotNames::Manual1, false, false, true, false, false);
		ExpectView(TEXT("empty Manual2"), SaveSlotNames::Manual2, false, false, true, false, false);
		ExpectView(TEXT("empty Manual3"), SaveSlotNames::Manual3, false, false, true, false, false);
		TestEqual(TEXT("an empty slot shows a dash as date"), GetView(SaveSlotNames::Manual1).DateText.ToString(), DashString());

		if (!TestTrue(TEXT("harness: Auto written"), WriteSlot(SaveSlotNames::Auto))) { return; }
		if (!TestTrue(TEXT("harness: Manual1 written"), WriteSlot(SaveSlotNames::Manual1))) { return; }
		Panel->Refresh();

		// Auto: Load only. An occupied manual slot: Load, Overwrite, Delete. The others did not change.
		ExpectView(TEXT("occupied Auto"), SaveSlotNames::Auto, true, true, false, false, true);
		ExpectView(TEXT("occupied Manual1"), SaveSlotNames::Manual1, true, true, true, true, true);
		ExpectView(TEXT("still empty Manual2"), SaveSlotNames::Manual2, false, false, true, false, false);
		TestTrue(TEXT("an occupied slot shows its date, not a dash"), GetView(SaveSlotNames::Manual1).DateText.ToString() != DashString());
		TestEqual(TEXT("one OnSlotsRefreshed per Refresh"), Panel->RefreshCount, 2);
	});

	// ---------------------------------------------------------------------------------------------------------------------
	// C2 wave lock
	// ---------------------------------------------------------------------------------------------------------------------

	// Mutation: IsWriteLocked always false -> the forced Create and Overwrite succeed and touch the files, red;
	//           the lock only greys the view (CheckAction ignores it) -> same, red; the lock also blocks Delete or Load -> red;
	//           a spawner that is not running counts as active -> the first assertions turn red.
	It("C2 an active wave refuses Create and Overwrite even when forced and still allows Delete and Load", [this]()
	{
		if (!RequireHarness()) { return; }
		if (!TestTrue(TEXT("harness: Manual1 written"), WriteSlot(SaveSlotNames::Manual1))) { return; }
		if (!TestTrue(TEXT("harness: Manual3 written"), WriteSlot(SaveSlotNames::Manual3))) { return; }
		TArray<uint8> BeforeManual1;
		if (!TestTrue(TEXT("harness: bytes of Manual1"), ReadBytes(SaveSlotNames::Manual1, BeforeManual1))) { return; }

		// No spawner in the world, then a spawner that did not start: everything is permitted
		TestFalse(TEXT("no spawner: not locked"), Panel->IsWriteLocked());
		AEnemyWaveSpawner* Spawner = SaveUITest::SpawnWaveSpawner(Ctx.World, { SaveUITest::MakeWaveEntry(1), SaveUITest::MakeWaveEntry(1) }, 5.0);
		if (!TestNotNull(TEXT("harness: spawner"), Spawner)) { return; }
		TestFalse(TEXT("spawner not started: not locked"), Panel->IsWriteLocked());
		Panel->Refresh();
		ExpectView(TEXT("no wave Manual1"), SaveSlotNames::Manual1, true, true, true, true, true);
		ExpectView(TEXT("no wave Manual2"), SaveSlotNames::Manual2, false, false, true, false, false);

		Spawner->StartWaves();
		TestTrue(TEXT("wave in progress: locked"), Panel->IsWriteLocked());
		Panel->Refresh();
		ExpectView(TEXT("wave Manual1"), SaveSlotNames::Manual1, true, true, false, true, true);
		ExpectView(TEXT("wave Manual2"), SaveSlotNames::Manual2, false, false, false, false, false);
		ExpectView(TEXT("wave Manual3"), SaveSlotNames::Manual3, true, true, false, true, true);

		// Forced Overwrite and forced Create: refused with the lock status, no dialog, no file touched
		Panel->ClearRecords();
		Panel->RequestAction(ESaveSlotAction::Save, SaveSlotNames::Manual1);
		TestTrue(TEXT("forced Overwrite: LockedByWave"), LastStatusIs(ESaveStatus::LockedByWave, SaveSlotNames::Manual1));
		TestEqual(TEXT("forced Overwrite: no confirmation asked"), Panel->Confirmations.Num(), 0);
		TArray<uint8> AfterManual1;
		ReadBytes(SaveSlotNames::Manual1, AfterManual1);
		TestTrue(TEXT("forced Overwrite: the file is byte for byte intact"), AfterManual1 == BeforeManual1);

		Panel->RequestAction(ESaveSlotAction::Save, SaveSlotNames::Manual2);
		TestTrue(TEXT("forced Create: LockedByWave"), LastStatusIs(ESaveStatus::LockedByWave, SaveSlotNames::Manual2));
		TestFalse(TEXT("forced Create: no file was created"), SlotExists(SaveSlotNames::Manual2));
		TestEqual(TEXT("the participant was never asked to write during the refused attempts"), Participant->WriteCalls, 2); // the two harness writes only

		// Delete and Load stay available (each behind its confirmation)
		Panel->ClearRecords();
		Panel->RequestAction(ESaveSlotAction::Delete, SaveSlotNames::Manual1);
		TestEqual(TEXT("Delete during a wave asks for its confirmation"), Panel->Confirmations.Num(), 1);
		Panel->ConfirmPending();
		TestTrue(TEXT("Delete during a wave: Deleted"), LastStatusIs(ESaveStatus::Deleted, SaveSlotNames::Manual1));
		TestFalse(TEXT("Delete during a wave: the file is gone"), SlotExists(SaveSlotNames::Manual1));

		Panel->RequestAction(ESaveSlotAction::Load, SaveSlotNames::Manual3);
		TestEqual(TEXT("Load during a wave asks for its confirmation"), Panel->Confirmations.Num(), 2);
		Panel->ConfirmPending();
		TestTrue(TEXT("Load during a wave: LoadRequested"), LastStatusIs(ESaveStatus::LoadRequested, SaveSlotNames::Manual3));
		TestEqual(TEXT("Load during a wave reaches the save subsystem"), Panel->LoadCalls.Num(), 1);
	});

	// Mutation: the lock stays on after the wave is cleared (bIsWaveInProgress ignored) -> red; IsWriteLocked reads a cached value -> red.
	It("C2 the lock follows the wave: off between waves and after the last one and on again in the next wave", [this]()
	{
		if (!RequireHarness()) { return; }
		AEnemyWaveSpawner* Spawner = StartWave();
		if (!TestNotNull(TEXT("harness: wave started"), Spawner)) { return; }
		if (!TestEqual(TEXT("harness: one soldier"), SaveUITest::FindSoldiers(Ctx.World).Num(), 1)) { return; }
		TestTrue(TEXT("first wave: locked"), Panel->IsWriteLocked());

		SaveUITest::DestroySoldiers(Ctx.World);
		TestFalse(TEXT("between two waves: not locked"), Panel->IsWriteLocked());
		Panel->Refresh();
		ExpectView(TEXT("between waves Manual1"), SaveSlotNames::Manual1, false, false, true, false, false);

		Ctx.Tick(110); // 5.5 s: the second wave starts after the 5 s interval
		TestTrue(TEXT("second wave: locked again"), Panel->IsWriteLocked());

		SaveUITest::DestroySoldiers(Ctx.World);
		Ctx.Tick(20);
		TestFalse(TEXT("after the last wave: not locked"), Panel->IsWriteLocked());
	});

	// Mutation: ConfirmPending runs the action without checking the lock again -> the overwrite goes through after the wave began, red.
	It("C2 a confirmation pending when a wave begins is refused at confirmation time", [this]()
	{
		if (!RequireHarness()) { return; }
		if (!TestTrue(TEXT("harness: Manual1 written"), WriteSlot(SaveSlotNames::Manual1))) { return; }
		TArray<uint8> Before;
		ReadBytes(SaveSlotNames::Manual1, Before);
		const int32 WritesBefore = Participant->WriteCalls;

		Panel->RequestAction(ESaveSlotAction::Save, SaveSlotNames::Manual1);
		if (!TestTrue(TEXT("overwrite waits for its confirmation"), Panel->HasPendingConfirmation())) { return; }
		Participant->IntValue = 99;

		if (!TestNotNull(TEXT("harness: wave started"), StartWave())) { return; }
		Panel->ConfirmPending();

		TestTrue(TEXT("the confirmed overwrite is refused: LockedByWave"), LastStatusIs(ESaveStatus::LockedByWave, SaveSlotNames::Manual1));
		TArray<uint8> After;
		ReadBytes(SaveSlotNames::Manual1, After);
		TestTrue(TEXT("the file is intact"), After == Before);
		TestEqual(TEXT("nothing was written"), Participant->WriteCalls, WritesBefore);
		TestFalse(TEXT("the pending action is consumed"), Panel->HasPendingConfirmation());
	});

	// ---------------------------------------------------------------------------------------------------------------------
	// C3 confirmations
	// ---------------------------------------------------------------------------------------------------------------------

	// Mutation: the Overwrite runs at once (no confirmation) -> the file changes before ConfirmPending, red; ConfirmPending not running the action -> red.
	It("C3 Overwrite touches nothing before the confirmation and writes the current state after it", [this]()
	{
		if (!RequireHarness()) { return; }
		if (!TestTrue(TEXT("harness: Manual1 written"), WriteSlot(SaveSlotNames::Manual1))) { return; }
		TArray<uint8> Before;
		ReadBytes(SaveSlotNames::Manual1, Before);
		const int32 WritesBefore = Participant->WriteCalls;
		Participant->IntValue = 77;
		Panel->ClearRecords();

		Panel->RequestAction(ESaveSlotAction::Save, SaveSlotNames::Manual1);
		if (!TestEqual(TEXT("one confirmation requested"), Panel->Confirmations.Num(), 1)) { return; }
		TestTrue(TEXT("for Save on Manual1"), Panel->Confirmations[0].Key == ESaveSlotAction::Save && Panel->Confirmations[0].Value == SaveSlotNames::Manual1);
		TestTrue(TEXT("a confirmation is pending"), Panel->HasPendingConfirmation());
		TestEqual(TEXT("no status yet"), Panel->Statuses.Num(), 0);
		TArray<uint8> Waiting;
		ReadBytes(SaveSlotNames::Manual1, Waiting);
		TestTrue(TEXT("the file is intact before the confirmation"), Waiting == Before);
		TestEqual(TEXT("the participant was not asked to write"), Participant->WriteCalls, WritesBefore);

		Panel->ConfirmPending();
		TestFalse(TEXT("nothing pending afterwards"), Panel->HasPendingConfirmation());
		int32 Stored = 0;
		TestTrue(TEXT("the file holds the state at confirmation time"), ReadDemoInt(SaveSlotNames::Manual1, Stored) && Stored == 77);
		TestTrue(TEXT("announced as Saved"), LastStatusIs(ESaveStatus::Saved, SaveSlotNames::Manual1));
	});

	// Mutation: Delete runs at once -> the file is gone before ConfirmPending, red; CancelPending still runs the action -> red;
	//           ConfirmPending after a cancel runs the dropped action -> red.
	It("C3 Delete touches nothing before the confirmation and a cancel drops it", [this]()
	{
		if (!RequireHarness()) { return; }
		if (!TestTrue(TEXT("harness: Manual2 written"), WriteSlot(SaveSlotNames::Manual2))) { return; }
		Panel->ClearRecords();

		Panel->RequestAction(ESaveSlotAction::Delete, SaveSlotNames::Manual2);
		TestEqual(TEXT("one confirmation requested"), Panel->Confirmations.Num(), 1);
		TestTrue(TEXT("the file is still there before the confirmation"), SlotExists(SaveSlotNames::Manual2));

		Panel->CancelPending();
		TestFalse(TEXT("cancelled: nothing pending"), Panel->HasPendingConfirmation());
		TestTrue(TEXT("cancelled: the file is still there"), SlotExists(SaveSlotNames::Manual2));
		TestEqual(TEXT("cancelled: no status"), Panel->Statuses.Num(), 0);

		Panel->ConfirmPending();
		TestTrue(TEXT("a confirmation after a cancel does nothing"), SlotExists(SaveSlotNames::Manual2));
		TestEqual(TEXT("and announces nothing"), Panel->Statuses.Num(), 0);

		Panel->RequestAction(ESaveSlotAction::Delete, SaveSlotNames::Manual2);
		Panel->ConfirmPending();
		TestFalse(TEXT("confirmed: the file is deleted"), SlotExists(SaveSlotNames::Manual2));
		TestTrue(TEXT("announced as Deleted"), LastStatusIs(ESaveStatus::Deleted, SaveSlotNames::Manual2));
	});

	// Mutation: Load runs at once (no confirmation) -> LoadCalls filled before ConfirmPending, red (Auto and a manual slot).
	It("C3 Load asks for a confirmation on Auto and on a manual slot and cancelling calls nothing", [this]()
	{
		if (!RequireHarness()) { return; }
		if (!TestTrue(TEXT("harness: Auto written"), WriteSlot(SaveSlotNames::Auto))) { return; }
		if (!TestTrue(TEXT("harness: Manual1 written"), WriteSlot(SaveSlotNames::Manual1))) { return; }
		Controller->OpenUI(SaveUITest::SettingsUIId);
		Panel->ClearRecords();

		const FName Slots[] = { SaveSlotNames::Auto, SaveSlotNames::Manual1 };
		for (const FName Slot : Slots)
		{
			Panel->RequestAction(ESaveSlotAction::Load, Slot);
			TestTrue(*FString::Printf(TEXT("%s: a Load confirmation is pending"), *Slot.ToString()), Panel->HasPendingConfirmation());
			TestEqual(*FString::Printf(TEXT("%s: nothing loaded before the confirmation"), *Slot.ToString()), Panel->LoadCalls.Num(), 0);
			TestTrue(*FString::Printf(TEXT("%s: the menu is still open before the confirmation"), *Slot.ToString()), Controller->IsUIOpen(SaveUITest::SettingsUIId));
			Panel->CancelPending();
			TestEqual(*FString::Printf(TEXT("%s: nothing loaded after the cancel"), *Slot.ToString()), Panel->LoadCalls.Num(), 0);
			TestTrue(*FString::Printf(TEXT("%s: the menu is still open after the cancel"), *Slot.ToString()), Controller->IsUIOpen(SaveUITest::SettingsUIId));
		}
		TestEqual(TEXT("two Load confirmations were asked"), Panel->Confirmations.Num(), 2);
		TestTrue(TEXT("both are for Load"), Panel->Confirmations[0].Key == ESaveSlotAction::Load && Panel->Confirmations[1].Key == ESaveSlotAction::Load);
	});

	// Mutation: Create on an empty slot asks for a confirmation (or waits) -> the file does not exist right after the request, red.
	It("C3 Create on an empty slot runs at once without confirmation", [this]()
	{
		if (!RequireHarness()) { return; }
		Participant->IntValue = 5;
		Panel->ClearRecords();

		Panel->RequestAction(ESaveSlotAction::Save, SaveSlotNames::Manual2);

		TestEqual(TEXT("no confirmation"), Panel->Confirmations.Num(), 0);
		TestFalse(TEXT("nothing pending"), Panel->HasPendingConfirmation());
		int32 Stored = 0;
		TestTrue(TEXT("the file exists and holds the state"), ReadDemoInt(SaveSlotNames::Manual2, Stored) && Stored == 5);
		TestTrue(TEXT("announced as Saved"), LastStatusIs(ESaveStatus::Saved, SaveSlotNames::Manual2));
		ExpectView(TEXT("Manual2 after Create"), SaveSlotNames::Manual2, true, true, true, true, true);
	});

	// Mutation: the sentence is reworded, loses an accent or a space -> red.
	It("C3 the load confirmation text is exactly the sentence of the spec", [this]()
	{
		// Case sensitive: a changed capital letter is a different sentence
		TestEqualSensitive(TEXT("static text"), USaveSlotsPanelWidget::GetLoadConfirmationText().ToString(), LoadPhrase());
	});

	// A new request drops the pending one: the dialog only ever concerns the last request.
	// Mutation: the first pending action survives -> the confirmation deletes Manual1 (asked first), red.
	It("C3 a new request replaces the pending confirmation", [this]()
	{
		if (!RequireHarness()) { return; }
		if (!TestTrue(TEXT("harness: Manual1 written"), WriteSlot(SaveSlotNames::Manual1))) { return; }
		if (!TestTrue(TEXT("harness: Manual2 written"), WriteSlot(SaveSlotNames::Manual2))) { return; }

		Panel->RequestAction(ESaveSlotAction::Delete, SaveSlotNames::Manual1);
		Panel->RequestAction(ESaveSlotAction::Delete, SaveSlotNames::Manual2);
		Panel->ConfirmPending();

		TestTrue(TEXT("the first request was dropped"), SlotExists(SaveSlotNames::Manual1));
		TestFalse(TEXT("only the last request was run"), SlotExists(SaveSlotNames::Manual2));
	});

	// ---------------------------------------------------------------------------------------------------------------------
	// C4 unreadable and metadata-less headers
	// ---------------------------------------------------------------------------------------------------------------------

	// Mutation: bCanLoad = bExists -> the unreadable slot can be loaded, red; Overwrite or Delete refused on an unreadable slot -> red;
	//           an unreadable row shows a date or fresh texts -> red.
	It("C4 an unreadable file cannot be loaded but can be overwritten and deleted", [this]()
	{
		if (!RequireHarness()) { return; }
		// The core reports every read of a corrupted file. At least once, not an exact count: the number of header reads depends on how often
		// the panel refreshes, which is not what this test is about.
		AddExpectedMessagePlain(TEXT("refused: not a JSON object"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 0);
		if (!TestTrue(TEXT("harness: Manual1 written"), WriteSlot(SaveSlotNames::Manual1))) { return; }
		if (!TestTrue(TEXT("harness: Manual2 written"), WriteSlot(SaveSlotNames::Manual2))) { return; }
		const FString BrokenPath = Ctx.Env.SlotFile(SaveSlotNames::Manual1.ToString());
		if (!TestTrue(TEXT("harness: Manual1 corrupted"), SaveTest::WriteFileBytes(BrokenPath, SaveTest::ToBytes(TEXT("this is not json at all"))))) { return; }

		Panel->Refresh();
		ExpectView(TEXT("unreadable Manual1"), SaveSlotNames::Manual1, true, false, true, true, false);
		TestEqual(TEXT("an unreadable row shows a dash as date"), GetView(SaveSlotNames::Manual1).DateText.ToString(), DashString());
		ExpectView(TEXT("readable Manual2"), SaveSlotNames::Manual2, true, true, true, true, true);

		// Load: refused outright (no dialog, no load, the menu stays open)
		Controller->OpenUI(SaveUITest::SettingsUIId);
		Panel->ClearRecords();
		Panel->RequestAction(ESaveSlotAction::Load, SaveSlotNames::Manual1);
		TestTrue(TEXT("Load of an unreadable slot: Failed"), LastStatusIs(ESaveStatus::Failed, SaveSlotNames::Manual1));
		TestEqual(TEXT("no confirmation"), Panel->Confirmations.Num(), 0);
		TestEqual(TEXT("no load"), Panel->LoadCalls.Num(), 0);
		TestTrue(TEXT("the menu stays open"), Controller->IsUIOpen(SaveUITest::SettingsUIId));

		// Overwrite repairs the slot
		Panel->RequestAction(ESaveSlotAction::Save, SaveSlotNames::Manual1);
		TestEqual(TEXT("Overwrite of an unreadable slot asks for a confirmation"), Panel->Confirmations.Num(), 1);
		Panel->ConfirmPending();
		TestTrue(TEXT("Overwrite: Saved"), LastStatusIs(ESaveStatus::Saved, SaveSlotNames::Manual1));
		Panel->Refresh();
		ExpectView(TEXT("repaired Manual1"), SaveSlotNames::Manual1, true, true, true, true, true);

		// Delete of an unreadable slot is allowed too
		TestTrue(TEXT("harness: Manual1 corrupted again"), SaveTest::WriteFileBytes(BrokenPath, SaveTest::ToBytes(TEXT("{"))));
		Panel->RequestAction(ESaveSlotAction::Delete, SaveSlotNames::Manual1);
		Panel->ConfirmPending();
		TestTrue(TEXT("Delete of an unreadable slot: Deleted"), LastStatusIs(ESaveStatus::Deleted, SaveSlotNames::Manual1));
		TestFalse(TEXT("the broken file is gone"), SlotExists(SaveSlotNames::Manual1));
	});

	// A header without metadata is valid: dashes, and the slot can be loaded (this is the case of every slot of this delivery).
	// Mutation: a valid header without metadata counts as unreadable (bCanLoad false) or shows empty texts instead of a dash -> red.
	It("C4 a valid header without metadata shows dashes and can be loaded", [this]()
	{
		if (!RequireHarness()) { return; }
		if (!TestTrue(TEXT("harness: Manual1 written (the participant exposes no metadata)"), WriteSlot(SaveSlotNames::Manual1))) { return; }

		Panel->Refresh();
		const FSaveSlotView View = GetView(SaveSlotNames::Manual1);
		ExpectView(TEXT("Manual1 without metadata"), SaveSlotNames::Manual1, true, true, true, true, true);
		TestEqual(TEXT("wave text is a dash"), View.WaveText.ToString(), DashString());
		TestEqual(TEXT("servants text is a dash"), View.ServantsText.ToString(), DashString());
		TestEqual(TEXT("play time text is a dash"), View.PlayTimeText.ToString(), DashString());
	});

	// ---------------------------------------------------------------------------------------------------------------------
	// C5 load flow
	// ---------------------------------------------------------------------------------------------------------------------

	// Mutation: RequestLoad before CloseUI -> bSettingsOpenAtCall true, red; no CloseUI -> the menu stays open, red; wrong slot or level -> red;
	//           the load runs at request time instead of confirmation -> the first assertions turn red; a Load refused in a wave -> red.
	It("C5 a confirmed Load closes the Settings menu first then requests the load of the right slot and level", [this]()
	{
		if (!RequireHarness()) { return; }
		if (!TestTrue(TEXT("harness: Manual2 written"), WriteSlot(SaveSlotNames::Manual2))) { return; }
		if (!TestTrue(TEXT("harness: Auto written"), WriteSlot(SaveSlotNames::Auto))) { return; }
		Controller->OpenUI(SaveUITest::SettingsUIId);
		TestTrue(TEXT("harness: the menu is open and the game is in modal state"), Controller->IsUIOpen(SaveUITest::SettingsUIId) && Controller->ModalCalls.Num() == 1);
		Panel->ClearRecords();
		Panel->TestLevelName = FName(TEXT("SaveUILevelA"));

		Panel->RequestAction(ESaveSlotAction::Load, SaveSlotNames::Manual2);
		TestEqual(TEXT("before the confirmation: no load"), Panel->LoadCalls.Num(), 0);
		TestTrue(TEXT("before the confirmation: the menu is open"), Controller->IsUIOpen(SaveUITest::SettingsUIId));

		Panel->ConfirmPending();
		if (!TestEqual(TEXT("one load requested"), Panel->LoadCalls.Num(), 1)) { return; }
		TestEqual(TEXT("the right slot"), Panel->LoadCalls[0].Slot, SaveSlotNames::Manual2.ToString());
		TestTrue(TEXT("the level given by the panel"), Panel->LoadCalls[0].Level == FName(TEXT("SaveUILevelA")));
		TestFalse(TEXT("the menu was already closed when the load was requested"), Panel->LoadCalls[0].bSettingsOpenAtCall);
		TestFalse(TEXT("the menu is closed"), Controller->IsUIOpen(SaveUITest::SettingsUIId));
		TestTrue(TEXT("closing restored the modal state (open then close)"), Controller->ModalCalls == TArray<bool>({ true, false }));
		TestTrue(TEXT("announced as LoadRequested"), LastStatusIs(ESaveStatus::LoadRequested, SaveSlotNames::Manual2));

		// Auto loads the same way
		Controller->OpenUI(SaveUITest::SettingsUIId);
		Panel->TestLevelName = FName(TEXT("SaveUILevelB"));
		Panel->RequestAction(ESaveSlotAction::Load, SaveSlotNames::Auto);
		Panel->ConfirmPending();
		if (!TestEqual(TEXT("second load requested"), Panel->LoadCalls.Num(), 2)) { return; }
		TestEqual(TEXT("Auto: the right slot"), Panel->LoadCalls[1].Slot, SaveSlotNames::Auto.ToString());
		TestTrue(TEXT("Auto: the current level of that moment"), Panel->LoadCalls[1].Level == FName(TEXT("SaveUILevelB")));
		TestFalse(TEXT("Auto: the menu was closed first"), Panel->LoadCalls[1].bSettingsOpenAtCall);
	});

	It("C5 a Load is also allowed during a wave", [this]()
	{
		if (!RequireHarness()) { return; }
		if (!TestTrue(TEXT("harness: Manual3 written"), WriteSlot(SaveSlotNames::Manual3))) { return; }
		Controller->OpenUI(SaveUITest::SettingsUIId);
		if (!TestNotNull(TEXT("harness: wave started"), StartWave())) { return; }
		TestTrue(TEXT("harness: locked"), Panel->IsWriteLocked());

		Panel->RequestAction(ESaveSlotAction::Load, SaveSlotNames::Manual3);
		Panel->ConfirmPending();

		TestEqual(TEXT("the load is requested during a wave"), Panel->LoadCalls.Num(), 1);
		TestFalse(TEXT("the menu is closed"), Controller->IsUIOpen(SaveUITest::SettingsUIId));
	});

	// Mutation: a cancelled Load still closes the menu or loads -> red.
	It("C5 a cancelled or refused Load neither closes the menu nor requests a load", [this]()
	{
		if (!RequireHarness()) { return; }
		if (!TestTrue(TEXT("harness: Manual1 written"), WriteSlot(SaveSlotNames::Manual1))) { return; }
		Controller->OpenUI(SaveUITest::SettingsUIId);
		Panel->ClearRecords();

		Panel->RequestAction(ESaveSlotAction::Load, SaveSlotNames::Manual1);
		Panel->CancelPending();
		Panel->ConfirmPending();
		TestEqual(TEXT("cancelled: no load"), Panel->LoadCalls.Num(), 0);
		TestTrue(TEXT("cancelled: the menu stays open"), Controller->IsUIOpen(SaveUITest::SettingsUIId));

		// An empty slot has nothing to load
		Panel->RequestAction(ESaveSlotAction::Load, SaveSlotNames::Manual3);
		TestEqual(TEXT("empty slot: no load"), Panel->LoadCalls.Num(), 0);
		TestEqual(TEXT("empty slot: no confirmation"), Panel->Confirmations.Num(), 1); // the one of Manual1 only
		TestTrue(TEXT("empty slot: Failed"), LastStatusIs(ESaveStatus::Failed, SaveSlotNames::Manual3));
		TestTrue(TEXT("the menu stays open"), Controller->IsUIOpen(SaveUITest::SettingsUIId));
	});

	// ---------------------------------------------------------------------------------------------------------------------
	// C6 tab and listeners
	// ---------------------------------------------------------------------------------------------------------------------

	// Mutation: OnTabChanged fired for an identical selection -> 2 events, red; no refresh on Saves -> RefreshCount unchanged, red;
	//           Settings also refreshes -> red; the tab is not stored (GetSelectedTab) -> red.
	It("C6 SelectTab fires OnTabChanged only when the tab changes and refreshing the panel when Saves is shown", [this]()
	{
		if (!RequireHarness()) { return; }
		UTestSaveTabMenu* Menu = nullptr;
		TStrongObjectPtr<UTestSaveTabMenu> MenuHolder(NewObject<UTestSaveTabMenu>(Ctx.Env.GameInstance.Get(), UTestSaveTabMenu::StaticClass(), NAME_None, RF_Transient));
		Menu = MenuHolder.Get();
		if (!TestNotNull(TEXT("harness: menu"), Menu)) { return; }
		Menu->Initialize();
		if (!TestTrue(TEXT("harness: RowsContainer bound"), Menu->bBindingsOk)) { return; }
		Menu->SavesTab = Panel.Get();
		Panel->ClearRecords();

		TestTrue(TEXT("starts on the Settings tab"), Menu->GetSelectedTab() == ESettingsTab::Settings);
		TestEqual(TEXT("no event at creation"), Menu->TabChanges.Num(), 0);

		Menu->SelectTab(ESettingsTab::Settings);
		TestEqual(TEXT("selecting the current tab fires nothing"), Menu->TabChanges.Num(), 0);
		TestEqual(TEXT("and refreshes nothing"), Panel->RefreshCount, 0);

		Menu->SelectTab(ESettingsTab::Saves);
		TestTrue(TEXT("Saves is selected"), Menu->GetSelectedTab() == ESettingsTab::Saves);
		if (!TestEqual(TEXT("one event for the change"), Menu->TabChanges.Num(), 1)) { return; }
		TestTrue(TEXT("carrying the new tab"), Menu->TabChanges[0] == ESettingsTab::Saves);
		TestEqual(TEXT("showing Saves refreshes the panel"), Panel->RefreshCount, 1);

		Menu->SelectTab(ESettingsTab::Saves);
		TestEqual(TEXT("selecting Saves again fires nothing"), Menu->TabChanges.Num(), 1);
		TestEqual(TEXT("and does not refresh again"), Panel->RefreshCount, 1);

		Menu->SelectTab(ESettingsTab::Settings);
		TestEqual(TEXT("going back fires the event"), Menu->TabChanges.Num(), 2);
		TestTrue(TEXT("carrying Settings"), Menu->TabChanges[1] == ESettingsTab::Settings);
		TestEqual(TEXT("going back to Settings does not refresh the panel"), Panel->RefreshCount, 1);
	});

	// Mutation: Refresh dereferences SavesTab without a null check -> crash, red; the missing tab blocks the event -> red.
	It("C6 a menu without a Saves tab still changes tabs", [this]()
	{
		if (!RequireHarness()) { return; }
		TStrongObjectPtr<UTestSaveTabMenu> MenuHolder(NewObject<UTestSaveTabMenu>(Ctx.Env.GameInstance.Get(), UTestSaveTabMenu::StaticClass(), NAME_None, RF_Transient));
		UTestSaveTabMenu* Menu = MenuHolder.Get();
		if (!TestNotNull(TEXT("harness: menu"), Menu)) { return; }
		Menu->Initialize();

		Menu->SelectTab(ESettingsTab::Saves);

		TestTrue(TEXT("Saves is selected"), Menu->GetSelectedTab() == ESettingsTab::Saves);
		TestEqual(TEXT("the event is fired"), Menu->TabChanges.Num(), 1);
	});

	// Mutation: the panel refreshes on any UI change (Id not checked) or on close -> counts too high, red; no listener -> 0, red;
	//           AddDynamic without removing the previous binding -> 2 refreshes per opening after two initializations, red.
	It("C6 opening the Settings menu refreshes the panel and a second InitializeForPlayer adds no listener", [this]()
	{
		if (!RequireHarness()) { return; }
		Panel->ClearRecords();

		Controller->OpenUI(SaveUITest::SettingsUIId);
		TestEqual(TEXT("opening the menu refreshes once"), Panel->RefreshCount, 1);

		Controller->CloseUI(SaveUITest::SettingsUIId);
		TestEqual(TEXT("closing the menu does not refresh"), Panel->RefreshCount, 1);

		IPlayerUIWidget::Execute_InitializeForPlayer(Panel.Get(), Controller, nullptr);
		IPlayerUIWidget::Execute_InitializeForPlayer(Panel.Get(), Controller, nullptr);
		Panel->ClearRecords();
		Controller->OpenUI(SaveUITest::SettingsUIId);
		TestEqual(TEXT("after two more initializations an opening still refreshes once"), Panel->RefreshCount, 1);
	});

	// Mutation: the menu does not forward InitializeForPlayer to SavesTab -> the panel never listens, RefreshCount 0, red.
	It("C6 the menu forwards InitializeForPlayer to its Saves tab", [this]()
	{
		if (!RequireHarness()) { return; }
		// The settings rows are not under test here: no definition means no row (and no row class needed)
		USettingsSubsystem* Settings = Ctx.Env.GameInstance->GetSubsystem<USettingsSubsystem>();
		if (!TestNotNull(TEXT("harness: settings subsystem"), Settings)) { return; }
		Settings->InitializeFromDefinitions(TArray<FSettingDefinition>(), SettingsTestPrivate::MakeUniqueSlotName(TEXT("SaveUiMenu")));

		TStrongObjectPtr<UTestSaveTabMenu> MenuHolder(NewObject<UTestSaveTabMenu>(Ctx.Env.GameInstance.Get(), UTestSaveTabMenu::StaticClass(), NAME_None, RF_Transient));
		UTestSaveTabMenu* Menu = MenuHolder.Get();
		if (!TestNotNull(TEXT("harness: menu"), Menu)) { return; }
		Menu->Initialize();
		if (!TestTrue(TEXT("harness: RowsContainer bound"), Menu->bBindingsOk)) { return; }

		// A fresh panel that nobody initialized yet
		TStrongObjectPtr<UTestSaveSlotsPanel> OtherPanel(NewObject<UTestSaveSlotsPanel>(Ctx.Env.GameInstance.Get(), UTestSaveSlotsPanel::StaticClass(), NAME_None, RF_Transient));
		if (!TestTrue(TEXT("harness: panel"), OtherPanel.IsValid())) { return; }
		Menu->SavesTab = OtherPanel.Get();

		IPlayerUIWidget::Execute_InitializeForPlayer(Menu, Controller, nullptr);
		Controller->OpenUI(SaveUITest::SettingsUIId);

		TestEqual(TEXT("the Saves tab got its controller through the menu and refreshes on opening"), OtherPanel->RefreshCount, 1);
	});

	// A confirmation belongs to the dialog of the menu that showed it: it must not be answerable after the menu was closed or reopened.
	// Mutation: HandleUIOpenChanged does not call CancelPending -> the ConfirmPending after the close (or after the reopening) deletes Manual1, red;
	//           CancelPending only on close -> the case "requested while closed, then opened" deletes Manual1, red;
	//           CancelPending only on open -> the case "requested open, then closed" deletes Manual1, red;
	//           the Id of the changed UI is not checked -> the unrelated UI keeps no confirmation, red.
	It("C6 a pending confirmation does not survive the closing or the opening of the Settings menu", [this]()
	{
		if (!RequireHarness()) { return; }
		if (!TestTrue(TEXT("harness: Manual1 written"), WriteSlot(SaveSlotNames::Manual1))) { return; }
		Controller->OpenUI(SaveUITest::SettingsUIId);
		Panel->ClearRecords();

		// Requested while the menu is open, then the menu closes
		Panel->RequestAction(ESaveSlotAction::Delete, SaveSlotNames::Manual1);
		if (!TestTrue(TEXT("harness: Delete waits for its confirmation"), Panel->HasPendingConfirmation())) { return; }
		Controller->CloseUI(SaveUITest::SettingsUIId);
		TestFalse(TEXT("closing the menu dropped the pending confirmation"), Panel->HasPendingConfirmation());
		Panel->ConfirmPending();
		TestTrue(TEXT("a late ConfirmPending after the close deletes nothing"), SlotExists(SaveSlotNames::Manual1));

		// Requested while the menu is closed, then the menu opens
		Panel->RequestAction(ESaveSlotAction::Delete, SaveSlotNames::Manual1);
		if (!TestTrue(TEXT("harness: Delete waits again"), Panel->HasPendingConfirmation())) { return; }
		Controller->OpenUI(SaveUITest::SettingsUIId);
		TestFalse(TEXT("opening the menu dropped the pending confirmation"), Panel->HasPendingConfirmation());
		Panel->ConfirmPending();
		TestTrue(TEXT("a ConfirmPending after the reopening deletes nothing"), SlotExists(SaveSlotNames::Manual1));

		// Another UI opening or closing is none of this panel's business
		Panel->RequestAction(ESaveSlotAction::Delete, SaveSlotNames::Manual1);
		Controller->OnUIOpenChanged.Broadcast(FName(TEXT("SomeOtherUi")), true);
		Controller->OnUIOpenChanged.Broadcast(FName(TEXT("SomeOtherUi")), false);
		TestTrue(TEXT("an unrelated UI keeps the pending confirmation"), Panel->HasPendingConfirmation());
		Panel->ConfirmPending();
		TestFalse(TEXT("which then still runs"), SlotExists(SaveSlotNames::Manual1));

		// Dropping a confirmation is silent: the only status is the Deleted of the confirmed one
		TestEqual(TEXT("no parasitic status from the cancellations"), Panel->Statuses.Num(), 1);
		TestTrue(TEXT("and it is the Deleted of Manual1"), LastStatusIs(ESaveStatus::Deleted, SaveSlotNames::Manual1));
	});

	// Mutation: SelectTab does not cancel -> the ConfirmPending after the change deletes Manual1, red;
	//           SelectTab cancels also when the tab does not change -> the last block loses its confirmation, red.
	It("C6 a pending confirmation does not survive a real change of tab but a repeated selection keeps it", [this]()
	{
		if (!RequireHarness()) { return; }
		if (!TestTrue(TEXT("harness: Manual1 written"), WriteSlot(SaveSlotNames::Manual1))) { return; }
		TStrongObjectPtr<UTestSaveTabMenu> MenuHolder(NewObject<UTestSaveTabMenu>(Ctx.Env.GameInstance.Get(), UTestSaveTabMenu::StaticClass(), NAME_None, RF_Transient));
		UTestSaveTabMenu* Menu = MenuHolder.Get();
		if (!TestNotNull(TEXT("harness: menu"), Menu)) { return; }
		Menu->Initialize();
		if (!TestTrue(TEXT("harness: RowsContainer bound"), Menu->bBindingsOk)) { return; }
		Menu->SavesTab = Panel.Get();
		Panel->ClearRecords();

		// Settings -> Saves
		Panel->RequestAction(ESaveSlotAction::Delete, SaveSlotNames::Manual1);
		if (!TestTrue(TEXT("harness: Delete waits for its confirmation"), Panel->HasPendingConfirmation())) { return; }
		Menu->SelectTab(ESettingsTab::Saves);
		TestFalse(TEXT("entering the Saves tab dropped the pending confirmation"), Panel->HasPendingConfirmation());
		Panel->ConfirmPending();
		TestTrue(TEXT("a ConfirmPending after the change of tab deletes nothing"), SlotExists(SaveSlotNames::Manual1));

		// Saves -> Settings
		Panel->RequestAction(ESaveSlotAction::Delete, SaveSlotNames::Manual1);
		Menu->SelectTab(ESettingsTab::Settings);
		TestFalse(TEXT("leaving the Saves tab dropped the pending confirmation"), Panel->HasPendingConfirmation());
		Panel->ConfirmPending();
		TestTrue(TEXT("a ConfirmPending after leaving the tab deletes nothing"), SlotExists(SaveSlotNames::Manual1));

		// Same tab again: no change, so the confirmation stays answerable
		Panel->RequestAction(ESaveSlotAction::Delete, SaveSlotNames::Manual1);
		Menu->SelectTab(ESettingsTab::Settings);
		TestTrue(TEXT("selecting the current tab keeps the pending confirmation"), Panel->HasPendingConfirmation());
		Panel->ConfirmPending();
		TestFalse(TEXT("which then runs"), SlotExists(SaveSlotNames::Manual1));
		TestEqual(TEXT("no parasitic status from the cancellations"), Panel->Statuses.Num(), 1);
	});

	// ---------------------------------------------------------------------------------------------------------------------
	// C9 metadata
	// ---------------------------------------------------------------------------------------------------------------------

	// Mutation: a key mapped to the wrong field -> red; an absent key not replaced by a dash -> red; the date taken raw instead of by the table -> red.
	It("C9 the header metadata fills the texts of the row and an absent key shows a dash", [this]()
	{
		if (!RequireHarness()) { return; }
		Participant->Metadata.Add(FName(TEXT("Wave")), TEXT("Wave 7"));
		Participant->Metadata.Add(FName(TEXT("Servants")), TEXT("3 servants"));
		Participant->Metadata.Add(FName(TEXT("PlayTime")), TEXT("1h 02min"));
		if (!TestTrue(TEXT("harness: Manual1 written with metadata"), WriteSlot(SaveSlotNames::Manual1))) { return; }
		Participant->Metadata.Remove(FName(TEXT("Servants")));
		Participant->Metadata.Remove(FName(TEXT("PlayTime")));
		if (!TestTrue(TEXT("harness: Manual2 written with the wave only"), WriteSlot(SaveSlotNames::Manual2))) { return; }

		Panel->Refresh();
		const FSaveSlotView Full = GetView(SaveSlotNames::Manual1);
		TestEqual(TEXT("wave text"), Full.WaveText.ToString(), FString(TEXT("Wave 7")));
		TestEqual(TEXT("servants text"), Full.ServantsText.ToString(), FString(TEXT("3 servants")));
		TestEqual(TEXT("play time text"), Full.PlayTimeText.ToString(), FString(TEXT("1h 02min")));

		const FSaveSlotView Partial = GetView(SaveSlotNames::Manual2);
		TestEqual(TEXT("the key that is present"), Partial.WaveText.ToString(), FString(TEXT("Wave 7")));
		TestEqual(TEXT("an absent servants key is a dash"), Partial.ServantsText.ToString(), DashString());
		TestEqual(TEXT("an absent play time key is a dash"), Partial.PlayTimeText.ToString(), DashString());

		// The date is the saved UTC time shown in the local time zone of the player
		FSaveSlotHeader Header;
		if (!TestTrue(TEXT("harness: header readable"), Ctx.Env.Save->ReadSlotHeader(SaveSlotNames::Manual1.ToString(), Header))) { return; }
		TestEqual(TEXT("date text"), Full.DateText.ToString(), FText::AsDateTime(Header.SavedAtUtc).ToString());
	});

	// ---------------------------------------------------------------------------------------------------------------------
	// C10 statuses
	// ---------------------------------------------------------------------------------------------------------------------

	// Mutation: any action announces a fixed status -> red; Created not refreshing the rows -> the view still shows an empty slot, red.
	It("C10 each successful action announces its status and updates the rows", [this]()
	{
		if (!RequireHarness()) { return; }
		Panel->ClearRecords();

		Panel->RequestAction(ESaveSlotAction::Save, SaveSlotNames::Manual1);
		TestTrue(TEXT("Create: Saved"), LastStatusIs(ESaveStatus::Saved, SaveSlotNames::Manual1));
		ExpectView(TEXT("Manual1 after Create"), SaveSlotNames::Manual1, true, true, true, true, true);

		Panel->RequestAction(ESaveSlotAction::Save, SaveSlotNames::Manual1);
		Panel->ConfirmPending();
		TestTrue(TEXT("Overwrite: Saved"), LastStatusIs(ESaveStatus::Saved, SaveSlotNames::Manual1));

		Panel->RequestAction(ESaveSlotAction::Load, SaveSlotNames::Manual1);
		Panel->ConfirmPending();
		TestTrue(TEXT("Load: LoadRequested"), LastStatusIs(ESaveStatus::LoadRequested, SaveSlotNames::Manual1));

		Panel->RequestAction(ESaveSlotAction::Delete, SaveSlotNames::Manual1);
		Panel->ConfirmPending();
		TestTrue(TEXT("Delete: Deleted"), LastStatusIs(ESaveStatus::Deleted, SaveSlotNames::Manual1));
		ExpectView(TEXT("Manual1 after Delete"), SaveSlotNames::Manual1, false, false, true, false, false);
		TestEqual(TEXT("four statuses in all"), Panel->Statuses.Num(), 4);
	});

	// A failed write keeps the old file and does not touch the rows.
	// Mutation: Failed not reported (status Saved) -> red; the rows refreshed after a failure -> RefreshCount changes, red;
	//           the failure of SaveGame ignored -> status Saved, red.
	It("C10 a failed Save announces Failed and changes neither the file nor the rows", [this]()
	{
		if (!RequireHarness()) { return; }
		// One refused SaveGame per attempt (Overwrite of Manual1, then Create of Manual3), each reported once by the core
		AddExpectedMessagePlain(TEXT("participant 'Demo' wrote a NaN or infinite value, nothing written, slot 'Manual1' unchanged"),
			ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
		AddExpectedMessagePlain(TEXT("participant 'Demo' wrote a NaN or infinite value, nothing written, slot 'Manual3' unchanged"),
			ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
		if (!TestTrue(TEXT("harness: Manual1 written"), WriteSlot(SaveSlotNames::Manual1))) { return; }
		Panel->Refresh();
		const TArray<FSaveSlotView> ViewsBefore = Panel->GetSlotViews();
		TArray<uint8> BytesBefore;
		ReadBytes(SaveSlotNames::Manual1, BytesBefore);
		Panel->ClearRecords();

		// A participant that writes a NaN makes the core refuse the whole save
		Participant->NonFinite = ESaveTestNonFinite::NaNFloat;
		Panel->RequestAction(ESaveSlotAction::Save, SaveSlotNames::Manual1);
		Panel->ConfirmPending();

		TestTrue(TEXT("Failed"), LastStatusIs(ESaveStatus::Failed, SaveSlotNames::Manual1));
		TestEqual(TEXT("the rows were not recomputed"), Panel->RefreshCount, 0);
		TestTrue(TEXT("the rows are unchanged"), SameViews(ViewsBefore, Panel->GetSlotViews()));
		TArray<uint8> BytesAfter;
		ReadBytes(SaveSlotNames::Manual1, BytesAfter);
		TestTrue(TEXT("the old file is intact"), BytesAfter == BytesBefore);

		// A failed Create leaves the slot empty
		Panel->RequestAction(ESaveSlotAction::Save, SaveSlotNames::Manual3);
		TestTrue(TEXT("a failed Create announces Failed"), LastStatusIs(ESaveStatus::Failed, SaveSlotNames::Manual3));
		TestFalse(TEXT("and creates no file"), SlotExists(SaveSlotNames::Manual3));
	});

#if PLATFORM_WINDOWS
	// Windows refuses to delete a file that is open for reading (the engine opens it with FILE_SHARE_READ only): a way to make the real DeleteSlot fail.
	// Mutation: the result of DeleteSlot ignored (status Deleted whatever happens) or the rows refreshed after a failure -> red.
	It("C10 a failed Delete announces Failed and keeps the row", [this]()
	{
		if (!RequireHarness()) { return; }
		if (!TestTrue(TEXT("harness: Manual1 written"), WriteSlot(SaveSlotNames::Manual1))) { return; }
		Panel->Refresh();
		const TArray<FSaveSlotView> ViewsBefore = Panel->GetSlotViews();
		Panel->ClearRecords();

		const FString Path = Ctx.Env.SlotFile(SaveSlotNames::Manual1.ToString());
		TUniquePtr<IFileHandle> Held(FPlatformFileManager::Get().GetPlatformFile().OpenRead(*Path));
		if (!TestTrue(TEXT("harness: the file is held open"), Held.IsValid())) { return; }

		Panel->RequestAction(ESaveSlotAction::Delete, SaveSlotNames::Manual1);
		Panel->ConfirmPending();
		const bool bStillThere = IFileManager::Get().FileExists(*Path);
		Held.Reset();
		if (!TestTrue(TEXT("harness: the operating system kept the open file (otherwise this test does not apply)"), bStillThere)) { return; }

		TestTrue(TEXT("Failed"), LastStatusIs(ESaveStatus::Failed, SaveSlotNames::Manual1));
		TestEqual(TEXT("the rows were not recomputed"), Panel->RefreshCount, 0);
		TestTrue(TEXT("the rows are unchanged"), SameViews(ViewsBefore, Panel->GetSlotViews()));
	});
#endif

	// Mutation: Auto accepts Save or Delete -> red; an unknown slot name accepted -> a file Manual9 appears, red; a refusal reported as LockedByWave outside a wave -> red.
	It("C10 refused actions announce Failed and touch nothing", [this]()
	{
		if (!RequireHarness()) { return; }
		if (!TestTrue(TEXT("harness: Auto written"), WriteSlot(SaveSlotNames::Auto))) { return; }
		TArray<uint8> AutoBefore;
		ReadBytes(SaveSlotNames::Auto, AutoBefore);
		const int32 WritesBefore = Participant->WriteCalls;
		Panel->ClearRecords();

		// Auto is never written or deleted by hand
		Panel->RequestAction(ESaveSlotAction::Save, SaveSlotNames::Auto);
		TestTrue(TEXT("Save on Auto: Failed (not a wave lock)"), LastStatusIs(ESaveStatus::Failed, SaveSlotNames::Auto));
		Panel->RequestAction(ESaveSlotAction::Delete, SaveSlotNames::Auto);
		TestTrue(TEXT("Delete on Auto: Failed"), LastStatusIs(ESaveStatus::Failed, SaveSlotNames::Auto));
		TArray<uint8> AutoAfter;
		ReadBytes(SaveSlotNames::Auto, AutoAfter);
		TestTrue(TEXT("Auto is intact"), AutoAfter == AutoBefore);

		// An empty slot cannot be deleted or loaded
		Panel->RequestAction(ESaveSlotAction::Delete, SaveSlotNames::Manual2);
		TestTrue(TEXT("Delete of an empty slot: Failed"), LastStatusIs(ESaveStatus::Failed, SaveSlotNames::Manual2));
		Panel->RequestAction(ESaveSlotAction::Load, SaveSlotNames::Manual2);
		TestTrue(TEXT("Load of an empty slot: Failed"), LastStatusIs(ESaveStatus::Failed, SaveSlotNames::Manual2));

		// A slot that is not one of the four
		Panel->RequestAction(ESaveSlotAction::Save, FName(TEXT("Manual9")));
		TestTrue(TEXT("unknown slot: Failed"), LastStatusIs(ESaveStatus::Failed, FName(TEXT("Manual9"))));
		TestFalse(TEXT("no file for the unknown slot"), Ctx.Env.Save->DoesSlotExist(TEXT("Manual9")));

		TestEqual(TEXT("five refusals"), Panel->Statuses.Num(), 5);
		TestEqual(TEXT("no confirmation for a refusal"), Panel->Confirmations.Num(), 0);
		TestEqual(TEXT("the participant was never asked to write"), Participant->WriteCalls, WritesBefore);
		TestEqual(TEXT("no load"), Panel->LoadCalls.Num(), 0);
	});

	// Mutation: the panel dereferences a missing save subsystem -> crash, red; a missing subsystem reported as success -> red.
	It("C10 without a save subsystem every action fails cleanly", [this]()
	{
		if (!RequireHarness()) { return; }
		Panel->SetupForTest(nullptr, nullptr);
		Panel->ClearRecords();

		Panel->Refresh();
		TestEqual(TEXT("the four rows are still built"), Panel->GetSlotViews().Num(), 4);
		ExpectView(TEXT("no subsystem Manual1"), SaveSlotNames::Manual1, false, false, false, false, false);

		Panel->RequestAction(ESaveSlotAction::Save, SaveSlotNames::Manual1);
		TestTrue(TEXT("Failed"), LastStatusIs(ESaveStatus::Failed, SaveSlotNames::Manual1));
		TestFalse(TEXT("nothing was written"), SlotExists(SaveSlotNames::Manual1));
	});

	// Main menu (docs/specs/main-menu.md, criterion 10): the controller of the main menu says its save slots are unavailable (there is no world to
	// save, and a load would reload the menu). Save and Load are then refused by the panel, whatever the slot, with no confirmation either. The same
	// slots and the same panel class are first driven by the default controller (slots available), so that "everything is refused" can not pass.
	// The refusal runs FIRST (before the control writes the files): bytes are compared with the state written here.
	// Mutation (critical): CheckAction ignoring AreSaveSlotsAvailable -> the overwrite changes Manual1, the create writes Manual2 and the loads reach
	//           ExecuteLoad, red; the refusal limited to an occupied slot (the empty-slot create is not covered by the confirmation path) -> Manual2
	//           appears, red; the refusal limited to Save (or to Load) -> the other half is red; bCanSave still true in the view -> red;
	//           the refusal applied whatever the controller says (always false) -> the control half is red.
	It("MM Save and Load are refused when the controller says the save slots are unavailable and work as before otherwise", [this]()
	{
		if (!RequireHarness()) { return; }
		if (!TestTrue(TEXT("harness: Manual1 written"), WriteSlot(SaveSlotNames::Manual1))) { return; }
		if (!TestTrue(TEXT("harness: Auto written"), WriteSlot(SaveSlotNames::Auto))) { return; }

		// The state a refused Save would overwrite: a different value, so that a write is visible in the bytes.
		Participant->IntValue = 2;
		TArray<uint8> Manual1Before;
		TArray<uint8> AutoBefore;
		ReadBytes(SaveSlotNames::Manual1, Manual1Before);
		ReadBytes(SaveSlotNames::Auto, AutoBefore);
		const int32 WritesBefore = Participant->WriteCalls;

		ATestNoSaveSlotsController* NoSlots = Ctx.World->SpawnActorDeferred<ATestNoSaveSlotsController>(
			ATestNoSaveSlotsController::StaticClass(), FTransform::Identity, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (!TestNotNull(TEXT("harness: controller without save slots"), NoSlots)) { return; }
		FUIWidgetEntry SettingsEntry;
		SettingsEntry.Id = SaveUITest::SettingsUIId;
		SettingsEntry.WidgetClass = UTestPlayerUIWidget::StaticClass();
		NoSlots->SetEntries({ SettingsEntry });
		NoSlots->FinishSpawning(FTransform::Identity);
		TestFalse(TEXT("harness: the controller reports its slots unavailable"), NoSlots->AreSaveSlotsAvailable());
		TestTrue(TEXT("harness: the default test controller reports them available"), Controller->AreSaveSlotsAvailable());

		TStrongObjectPtr<UTestSaveSlotsPanel> LockedPanel(
			NewObject<UTestSaveSlotsPanel>(Ctx.Env.GameInstance.Get(), UTestSaveSlotsPanel::StaticClass(), NAME_None, RF_Transient));
		if (!TestTrue(TEXT("harness: panel for the menu controller"), LockedPanel.IsValid())) { return; }
		LockedPanel->ProbeController = NoSlots;
		IPlayerUIWidget::Execute_InitializeForPlayer(LockedPanel.Get(), NoSlots, nullptr);
		LockedPanel->ClearRecords();

		// Views: nothing can be saved (occupied row and empty row)
		LockedPanel->Refresh();
		const FSaveSlotView* OccupiedView = LockedPanel->GetSlotViews().FindByPredicate([](const FSaveSlotView& View) { return View.SlotName == SaveSlotNames::Manual1; });
		const FSaveSlotView* EmptyView = LockedPanel->GetSlotViews().FindByPredicate([](const FSaveSlotView& View) { return View.SlotName == SaveSlotNames::Manual2; });
		if (TestTrue(TEXT("harness: the rows exist"), OccupiedView != nullptr && EmptyView != nullptr))
		{
			TestFalse(TEXT("bCanSave is false on an occupied slot"), OccupiedView->bCanSave);
			TestFalse(TEXT("bCanSave is false on an empty slot"), EmptyView->bCanSave);
		}

		// Actions: overwrite, create, load of a manual slot and load of Auto, each one confirmed if (wrongly) asked
		LockedPanel->RequestAction(ESaveSlotAction::Save, SaveSlotNames::Manual1);
		LockedPanel->ConfirmPending();
		LockedPanel->RequestAction(ESaveSlotAction::Save, SaveSlotNames::Manual2);
		LockedPanel->ConfirmPending();
		LockedPanel->RequestAction(ESaveSlotAction::Load, SaveSlotNames::Manual1);
		LockedPanel->ConfirmPending();
		LockedPanel->RequestAction(ESaveSlotAction::Load, SaveSlotNames::Auto);
		LockedPanel->ConfirmPending();

		TArray<uint8> Manual1After;
		TArray<uint8> AutoAfter;
		ReadBytes(SaveSlotNames::Manual1, Manual1After);
		ReadBytes(SaveSlotNames::Auto, AutoAfter);
		TestTrue(TEXT("refused Save: the file of Manual1 is unchanged"), Manual1After == Manual1Before);
		TestTrue(TEXT("Auto is unchanged"), AutoAfter == AutoBefore);
		TestFalse(TEXT("refused create: no file for Manual2"), SlotExists(SaveSlotNames::Manual2));
		TestEqual(TEXT("the participant was never asked to write (SaveGame not called)"), Participant->WriteCalls, WritesBefore);
		TestEqual(TEXT("refused Load: ExecuteLoad never called"), LockedPanel->LoadCalls.Num(), 0);
		TestEqual(TEXT("no confirmation dialog for a refused action"), LockedPanel->Confirmations.Num(), 0);
		TestFalse(TEXT("nothing is left pending"), LockedPanel->HasPendingConfirmation());

		// Control: same files, same panel class, default controller (slots available): the actions work as before
		Panel->ClearRecords();
		Panel->Refresh();
		TestTrue(TEXT("control: bCanSave is true on an occupied slot"), GetView(SaveSlotNames::Manual1).bCanSave);
		TestTrue(TEXT("control: bCanSave is true on an empty slot"), GetView(SaveSlotNames::Manual2).bCanSave);

		Panel->RequestAction(ESaveSlotAction::Save, SaveSlotNames::Manual2);
		TestTrue(TEXT("control: the create runs at once"), SlotExists(SaveSlotNames::Manual2));
		Panel->RequestAction(ESaveSlotAction::Save, SaveSlotNames::Manual1);
		Panel->ConfirmPending();
		TArray<uint8> Manual1Overwritten;
		ReadBytes(SaveSlotNames::Manual1, Manual1Overwritten);
		TestTrue(TEXT("control: the confirmed overwrite changes the file"), Manual1Overwritten != Manual1Before);
		Controller->OpenUI(SaveUITest::SettingsUIId);
		Panel->RequestAction(ESaveSlotAction::Load, SaveSlotNames::Manual1);
		Panel->ConfirmPending();
		TestEqual(TEXT("control: the confirmed Load reaches ExecuteLoad"), Panel->LoadCalls.Num(), 1);
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
