// Automation Specs for UWaveSpawnerSubsystem (registry, IsWaveActive) and UWaveAutosaveSubsystem (autosave of the Auto slot at the end of a wave).
// Source of truth: docs/specs/save-ui.md (removed at merge), acceptance criteria C7 and C8.
//
// Real objects only: a test world whose subsystems (registry, autosave) are the real ones, the real USaveSubsystem on a temporary folder
// (FSaveUIWorld), the real AEnemyWaveSpawner driven with test soldiers. A wave is cleared exactly as in the game: its soldier is destroyed and the
// spawner broadcasts OnWaveCleared synchronously from OnDestroyed. The world is ticked through TickTestWorld (no real waiting).
// A fake participant (USaveTestParticipant) is registered: its WriteCalls count the saves and the content of the Auto file tells WHEN the state was read.
// Every test lists its mutation: the change of behaviour that must turn it red.
//
// Not automated (PIE by Timeo): the real placed spawner of Lvl_Principal, a real wave with the real soldiers, the order of BeginPlay in a real level
// (here the spawner also begins play after the subsystems, which is the order UWorld::BeginPlay guarantees: subsystems first, then the actors).

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/SaveUITestHelpers.h"
#include "Enemies/EnemyWaveSpawner.h"
#include "Enemies/WaveSpawnerSubsystem.h"
#include "GameSave/SaveSlotNames.h"
#include "GameSave/WaveAutosaveSubsystem.h"
#include "Save/SaveSubsystem.h"
#include "Dom/JsonObject.h"
#include "UObject/StrongObjectPtr.h"

namespace WaveAutosaveSpecPrivate
{
	TArray<FEnemyWaveEntry> Waves(int32 WaveCount)
	{
		TArray<FEnemyWaveEntry> Result;
		for (int32 Index = 0; Index < WaveCount; ++Index)
		{
			Result.Add(SaveUITest::MakeWaveEntry(1));
		}
		return Result;
	}

	// Seconds the world is ticked to pass the 5 s interval between two waves (with a margin).
	constexpr int32 TicksPastInterval = 110;
}

// ---------------------------------------------------------------------------------------------------------------------
// C8 registry
// ---------------------------------------------------------------------------------------------------------------------

