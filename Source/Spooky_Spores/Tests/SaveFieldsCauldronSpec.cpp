// Automation Spec for block 4 of docs/specs/save-5b2.md (removed at merge): the field plots (AFieldPlot) and the cauldron (ACauldron) as keyed
// save participants. Criteria C8 and C9. Written from the spec and the public headers only: no .cpp of Source/ was read.
//
// World: SaveSpec::FFixture (real USaveSubsystem on a temporary folder, GameInstance attached after the world is created). The actors are real and
// register themselves at BeginPlay. A field is planted with the real TryPlant. A cauldron is NOT started through its interaction (the spec does not
// say how a brew starts): its Brewing and Ready states are FORGED into a real file (a saved Idle cauldron whose Data is edited with the keys of the
// spec: State, RecipeIndex, BrewRemaining), which also tests the reader; the writer is tested by saving again after the restore.
// The recipes are written by reflection (private tunable, spec: "Recipes"). The cauldron debug drawing is switched off (bShowDebug).
// Every test lists its mutation: the change of behaviour that must turn it red.
//
// Not covered here: the real Blueprint children (their recipes), a brew started by a player (a cauldron that is Brewing through TryStartBrewing keeps
// the same fields: the restore is what is tested), several cauldrons, the ingredients lost when the configuration changed (accepted risk of the spec).

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/SaveSpecHelpers.h"
#include "Tests/FieldPlotTestHelpers.h"
#include "Inventory/BaseInventorySubsystem.h"
#include "Interaction/Interactable.h"
#include "Resources/Cauldron.h"
#include "Resources/FieldPlot.h"
#include "Resources/FieldPlotSubsystem.h"
#include "Save/SaveSubsystem.h"

namespace SaveFieldsCauldronSpecPrivate
{
	const FString SlotA(TEXT("Manual1"));
	const FString SlotB(TEXT("Manual2"));

	struct FForgedVariant
	{
		const TCHAR* Name;
		TFunction<void(const TSharedPtr<FJsonObject>& Data)> Apply;
	};

	// Counts the broadcasts of the field registry about one field (removed in the destructor: the registry outlives the test body, the world teardown
	// broadcasts a removal and must not reach a dead counter).
	struct FFieldWatch
	{
		UFieldPlotSubsystem* Registry = nullptr;
		AFieldPlot* Target = nullptr;
		FDelegateHandle Handle;
		int32 ChangedCount = 0;
		int32 RemovedCount = 0;

		FFieldWatch(UFieldPlotSubsystem* InRegistry, AFieldPlot* InTarget) : Registry(InRegistry), Target(InTarget)
		{
			Handle = Registry->OnFieldChanged.AddLambda([this](AFieldPlot* Field, bool bRemoved)
			{
				if (Field == Target) { ++(bRemoved ? RemovedCount : ChangedCount); }
			});
		}

		~FFieldWatch()
		{
			if (Registry != nullptr) { Registry->OnFieldChanged.Remove(Handle); }
		}

		FFieldWatch(const FFieldWatch&) = delete;
		FFieldWatch& operator=(const FFieldWatch&) = delete;
	};

	bool SlotsEqual(const TArray<FInventorySlot>& A, const TArray<FInventorySlot>& B)
	{
		if (A.Num() != B.Num()) { return false; }
		for (int32 Index = 0; Index < A.Num(); ++Index)
		{
			if (A[Index].Amount != B[Index].Amount || (A[Index].Amount > 0 && A[Index].Type != B[Index].Type)) { return false; }
		}
		return true;
	}

	// Recipe 0: Wheat 2 -> Potion 1 in 30 s. Recipe 1: Seed 3 -> Bone 2 in 40 s (different type, amount and duration: no field can be taken for the other).
	TArray<FCauldronRecipe> MakeRecipes()
	{
		FCauldronRecipe First;
		First.Ingredients.Add(EResourceType::Wheat, 2);
		First.OutputType = EResourceType::Potion;
		First.OutputAmount = 1;
		First.BrewDuration = 30.0f;
		FCauldronRecipe Second;
		Second.Ingredients.Add(EResourceType::Seed, 3);
		Second.OutputType = EResourceType::Bone;
		Second.OutputAmount = 2;
		Second.BrewDuration = 40.0f;
		return { First, Second };
	}
}

