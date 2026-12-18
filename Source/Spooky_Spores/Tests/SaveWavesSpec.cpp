// Automation Spec for block 3 of docs/specs/save-5b2.md (removed at merge): the wave spawner (AEnemyWaveSpawner) as a keyed save participant.
// Criteria C6 and C7. Written from the spec and the public headers only: no .cpp of Source/ was read.
//
// World: SaveSpec::FFixture (real USaveSubsystem on a temporary folder: the real wave autosave writes its Auto slot THERE, and the real Auto.json of
// the developer is guarded), the REAL AEnemyWaveSpawner driven with test soldiers (ATestEnemySoldier). A wave is cleared exactly as in the game: its
// soldier is destroyed. Time advances only through TickTestWorld. The spawner registers itself at BeginPlay (spawned after the attachment).
// To tell a restored state from the live one, the spawner is put in ANOTHER state before every load (StopWaves then StartWaves: wave 0 in progress).
// The timer value is observed through the world time of the OnWaveStarted event (UEnemyWaveTestListener records it), never through a private timer.
// Every test lists its mutation: the change of behaviour that must turn it red.
//
// Not covered here: the real placed spawner of Lvl_Principal and the real soldiers, soldiers already present at a direct LoadGame (they stay,
// StopWaves does not destroy them: not asserted), the real level reload.

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/SaveSpecHelpers.h"
#include "Tests/EnemyTestActors.h"
#include "Enemies/EnemySoldier.h"
#include "Enemies/EnemyWaveSpawner.h"
#include "EngineUtils.h"
#include "Save/SaveSubsystem.h"
#include "UObject/StrongObjectPtr.h"

namespace SaveWavesSpecPrivate
{
	const FString SlotA(TEXT("Manual1"));

	// Waiting interval used by every scenario: unusual on purpose (the class default is 180, the other numbers below are 3, 9, 12).
	constexpr double Interval = 12.0;

	struct FForgedVariant
	{
		const TCHAR* Name;
		TFunction<void(const TSharedPtr<FJsonObject>& Data)> Apply;
	};
}

