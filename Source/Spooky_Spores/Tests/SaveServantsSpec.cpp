// Automation Spec for block 2 of docs/specs/save-5b2.md (removed at merge): the servants as dynamic save actors (AServant) and the servant
// registry as a keyed participant (UServantSubsystem, the number counter). Criteria C4 and C5.
// Written from the spec and the public headers only: no .cpp of Source/ was read.
//
// World: SaveSpec::FFixture (real USaveSubsystem on a temporary folder, GameInstance attached after the world is created). The UServantSubsystem
// cannot register itself in Initialize in this harness: the tests register it by hand. Servants are real AServant actors (they register as
// dynamic actors at BeginPlay), spawned after the attachment, with the movement tick off (no floor, no NavMesh in the test world).
// The world is never ticked between a load and its assertions: the recreated servants have their movement tick on and would fall.
// Every test lists its mutation: the change of behaviour that must turn it red.
//
// Not covered here: the servant wandering again after a load (it needs a NavMesh), the real hand-over of a level reload, the registration of the
// subsystem in Initialize (PIE test of Timeo), a servant placed by hand in the level.

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/SaveSpecHelpers.h"
#include "Tests/ServantFieldTestHelpers.h"
#include "Tests/ServantTaskTestListener.h"
#include "Health/HealthComponent.h"
#include "Servants/Servant.h"
#include "Servants/ServantSubsystem.h"
#include "Servants/ServantTask.h"
#include "EngineUtils.h"
#include "UObject/StrongObjectPtr.h"

namespace SaveServantsSpecPrivate
{
	const FString SlotA(TEXT("Manual1"));

	// Plain names of EServantTask values: the way a file names a task (the reader accepts the short enum names).
	const TCHAR* TaskName(EServantTask Task)
	{
		switch (Task)
		{
		case EServantTask::AttackDefense: return TEXT("AttackDefense");
		case EServantTask::FieldHarvest: return TEXT("FieldHarvest");
		default: return TEXT("Unassigned");
		}
	}

	struct FExpectedServant
	{
		int32 Number;
		EServantTask Task;
		float Health;
		FVector Location;
	};
}