BEGIN_DEFINE_SPEC(FSaveFieldsCauldronSpec, "SpookySpores.Save.FieldsCauldron",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

	SaveSpec::FFixture Fx;

	bool Open();
	void IgnoreLogs();
	// A field of the given state (a Growing one is planted for real: its timer runs, GrowthDuration seconds).
	AFieldPlot* MakeField(const TCHAR* Name, EFieldState State, double GrowthDuration = 20.0);
	ACauldron* MakeCauldron(const TCHAR* Name);
	UBaseInventorySubsystem* InventoryOf(int32 SlotCount) const;

END_DEFINE_SPEC(FSaveFieldsCauldronSpec)

bool FSaveFieldsCauldronSpec::Open()
{
	return Fx.StartWorld(*this);
}

void FSaveFieldsCauldronSpec::IgnoreLogs()
{
	AddExpectedMessage(TEXT(".*"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
}

AFieldPlot* FSaveFieldsCauldronSpec::MakeField(const TCHAR* Name, EFieldState State, double GrowthDuration)
{
	if (State != EFieldState::Growing)
	{
		return FieldPlotTest::SpawnField(Fx.World, Name, FVector(100.0, 100.0, 0.0), State);
	}
	AFieldPlot* Field = FieldPlotTest::SpawnField(Fx.World, Name, FVector(300.0, 100.0, 0.0), EFieldState::Empty);
	UBaseInventorySubsystem* Inventory = Field != nullptr ? FieldPlotTest::MakeCounter(Field, 0, 5) : nullptr;
	if (Field == nullptr || Inventory == nullptr || !FieldPlotTest::SetGrowthDuration(Field, GrowthDuration) || !Field->TryPlant(Inventory))
	{
		AddError(TEXT("Harness problem: the field could not be planted."));
		return nullptr;
	}
	return Field;
}

ACauldron* FSaveFieldsCauldronSpec::MakeCauldron(const TCHAR* Name)
{
	FActorSpawnParameters Params;
	Params.Name = FName(Name);
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ACauldron* Cauldron = Fx.World->SpawnActor<ACauldron>(ACauldron::StaticClass(), FTransform(FVector(0.0, 500.0, 0.0)), Params);
	if (Cauldron == nullptr || !EnemyTest::WriteBool(Cauldron, TEXT("bShowDebug"), false) || !SaveSpec::SetRecipes(Cauldron, SaveFieldsCauldronSpecPrivate::MakeRecipes()))
	{
		AddError(TEXT("Harness problem: the cauldron could not be built."));
		return nullptr;
	}
	return Cauldron;
}

UBaseInventorySubsystem* FSaveFieldsCauldronSpec::InventoryOf(int32 SlotCount) const
{
	UBaseInventorySubsystem* Inventory = Fx.World != nullptr ? Fx.World->GetSubsystem<UBaseInventorySubsystem>() : nullptr;
	if (Inventory != nullptr)
	{
		Inventory->Configure(SlotCount, 64, TMap<EResourceType, int32>());
	}
	return Inventory;
}

void FSaveFieldsCauldronSpec::Define()
{
	using namespace SaveFieldsCauldronSpecPrivate;

	BeforeEach([this]()
	{
		Fx.Begin();
	});

	AfterEach([this]()
	{
		Fx.End(*this);
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// C8: fields
	// ------------------------------------------------------------------------------------------------------------------------------

	// Three fields (Empty, Growing with 20 s of growth and 5 s elapsed, Grown), saved, then ALL changed (the Empty one is Grown, the Grown one Empty,
	// the Growing one has 7 s more behind it) and loaded. After the load the Growing field has 15 s left: still Growing at +14 s, Grown at +15.5 s.
	// Here the old timer is replaced by SetTimer on the SAME handle, so removing the ClearTimer of ReadSave is NOT detected by this test: it is
	// covered by "C8 a growing field that loads an Empty or Grown section drops its timer" below.
	// Mutation: the growth timer is re-armed with GrowthDuration -> still Growing at +15.5 s (20), red;
	//           the remaining time is not written (or written as GrowthDuration) -> the GrowthRemaining line turns red; a state is not restored
	//           -> its line turns red; GrowthRemaining is written for an Empty or Grown field -> the HasField lines turn red.
	It("C8 the three states come back and a growing field finishes after its saved remaining time", [this]()
	{
		if (!Open()) { return; }
		AFieldPlot* Growing = MakeField(TEXT("FieldGrowing"), EFieldState::Growing, 20.0);
		AFieldPlot* Empty = FieldPlotTest::SpawnField(Fx.World, TEXT("FieldEmpty"), FVector(0.0, 0.0, 0.0), EFieldState::Empty);
		AFieldPlot* Grown = FieldPlotTest::SpawnField(Fx.World, TEXT("FieldGrown"), FVector(200.0, 0.0, 0.0), EFieldState::Grown);
		if (!TestTrue(TEXT("harness: three fields"), Growing != nullptr && Empty != nullptr && Grown != nullptr)) { return; }
		FieldPlotTest::ExpectState(*this, TEXT("harness: planted field"), Growing, EFieldState::Growing);
		Fx.Tick(5.0);

		TestTrue(TEXT("SaveGame returns true"), Fx.Env.Save->SaveGame(SlotA));
		const TSharedPtr<FJsonObject> Root = Fx.Env.ReadJson(SlotA);
		const TSharedPtr<FJsonObject> GrowingData = SaveTest::SectionData(Root, Growing->GetSaveKey().ToString());
		const TSharedPtr<FJsonObject> EmptyData = SaveTest::SectionData(Root, Empty->GetSaveKey().ToString());
		const TSharedPtr<FJsonObject> GrownData = SaveTest::SectionData(Root, Grown->GetSaveKey().ToString());
		if (!TestTrue(TEXT("each field registered itself at BeginPlay"), GrowingData.IsValid() && EmptyData.IsValid() && GrownData.IsValid())) { return; }
		TestTrue(TEXT("the keys are in the Field family"), Growing->GetSaveKey().ToString().StartsWith(TEXT("Field.")));
		TestEqual(TEXT("the class is written"), SaveSpec::Str(GrowingData, TEXT("Class")), Growing->GetClass()->GetPathName());
		TestTrue(TEXT("the growing field is written as Growing"), SaveSpec::Str(GrowingData, TEXT("State")).EndsWith(TEXT("Growing")));
		SaveSpec::ExpectNear(*this, TEXT("GrowthRemaining is the remaining time (20 - 5)"), SaveSpec::Num(GrowingData, TEXT("GrowthRemaining")), 15.0, 0.1);
		TestFalse(TEXT("an Empty field has no GrowthRemaining"), EmptyData->HasField(TEXT("GrowthRemaining")));
		TestFalse(TEXT("a Grown field has no GrowthRemaining"), GrownData->HasField(TEXT("GrowthRemaining")));

		FieldPlotTest::SetState(Empty, EFieldState::Grown);
		FieldPlotTest::SetState(Grown, EFieldState::Empty);
		Fx.Tick(7.0); // the live growth is now 8 s from its end
		FieldPlotTest::ExpectState(*this, TEXT("harness: the growing field is still growing"), Growing, EFieldState::Growing);

		FSaveLoadReport Report;
		TestTrue(TEXT("LoadGame"), Fx.Env.Save->LoadGameWithReport(SlotA, Report));
		TestEqual(TEXT("no section is refused"), Report.Refused, 0);
		TestEqual(TEXT("the three sections are applied"), Report.Applied, 3);
		FieldPlotTest::ExpectState(*this, TEXT("the Empty field"), Empty, EFieldState::Empty);
		FieldPlotTest::ExpectState(*this, TEXT("the Growing field"), Growing, EFieldState::Growing);
		FieldPlotTest::ExpectState(*this, TEXT("the Grown field"), Grown, EFieldState::Grown);

		Fx.Tick(14.0);
		FieldPlotTest::ExpectState(*this, TEXT("the growing field at +14 s (1 s left, the old 8 s timer was cleared)"), Growing, EFieldState::Growing);
		Fx.Tick(1.5);
		FieldPlotTest::ExpectState(*this, TEXT("the growing field at +15.5 s (finished after the saved remaining time, not after 20 s)"), Growing, EFieldState::Grown);
		FieldPlotTest::ExpectState(*this, TEXT("the Empty field is still Empty"), Empty, EFieldState::Empty);
		FieldPlotTest::ExpectState(*this, TEXT("the Grown field is still Grown"), Grown, EFieldState::Grown);
	});

	// The case that really depends on ClearTimer: a LIVE field that is Growing (real timer, 15 s left) receives a file that says Empty (then Grown).
	// Without ClearTimer nothing replaces the old timer (only a Growing section re-arms it), so it would fire later and turn the field Grown, with
	// a second OnFieldChanged. The Empty and the Grown files are real saves (the field in that state), taken before the planting.
	// Mutation: ClearTimer removed from ReadSave -> at +25 s the field is Grown (Empty case) or the registry heard a second broadcast (Grown case),
	//           red; the registry is not told by the read -> the count line turns red; the state is not restored -> the state line turns red.
	It("C8 a growing field that loads an Empty or Grown section drops its timer", [this]()
	{
		if (!Open()) { return; }
		AFieldPlot* Field = FieldPlotTest::SpawnField(Fx.World, TEXT("FieldLive"), FVector(300.0, 100.0, 0.0), EFieldState::Empty);
		UFieldPlotSubsystem* Registry = Fx.World->GetSubsystem<UFieldPlotSubsystem>();
		UBaseInventorySubsystem* Inventory = Field != nullptr ? FieldPlotTest::MakeCounter(Field, 0, 5) : nullptr;
		if (!TestTrue(TEXT("harness: field, registry and seeds"), Field != nullptr && Registry != nullptr && Inventory != nullptr && FieldPlotTest::SetGrowthDuration(Field, 20.0))) { return; }
		TestTrue(TEXT("SaveGame Empty"), Fx.Env.Save->SaveGame(SlotA));
		FieldPlotTest::SetState(Field, EFieldState::Grown);
		TestTrue(TEXT("SaveGame Grown"), Fx.Env.Save->SaveGame(SlotB));
		FieldPlotTest::SetState(Field, EFieldState::Empty);

		const auto RunCase = [&](const FString& Slot, EFieldState Expected, const TCHAR* What)
		{
			FieldPlotTest::SetState(Field, EFieldState::Empty); // the previous case may have left it Grown
			if (!TestTrue(FString::Printf(TEXT("harness: %s: planted"), What), Field->TryPlant(Inventory))) { return; }
			Fx.Tick(5.0); // 15 s left on the live timer
			FieldPlotTest::ExpectState(*this, FString::Printf(TEXT("harness: %s: the field is growing"), What), Field, EFieldState::Growing);
			FFieldWatch Watch(Registry, Field);
			FSaveLoadReport Report;
			TestTrue(FString::Printf(TEXT("%s: LoadGame"), What), Fx.Env.Save->LoadGameWithReport(Slot, Report));
			FieldPlotTest::ExpectState(*this, FString::Printf(TEXT("%s: the state is the loaded one"), What), Field, Expected);
			TestEqual(FString::Printf(TEXT("%s: one broadcast for the read itself"), What), Watch.ChangedCount, 1);
			Fx.Tick(25.0); // well past the old 15 s remainder (and past the full 20 s duration)
			FieldPlotTest::ExpectState(*this, FString::Printf(TEXT("%s: 25 s later the old timer did not change the state"), What), Field, Expected);
			TestEqual(FString::Printf(TEXT("%s: no parasitic broadcast afterwards"), What), Watch.ChangedCount, 1);
		};
		RunCase(SlotA, EFieldState::Empty, TEXT("Empty file"));
		RunCase(SlotB, EFieldState::Grown, TEXT("Grown file"));
	});

	// The restore tells the field registry exactly once (servants listen to it): the live field is Empty (changed by reflection, no timer), the file
	// says Growing.
	// Mutation: the state is set directly and the registry notified by hand, or SetState called twice -> 2 broadcasts, red;
	//           the registry is not told -> 0, red; a removal is broadcast -> the removal line turns red.
	It("C8 restoring a growing field notifies the field registry once", [this]()
	{
		if (!Open()) { return; }
		AFieldPlot* Field = MakeField(TEXT("FieldGrowing"), EFieldState::Growing, 20.0);
		UFieldPlotSubsystem* Registry = Fx.World->GetSubsystem<UFieldPlotSubsystem>();
		if (!TestTrue(TEXT("harness: a planted field and the field registry"), Field != nullptr && Registry != nullptr)) { return; }
		Fx.Tick(5.0);
		TestTrue(TEXT("SaveGame returns true"), Fx.Env.Save->SaveGame(SlotA));
		FieldPlotTest::SetState(Field, EFieldState::Empty);

		FFieldWatch Watch(Registry, Field);
		FSaveLoadReport Report;
		TestTrue(TEXT("LoadGame"), Fx.Env.Save->LoadGameWithReport(SlotA, Report));
		FieldPlotTest::ExpectState(*this, TEXT("the field is Growing"), Field, EFieldState::Growing);
		TestEqual(TEXT("OnFieldChanged is broadcast once"), Watch.ChangedCount, 1);
		TestEqual(TEXT("no removal is announced"), Watch.RemovedCount, 0);
	});

	// A new world (a level reload): the saved field name is the key, the live field is Empty and has no timer, the file says Growing. Each invalid
	// variant differs from the valid file by ONE value; the field must stay Empty and, 35 s later, still be Empty (no timer was armed by a refusal).
	// The boundary 86400 is accepted at the end (it also proves the refusals come from the edit).
	// Mutation: a bound is missing -> that variant is applied (the field becomes Growing), red; GrowthRemaining 0 or a negative one is clamped
	//           and applied -> red; a Growing field without a remaining time is applied with the full duration -> red; the class is not compared ->
	//           the other-class variant is applied, red; the section is applied before it is validated -> state changes, red.
	It("C8 an invalid field section is refused and the field is unchanged", [this]()
	{
		if (!Open()) { return; }
		IgnoreLogs();
		AFieldPlot* Planted = MakeField(TEXT("FieldX"), EFieldState::Growing, 20.0);
		if (Planted == nullptr) { return; }
		Fx.Tick(5.0);
		TestTrue(TEXT("SaveGame returns true"), Fx.Env.Save->SaveGame(SlotA));
		const TSharedPtr<FJsonObject> Pristine = Fx.Env.ReadJson(SlotA);
		const FString Key = Planted->GetSaveKey().ToString();

		Fx.EndWorld();
		if (!Open()) { return; }
		AFieldPlot* Field = FieldPlotTest::SpawnField(Fx.World, TEXT("FieldX"), FVector(300.0, 100.0, 0.0), EFieldState::Empty);
		if (!TestTrue(TEXT("harness: the new field has the same key"), Field != nullptr && Field->GetSaveKey().ToString() == Key)) { return; }

		TArray<FForgedVariant> Variants;
		Variants.Add({ TEXT("unknown state"), [](const TSharedPtr<FJsonObject>& Data) { Data->SetStringField(TEXT("State"), TEXT("Blooming")); } });
		Variants.Add({ TEXT("the enum sentinel"), [](const TSharedPtr<FJsonObject>& Data) { Data->SetStringField(TEXT("State"), TEXT("EFieldState_MAX")); } });
		Variants.Add({ TEXT("state missing"), [](const TSharedPtr<FJsonObject>& Data) { Data->RemoveField(TEXT("State")); } });
		Variants.Add({ TEXT("Growing without a remaining time"), [](const TSharedPtr<FJsonObject>& Data) { Data->RemoveField(TEXT("GrowthRemaining")); } });
		Variants.Add({ TEXT("remaining time 0"), [](const TSharedPtr<FJsonObject>& Data) { Data->SetNumberField(TEXT("GrowthRemaining"), 0.0); } });
		Variants.Add({ TEXT("remaining time negative"), [](const TSharedPtr<FJsonObject>& Data) { Data->SetNumberField(TEXT("GrowthRemaining"), -1.0); } });
		Variants.Add({ TEXT("remaining time above 86400"), [](const TSharedPtr<FJsonObject>& Data) { Data->SetNumberField(TEXT("GrowthRemaining"), 86401.0); } });
		Variants.Add({ TEXT("another class"), [](const TSharedPtr<FJsonObject>& Data) { Data->SetStringField(TEXT("Class"), TEXT("/Script/Engine.StaticMeshActor")); } });

		for (const FForgedVariant& Variant : Variants)
		{
			FSaveLoadReport Report;
			const bool bLoaded = Fx.LoadForged(*this, SlotA, Pristine, [&Variant, &Key](const TSharedPtr<FJsonObject>& Root)
			{
				const TSharedPtr<FJsonObject> Data = SaveTest::SectionData(Root, Key);
				if (Data.IsValid()) { Variant.Apply(Data); }
			}, Report);
			if (!TestTrue(FString::Printf(TEXT("harness: %s: file written and load called"), Variant.Name), bLoaded)) { continue; }
			TestEqual(FString::Printf(TEXT("%s: the section is refused"), Variant.Name), Report.Refused, 1);
			FieldPlotTest::ExpectState(*this, FString::Printf(TEXT("%s: the field is unchanged"), Variant.Name), Field, EFieldState::Empty);
		}
		Fx.Tick(35.0);
		FieldPlotTest::ExpectState(*this, TEXT("35 s later: no refusal armed a growth timer"), Field, EFieldState::Empty);

		FSaveLoadReport Boundary;
		const bool bLoaded = Fx.LoadForged(*this, SlotA, Pristine, [&Key](const TSharedPtr<FJsonObject>& Root)
		{
			const TSharedPtr<FJsonObject> Data = SaveTest::SectionData(Root, Key);
			if (Data.IsValid()) { Data->SetNumberField(TEXT("GrowthRemaining"), 86400.0); }
		}, Boundary);
		if (!TestTrue(TEXT("harness: boundary file loaded"), bLoaded)) { return; }
		TestEqual(TEXT("the boundary 86400 is accepted"), Boundary.Refused, 0);
		FieldPlotTest::ExpectState(*this, TEXT("the boundary file makes the field Growing"), Field, EFieldState::Growing);
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// C9: cauldron
	// ------------------------------------------------------------------------------------------------------------------------------

	// The inventory is FULL (two slots: Seed 64, Stone 64) so that a finished brew cannot be delivered and stays Ready; it also holds Seed, the
	// ingredient of recipe 1: a re-spent ingredient shows. Brewing recipe 1 (40 s) with 12 s left is forged: progress is (40 - 12) / 40 = 0.7.
	// After 4 s the cauldron is saved again: the writer must give the REMAINING time (8), not the duration. Ready comes 12 s after the load.
	// Mutation: the start time is not rebuilt -> the progress line turns red; the timer is armed with BrewDuration -> still Brewing at +12.5 s, red;
	//           the load spends the ingredients (Seed 64 -> 61) -> the slots line turns red; the writer gives BrewDuration or a stale value ->
	//           the BrewRemaining line turns red; the recipe index is not restored -> the index line turns red; an Idle cauldron writes a RecipeIndex
	//           -> the HasField line turns red.
	It("C9 a brewing cauldron comes back with its progress and becomes ready after the saved remaining time", [this]()
	{
		if (!Open()) { return; }
		UBaseInventorySubsystem* Inventory = InventoryOf(2);
		ACauldron* Cauldron = Inventory != nullptr ? MakeCauldron(TEXT("Cauldron1")) : nullptr;
		if (!TestTrue(TEXT("harness: inventory and cauldron"), Inventory != nullptr && Cauldron != nullptr)) { return; }
		TestTrue(TEXT("harness: Seed fills a slot"), Inventory->TryAddResource(EResourceType::Seed, 64));
		TestTrue(TEXT("harness: Stone fills the other"), Inventory->TryAddResource(EResourceType::Stone, 64));

		TestTrue(TEXT("SaveGame returns true"), Fx.Env.Save->SaveGame(SlotA));
		const TSharedPtr<FJsonObject> Pristine = Fx.Env.ReadJson(SlotA);
		const FString Key = Cauldron->GetSaveKey().ToString();
		const TSharedPtr<FJsonObject> IdleData = SaveTest::SectionData(Pristine, Key);
		if (!TestTrue(TEXT("the cauldron registered itself at BeginPlay"), IdleData.IsValid())) { return; }
		TestTrue(TEXT("the key is in the Cauldron family"), Key.StartsWith(TEXT("Cauldron.")));
		TestEqual(TEXT("the class is written"), SaveSpec::Str(IdleData, TEXT("Class")), Cauldron->GetClass()->GetPathName());
		TestTrue(TEXT("an idle cauldron is written as Idle"), SaveSpec::Str(IdleData, TEXT("State")).EndsWith(TEXT("Idle")));
		TestFalse(TEXT("an idle cauldron has no RecipeIndex"), IdleData->HasField(TEXT("RecipeIndex")));
		TestFalse(TEXT("an idle cauldron has no BrewRemaining"), IdleData->HasField(TEXT("BrewRemaining")));

		const TArray<FInventorySlot> SlotsBefore = Inventory->GetSlots();
		FSaveLoadReport Report;
		const bool bLoaded = Fx.LoadForged(*this, SlotA, Pristine, [&Key](const TSharedPtr<FJsonObject>& Root)
		{
			const TSharedPtr<FJsonObject> Data = SaveTest::SectionData(Root, Key);
			if (!Data.IsValid()) { return; }
			Data->SetStringField(TEXT("State"), TEXT("Brewing"));
			Data->SetNumberField(TEXT("RecipeIndex"), 1.0);
			Data->SetNumberField(TEXT("BrewRemaining"), 12.0);
		}, Report);
		if (!TestTrue(TEXT("harness: load called"), bLoaded)) { return; }
		TestEqual(TEXT("not refused"), Report.Refused, 0);
		TestTrue(TEXT("applied"), Report.Applied >= 1);
		TestTrue(TEXT("the cauldron is Brewing"), Cauldron->GetState() == ECauldronState::Brewing);
		TestEqual(TEXT("with recipe 1"), Cauldron->GetActiveRecipeIndex(), 1);
		SaveSpec::ExpectNear(*this, TEXT("GetBrewProgress is (40 - 12) / 40"), Cauldron->GetBrewProgress(), 0.7, 0.02);
		TestTrue(TEXT("no ingredient was spent or refunded by the load"), SlotsEqual(Inventory->GetSlots(), SlotsBefore));

		Fx.Tick(4.0);
		SaveSpec::ExpectNear(*this, TEXT("the progress follows the time (+4 s)"), Cauldron->GetBrewProgress(), 0.8, 0.02);
		TestTrue(TEXT("SaveGame again"), Fx.Env.Save->SaveGame(SlotB));
		const TSharedPtr<FJsonObject> BrewData = SaveTest::SectionData(Fx.Env.ReadJson(SlotB), Key);
		if (TestTrue(TEXT("the second file has the section"), BrewData.IsValid()))
		{
			TestTrue(TEXT("written as Brewing"), SaveSpec::Str(BrewData, TEXT("State")).EndsWith(TEXT("Brewing")));
			SaveSpec::ExpectNear(*this, TEXT("RecipeIndex written"), SaveSpec::Num(BrewData, TEXT("RecipeIndex")), 1.0, 0.0);
			SaveSpec::ExpectNear(*this, TEXT("BrewRemaining written is the remaining time (12 - 4)"), SaveSpec::Num(BrewData, TEXT("BrewRemaining")), 8.0, 0.1);
		}

		Fx.Tick(7.5);
		TestTrue(TEXT("still Brewing at +11.5 s"), Cauldron->GetState() == ECauldronState::Brewing);
		Fx.Tick(1.0);
		TestTrue(TEXT("Ready at +12.5 s (the saved remaining time, not the 40 s duration)"), Cauldron->GetState() == ECauldronState::Ready);
		TestTrue(TEXT("the inventory is still full: the output was not delivered and nothing was spent"), SlotsEqual(Inventory->GetSlots(), SlotsBefore));
	});

	// Ready with recipe 1 (output Bone x2): after the load the state is Ready at once (the read does not collect), the inventory is unchanged
	// (nothing spent, nothing delivered), and the output delivered afterwards is the one of the RESTORED recipe: Bone 2, exactly once.
	// The delivery is given a tick and then the interaction (the spec says "Ready livre sa sortie" without saying which of the two does it).
	// Mutation: the recipe index is lost on Ready -> recipe 0 is delivered (Potion 1), red; the read collects at once -> the state line turns red;
	//           the load spends the ingredients -> the Seed line turns red; the output is delivered twice or never -> the Bone line turns red.
	It("C9 a ready cauldron stays ready and delivers the output of its saved recipe once", [this]()
	{
		if (!Open()) { return; }
		UBaseInventorySubsystem* Inventory = InventoryOf(4);
		ACauldron* Cauldron = Inventory != nullptr ? MakeCauldron(TEXT("Cauldron1")) : nullptr;
		if (!TestTrue(TEXT("harness: inventory and cauldron"), Inventory != nullptr && Cauldron != nullptr)) { return; }
		TestTrue(TEXT("harness: Seed"), Inventory->TryAddResource(EResourceType::Seed, 64));
		TestTrue(TEXT("harness: Wheat"), Inventory->TryAddResource(EResourceType::Wheat, 6));
		AActor* Visitor = FieldPlotTest::SpawnPlainActor(Fx.World, TEXT("Visitor"));
		if (!TestNotNull(TEXT("harness: an interacting actor"), Visitor)) { return; }

		TestTrue(TEXT("SaveGame returns true"), Fx.Env.Save->SaveGame(SlotA));
		const TSharedPtr<FJsonObject> Pristine = Fx.Env.ReadJson(SlotA);
		const FString Key = Cauldron->GetSaveKey().ToString();
		const TArray<FInventorySlot> SlotsBefore = Inventory->GetSlots();

		FSaveLoadReport Report;
		const bool bLoaded = Fx.LoadForged(*this, SlotA, Pristine, [&Key](const TSharedPtr<FJsonObject>& Root)
		{
			const TSharedPtr<FJsonObject> Data = SaveTest::SectionData(Root, Key);
			if (!Data.IsValid()) { return; }
			Data->SetStringField(TEXT("State"), TEXT("Ready"));
			Data->SetNumberField(TEXT("RecipeIndex"), 1.0);
		}, Report);
		if (!TestTrue(TEXT("harness: load called"), bLoaded)) { return; }
		TestEqual(TEXT("not refused"), Report.Refused, 0);
		TestTrue(TEXT("the cauldron is Ready right after the read"), Cauldron->GetState() == ECauldronState::Ready);
		TestEqual(TEXT("with recipe 1"), Cauldron->GetActiveRecipeIndex(), 1);
		TestTrue(TEXT("no ingredient was spent or refunded and nothing delivered by the read"), SlotsEqual(Inventory->GetSlots(), SlotsBefore));

		Fx.Tick(1.0);
		if (Cauldron->GetState() == ECauldronState::Ready)
		{
			IInteractable::Execute_OnInteract(Cauldron, Visitor);
		}
		TestEqual(TEXT("the output of recipe 1 was delivered exactly once (Bone x2)"), Inventory->GetResourceCount(EResourceType::Bone), 2);
		TestEqual(TEXT("the output of recipe 0 was not delivered"), Inventory->GetResourceCount(EResourceType::Potion), 0);
		TestEqual(TEXT("the ingredients are untouched (Seed)"), Inventory->GetResourceCount(EResourceType::Seed), 64);
		TestEqual(TEXT("the ingredients are untouched (Wheat)"), Inventory->GetResourceCount(EResourceType::Wheat), 6);
		TestTrue(TEXT("the cauldron is no longer Ready after the delivery"), Cauldron->GetState() != ECauldronState::Ready);
	});

	// The case that really depends on ClearTimer: a LIVE cauldron that is Brewing (timer armed, 25 s left) receives an Idle file, then a Ready one.
	// Without ClearTimer nothing replaces the old timer (only a Brewing section re-arms it), so it would fire later and make the cauldron Ready
	// (and deliver), against the file. Idle case: still Idle 40 s later, inventory unchanged. Ready case: the output is collected at once (recipe 1:
	// Bone x2), then 40 s pass; the old timer would turn the collected cauldron Ready again, and the Bone line would not change but the state line would.
	// Mutation: ClearTimer removed from ReadSave -> Ready at +40 s in the Idle case, and Ready again after the delivery in the Ready case, red;
	//           an Idle read spends or delivers something -> the slots line turns red; the Ready read does not keep the recipe -> the Bone line turns red.
	It("C9 a brewing cauldron that loads an Idle or Ready section drops its timer", [this]()
	{
		if (!Open()) { return; }
		UBaseInventorySubsystem* Inventory = InventoryOf(4);
		ACauldron* Cauldron = Inventory != nullptr ? MakeCauldron(TEXT("Cauldron1")) : nullptr;
		if (!TestTrue(TEXT("harness: inventory and cauldron"), Inventory != nullptr && Cauldron != nullptr)) { return; }
		TestTrue(TEXT("harness: Seed"), Inventory->TryAddResource(EResourceType::Seed, 64));
		TestTrue(TEXT("harness: Wheat"), Inventory->TryAddResource(EResourceType::Wheat, 6));
		AActor* Visitor = FieldPlotTest::SpawnPlainActor(Fx.World, TEXT("Visitor"));
		if (!TestNotNull(TEXT("harness: an interacting actor"), Visitor)) { return; }

		TestTrue(TEXT("SaveGame Idle (creates SlotA, which LoadForged only overwrites)"), Fx.Env.Save->SaveGame(SlotA));
		TestTrue(TEXT("SaveGame Idle (kept intact in SlotB)"), Fx.Env.Save->SaveGame(SlotB)); // the real Idle file; LoadForged overwrites SlotA
		const TSharedPtr<FJsonObject> Pristine = Fx.Env.ReadJson(SlotB);
		const FString Key = Cauldron->GetSaveKey().ToString();
		const TArray<FInventorySlot> SlotsBefore = Inventory->GetSlots();

		// Puts the live cauldron in Brewing (recipe 0, 25 s left on its timer) through the reader.
		const auto StartBrewing = [&]() -> bool
		{
			FSaveLoadReport Report;
			const bool bLoaded = Fx.LoadForged(*this, SlotA, Pristine, [&Key](const TSharedPtr<FJsonObject>& Root)
			{
				const TSharedPtr<FJsonObject> Data = SaveTest::SectionData(Root, Key);
				if (!Data.IsValid()) { return; }
				Data->SetStringField(TEXT("State"), TEXT("Brewing"));
				Data->SetNumberField(TEXT("RecipeIndex"), 0.0);
				Data->SetNumberField(TEXT("BrewRemaining"), 25.0);
			}, Report);
			return TestTrue(TEXT("harness: the cauldron is brewing"), bLoaded && Report.Refused == 0 && Cauldron->GetState() == ECauldronState::Brewing);
		};

		// Idle case
		if (!StartBrewing()) { return; }
		Fx.Tick(5.0); // 20 s left on the live timer
		FSaveLoadReport IdleReport;
		TestTrue(TEXT("LoadGame of the Idle file"), Fx.Env.Save->LoadGameWithReport(SlotB, IdleReport));
		TestEqual(TEXT("the Idle section is not refused"), IdleReport.Refused, 0);
		TestTrue(TEXT("the cauldron is Idle"), Cauldron->GetState() == ECauldronState::Idle);
		Fx.Tick(40.0); // well past the old 20 s remainder
		TestTrue(TEXT("40 s later the old timer did not make it Ready"), Cauldron->GetState() == ECauldronState::Idle);
		TestTrue(TEXT("nothing was delivered or spent"), SlotsEqual(Inventory->GetSlots(), SlotsBefore));

		// Ready case
		if (!StartBrewing()) { return; }
		Fx.Tick(5.0);
		FSaveLoadReport ReadyReport;
		const bool bReadyLoaded = Fx.LoadForged(*this, SlotA, Pristine, [&Key](const TSharedPtr<FJsonObject>& Root)
		{
			const TSharedPtr<FJsonObject> Data = SaveTest::SectionData(Root, Key);
			if (!Data.IsValid()) { return; }
			Data->SetStringField(TEXT("State"), TEXT("Ready"));
			Data->SetNumberField(TEXT("RecipeIndex"), 1.0);
		}, ReadyReport);
		if (!TestTrue(TEXT("harness: Ready file loaded"), bReadyLoaded)) { return; }
		TestEqual(TEXT("the Ready section is not refused"), ReadyReport.Refused, 0);
		TestTrue(TEXT("the cauldron is Ready"), Cauldron->GetState() == ECauldronState::Ready);
		IInteractable::Execute_OnInteract(Cauldron, Visitor);
		TestEqual(TEXT("the output of the saved recipe was delivered (Bone x2)"), Inventory->GetResourceCount(EResourceType::Bone), 2);
		TestTrue(TEXT("the cauldron is no longer Ready after the delivery"), Cauldron->GetState() != ECauldronState::Ready);
		Fx.Tick(40.0); // well past the old 20 s remainder
		TestTrue(TEXT("40 s later the old timer did not make it Ready again"), Cauldron->GetState() != ECauldronState::Ready);
		TestEqual(TEXT("still exactly one delivery (Bone x2)"), Inventory->GetResourceCount(EResourceType::Bone), 2);
		TestEqual(TEXT("no Potion from the old recipe"), Inventory->GetResourceCount(EResourceType::Potion), 0);
	});

	// A first valid load (recipe 0, 25 s left) gives the cauldron a state the variants must not disturb. Each variant differs from a valid Brewing
	// file of recipe 1 (12 s left) by ONE value. The boundary BrewRemaining == BrewDuration of recipe 1 (40) is accepted at the end.
	// Mutation: RecipeIndex is not checked against Recipes.Num() -> an out of range index is accepted, red; BrewRemaining above the duration of the
	//           RECIPE (not of the first one) is clamped and applied -> red; 0 or negative accepted -> red; the section is applied before being
	//           validated -> the active recipe changes, red; the boundary is excluded -> the last lines turn red.
	It("C9 an invalid cauldron section is refused and the cauldron is unchanged", [this]()
	{
		if (!Open()) { return; }
		IgnoreLogs();
		UBaseInventorySubsystem* Inventory = InventoryOf(2);
		ACauldron* Cauldron = Inventory != nullptr ? MakeCauldron(TEXT("Cauldron1")) : nullptr;
		if (!TestTrue(TEXT("harness: inventory and cauldron"), Inventory != nullptr && Cauldron != nullptr)) { return; }
		TestTrue(TEXT("SaveGame returns true"), Fx.Env.Save->SaveGame(SlotA));
		const TSharedPtr<FJsonObject> Pristine = Fx.Env.ReadJson(SlotA);
		const FString Key = Cauldron->GetSaveKey().ToString();

		FSaveLoadReport Base;
		const bool bBaseLoaded = Fx.LoadForged(*this, SlotA, Pristine, [&Key](const TSharedPtr<FJsonObject>& Root)
		{
			const TSharedPtr<FJsonObject> Data = SaveTest::SectionData(Root, Key);
			if (!Data.IsValid()) { return; }
			Data->SetStringField(TEXT("State"), TEXT("Brewing"));
			Data->SetNumberField(TEXT("RecipeIndex"), 0.0);
			Data->SetNumberField(TEXT("BrewRemaining"), 25.0);
		}, Base);
		if (!TestTrue(TEXT("harness: base state loaded"), bBaseLoaded)) { return; }
		if (!TestTrue(TEXT("harness: base state is Brewing recipe 0"), Base.Refused == 0 && Cauldron->GetState() == ECauldronState::Brewing && Cauldron->GetActiveRecipeIndex() == 0)) { return; }
		const float BaseProgress = Cauldron->GetBrewProgress();
		SaveSpec::ExpectNear(*this, TEXT("harness: base progress is (30 - 25) / 30"), BaseProgress, 5.0 / 30.0, 0.02);

		const auto ApplyBrewing = [&Key](const TSharedPtr<FJsonObject>& Root, TFunctionRef<void(const TSharedPtr<FJsonObject>&)> Variant)
		{
			const TSharedPtr<FJsonObject> Data = SaveTest::SectionData(Root, Key);
			if (!Data.IsValid()) { return; }
			Data->SetStringField(TEXT("State"), TEXT("Brewing"));
			Data->SetNumberField(TEXT("RecipeIndex"), 1.0);
			Data->SetNumberField(TEXT("BrewRemaining"), 12.0);
			Variant(Data);
		};

		TArray<FForgedVariant> Variants;
		Variants.Add({ TEXT("RecipeIndex equal to the number of recipes"), [](const TSharedPtr<FJsonObject>& Data) { Data->SetNumberField(TEXT("RecipeIndex"), 2.0); } });
		Variants.Add({ TEXT("RecipeIndex negative"), [](const TSharedPtr<FJsonObject>& Data) { Data->SetNumberField(TEXT("RecipeIndex"), -1.0); } });
		Variants.Add({ TEXT("RecipeIndex missing"), [](const TSharedPtr<FJsonObject>& Data) { Data->RemoveField(TEXT("RecipeIndex")); } });
		Variants.Add({ TEXT("BrewRemaining above the duration of its recipe"), [](const TSharedPtr<FJsonObject>& Data) { Data->SetNumberField(TEXT("BrewRemaining"), 41.0); } });
		Variants.Add({ TEXT("BrewRemaining 0"), [](const TSharedPtr<FJsonObject>& Data) { Data->SetNumberField(TEXT("BrewRemaining"), 0.0); } });
		Variants.Add({ TEXT("BrewRemaining negative"), [](const TSharedPtr<FJsonObject>& Data) { Data->SetNumberField(TEXT("BrewRemaining"), -1.0); } });
		Variants.Add({ TEXT("BrewRemaining missing"), [](const TSharedPtr<FJsonObject>& Data) { Data->RemoveField(TEXT("BrewRemaining")); } });
		Variants.Add({ TEXT("unknown state"), [](const TSharedPtr<FJsonObject>& Data) { Data->SetStringField(TEXT("State"), TEXT("Boiling")); } });
		Variants.Add({ TEXT("the enum sentinel"), [](const TSharedPtr<FJsonObject>& Data) { Data->SetStringField(TEXT("State"), TEXT("ECauldronState_MAX")); } });
		Variants.Add({ TEXT("another class"), [](const TSharedPtr<FJsonObject>& Data) { Data->SetStringField(TEXT("Class"), TEXT("/Script/Engine.StaticMeshActor")); } });

		for (const FForgedVariant& Variant : Variants)
		{
			FSaveLoadReport Report;
			const bool bLoaded = Fx.LoadForged(*this, SlotA, Pristine, [&ApplyBrewing, &Variant](const TSharedPtr<FJsonObject>& Root)
			{
				ApplyBrewing(Root, [&Variant](const TSharedPtr<FJsonObject>& Data) { Variant.Apply(Data); });
			}, Report);
			if (!TestTrue(FString::Printf(TEXT("harness: %s: file written and load called"), Variant.Name), bLoaded)) { continue; }
			TestEqual(FString::Printf(TEXT("%s: the section is refused"), Variant.Name), Report.Refused, 1);
			TestTrue(FString::Printf(TEXT("%s: still Brewing"), Variant.Name), Cauldron->GetState() == ECauldronState::Brewing);
			TestEqual(FString::Printf(TEXT("%s: still recipe 0"), Variant.Name), Cauldron->GetActiveRecipeIndex(), 0);
			SaveSpec::ExpectNear(*this, FString::Printf(TEXT("%s: the progress is unchanged"), Variant.Name), Cauldron->GetBrewProgress(), BaseProgress, 0.02);
		}

		FSaveLoadReport Boundary;
		const bool bBoundaryLoaded = Fx.LoadForged(*this, SlotA, Pristine, [&ApplyBrewing](const TSharedPtr<FJsonObject>& Root)
		{
			ApplyBrewing(Root, [](const TSharedPtr<FJsonObject>& Data) { Data->SetNumberField(TEXT("BrewRemaining"), 40.0); });
		}, Boundary);
		if (!TestTrue(TEXT("harness: boundary file loaded"), bBoundaryLoaded)) { return; }
		TestEqual(TEXT("BrewRemaining equal to the duration is accepted"), Boundary.Refused, 0);
		TestEqual(TEXT("recipe 1 is now the active one"), Cauldron->GetActiveRecipeIndex(), 1);
		SaveSpec::ExpectNear(*this, TEXT("its progress is 0"), Cauldron->GetBrewProgress(), 0.0, 0.02);
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