BEGIN_DEFINE_SPEC(FSaveWavesSpec, "SpookySpores.Save.Waves",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

	SaveSpec::FFixture Fx;
	TStrongObjectPtr<UEnemyWaveTestListener> Listener;

	bool Open();
	void IgnoreLogs();
	AEnemyWaveSpawner* MakeSpawner(int32 WaveCount, bool bAutoStart = false, double FirstDelay = 180.0);
	// Binds a fresh listener to the spawner (events counted from now on).
	void Listen(AEnemyWaveSpawner* Spawner);
	// Puts the spawner in a state that differs from every saved one: wave 0 in progress.
	void Scramble(AEnemyWaveSpawner* Spawner) const;
	TSharedPtr<FJsonObject> DataOf(const TSharedPtr<FJsonObject>& Root, AEnemyWaveSpawner* Spawner) const;
	FString WaveMetadata(const FString& Slot) const;
	int32 SoldierCount() const;

END_DEFINE_SPEC(FSaveWavesSpec)

bool FSaveWavesSpec::Open()
{
	Listener.Reset();
	return Fx.StartWorld(*this);
}

void FSaveWavesSpec::IgnoreLogs()
{
	AddExpectedMessage(TEXT(".*"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
}

AEnemyWaveSpawner* FSaveWavesSpec::MakeSpawner(int32 WaveCount, bool bAutoStart, double FirstDelay)
{
	AEnemyWaveSpawner* Spawner = SaveSpec::SpawnSpawner(Fx.World, WaveCount, SaveWavesSpecPrivate::Interval, bAutoStart, FirstDelay);
	if (Spawner == nullptr)
	{
		AddError(TEXT("Harness problem: the wave spawner could not be built."));
	}
	return Spawner;
}

void FSaveWavesSpec::Listen(AEnemyWaveSpawner* Spawner)
{
	Listener.Reset(NewObject<UEnemyWaveTestListener>());
	Listener->World = Fx.World;
	Spawner->OnWaveStarted.AddDynamic(Listener.Get(), &UEnemyWaveTestListener::HandleWaveStarted);
	Spawner->OnWaveCleared.AddDynamic(Listener.Get(), &UEnemyWaveTestListener::HandleWaveCleared);
}

void FSaveWavesSpec::Scramble(AEnemyWaveSpawner* Spawner) const
{
	Spawner->StopWaves();
	Spawner->StartWaves();
}

TSharedPtr<FJsonObject> FSaveWavesSpec::DataOf(const TSharedPtr<FJsonObject>& Root, AEnemyWaveSpawner* Spawner) const
{
	return SaveTest::SectionData(Root, Spawner->GetSaveKey().ToString());
}

FString FSaveWavesSpec::WaveMetadata(const FString& Slot) const
{
	FSaveSlotHeader Header;
	if (!Fx.Env.Save->ReadSlotHeader(Slot, Header))
	{
		return TEXT("<header unreadable>");
	}
	const FString* Text = Header.Metadata.Find(FName(TEXT("Wave")));
	return Text != nullptr ? *Text : FString(TEXT("<absent>"));
}

int32 FSaveWavesSpec::SoldierCount() const
{
	return SaveUITest::FindSoldiers(Fx.World).Num();
}

void FSaveWavesSpec::Define()
{
	using namespace SaveWavesSpecPrivate;

	BeforeEach([this]()
	{
		Listener.Reset();
		Fx.Begin();
	});

	AfterEach([this]()
	{
		Listener.Reset();
		Fx.End(*this);
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// C6
	// ------------------------------------------------------------------------------------------------------------------------------

	// Three waves, interval 12. Wave 0 cleared, wave 1 started (12.2 s later), cleared: 3.0 s of the 12 have passed, 9.0 remain, and the index is 1
	// (not 0: an off-by-one on the index is visible). The state is saved, then changed (wave 0 in progress), then loaded: the index is back, nothing
	// is active, no event is replayed, and wave 2 starts 9 s after the load: not after 12 (the interval), not at once, not never.
	// Mutation: the timer is re-armed with WaveInterval instead of the remaining time -> wave 2 starts at +12, the time line turns red;
	//           the timer is not re-armed -> no wave 2, red; the old timer is not cleared and the new one is added -> wave 2 starts twice, red;
	//           the index is written or restored with an offset -> the index line turns red; ReadSave emits OnWaveStarted / OnWaveCleared -> the
	//           event count is not 0 right after the load, red; the load leaves a wave active -> IsWaveActive is true, red;
	//           the header counts the waves wrong ((index) instead of (index + 1) for a waiting spawner) -> "1/3" instead of "2/3", red.
	It("C6 a spawner waiting between two waves keeps its index and starts the next wave after the saved remaining time", [this]()
	{
		if (!Open()) { return; }
		AEnemyWaveSpawner* Spawner = MakeSpawner(3);
		if (Spawner == nullptr) { return; }
		Spawner->StartWaves();
		SaveUITest::DestroySoldiers(Fx.World);
		Fx.Tick(Interval + 0.2);
		if (!TestTrue(TEXT("harness: wave 1 in progress"), Spawner->IsWaveActive() && Spawner->GetWaveIndex() == 1)) { return; }
		SaveUITest::DestroySoldiers(Fx.World);
		Fx.Tick(3.0);
		if (!TestTrue(TEXT("harness: waiting before wave 2 (index 1)"), !Spawner->IsWaveActive() && Spawner->GetWaveIndex() == 1)) { return; }

		TestTrue(TEXT("SaveGame returns true"), Fx.Env.Save->SaveGame(SlotA));
		const TSharedPtr<FJsonObject> Data = DataOf(Fx.Env.ReadJson(SlotA), Spawner);
		if (!TestTrue(TEXT("the spawner registered itself at BeginPlay: its section is in the file"), Data.IsValid())) { return; }
		bool bRunning = false;
		TestTrue(TEXT("Running is written and true"), Data->TryGetBoolField(TEXT("Running"), bRunning) && bRunning);
		SaveSpec::ExpectNear(*this, TEXT("WaveIndex written"), SaveSpec::Num(Data, TEXT("WaveIndex")), 1.0, 0.0);
		const double WrittenRemaining = SaveSpec::Num(Data, TEXT("TimerRemaining"));
		SaveSpec::ExpectNear(*this, TEXT("TimerRemaining written is the remaining time (12 - 3)"), WrittenRemaining, Interval - 3.0, 0.1);
		TestEqual(TEXT("the header says 2 waves cleared out of 3"), WaveMetadata(SlotA), FString(TEXT("2/3")));

		Scramble(Spawner);
		if (!TestTrue(TEXT("harness: the live spawner is in another state (wave 0 in progress)"), Spawner->IsWaveActive() && Spawner->GetWaveIndex() == 0)) { return; }
		Listen(Spawner);
		const double LoadTime = Fx.World->GetTimeSeconds();
		FSaveLoadReport Report;
		TestTrue(TEXT("LoadGame"), Fx.Env.Save->LoadGameWithReport(SlotA, Report));
		TestEqual(TEXT("the section is not refused"), Report.Refused, 0);
		TestTrue(TEXT("the section is applied"), Report.Applied >= 1);
		TestEqual(TEXT("the wave index is restored"), Spawner->GetWaveIndex(), 1);
		TestFalse(TEXT("no wave is active after the read"), Spawner->IsWaveActive());
		TestEqual(TEXT("no OnWaveStarted at the read"), Listener->Count(EnemyTest::EWaveEvent::Started), 0);
		TestEqual(TEXT("no OnWaveCleared at the read"), Listener->Count(EnemyTest::EWaveEvent::Cleared), 0);

		Fx.Tick(8.5);
		TestEqual(TEXT("nothing starts before the saved remaining time"), Listener->Count(EnemyTest::EWaveEvent::Started), 0);
		Fx.Tick(1.5);
		TestEqual(TEXT("wave 2 started exactly once"), Listener->Count(EnemyTest::EWaveEvent::Started), 1);
		const double StartedAt = Listener->TimeOf(EnemyTest::EWaveEvent::Started, 2);
		TestTrue(TEXT("it is wave 2 (the index 1 was restored)"), StartedAt >= 0.0);
		// Compared with the value really written, in a window (never earlier, at most TimerArmLatencyTicks ticks later), not with a deduced constant.
		SaveSpec::ExpectTimerFired(*this, TEXT("wave 2 starts at the written remaining time after the load (not after 12)"), StartedAt - LoadTime, WrittenRemaining);
	});

	// A spawner that finished its last wave (nothing running, index 1 of 2, no timer) must still be finished after a load: it does not restart.
	// Mutation: !Running is restored by calling StartWaves, or by arming a timer -> an event or a soldier appears, red;
	//           a TimerRemaining is written for a finished spawner -> the HasField line turns red; the index is not restored -> the index line turns red;
	//           the header counts a finished spawner as (index) -> "1/2" instead of "2/2", red.
	It("C6 a spawner that finished its waves is still finished after a load", [this]()
	{
		if (!Open()) { return; }
		AEnemyWaveSpawner* Spawner = MakeSpawner(2);
		if (Spawner == nullptr) { return; }
		Spawner->StartWaves();
		SaveUITest::DestroySoldiers(Fx.World);
		Fx.Tick(Interval + 0.2);
		if (!TestTrue(TEXT("harness: wave 1 in progress"), Spawner->IsWaveActive() && Spawner->GetWaveIndex() == 1)) { return; }
		SaveUITest::DestroySoldiers(Fx.World);
		Fx.Tick(0.2);
		if (!TestTrue(TEXT("harness: all waves cleared"), !Spawner->IsWaveActive() && Spawner->GetWaveIndex() == 1)) { return; }

		TestTrue(TEXT("SaveGame returns true"), Fx.Env.Save->SaveGame(SlotA));
		const TSharedPtr<FJsonObject> Data = DataOf(Fx.Env.ReadJson(SlotA), Spawner);
		if (!TestTrue(TEXT("the spawner's section is in the file"), Data.IsValid())) { return; }
		bool bRunning = true;
		TestTrue(TEXT("Running is written and false"), Data->TryGetBoolField(TEXT("Running"), bRunning) && !bRunning);
		TestFalse(TEXT("no timer is running: no TimerRemaining"), Data->HasField(TEXT("TimerRemaining")));
		TestEqual(TEXT("the header says 2 waves cleared out of 2"), WaveMetadata(SlotA), FString(TEXT("2/2")));

		Scramble(Spawner);
		Listen(Spawner);
		const int32 SoldiersBefore = SoldierCount();
		FSaveLoadReport Report;
		TestTrue(TEXT("LoadGame"), Fx.Env.Save->LoadGameWithReport(SlotA, Report));
		TestEqual(TEXT("not refused"), Report.Refused, 0);
		TestEqual(TEXT("the index of the last wave is restored"), Spawner->GetWaveIndex(), 1);
		TestFalse(TEXT("no wave is active"), Spawner->IsWaveActive());
		Fx.Tick(2.0 * Interval + 5.0);
		TestEqual(TEXT("it never restarts: no event"), Listener->Events.Num(), 0);
		TestEqual(TEXT("and no soldier is spawned"), SoldierCount(), SoldiersBefore);
	});

	// Mutation: "never started" is restored as started (or the index as 0) -> the index line or the event line turns red;
	//           the header of a spawner that never started is not "0/3" -> red.
	It("C6 a spawner that never started stays unstarted after a load", [this]()
	{
		if (!Open()) { return; }
		AEnemyWaveSpawner* Spawner = MakeSpawner(3);
		if (Spawner == nullptr) { return; }
		if (!TestEqual(TEXT("harness: never started"), Spawner->GetWaveIndex(), -1)) { return; }
		TestTrue(TEXT("SaveGame returns true"), Fx.Env.Save->SaveGame(SlotA));
		const TSharedPtr<FJsonObject> Data = DataOf(Fx.Env.ReadJson(SlotA), Spawner);
		if (!TestTrue(TEXT("the spawner's section is in the file"), Data.IsValid())) { return; }
		TestFalse(TEXT("no timer is running: no TimerRemaining"), Data->HasField(TEXT("TimerRemaining")));
		SaveSpec::ExpectNear(*this, TEXT("WaveIndex written is -1"), SaveSpec::Num(Data, TEXT("WaveIndex")), -1.0, 0.0);
		TestEqual(TEXT("the header says 0 waves cleared out of 3"), WaveMetadata(SlotA), FString(TEXT("0/3")));

		Scramble(Spawner);
		Listen(Spawner);
		const int32 SoldiersBefore = SoldierCount();
		FSaveLoadReport Report;
		TestTrue(TEXT("LoadGame"), Fx.Env.Save->LoadGameWithReport(SlotA, Report));
		TestEqual(TEXT("not refused"), Report.Refused, 0);
		TestEqual(TEXT("the index is back to -1"), Spawner->GetWaveIndex(), -1);
		TestFalse(TEXT("no wave is active"), Spawner->IsWaveActive());
		Fx.Tick(2.0 * Interval);
		TestEqual(TEXT("it never starts by itself: no event"), Listener->Events.Num(), 0);
		TestEqual(TEXT("and no soldier is spawned"), SoldierCount(), SoldiersBefore);
	});

	// The auto-start delay of a spawner that has not started yet is saved as a remaining time (20 s delay, 5 s passed): after the load the first wave
	// starts after 15 s (not after the full 20, not at once, not never). The spawner is stopped before the load (that clears the timer of its
	// BeginPlay): only the read can re-arm it.
	// Mutation: the delay is re-armed with FirstWaveDelay -> wave 0 starts at +20, red; not re-armed -> never, red; re-armed with WaveInterval (12)
	//           -> starts at +12, red; written as Running -> the Running line turns red.
	It("C6 the auto-start delay of an unstarted spawner is re-armed with its remaining time", [this]()
	{
		if (!Open()) { return; }
		AEnemyWaveSpawner* Spawner = MakeSpawner(2, true, 20.0);
		if (Spawner == nullptr) { return; }
		Fx.Tick(5.0);
		if (!TestTrue(TEXT("harness: the delay is running, nothing started yet"), SoldierCount() == 0 && Spawner->GetWaveIndex() == -1)) { return; }
		TestTrue(TEXT("SaveGame returns true"), Fx.Env.Save->SaveGame(SlotA));
		const TSharedPtr<FJsonObject> Data = DataOf(Fx.Env.ReadJson(SlotA), Spawner);
		if (!TestTrue(TEXT("the spawner's section is in the file"), Data.IsValid())) { return; }
		bool bRunning = true;
		TestTrue(TEXT("Running is written and false"), Data->TryGetBoolField(TEXT("Running"), bRunning) && !bRunning);
		SaveSpec::ExpectNear(*this, TEXT("WaveIndex is -1"), SaveSpec::Num(Data, TEXT("WaveIndex")), -1.0, 0.0);
		const double WrittenDelay = SaveSpec::Num(Data, TEXT("TimerRemaining"));
		SaveSpec::ExpectNear(*this, TEXT("TimerRemaining is the remaining delay (20 - 5)"), WrittenDelay, 15.0, 0.1);

		Spawner->StopWaves(); // clears the auto-start timer
		Listen(Spawner);
		const double LoadTime = Fx.World->GetTimeSeconds();
		FSaveLoadReport Report;
		TestTrue(TEXT("LoadGame"), Fx.Env.Save->LoadGameWithReport(SlotA, Report));
		TestEqual(TEXT("not refused"), Report.Refused, 0);
		TestFalse(TEXT("no wave is active after the read"), Spawner->IsWaveActive());
		TestEqual(TEXT("no event at the read"), Listener->Events.Num(), 0);
		Fx.Tick(14.0);
		TestEqual(TEXT("nothing starts before the remaining delay"), Listener->Count(EnemyTest::EWaveEvent::Started), 0);
		Fx.Tick(2.0);
		TestEqual(TEXT("wave 0 started exactly once"), Listener->Count(EnemyTest::EWaveEvent::Started), 1);
		const double StartedAt = Listener->TimeOf(EnemyTest::EWaveEvent::Started, 0);
		TestTrue(TEXT("it is wave 0"), StartedAt >= 0.0);
		// Compared with the value really written, in a window (never earlier, at most TimerArmLatencyTicks ticks later), not with a deduced constant.
		SaveSpec::ExpectTimerFired(*this, TEXT("wave 0 starts at the written remaining delay after the load (not after 20)"), StartedAt - LoadTime, WrittenDelay);
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// C7
	// ------------------------------------------------------------------------------------------------------------------------------

	// One valid file (3 waves, waiting before wave 2: Running, index 1, 9 s), then one variant per invalid value. Before every load the spawner is in
	// another state (wave 0 in progress): a refusal must leave it exactly so. The control (the pristine file) is accepted first.
	// Mutation: a validation is missing -> that variant is applied (Refused 0, the index changes), red; the section is applied before it is
	//           validated -> the index changes although it is refused, red; StopWaves is called before the validation -> the wave is no longer
	//           active after a refusal, red; an off-by-one on "Running needs an index <= Waves.Num()-2" -> the index 2 variant is applied, red.
	It("C7 an invalid spawner section is refused and the spawner is left as it was", [this]()
	{
		if (!Open()) { return; }
		IgnoreLogs();
		AEnemyWaveSpawner* Spawner = MakeSpawner(3);
		if (Spawner == nullptr) { return; }
		Spawner->StartWaves();
		SaveUITest::DestroySoldiers(Fx.World);
		Fx.Tick(Interval + 0.2);
		SaveUITest::DestroySoldiers(Fx.World);
		Fx.Tick(3.0);
		if (!TestTrue(TEXT("harness: waiting before wave 2 (index 1)"), !Spawner->IsWaveActive() && Spawner->GetWaveIndex() == 1)) { return; }
		TestTrue(TEXT("SaveGame returns true"), Fx.Env.Save->SaveGame(SlotA));
		const TSharedPtr<FJsonObject> Pristine = Fx.Env.ReadJson(SlotA);
		const FString Key = Spawner->GetSaveKey().ToString();

		Scramble(Spawner);
		FSaveLoadReport Control;
		TestTrue(TEXT("control: LoadGame of the unforged file"), Fx.LoadForged(*this, SlotA, Pristine, [](const TSharedPtr<FJsonObject>&) {}, Control));
		TestEqual(TEXT("control: the unforged file is accepted"), Control.Refused, 0);
		TestEqual(TEXT("control: its index is restored"), Spawner->GetWaveIndex(), 1);

		TArray<FForgedVariant> Variants;
		Variants.Add({ TEXT("WaveIndex equal to the number of waves"), [](const TSharedPtr<FJsonObject>& Data) { Data->SetNumberField(TEXT("WaveIndex"), 3.0); } });
		Variants.Add({ TEXT("Running with the last index"), [](const TSharedPtr<FJsonObject>& Data) { Data->SetNumberField(TEXT("WaveIndex"), 2.0); } });
		Variants.Add({ TEXT("WaveIndex below -1"), [](const TSharedPtr<FJsonObject>& Data) { Data->SetNumberField(TEXT("WaveIndex"), -2.0); } });
		Variants.Add({ TEXT("Running without a timer"), [](const TSharedPtr<FJsonObject>& Data) { Data->RemoveField(TEXT("TimerRemaining")); } });
		Variants.Add({ TEXT("not Running with an index and a timer"), [](const TSharedPtr<FJsonObject>& Data) { Data->SetBoolField(TEXT("Running"), false); } });
		Variants.Add({ TEXT("TimerRemaining 0"), [](const TSharedPtr<FJsonObject>& Data) { Data->SetNumberField(TEXT("TimerRemaining"), 0.0); } });
		Variants.Add({ TEXT("TimerRemaining negative"), [](const TSharedPtr<FJsonObject>& Data) { Data->SetNumberField(TEXT("TimerRemaining"), -3.0); } });
		Variants.Add({ TEXT("TimerRemaining above 86400"), [](const TSharedPtr<FJsonObject>& Data) { Data->SetNumberField(TEXT("TimerRemaining"), 86401.0); } });
		Variants.Add({ TEXT("Running missing"), [](const TSharedPtr<FJsonObject>& Data) { Data->RemoveField(TEXT("Running")); } });
		Variants.Add({ TEXT("WaveIndex missing"), [](const TSharedPtr<FJsonObject>& Data) { Data->RemoveField(TEXT("WaveIndex")); } });
		Variants.Add({ TEXT("another class"), [](const TSharedPtr<FJsonObject>& Data) { Data->SetStringField(TEXT("Class"), TEXT("/Script/Engine.StaticMeshActor")); } });

		for (const FForgedVariant& Variant : Variants)
		{
			Scramble(Spawner);
			if (!TestTrue(TEXT("harness: wave 0 in progress before the variant"), Spawner->IsWaveActive() && Spawner->GetWaveIndex() == 0)) { return; }
			FSaveLoadReport Report;
			const bool bLoaded = Fx.LoadForged(*this, SlotA, Pristine, [&Variant, &Key](const TSharedPtr<FJsonObject>& Root)
			{
				const TSharedPtr<FJsonObject> Data = SaveTest::SectionData(Root, Key);
				if (Data.IsValid()) { Variant.Apply(Data); }
			}, Report);
			if (!TestTrue(FString::Printf(TEXT("harness: %s: file written and load called"), Variant.Name), bLoaded)) { continue; }
			TestEqual(FString::Printf(TEXT("%s: the section is refused"), Variant.Name), Report.Refused, 1);
			TestEqual(FString::Printf(TEXT("%s: nothing applied"), Variant.Name), Report.Applied, 0);
			TestEqual(FString::Printf(TEXT("%s: the index is unchanged"), Variant.Name), Spawner->GetWaveIndex(), 0);
			TestTrue(FString::Printf(TEXT("%s: the wave in progress is still in progress"), Variant.Name), Spawner->IsWaveActive());
		}
	});

	// A wave in progress at the write (possible through the API) is written as "waiting before that same wave": Running, the previous index and a
	// FULL interval. Wave 1 is in progress (index 1): the file says index 0 and 12 s. Loaded, the spawner starts wave 1 again after 12 s.
	// Mutation: the index of the wave in progress is written as it is (1) -> the index line turns red; no TimerRemaining (there is no timer in a wave)
	//           -> the field line turns red; TimerRemaining written as 0 or as a stale value -> red; the header counts the wave in progress as cleared
	//           ("2/3") -> the header line turns red; the restored wave starts at once -> the time line turns red.
	It("C7 a wave in progress is written as waiting before that same wave with a full interval", [this]()
	{
		if (!Open()) { return; }
		AEnemyWaveSpawner* Spawner = MakeSpawner(3);
		if (Spawner == nullptr) { return; }
		Spawner->StartWaves();
		SaveUITest::DestroySoldiers(Fx.World);
		Fx.Tick(Interval + 0.2);
		if (!TestTrue(TEXT("harness: wave 1 in progress"), Spawner->IsWaveActive() && Spawner->GetWaveIndex() == 1)) { return; }

		TestTrue(TEXT("SaveGame returns true"), Fx.Env.Save->SaveGame(SlotA));
		const TSharedPtr<FJsonObject> Data = DataOf(Fx.Env.ReadJson(SlotA), Spawner);
		if (!TestTrue(TEXT("the spawner's section is in the file"), Data.IsValid())) { return; }
		bool bRunning = false;
		TestTrue(TEXT("Running is true"), Data->TryGetBoolField(TEXT("Running"), bRunning) && bRunning);
		SaveSpec::ExpectNear(*this, TEXT("WaveIndex written is index - 1"), SaveSpec::Num(Data, TEXT("WaveIndex")), 0.0, 0.0);
		SaveSpec::ExpectNear(*this, TEXT("TimerRemaining written is a full WaveInterval"), SaveSpec::Num(Data, TEXT("TimerRemaining")), Interval, 0.01);
		TestEqual(TEXT("the header says 1 wave cleared out of 3 (the wave in progress does not count)"), WaveMetadata(SlotA), FString(TEXT("1/3")));

		Scramble(Spawner);
		Listen(Spawner);
		const double LoadTime = Fx.World->GetTimeSeconds();
		FSaveLoadReport Report;
		TestTrue(TEXT("LoadGame"), Fx.Env.Save->LoadGameWithReport(SlotA, Report));
		TestEqual(TEXT("not refused"), Report.Refused, 0);
		TestEqual(TEXT("the restored index is the one before the wave"), Spawner->GetWaveIndex(), 0);
		TestFalse(TEXT("no wave is active after the read"), Spawner->IsWaveActive());
		Fx.Tick(Interval - 1.0);
		TestEqual(TEXT("wave 1 does not start before a full interval"), Listener->Count(EnemyTest::EWaveEvent::Started), 0);
		Fx.Tick(2.0);
		const double StartedAt = Listener->TimeOf(EnemyTest::EWaveEvent::Started, 1);
		TestTrue(TEXT("wave 1 starts again"), StartedAt >= 0.0);
		SaveSpec::ExpectTimerFired(*this, TEXT("a full interval after the load"), StartedAt - LoadTime, Interval);
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
