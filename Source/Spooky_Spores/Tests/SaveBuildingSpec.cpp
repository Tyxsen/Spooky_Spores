// Automation Spec for the save of the buildings (ABuilding as a dynamic ISaveParticipant). Pass 14a of docs/specs/construction-bar.md
// (removed at merge): "Aller-retour de sauvegarde (acteur recree) : classe, pose, sante et bTouched restitues, cases reoccupees ;
// ReadSave refuse un ratio hors [0,1] sans rien modifier" and the edge case "BuildingId absent du catalogue : batiment restaure, remboursement 0
// et Warning (jamais Error)".
// Written from the spec and the public headers only: no .cpp of Building/ was read.
//
// Contract used (spec): version 1, keys BuildingId (string), Health (ratio), Touched (bool); position and rotation are in the envelope of the save
// core; ReadSave validates everything before touching anything (refusal, never a clamp); on a recreated actor it runs BEFORE BeginPlay, so the
// restored values are applied after Super::BeginPlay (the health component resets itself to its maximum in its own BeginPlay).
//
// World: SaveSpec::FFixture (real USaveSubsystem on a temporary folder, GameInstance attached after the world is created). A level reload is two
// successive worlds in one test: the base zone, the catalog and the inventory are set up again in the second one (BuildingTest::FRig).
// The world is never ticked between a load and its assertions.
// Every test lists its mutation: the change of behaviour that must turn it red.
//
// Not covered here: the real Blueprint child of ABuilding with its mesh, the real level reload, a forged file (the direct ReadSave tests below
// exercise the same validator with the values one by one), a save version other than 1 (the spec fixes none).

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/SaveSpecHelpers.h"
#include "Tests/BuildingTestHelpers.h"
#include "Save/SaveSection.h"
#include "Save/SaveSubsystem.h"

namespace SaveBuildingSpecPrivate
{
	const FString SlotA(TEXT("Manual1"));

	struct FExpectedBuilding
	{
		const TCHAR* Label;
		FName Id;
		FVector Location;
		double Yaw;
		float Health;
		bool bTouched;
	};

	ABuilding* FindAt(const TArray<ABuilding*>& Buildings, const FVector& Location)
	{
		for (ABuilding* Candidate : Buildings)
		{
			if (Candidate->GetActorLocation().Equals(Location, 0.5))
			{
				return Candidate;
			}
		}
		return nullptr;
	}

	FSaveSection MakeSection(const FString& Id, float Health, bool bTouched)
	{
		FSaveSection Section;
		Section.SetString(TEXT("BuildingId"), Id);
		Section.SetFloat(TEXT("Health"), Health);
		Section.SetBool(TEXT("Touched"), bTouched);
		return Section;
	}
}