BEGIN_DEFINE_SPEC(FWaveSpawnerRegistrySpec, "SpookySpores.Enemies.WaveSpawnerRegistry",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

	SaveUITest::FSaveUIWorld Ctx;
	bool bReady = false;
	UWaveSpawnerSubsystem* Registry = nullptr;

	bool RequireHarness();

END_DEFINE_SPEC(FWaveSpawnerRegistrySpec)

bool FWaveSpawnerRegistrySpec::RequireHarness()
{
	if (!bReady)
	{
		AddError(TEXT("Harness problem (save environment, world or registry unavailable): the assertions of this test did not run."));
	}
	return bReady;
}

void FWaveSpawnerRegistrySpec::Define()
{
	using namespace WaveAutosaveSpecPrivate;

	BeforeEach([this]()
	{
		bReady = false;
		Registry = nullptr;
		if (!Ctx.Start(*this))
		{
			return;
		}
		Registry = Ctx.World->GetSubsystem<UWaveSpawnerSubsystem>();
		bReady = Registry != nullptr;
	});

	AfterEach([this]()
	{
		Registry = nullptr;
		Ctx.Stop();
		bReady = false;
	});

	// Mutation: the last spawner wins -> GetWaveSpawner is the second, red; the second is accepted silently (no Error) -> the expected Error is missing, red;
	//           UnregisterSpawner clears whatever the argument -> the ignored second clears the first, red; Unregister never clears -> red.
	It("C8 the first registered spawner wins and an ignored one cannot unregister it", [this]()
	{
		if (!RequireHarness()) { return; }
		TestNull(TEXT("no spawner registered yet"), Registry->GetWaveSpawner());

		AEnemyWaveSpawner* First = SaveUITest::SpawnWaveSpawner(Ctx.World, Waves(1), 5.0);
		if (!TestNotNull(TEXT("harness: first spawner"), First)) { return; }
		TestTrue(TEXT("a spawner registers itself when it begins play"), Registry->GetWaveSpawner() == First);

		AddExpectedMessage(TEXT("Several wave spawners"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1, false);
		AEnemyWaveSpawner* Second = SaveUITest::SpawnWaveSpawner(Ctx.World, Waves(1), 5.0);
		if (!TestNotNull(TEXT("harness: second spawner"), Second)) { return; }
		TestTrue(TEXT("the first one stays registered"), Registry->GetWaveSpawner() == First);

		Registry->UnregisterSpawner(Second);
		TestTrue(TEXT("the ignored spawner cannot unregister the first"), Registry->GetWaveSpawner() == First);

		Registry->UnregisterSpawner(First);
		TestNull(TEXT("the registered spawner can unregister itself"), Registry->GetWaveSpawner());
	});

	// Mutation: IsWaveActive = bIsRunning alone -> true between two waves, red; always true once started -> true after the last wave, red;
	//           never true -> red at the first assertion after StartWaves.
	It("C8 IsWaveActive is false before between and after the waves and true during a wave", [this]()
	{
		if (!RequireHarness()) { return; }
		AEnemyWaveSpawner* Spawner = SaveUITest::SpawnWaveSpawner(Ctx.World, Waves(2), 5.0);
		if (!TestNotNull(TEXT("harness: spawner"), Spawner)) { return; }

		TestFalse(TEXT("before the first wave"), Spawner->IsWaveActive());

		Spawner->StartWaves();
		TestTrue(TEXT("first wave in progress"), Spawner->IsWaveActive());
		TestEqual(TEXT("harness: first wave"), Spawner->GetWaveIndex(), 0);

		SaveUITest::DestroySoldiers(Ctx.World);
		TestFalse(TEXT("first wave cleared: between two waves"), Spawner->IsWaveActive());
		Ctx.Tick(60); // 3 s of the 5 s interval
		TestFalse(TEXT("still between two waves while the interval runs"), Spawner->IsWaveActive());

		Ctx.Tick(60);
		TestEqual(TEXT("harness: second wave started"), Spawner->GetWaveIndex(), 1);
		TestTrue(TEXT("second wave in progress"), Spawner->IsWaveActive());

		SaveUITest::DestroySoldiers(Ctx.World);
		Ctx.Tick(40);
		TestFalse(TEXT("after the last wave"), Spawner->IsWaveActive());
	});

	// Mutation: StopWaves leaves the activity flag on (IsWaveActive reads something StopWaves does not reset) -> red.
	It("C8 IsWaveActive is false once the waves are stopped", [this]()
	{
		if (!RequireHarness()) { return; }
		AEnemyWaveSpawner* Spawner = SaveUITest::SpawnWaveSpawner(Ctx.World, Waves(2), 5.0);
		if (!TestNotNull(TEXT("harness: spawner"), Spawner)) { return; }
		Spawner->StartWaves();
		if (!TestTrue(TEXT("harness: wave in progress"), Spawner->IsWaveActive())) { return; }

		Spawner->StopWaves();

		TestFalse(TEXT("stopped mid-wave"), Spawner->IsWaveActive());
	});
}

// ---------------------------------------------------------------------------------------------------------------------
// C7 autosave
// ---------------------------------------------------------------------------------------------------------------------

BEGIN_DEFINE_SPEC(FWaveAutosaveSpec, "SpookySpores.GameSave.WaveAutosave",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

	SaveUITest::FSaveUIWorld Ctx;
	bool bReady = false;
	TStrongObjectPtr<USaveTestParticipant> Participant;

	bool RequireHarness();
	bool SlotExists(FName SlotName) const;
	bool ReadDemoInt(FName SlotName, int32& OutValue) const;
	// A real spawner with WaveCount waves of one soldier and a 5 s interval, not started. Null (and an error) if the harness failed.
	AEnemyWaveSpawner* MakeSpawner(int32 WaveCount);

END_DEFINE_SPEC(FWaveAutosaveSpec)

bool FWaveAutosaveSpec::RequireHarness()
{
	if (!bReady)
	{
		AddError(TEXT("Harness problem (save environment, world or participant unavailable): the assertions of this test did not run."));
	}
	return bReady;
}

bool FWaveAutosaveSpec::SlotExists(FName SlotName) const
{
	return Ctx.Env.Save->DoesSlotExist(SlotName.ToString());
}

bool FWaveAutosaveSpec::ReadDemoInt(FName SlotName, int32& OutValue) const
{
	const TSharedPtr<FJsonObject> Root = Ctx.Env.ReadJson(SlotName.ToString());
	const TSharedPtr<FJsonObject> Data = SaveTest::SectionData(Root, TEXT("Demo"));
	return Data.IsValid() && Data->TryGetNumberField(TEXT("Int"), OutValue);
}

AEnemyWaveSpawner* FWaveAutosaveSpec::MakeSpawner(int32 WaveCount)
{
	AEnemyWaveSpawner* Spawner = SaveUITest::SpawnWaveSpawner(Ctx.World, WaveAutosaveSpecPrivate::Waves(WaveCount), 5.0);
	if (Spawner == nullptr)
	{
		AddError(TEXT("Harness problem: the wave spawner could not be built."));
	}
	return Spawner;
}

void FWaveAutosaveSpec::Define()
{
	using namespace WaveAutosaveSpecPrivate;

	BeforeEach([this]()
	{
		bReady = false;
		if (!Ctx.Start(*this))
		{
			return;
		}
		Participant.Reset(NewObject<USaveTestParticipant>(GetTransientPackage()));
		Participant->Key = FName(TEXT("Demo"));
		Participant->IntValue = 1;
		bReady = Ctx.Env.Save->RegisterParticipant(Participant.Get());
	});

	AfterEach([this]()
	{
		Participant.Reset();
		Ctx.Stop();
		bReady = false;
	});

	// Mutation: the autosave also listens to OnWaveStarted -> a write at the start of the wave, red.
	It("C7 the start of a wave writes nothing", [this]()
	{
		if (!RequireHarness()) { return; }
		AEnemyWaveSpawner* Spawner = MakeSpawner(2);
		if (!TestNotNull(TEXT("harness: spawner"), Spawner)) { return; }

		Spawner->StartWaves();
		Ctx.Tick(40);

		TestEqual(TEXT("no save during a wave"), Participant->WriteCalls, 0);
		TestFalse(TEXT("no Auto file"), SlotExists(SaveSlotNames::Auto));
	});

	// Mutation: the write happens inside OnWaveCleared (no SetTimerForNextTick) -> Auto exists before the tick and holds 1, not 42, red;
	//           the autosave never subscribes (or after the spawner began play) -> no Auto at all, red;
	//           the write goes to a manual slot -> Manual1 changes or Manual2 appears, red.
	It("C7 a cleared wave writes Auto on the next frame with the state of that frame and touches no manual slot", [this]()
	{
		if (!RequireHarness()) { return; }
		if (!TestTrue(TEXT("harness: Manual1 written"), Ctx.Env.Save->SaveGame(SaveSlotNames::Manual1.ToString()))) { return; }
		TArray<uint8> ManualBefore;
		if (!TestTrue(TEXT("harness: bytes of Manual1"), Ctx.Env.ReadBytes(SaveSlotNames::Manual1.ToString(), ManualBefore))) { return; }
		const int32 WritesBefore = Participant->WriteCalls;
		AEnemyWaveSpawner* Spawner = MakeSpawner(2);
		if (!TestNotNull(TEXT("harness: spawner"), Spawner)) { return; }
		Spawner->StartWaves();
		if (!TestEqual(TEXT("harness: one soldier"), SaveUITest::FindSoldiers(Ctx.World).Num(), 1)) { return; }

		SaveUITest::DestroySoldiers(Ctx.World); // OnWaveCleared is broadcast right here
		TestFalse(TEXT("nothing is written inside the broadcast: no Auto yet"), SlotExists(SaveSlotNames::Auto));
		TestEqual(TEXT("the participant was not asked to write yet"), Participant->WriteCalls, WritesBefore);
		Participant->IntValue = 42; // the state of the next frame

		Ctx.Tick(1);

		TestTrue(TEXT("Auto exists after one frame"), SlotExists(SaveSlotNames::Auto));
		TestEqual(TEXT("exactly one save"), Participant->WriteCalls, WritesBefore + 1);
		int32 Stored = 0;
		TestTrue(TEXT("Auto holds the state read on the next frame"), ReadDemoInt(SaveSlotNames::Auto, Stored) && Stored == 42);
		TArray<uint8> ManualAfter;
		Ctx.Env.ReadBytes(SaveSlotNames::Manual1.ToString(), ManualAfter);
		TestTrue(TEXT("Manual1 is byte for byte intact"), ManualAfter == ManualBefore);
		TestFalse(TEXT("Manual2 was not created"), SlotExists(SaveSlotNames::Manual2));
		TestFalse(TEXT("Manual3 was not created"), SlotExists(SaveSlotNames::Manual3));
	});

	// Mutation: the last wave also subscribes OnAllWavesCleared -> a second write after the last wave, red;
	//           a write only for the first wave (a one-shot subscription) -> the second count stays 1, red;
	//           OnWaveStarted of the second wave writes -> the middle count is 2, red.
	It("C7 one write per cleared wave and a single write for the last wave", [this]()
	{
		if (!RequireHarness()) { return; }
		AEnemyWaveSpawner* Spawner = MakeSpawner(2);
		if (!TestNotNull(TEXT("harness: spawner"), Spawner)) { return; }
		Spawner->StartWaves();

		SaveUITest::DestroySoldiers(Ctx.World);
		Ctx.Tick(1);
		TestEqual(TEXT("first wave cleared: one write"), Participant->WriteCalls, 1);

		Ctx.Tick(TicksPastInterval);
		if (!TestEqual(TEXT("harness: second wave started"), Spawner->GetWaveIndex(), 1)) { return; }
		TestEqual(TEXT("second wave started: still one write"), Participant->WriteCalls, 1);

		SaveUITest::DestroySoldiers(Ctx.World); // last wave: OnWaveCleared then OnAllWavesCleared
		Ctx.Tick(1);
		TestEqual(TEXT("last wave cleared: one more write"), Participant->WriteCalls, 2);

		Ctx.Tick(40);
		TestEqual(TEXT("nothing more afterwards"), Participant->WriteCalls, 2);
	});

	// A spawner refused by the registry is not the spawner of the world: its waves do not autosave.
	// Mutation: the registry announces every spawner (also the ignored one) -> the autosave listens to the second and writes, red.
	It("C7 only the registered spawner triggers the autosave", [this]()
	{
		if (!RequireHarness()) { return; }
		AEnemyWaveSpawner* First = MakeSpawner(1);
		if (!TestNotNull(TEXT("harness: first spawner"), First)) { return; }
		AddExpectedMessage(TEXT("Several wave spawners"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1, false);
		AEnemyWaveSpawner* Second = MakeSpawner(1);
		if (!TestNotNull(TEXT("harness: second spawner"), Second)) { return; }

		Second->StartWaves();
		SaveUITest::DestroySoldiers(Ctx.World);
		Ctx.Tick(5);

		TestEqual(TEXT("the ignored spawner's wave wrote nothing"), Participant->WriteCalls, 0);
		TestFalse(TEXT("no Auto file"), SlotExists(SaveSlotNames::Auto));
	});

	// The registry announces a spawner only once: a spawner registered before the autosave listens must be picked up when it connects.
	// The world's autosave is disconnected first (Deinitialize) to rebuild that state: a world subsystem can not be initialized twice from a test.
	// Mutation: ConnectToRegistry does not bind the spawner the registry already holds -> no write after the wave, red.
	It("C7 a spawner registered before the autosave listens still triggers it", [this]()
	{
		if (!RequireHarness()) { return; }
		UWaveAutosaveSubsystem* Autosave = Ctx.World->GetSubsystem<UWaveAutosaveSubsystem>();
		UWaveSpawnerSubsystem* Registry = Ctx.World->GetSubsystem<UWaveSpawnerSubsystem>();
		if (!TestTrue(TEXT("harness: the world has the autosave and the registry"), Autosave != nullptr && Registry != nullptr)) { return; }
		Autosave->Deinitialize();
		AEnemyWaveSpawner* Spawner = MakeSpawner(2);
		if (!TestNotNull(TEXT("harness: spawner"), Spawner)) { return; }
		if (!TestTrue(TEXT("harness: the spawner is registered"), Registry->GetWaveSpawner() == Spawner)) { return; }

		Spawner->StartWaves();
		SaveUITest::DestroySoldiers(Ctx.World);
		Ctx.Tick(1);
		if (!TestEqual(TEXT("precondition: a disconnected autosave writes nothing"), Participant->WriteCalls, 0)) { return; }
		Ctx.Tick(TicksPastInterval);
		if (!TestEqual(TEXT("harness: second wave started"), Spawner->GetWaveIndex(), 1)) { return; }

		Autosave->ConnectToRegistry(*Registry);
		SaveUITest::DestroySoldiers(Ctx.World);
		Ctx.Tick(1);

		TestEqual(TEXT("the already registered spawner now autosaves: one write"), Participant->WriteCalls, 1);
		TestTrue(TEXT("and it went to Auto"), SlotExists(SaveSlotNames::Auto));
	});

	// Mutation: a failed write is silent (no warning) -> the capture finds no line, red; the failure breaks the subscription or asserts -> the next wave
	//           writes nothing, red.
	It("C7 a failed autosave is logged and does not stop the next ones", [this]()
	{
		if (!RequireHarness()) { return; }
		// Exactly one refused write (the first wave): the core reports it, then the autosave reports that it failed
		AddExpectedMessagePlain(TEXT("participant 'Demo' wrote a NaN or infinite value, nothing written, slot 'Auto' unchanged"),
			ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
		AddExpectedMessagePlain(TEXT("WaveAutosave: writing the slot 'Auto' failed"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		SaveTest::FSaveLogCapture Capture;
		AEnemyWaveSpawner* Spawner = MakeSpawner(2);
		if (!TestNotNull(TEXT("harness: spawner"), Spawner)) { return; }
		Spawner->StartWaves();

		Participant->NonFinite = ESaveTestNonFinite::NaNFloat; // the core refuses the whole save
		SaveUITest::DestroySoldiers(Ctx.World);
		Ctx.Tick(1);

		TestFalse(TEXT("no Auto file after the failed write"), SlotExists(SaveSlotNames::Auto));
		GLog->FlushThreadedLogs();
		bool bWarned = false;
		for (const SaveTest::FSaveLogCapture::FLine& Line : Capture.Lines)
		{
			bWarned |= (Line.Verbosity & ELogVerbosity::VerbosityMask) <= ELogVerbosity::Warning && Line.Text.Contains(TEXT("WaveAutosave"));
		}
		TestTrue(TEXT("the failure is logged as a warning by the autosave"), bWarned);

		Participant->NonFinite = ESaveTestNonFinite::None;
		Ctx.Tick(TicksPastInterval);
		SaveUITest::DestroySoldiers(Ctx.World);
		Ctx.Tick(1);
		TestTrue(TEXT("the next wave autosaves normally"), SlotExists(SaveSlotNames::Auto));
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