BEGIN_DEFINE_SPEC(FSaveServantsSpec, "SpookySpores.Save.Servants",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

	SaveSpec::FFixture Fx;
	TStrongObjectPtr<UServantTaskTestListener> Listener;

	bool Open();
	void IgnoreLogs();
	// The world's servant registry, registered as a save participant by hand.
	UServantSubsystem* UseRegistry();
	AServant* Spawn(const TCHAR* Name, const FVector& Where);
	void SetHealth(AServant* Servant, float Ratio) const;
	TArray<AServant*> LiveServants() const;

END_DEFINE_SPEC(FSaveServantsSpec)

bool FSaveServantsSpec::Open()
{
	Listener.Reset();
	return Fx.StartWorld(*this);
}

void FSaveServantsSpec::IgnoreLogs()
{
	AddExpectedMessage(TEXT(".*"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
}

UServantSubsystem* FSaveServantsSpec::UseRegistry()
{
	UServantSubsystem* Registry = Fx.World != nullptr ? Fx.World->GetSubsystem<UServantSubsystem>() : nullptr;
	if (!TestNotNull(TEXT("harness: the world has a UServantSubsystem"), Registry)) { return nullptr; }
	TestTrue(TEXT("harness: the servant registry registers as a save participant"), Fx.RegisterByHand(Registry));
	return Registry;
}

AServant* FSaveServantsSpec::Spawn(const TCHAR* Name, const FVector& Where)
{
	return ServantFieldTest::SpawnServant(Fx.World, Name, Where);
}

void FSaveServantsSpec::SetHealth(AServant* Servant, float Ratio) const
{
	Servant->GetHealthComponent_Implementation()->SetHealthPercent(Ratio);
}

TArray<AServant*> FSaveServantsSpec::LiveServants() const
{
	TArray<AServant*> Result;
	for (TActorIterator<AServant> Iter(Fx.World); Iter; ++Iter)
	{
		if (IsValid(*Iter))
		{
			Result.Add(*Iter);
		}
	}
	return Result;
}

void FSaveServantsSpec::Define()
{
	using namespace SaveServantsSpecPrivate;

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
	// C4
	// ------------------------------------------------------------------------------------------------------------------------------

	// Two worlds (a level reload): in the second one the registry starts at 0, so only a SAVED counter can give the next number. Five servants are
	// spawned (numbers 1..5), the highest is destroyed, another is killed: neither is written, and the counter written is 5 (not the number of
	// living servants, not their highest number). Tasks, healths and positions are all different, the healths are not MaxHealth.
	// Mutation: ReadSave of the servant sets the health before Super::BeginPlay -> the health component resets it to its maximum, every health line
	//           turns red; the task or the number is not restored -> its line turns red; the counter is written as the living count or the highest
	//           living number (3) -> the new servant gets 4, red; the counter is not read -> the new servant gets 1, red; a dead servant is written
	//           with a health of 0 -> the dynamic count is 4 and one is recreated, red.
	It("C4 three servants come back with their numbers tasks healths and positions and the next number follows the saved counter", [this]()
	{
		if (!Open()) { return; }
		UServantSubsystem* Registry = UseRegistry();
		if (Registry == nullptr) { return; }
		AServant* First = Spawn(TEXT("Srv1"), FVector(100.0, 0.0, 5000.0));
		AServant* Second = Spawn(TEXT("Srv2"), FVector(300.0, 200.0, 5100.0));
		AServant* Third = Spawn(TEXT("Srv3"), FVector(-400.0, 50.0, 4900.0));
		AServant* Fourth = Spawn(TEXT("Srv4"), FVector(0.0, 700.0, 5200.0));
		AServant* Fifth = Spawn(TEXT("Srv5"), FVector(0.0, -700.0, 5300.0));
		if (!TestTrue(TEXT("harness: five servants spawned"), First && Second && Third && Fourth && Fifth)) { return; }
		TestTrue(TEXT("harness: numbers 1 to 5 were handed out in spawn order"),
			Registry->GetServantNumber(First) == 1 && Registry->GetServantNumber(Second) == 2 && Registry->GetServantNumber(Third) == 3
			&& Registry->GetServantNumber(Fourth) == 4 && Registry->GetServantNumber(Fifth) == 5);
		TestTrue(TEXT("harness: task of the second"), ServantFieldTest::Assign(Fx.World, Second, EServantTask::AttackDefense));
		TestTrue(TEXT("harness: task of the third"), ServantFieldTest::Assign(Fx.World, Third, EServantTask::FieldHarvest));
		SetHealth(First, 0.8f);
		SetHealth(Second, 0.5f);
		SetHealth(Third, 0.25f);
		Fourth->Destroy();                // the highest number leaves for good
		EnemyTest::KillActor(Fifth);      // a dead servant is destroyed: it must never be written at 0
		TestFalse(TEXT("harness: the killed servant is gone"), IsValid(Fifth));
		TestEqual(TEXT("harness: three servants are alive"), Registry->GetServantCount(), 3);

		TestTrue(TEXT("SaveGame returns true"), Fx.Env.Save->SaveGame(SlotA));
		const TSharedPtr<FJsonObject> Root = Fx.Env.ReadJson(SlotA);
		TestEqual(TEXT("three dynamic entries: the destroyed and the killed servants are not written"), SaveTest::DynamicCount(Root), 3);
		SaveSpec::ExpectNear(*this, TEXT("the counter written is the last number handed out"),
			SaveSpec::Num(SaveTest::SectionData(Root, TEXT("Servants")), TEXT("LastServantNumber")), 5.0, 0.0);

		Fx.EndWorld();
		if (!Open()) { return; }
		UServantSubsystem* Registry2 = UseRegistry();
		if (Registry2 == nullptr) { return; }
		TestEqual(TEXT("harness: the new world has no servant"), Registry2->GetServantCount(), 0);

		FSaveLoadReport Report;
		TestTrue(TEXT("LoadGame"), Fx.Env.Save->LoadGameWithReport(SlotA, Report));
		TestEqual(TEXT("DynamicRecreated"), Report.DynamicRecreated, 3);
		TestEqual(TEXT("DynamicRejected"), Report.DynamicRejected, 0);
		TestEqual(TEXT("the registry counts three servants"), Registry2->GetServantCount(), 3);

		const TArray<FExpectedServant> Expected = {
			{ 1, EServantTask::Unassigned, 0.8f, FVector(100.0, 0.0, 5000.0) },
			{ 2, EServantTask::AttackDefense, 0.5f, FVector(300.0, 200.0, 5100.0) },
			{ 3, EServantTask::FieldHarvest, 0.25f, FVector(-400.0, 50.0, 4900.0) }
		};
		const TArray<AServant*> Live = LiveServants();
		TestEqual(TEXT("exactly three live servants (no half-built one is left)"), Live.Num(), 3);
		for (const FExpectedServant& Want : Expected)
		{
			AServant* Found = nullptr;
			for (AServant* Candidate : Live)
			{
				if (Registry2->GetServantNumber(Candidate) == Want.Number) { Found = Candidate; }
			}
			if (!TestNotNull(*FString::Printf(TEXT("a servant carries the number %d"), Want.Number), Found)) { continue; }
			TestTrue(FString::Printf(TEXT("servant %d: task"), Want.Number), Registry2->GetServantTask(Found) == Want.Task);
			SaveSpec::ExpectNear(*this, FString::Printf(TEXT("servant %d: health ratio (not MaxHealth)"), Want.Number),
				Found->GetHealthComponent_Implementation()->GetHealthPercent(), Want.Health, 1.0e-3);
			TestTrue(FString::Printf(TEXT("servant %d: position (got %s)"), Want.Number, *Found->GetActorLocation().ToString()),
				Found->GetActorLocation().Equals(Want.Location, 0.01));
		}

		AServant* Newcomer = Spawn(TEXT("SrvNew"), FVector(0.0, 0.0, 6000.0));
		if (!TestNotNull(TEXT("harness: a new servant spawned"), Newcomer)) { return; }
		TestEqual(TEXT("the new servant gets the saved counter + 1, although number 5 is gone"), Registry2->GetServantNumber(Newcomer), 6);
	});

	// Same world: the old servants must be destroyed (no duplicate) and the recreated ones are registered as dynamic actors again.
	// Mutation: the old servants are not destroyed by the load -> 4 live servants, red; the recreated servants are not registered at BeginPlay
	//           -> the second save has no dynamic entry, red; the task of an old servant survives -> the task line turns red.
	It("C4 a load in the same world destroys the old servants and leaves no duplicate", [this]()
	{
		if (!Open()) { return; }
		UServantSubsystem* Registry = UseRegistry();
		if (Registry == nullptr) { return; }
		AServant* First = Spawn(TEXT("Srv1"), FVector(100.0, 0.0, 5000.0));
		AServant* Second = Spawn(TEXT("Srv2"), FVector(300.0, 200.0, 5100.0));
		if (!TestTrue(TEXT("harness: two servants"), First != nullptr && Second != nullptr)) { return; }
		TestTrue(TEXT("harness: task of the first"), ServantFieldTest::Assign(Fx.World, First, EServantTask::FieldHarvest));
		TestTrue(TEXT("SaveGame returns true"), Fx.Env.Save->SaveGame(SlotA));

		TestTrue(TEXT("harness: the second servant changes task after the save"), ServantFieldTest::Assign(Fx.World, Second, EServantTask::AttackDefense));
		const TWeakObjectPtr<AServant> OldFirst(First);
		const TWeakObjectPtr<AServant> OldSecond(Second);
		FSaveLoadReport Report;
		TestTrue(TEXT("LoadGame"), Fx.Env.Save->LoadGameWithReport(SlotA, Report));
		TestEqual(TEXT("DynamicRecreated"), Report.DynamicRecreated, 2);
		TestFalse(TEXT("the first old servant is destroyed"), OldFirst.IsValid() && IsValid(OldFirst.Get()));
		TestFalse(TEXT("the second old servant is destroyed"), OldSecond.IsValid() && IsValid(OldSecond.Get()));
		TestEqual(TEXT("exactly two live servants"), LiveServants().Num(), 2);
		TestEqual(TEXT("exactly two registered servants"), Registry->GetServantCount(), 2);
		TestEqual(TEXT("the saved task assignments are back: one harvester"), Registry->GetServantsWithTask(EServantTask::FieldHarvest).Num(), 1);
		TestEqual(TEXT("and no attacker (the change made after the save is gone)"), Registry->GetServantsWithTask(EServantTask::AttackDefense).Num(), 0);

		TestTrue(TEXT("SaveGame after the load"), Fx.Env.Save->SaveGame(TEXT("After")));
		TestEqual(TEXT("the recreated servants registered themselves: the second save holds two entries"), SaveTest::DynamicCount(Fx.Env.ReadJson(TEXT("After"))), 2);
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// C5
	// ------------------------------------------------------------------------------------------------------------------------------

	// One file with 14 entries forged from a real one. World without any servant when it is loaded (so a broadcast can only come from a restore).
	// Valid: (7 AttackDefense 0.5) (7 FieldHarvest 0.6 = duplicate number) (1 AttackDefense 0.001 = lowest health and number)
	// (1000000 Unassigned 1.0 = highest number and health). Invalid: unknown task, the enum sentinel, health 0 / above 1 / negative, number 0 /
	// 1000001, and each of Task / Number / Health missing.
	// Mutation: a bound is missing or off by one -> that entry is recreated, the counts turn red; a rejected entry leaves a spawned and never
	//           finished servant -> the actor count line turns red; the duplicate keeps its number -> the number set has two 7, red;
	//           the restore broadcasts once for the registration and once for the assignment -> the listener count is 8, red;
	//           the counter is not raised above the largest restored number -> the duplicate gets 2 (not 8), red.
	It("C5 invalid servant entries are rejected without a spawn and a duplicate number gets a new one with one broadcast per servant", [this]()
	{
		if (!Open()) { return; }
		IgnoreLogs();
		UServantSubsystem* Registry = UseRegistry();
		if (Registry == nullptr) { return; }
		AServant* Original = Spawn(TEXT("Srv1"), FVector(100.0, 0.0, 5000.0));
		if (!TestNotNull(TEXT("harness: one servant"), Original)) { return; }
		TestTrue(TEXT("SaveGame returns true"), Fx.Env.Save->SaveGame(SlotA));
		const TSharedPtr<FJsonObject> Pristine = Fx.Env.ReadJson(SlotA);
		Original->Destroy();
		TestEqual(TEXT("harness: no servant is left"), Registry->GetServantCount(), 0);

		struct FEntry { TFunction<void(const TSharedPtr<FJsonObject>& Entry, const TSharedPtr<FJsonObject>& Data)> Apply; };
		TArray<FEntry> Entries;
		const auto Valid = [&Entries](double X, EServantTask Task, double Number, double Health)
		{
			Entries.Add({ [X, Task, Number, Health](const TSharedPtr<FJsonObject>& Entry, const TSharedPtr<FJsonObject>& Data)
			{
				SaveTest::SetLocationComponent(Entry, 0, X);
				Data->SetStringField(TEXT("Task"), TaskName(Task));
				Data->SetNumberField(TEXT("Number"), Number);
				Data->SetNumberField(TEXT("Health"), Health);
			} });
		};
		Valid(100.0, EServantTask::AttackDefense, 7.0, 0.5);
		Valid(200.0, EServantTask::FieldHarvest, 7.0, 0.6);
		Valid(300.0, EServantTask::AttackDefense, 1.0, 0.001);
		Valid(400.0, EServantTask::Unassigned, 1000000.0, 1.0);
		const int32 ValidCount = Entries.Num();
		const auto Invalid = [&Entries](TFunction<void(const TSharedPtr<FJsonObject>& Data)> Change)
		{
			Entries.Add({ [Change](const TSharedPtr<FJsonObject>&, const TSharedPtr<FJsonObject>& Data) { Change(Data); } });
		};
		Invalid([](const TSharedPtr<FJsonObject>& Data) { Data->SetStringField(TEXT("Task"), TEXT("Bogus")); });
		Invalid([](const TSharedPtr<FJsonObject>& Data) { Data->SetStringField(TEXT("Task"), TEXT("EServantTask_MAX")); });
		Invalid([](const TSharedPtr<FJsonObject>& Data) { Data->SetNumberField(TEXT("Health"), 0.0); });
		Invalid([](const TSharedPtr<FJsonObject>& Data) { Data->SetNumberField(TEXT("Health"), 1.5); });
		Invalid([](const TSharedPtr<FJsonObject>& Data) { Data->SetNumberField(TEXT("Health"), -0.2); });
		Invalid([](const TSharedPtr<FJsonObject>& Data) { Data->SetNumberField(TEXT("Number"), 0.0); });
		Invalid([](const TSharedPtr<FJsonObject>& Data) { Data->SetNumberField(TEXT("Number"), 1000001.0); });
		Invalid([](const TSharedPtr<FJsonObject>& Data) { Data->RemoveField(TEXT("Task")); });
		Invalid([](const TSharedPtr<FJsonObject>& Data) { Data->RemoveField(TEXT("Number")); });
		Invalid([](const TSharedPtr<FJsonObject>& Data) { Data->RemoveField(TEXT("Health")); });
		const int32 InvalidCount = Entries.Num() - ValidCount;

		bool bShape = false;
		FSaveLoadReport Report;
		Listener.Reset(NewObject<UServantTaskTestListener>());
		Registry->OnAssignmentsChanged.AddDynamic(Listener.Get(), &UServantTaskTestListener::HandleAssignmentsChanged);
		const bool bLoaded = Fx.LoadForged(*this, SlotA, Pristine, [&Entries, &bShape](const TSharedPtr<FJsonObject>& Root)
		{
			const TArray<TSharedPtr<FJsonObject>> Dynamic = SaveSpec::DynamicEntries(Root);
			if (Dynamic.Num() != 1) { return; }
			const TSharedPtr<FJsonObject>* TemplateData = nullptr;
			if (!Dynamic[0]->TryGetObjectField(TEXT("Data"), TemplateData)) { return; }
			bShape = true;
			TArray<TSharedPtr<FJsonValue>> List;
			for (const FEntry& Entry : Entries)
			{
				const TSharedPtr<FJsonObject> Copy = SaveTest::ShallowCopy(Dynamic[0]);
				const TSharedPtr<FJsonObject> Data = SaveTest::ShallowCopy(*TemplateData);
				Copy->SetObjectField(TEXT("Data"), Data);
				Entry.Apply(Copy, Data);
				List.Add(MakeShared<FJsonValueObject>(Copy));
			}
			Root->SetArrayField(TEXT("Dynamic"), List);
		}, Report);
		if (!TestTrue(TEXT("harness: the entry has a Data object and a Location the helper can edit"), bShape && bLoaded)) { return; }

		TestEqual(TEXT("DynamicRecreated: the four valid entries"), Report.DynamicRecreated, ValidCount);
		TestEqual(TEXT("DynamicRejected: the ten invalid entries"), Report.DynamicRejected, InvalidCount);
		TestEqual(TEXT("no half-built servant is left in the world"), LiveServants().Num(), ValidCount);
		TestEqual(TEXT("the registry holds the four servants"), Registry->GetServantCount(), ValidCount);
		TestEqual(TEXT("OnAssignmentsChanged: exactly one broadcast per restored servant"), Listener->BroadcastCount, ValidCount);

		// Identified by their (distinct) healths. The counter of the file is 1: the first 7 sets it to 7, so the duplicate gets 8.
		const auto NumberOfHealth = [this, Registry](float Health) -> int32
		{
			for (AServant* Candidate : LiveServants())
			{
				if (FMath::Abs(Candidate->GetHealthComponent_Implementation()->GetHealthPercent() - Health) < 1.0e-4f)
				{
					return Registry->GetServantNumber(Candidate);
				}
			}
			return INDEX_NONE;
		};
		TestEqual(TEXT("the first servant with number 7 keeps it"), NumberOfHealth(0.5f), 7);
		TestEqual(TEXT("the second servant with number 7 gets the counter + 1 (8)"), NumberOfHealth(0.6f), 8);
		TestEqual(TEXT("the lowest number and health are accepted"), NumberOfHealth(0.001f), 1);
		TestEqual(TEXT("the highest number and health are accepted"), NumberOfHealth(1.0f), 1000000);
		TArray<int32> Numbers;
		for (AServant* Candidate : LiveServants()) { Numbers.AddUnique(Registry->GetServantNumber(Candidate)); }
		TestEqual(TEXT("no two servants share a number"), Numbers.Num(), ValidCount);
		for (AServant* Candidate : LiveServants())
		{
			const float Health = Candidate->GetHealthComponent_Implementation()->GetHealthPercent();
			const EServantTask Task = Registry->GetServantTask(Candidate);
			if (FMath::Abs(Health - 0.6f) < 1.0e-4f) { TestTrue(TEXT("the renumbered servant keeps its own task"), Task == EServantTask::FieldHarvest); }
			if (FMath::Abs(Health - 1.0f) < 1.0e-4f) { TestTrue(TEXT("the last servant keeps its own task"), Task == EServantTask::Unassigned); }
		}
	});

	// The counter of the Servants section: a value outside [0, 1000000] refuses the section and the registry is left as it was. The Dynamic list of
	// the file is emptied so that no restored servant can mask the counter: a servant spawned afterwards shows the counter.
	// Mutation: the counter is clamped (1000001 -> 1000000) instead of refused -> the new servant gets 1000001, red; a negative counter is accepted
	//           -> the new servant gets 0, red; the section is applied before it is validated -> same lines, red.
	It("C5 an out of range servant counter refuses the Servants section and leaves the counter alone", [this]()
	{
		if (!Open()) { return; }
		IgnoreLogs();
		UServantSubsystem* Registry = UseRegistry();
		if (Registry == nullptr) { return; }
		for (int32 Index = 0; Index < 3; ++Index)
		{
			if (!TestNotNull(TEXT("harness: servant spawned"), Spawn(*FString::Printf(TEXT("Srv%d"), Index), FVector(100.0 * Index, 0.0, 5000.0)))) { return; }
		}
		TestEqual(TEXT("harness: three servants, counter 3"), Registry->GetServantCount(), 3);
		TestTrue(TEXT("SaveGame returns true"), Fx.Env.Save->SaveGame(SlotA));
		const TSharedPtr<FJsonObject> Pristine = Fx.Env.ReadJson(SlotA);

		const double BadCounters[] = { -1.0, 1000001.0 };
		int32 ExpectedNumber = 4;
		for (const double Bad : BadCounters)
		{
			FSaveLoadReport Report;
			const bool bLoaded = Fx.LoadForged(*this, SlotA, Pristine, [Bad](const TSharedPtr<FJsonObject>& Root)
			{
				const TSharedPtr<FJsonObject> Data = SaveTest::SectionData(Root, TEXT("Servants"));
				if (Data.IsValid()) { Data->SetNumberField(TEXT("LastServantNumber"), Bad); }
				Root->SetArrayField(TEXT("Dynamic"), TArray<TSharedPtr<FJsonValue>>());
			}, Report);
			if (!TestTrue(TEXT("harness: load called"), bLoaded)) { return; }
			TestEqual(*FString::Printf(TEXT("counter %f: the Servants section is refused"), Bad), Report.Refused, 1);
			AServant* Newcomer = Spawn(*FString::Printf(TEXT("SrvNew%d"), ExpectedNumber), FVector(0.0, 0.0, 6000.0));
			if (!TestNotNull(TEXT("harness: a new servant spawned"), Newcomer)) { return; }
			TestEqual(*FString::Printf(TEXT("counter %f: the counter is untouched (next number)"), Bad), Registry->GetServantNumber(Newcomer), ExpectedNumber);
			++ExpectedNumber; // numbers are never reused: the next load leaves the counter at the number just handed out
		}
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