BEGIN_DEFINE_SPEC(FSaveBuildingSpec, "SpookySpores.Save.Buildings",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

	SaveSpec::FFixture Fx;
	BuildingTest::FRig Rig;

	// Starts the world of the fixture and sets up the zone, the catalog and the stock.
	bool Open();
	void IgnoreWarnings();
	// A building spawned the deferred way (before BeginPlay) with an id, not yet finished: ReadSave is called on it by the test.
	ABuilding* SpawnUnfinished(const TCHAR* Id, const FVector& Location);

END_DEFINE_SPEC(FSaveBuildingSpec)

bool FSaveBuildingSpec::Open()
{
	return Fx.StartWorld(*this) && Rig.Init(*this, Fx.World);
}

void FSaveBuildingSpec::IgnoreWarnings()
{
	AddExpectedMessage(TEXT(".*"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
}

ABuilding* FSaveBuildingSpec::SpawnUnfinished(const TCHAR* Id, const FVector& Location)
{
	ABuilding* Building = Fx.World->SpawnActorDeferred<ABuilding>(ABuilding::StaticClass(), FTransform(Location), nullptr, nullptr,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (Building != nullptr)
	{
		Building->InitializeBuilding(FName(Id));
	}
	return Building;
}

void FSaveBuildingSpec::Define()
{
	using namespace SaveBuildingSpecPrivate;
	using namespace BuildingTest;

	BeforeEach([this]()
	{
		Fx.Begin();
	});

	AfterEach([this]()
	{
		Rig.Reset();
		Fx.End(*this);
	});

	// Three buildings (an untouched 1x1, a damaged turned 2x1, a touched THEN repaired 1x1) and a preview. The preview is not written. After a
	// reload (two worlds) all three come back with their class, pose, health ratio, touched flag and occupied cells. The three (health, touched)
	// pairs are all different: (1.0, false), (0.4, true), (1.0, true).
	// Mutation: the health is set before Super::BeginPlay -> the component resets it to the maximum, the 0.4 line is red; the touched flag is derived
	//           from the health (touched = health < 1) -> the repaired building comes back untouched, red; the restore itself sets the touched flag
	//           (a SetHealthPercent broadcast counted as a loss) -> the untouched building comes back touched, red; the rotation is lost -> the
	//           yaw line is red; the preview is written -> the dynamic count is 4, red; the cells are not re-occupied (registration missing at
	//           BeginPlay) -> the Occupied lines are red.
	It("S1 three buildings come back with class pose health touched flag and occupied cells and the preview is not saved", [this]()
	{
		if (!Open()) { return; }
		IgnoreWarnings();
		if (!Rig.Give(*this, EResourceType::Wood, 30)) { return; }
		EBuildRefusal Refusal = EBuildRefusal::None;
		ABuilding* Plain = Rig.Buildings->TryPlace(Wall(), At(50, 50), Refusal);
		ABuilding* Turned = Rig.Buildings->TryPlace(Wide(), At(250, 300, 90), Refusal);
		ABuilding* Repaired = Rig.Buildings->TryPlace(Wall(), At(450, 450), Refusal);
		if (!TestTrue(TEXT("harness: three buildings placed"), Plain != nullptr && Turned != nullptr && Repaired != nullptr)) { return; }
		DamageDownTo(Turned, 0.4f);
		DamageDownTo(Repaired, 0.5f);
		if (!TestTrue(TEXT("harness: the damaged wall is repaired"), Rig.Buildings->TryRepair(Repaired))) { return; }
		ABuilding* Preview = SpawnPreview(Fx.World, Wall(), nullptr, nullptr, FVector(150.0, 150.0, 0.0));
		if (!TestNotNull(TEXT("harness: preview spawned"), Preview)) { return; }

		TestTrue(TEXT("SaveGame returns true"), Fx.Env.Save->SaveGame(SlotA));
		TestEqual(TEXT("three dynamic entries: the preview is not written"), SaveTest::DynamicCount(Fx.Env.ReadJson(SlotA)), 3);

		Fx.EndWorld();
		if (!Open()) { return; }
		IgnoreWarnings();
		TestEqual(TEXT("harness: the new world has no building"), CountBuildings(Fx.World), 0);
		FSaveLoadReport Report;
		TestTrue(TEXT("LoadGame"), Fx.Env.Save->LoadGameWithReport(SlotA, Report));
		TestEqual(TEXT("DynamicRecreated"), Report.DynamicRecreated, 3);
		TestEqual(TEXT("DynamicRejected"), Report.DynamicRejected, 0);

		const TArray<ABuilding*> Live = FindBuildings(Fx.World);
		TestEqual(TEXT("exactly three buildings (the preview did not come back, no duplicate)"), Live.Num(), 3);
		const TArray<FExpectedBuilding> Expected = {
			{ TEXT("untouched wall"), Wall(), FVector(50.0, 50.0, 0.0), 0.0, 1.0f, false },
			{ TEXT("damaged turned 2x1"), Wide(), FVector(250.0, 300.0, 0.0), 90.0, 0.4f, true },
			{ TEXT("touched then repaired wall"), Wall(), FVector(450.0, 450.0, 0.0), 0.0, 1.0f, true },
		};
		for (const FExpectedBuilding& Want : Expected)
		{
			const ABuilding* Found = FindAt(Live, Want.Location);
			if (!TestNotNull(*FString::Printf(TEXT("%s: a building stands at %s"), Want.Label, *Want.Location.ToString()), Found)) { continue; }
			TestTrue(*FString::Printf(TEXT("%s: id"), Want.Label), Found->GetBuildingId() == Want.Id);
			TestTrue(*FString::Printf(TEXT("%s: class"), Want.Label), Found->GetClass() == ABuilding::StaticClass());
			TestFalse(*FString::Printf(TEXT("%s: not a preview"), Want.Label), Found->IsPreview());
			SaveSpec::ExpectNear(*this, FString::Printf(TEXT("%s: yaw"), Want.Label), FMath::UnwindDegrees(Found->GetActorRotation().Yaw), Want.Yaw, 0.01);
			SaveSpec::ExpectNear(*this, FString::Printf(TEXT("%s: health ratio"), Want.Label), HealthRatio(Found), Want.Health, 1.0e-3);
			TestTrue(*FString::Printf(TEXT("%s: touched flag"), Want.Label), Found->IsTouched() == Want.bTouched);
		}

		// The occupation is rebuilt from the registered buildings: cells of the three, and a free neighbour.
		const auto CanPlaceAt = [this](double X, double Y) { return Rig.Buildings->CanPlace(Wall(), At(X, Y)); };
		TestTrue(TEXT("the cell of the plain wall is occupied again"), CanPlaceAt(50, 50) == EBuildRefusal::Occupied);
		TestTrue(TEXT("the first cell of the turned 2x1 is occupied again"), CanPlaceAt(250, 250) == EBuildRefusal::Occupied);
		TestTrue(TEXT("the second cell of the turned 2x1 (it is 1x2 after the quarter turn)"), CanPlaceAt(250, 350) == EBuildRefusal::Occupied);
		TestTrue(TEXT("the cell beside the turned 2x1 is free"), CanPlaceAt(350, 250) == EBuildRefusal::None);
		TestTrue(TEXT("the cell of the repaired wall is occupied again"), CanPlaceAt(450, 450) == EBuildRefusal::Occupied);
		TestTrue(TEXT("the cell of the old preview is free"), CanPlaceAt(150, 150) == EBuildRefusal::None);

		// The recreated buildings registered themselves as dynamic actors: a second save holds them again.
		TestTrue(TEXT("SaveGame after the load"), Fx.Env.Save->SaveGame(TEXT("After")));
		TestEqual(TEXT("the recreated buildings are saved again"), SaveTest::DynamicCount(Fx.Env.ReadJson(TEXT("After"))), 3);
	});

	// WriteSave: the three keys of the spec and the version.
	// Mutation: a key is renamed or missing -> its line is red (the keys are written in saves: never renamed); the health is written as a
	//           percentage -> red; the touched flag is written as a number -> TryGetBool is false, red.
	It("S2 WriteSave writes BuildingId Health as a ratio and Touched with version 1", [this]()
	{
		if (!Open()) { return; }
		ABuilding* Fresh = SpawnBuilding(Fx.World, Wall(), FVector(50.0, 50.0, 0.0));
		ABuilding* Damaged = SpawnBuilding(Fx.World, Lumber(), FVector(150.0, 50.0, 0.0));
		if (!TestTrue(TEXT("harness: two buildings"), Fresh != nullptr && Damaged != nullptr)) { return; }
		DamageDownTo(Damaged, 0.4f);
		TestEqual(TEXT("save version"), Fresh->GetSaveVersion(), 1);

		const auto Check = [this](const TCHAR* Label, const ABuilding* Building, const FString& Id, float Health, bool bTouched)
		{
			FSaveSection Section;
			Building->WriteSave(Section);
			FString GotId;
			float GotHealth = -1.0f;
			bool bGotTouched = !bTouched;
			TestTrue(*FString::Printf(TEXT("%s: BuildingId is a string"), Label), Section.TryGetString(TEXT("BuildingId"), GotId));
			TestEqual(*FString::Printf(TEXT("%s: BuildingId"), Label), GotId, Id);
			TestTrue(*FString::Printf(TEXT("%s: Health is a number"), Label), Section.TryGetFloat(TEXT("Health"), GotHealth, -10.0f, 10.0f));
			SaveSpec::ExpectNear(*this, FString::Printf(TEXT("%s: Health ratio"), Label), GotHealth, Health, 1.0e-3);
			TestTrue(*FString::Printf(TEXT("%s: Touched is a bool"), Label), Section.TryGetBool(TEXT("Touched"), bGotTouched));
			TestTrue(*FString::Printf(TEXT("%s: Touched"), Label), bGotTouched == bTouched);
		};
		Check(TEXT("fresh"), Fresh, TEXT("Wall"), 1.0f, false);
		Check(TEXT("damaged"), Damaged, TEXT("Lumber"), 0.4f, true);
	});

	// A valid section is applied after BeginPlay. Four valid cases: (0.4, touched), (1.0, untouched), (1.0, touched), (0.7, untouched).
	// The id comes from the file (the building was initialised with "Wall"). 1.0 is a valid ratio (the bound is inclusive).
	// Mutation: the ratio bound is exclusive at 1 -> a 1.0 case is refused, red; the id is not restored -> the id line is red; touched is forced
	//           true when the health is below 1 -> the (0.7, untouched) case is red; the health is applied before BeginPlay -> red.
	It("S3 a valid section is restored after BeginPlay including the bounds of the ratio", [this]()
	{
		if (!Open()) { return; }
		IgnoreWarnings();
		struct FCase { const TCHAR* Label; float Health; bool bTouched; };
		const TArray<FCase> Cases = {
			{ TEXT("0.4 touched"), 0.4f, true },
			{ TEXT("1.0 untouched"), 1.0f, false },
			{ TEXT("1.0 touched"), 1.0f, true },
			{ TEXT("0.7 untouched"), 0.7f, false },
			{ TEXT("0.01 touched (smallest healthy witness)"), 0.01f, true },
		};
		double X = 50.0;
		for (const FCase& Case : Cases)
		{
			ABuilding* Building = SpawnUnfinished(TEXT("Wall"), FVector(X, 50.0, 0.0));
			X += 100.0;
			if (!TestNotNull(*FString::Printf(TEXT("%s: harness: building spawned"), Case.Label), Building)) { return; }
			const FSaveSection Section = MakeSection(TEXT("Lumber"), Case.Health, Case.bTouched);
			TestTrue(*FString::Printf(TEXT("%s: ReadSave accepts a valid section"), Case.Label), Building->ReadSave(Section, 1));
			Building->FinishSpawning(FTransform(Building->GetActorLocation()));
			TestTrue(*FString::Printf(TEXT("%s: id restored"), Case.Label), Building->GetBuildingId() == Lumber());
			SaveSpec::ExpectNear(*this, FString::Printf(TEXT("%s: health ratio (not the maximum)"), Case.Label), HealthRatio(Building), Case.Health, 1.0e-3);
			TestTrue(*FString::Printf(TEXT("%s: touched flag"), Case.Label), Building->IsTouched() == Case.bTouched);
		}
	});

	// Every invalid section is refused and NOTHING is modified: the building keeps its id and starts at full health, untouched, after BeginPlay.
	// The id of each invalid section differs from the initial one ("Wall") and the other fields are valid and not default, so a validator that
	// assigns field by field before finding the bad one leaves a trace.
	// Mutation: a ratio out of [0,1] is clamped instead of refused -> ReadSave returns true, red; the validation runs after the assignment
	//           (id / health / touched written, then refused) -> the id / health / touched lines after BeginPlay are red; an empty id is accepted -> red;
	//           a ratio of 0 is accepted (interval is ]0,1]) -> the zero case is red; a Touched that is not a bool reads as false -> accepted, red; a missing Health is read as 1 -> accepted, red.
	It("S4 ReadSave refuses a ratio outside 0..1 an empty id a non boolean Touched or a missing Health and modifies nothing", [this]()
	{
		if (!Open()) { return; }
		IgnoreWarnings();
		struct FCase { const TCHAR* Label; FSaveSection Section; };
		TArray<FCase> Cases;
		Cases.Add({ TEXT("ratio 1.5"), MakeSection(TEXT("Lumber"), 1.5f, true) });
		Cases.Add({ TEXT("ratio 1.001"), MakeSection(TEXT("Lumber"), 1.001f, true) });
		Cases.Add({ TEXT("ratio 0 (a building at 0 HP is never saved and would never die)"), MakeSection(TEXT("Lumber"), 0.0f, true) });
		Cases.Add({ TEXT("ratio -0.1"), MakeSection(TEXT("Lumber"), -0.1f, true) });
		Cases.Add({ TEXT("empty id"), MakeSection(TEXT(""), 0.3f, true) });
		FSaveSection BadTouched = MakeSection(TEXT("Lumber"), 0.3f, true);
		BadTouched.SetString(TEXT("Touched"), TEXT("yes"));
		Cases.Add({ TEXT("Touched is a string"), BadTouched });
		FSaveSection NoHealth;
		NoHealth.SetString(TEXT("BuildingId"), TEXT("Lumber"));
		NoHealth.SetBool(TEXT("Touched"), true);
		Cases.Add({ TEXT("Health missing"), NoHealth });
		FSaveSection NoId;
		NoId.SetFloat(TEXT("Health"), 0.3f);
		NoId.SetBool(TEXT("Touched"), true);
		Cases.Add({ TEXT("BuildingId missing"), NoId });

		double X = 50.0;
		for (const FCase& Case : Cases)
		{
			ABuilding* Building = SpawnUnfinished(TEXT("Wall"), FVector(X, 250.0, 0.0));
			X += 100.0;
			if (!TestNotNull(*FString::Printf(TEXT("%s: harness: building spawned"), Case.Label), Building)) { return; }
			TestFalse(*FString::Printf(TEXT("%s: ReadSave refuses"), Case.Label), Building->ReadSave(Case.Section, 1));
			Building->FinishSpawning(FTransform(Building->GetActorLocation()));
			TestTrue(*FString::Printf(TEXT("%s: the id is unchanged"), Case.Label), Building->GetBuildingId() == Wall());
			SaveSpec::ExpectNear(*this, FString::Printf(TEXT("%s: the health is the maximum, nothing was restored"), Case.Label), HealthRatio(Building), 1.0, 1.0e-3);
			TestFalse(*FString::Printf(TEXT("%s: not touched"), Case.Label), Building->IsTouched());
		}
	});

	// The id of the file is no longer in the catalog (a building removed from the data): the building is restored anyway, demolishing it refunds
	// nothing (its cost is unknown) and a Warning is logged, never an Error (an Error would fail this test).
	// Mutation: the unknown id makes the load reject the building -> DynamicRecreated is 0, red; the demolition refunds something or crashes -> red;
	//           an Error is logged -> the framework fails the test.
	It("S5 a building whose id left the catalog is restored and refunds nothing", [this]()
	{
		if (!Open()) { return; }
		IgnoreWarnings();
		if (!Rig.Give(*this, EResourceType::Wood, 5)) { return; }
		EBuildRefusal Refusal = EBuildRefusal::None;
		if (!TestNotNull(TEXT("harness: wall placed"), Rig.Buildings->TryPlace(Wall(), At(50, 50), Refusal))) { return; }
		TestTrue(TEXT("SaveGame returns true"), Fx.Env.Save->SaveGame(SlotA));

		Fx.EndWorld();
		if (!Open()) { return; }
		IgnoreWarnings();
		// The new catalog has no entry at all.
		UTestBuildingCatalog* Empty = NewObject<UTestBuildingCatalog>(GetTransientPackage());
		TStrongObjectPtr<UTestBuildingCatalog> KeepEmpty(Empty);
		Rig.Buildings->Configure(Empty);
		FWarningCounter Counter;
		FSaveLoadReport Report;
		TestTrue(TEXT("LoadGame"), Fx.Env.Save->LoadGameWithReport(SlotA, Report));
		TestEqual(TEXT("the building is restored"), Report.DynamicRecreated, 1);
		const TArray<ABuilding*> Live = FindBuildings(Fx.World);
		if (!TestEqual(TEXT("one building in the world"), Live.Num(), 1)) { return; }
		TestTrue(TEXT("with its saved id"), Live[0]->GetBuildingId() == Wall());
		TestTrue(TEXT("demolishing it works"), Rig.Buildings->TryDemolish(Live[0]));
		Counter.Flush();
		TestTrue(TEXT("a Warning was logged (load or demolition)"), Counter.Warnings >= 1);
		TestEqual(TEXT("nothing refunded (wood)"), Rig.Owned(EResourceType::Wood), 0);
		TestEqual(TEXT("no loose drop"), DroppedAmount(Fx.World, EResourceType::Wood), 0);
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
