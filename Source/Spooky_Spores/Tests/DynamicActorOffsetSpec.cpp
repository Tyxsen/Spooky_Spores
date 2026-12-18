// Automation Specs: a dynamic actor whose NATIVE root carries an archetype offset
// (the wall of BP_Building_Wall: relative location (0, 0, 100), relative scale (1, 1, 2)) must not drift when it is recreated by a load, and a
// relocated building must get the transform of a freshly placed one. Criteria C1 to C5 (+ the existing "ReadSave runs before BeginPlay" rule).
// Written from the spec and the public headers only: no .cpp of Save/ or Building/ was read. Expected values come from the spec.
//
// Why the engine matters here: for a native root component the engine composes the archetype transform with the spawn transform, so a freshly
// spawned actor stands at (spawn point + (0, 0, 100)). The save writes GetActorLocation(), i.e. already includes the offset. Every test first
// proves that precondition (control line): without it a green test would prove nothing.
//
// World: SaveSpec::FFixture for the save (real USaveSubsystem on a temporary folder; the developer's Auto.json is guarded). A load is a NEW world
// (two successive worlds, the GameInstance outlives them), as in the other save Specs. The world is never ticked between a load and its assertions.
// Construction: FTestWorldWrapper + BuildingTest::FRig, the flat floor at Z = 0 of the rig (so the seated Z of any pose is its own Z).
// Every test lists its mutation: the change of behaviour that must turn it red.
//
// Not covered here: the real BP_Building_Wall asset (Blueprint: PIE test of Timeo), a root offset that is not purely vertical (the spec fixes
// (0, 0, 100)), a building relocated onto a raised ground (TraceGround is covered by BuildingSubsystemSpec).

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/SaveSpecHelpers.h"
#include "Tests/BuildingTestHelpers.h"
#include "Tests/DynamicActorOffsetTestActors.h"
#include "Save/SaveSubsystem.h"
#include "EngineUtils.h"

namespace DynamicActorOffsetSpecPrivate
{
	const FString SlotName(TEXT("Manual1"));
	constexpr double LocationTolerance = 0.01;
	constexpr double RotationToleranceDegrees = 0.01;
	constexpr double ScaleTolerance = 0.001;
	constexpr int32 CycleCount = 3;

	// The offset the engine composes at spawn for ADynamicActorOffsetActor and ADynamicActorOffsetBuilding.
	inline FVector RootOffset() { return FVector(0.0, 0.0, 100.0); }
	inline FVector RootScale() { return FVector(1.0, 1.0, 2.0); }

	inline FName OffsetWallId() { return FName(TEXT("DynamicActorOffsetWall")); }
	inline FName SideWallId() { return FName(TEXT("DynamicActorOffsetSideWall")); }

	inline double AngleBetweenDegrees(const FQuat& A, const FQuat& B)
	{
		return FMath::RadiansToDegrees(A.AngularDistance(B));
	}

	inline FString Describe(const FVector& Location, const FQuat& Rotation, const FVector& Scale)
	{
		return FString::Printf(TEXT("location %s, rotation %s, scale %s"), *Location.ToString(), *Rotation.Rotator().ToString(), *Scale.ToString());
	}
}

// ----------------------------------------------------------------------------------------------------------------------------------
// Save: recreation of a dynamic actor with a root offset
// ----------------------------------------------------------------------------------------------------------------------------------

BEGIN_DEFINE_SPEC(FDynamicActorOffsetSaveSpec, "SpookySpores.Save.DynamicActorOffset",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

	SaveSpec::FFixture Fx;

	bool Open();
	void IgnoreLogs();
	AActor* SpawnAt(UClass* Class, const FVector& Point, const FRotator& Rotation);
	// The single live actor of exactly this class (reports an error unless there is one).
	AActor* FindOnly(UClass* Class, const TCHAR* Label);
	// Spawns one actor at Point, then runs CycleCount save / load cycles (a new world each time). After every load the actor must be exactly where
	// it was recorded after the first spawn (location, rotation). If ExpectedScale is given, its scale must be that one too.
	void RunCycles(const TCHAR* Label, UClass* Class, const FVector& Point, const FRotator& SpawnRotation, const FVector& ExpectedRootOffset,
		const FVector* ExpectedScale);

END_DEFINE_SPEC(FDynamicActorOffsetSaveSpec)

bool FDynamicActorOffsetSaveSpec::Open()
{
	return Fx.StartWorld(*this);
}

void FDynamicActorOffsetSaveSpec::IgnoreLogs()
{
	AddExpectedMessage(TEXT(".*"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
}

AActor* FDynamicActorOffsetSaveSpec::SpawnAt(UClass* Class, const FVector& Point, const FRotator& Rotation)
{
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	const FTransform Pose(Rotation, Point);
	return Fx.World->SpawnActor(Class, &Pose, Params);
}

AActor* FDynamicActorOffsetSaveSpec::FindOnly(UClass* Class, const TCHAR* Label)
{
	AActor* Found = nullptr;
	int32 Count = 0;
	for (TActorIterator<AActor> Iter(Fx.World); Iter; ++Iter)
	{
		if (IsValid(*Iter) && Iter->GetClass() == Class)
		{
			Found = *Iter;
			++Count;
		}
	}
	TestEqual(*FString::Printf(TEXT("%s: exactly one recreated actor of the class"), Label), Count, 1);
	return Count == 1 ? Found : nullptr;
}

void FDynamicActorOffsetSaveSpec::RunCycles(const TCHAR* Label, UClass* Class, const FVector& Point, const FRotator& SpawnRotation,
	const FVector& ExpectedRootOffset, const FVector* ExpectedScale)
{
	using namespace DynamicActorOffsetSpecPrivate;

	if (!Open()) { return; }
	IgnoreLogs();
	const AActor* Original = SpawnAt(Class, Point, SpawnRotation);
	if (!TestNotNull(*FString::Printf(TEXT("%s: harness: the actor spawned"), Label), Original)) { return; }

	// Control: the engine composes the archetype offset with the spawn transform. Without it the bug cannot exist and the test would be vacuous.
	const FVector RecordedLocation = Original->GetActorLocation();
	const FQuat RecordedRotation = Original->GetActorQuat();
	const FVector RecordedScale = Original->GetActorScale3D();
	TestTrue(*FString::Printf(TEXT("%s: control: a fresh actor stands at spawn point + root offset (got %s, expected %s)"), Label,
		*RecordedLocation.ToString(), *(Point + ExpectedRootOffset).ToString()), RecordedLocation.Equals(Point + ExpectedRootOffset, LocationTolerance));
	TestTrue(*FString::Printf(TEXT("%s: control: the rotation is the spawn rotation"), Label),
		AngleBetweenDegrees(RecordedRotation, SpawnRotation.Quaternion()) <= RotationToleranceDegrees);
	if (ExpectedScale != nullptr)
	{
		TestTrue(*FString::Printf(TEXT("%s: control: a fresh actor has the archetype scale %s (got %s)"), Label, *ExpectedScale->ToString(),
			*RecordedScale.ToString()), RecordedScale.Equals(*ExpectedScale, ScaleTolerance));
	}

	for (int32 Cycle = 1; Cycle <= CycleCount; ++Cycle)
	{
		TestTrue(*FString::Printf(TEXT("%s cycle %d: SaveGame returns true"), Label, Cycle), Fx.Env.Save->SaveGame(SlotName));
		TestEqual(*FString::Printf(TEXT("%s cycle %d: the actor registered itself: one dynamic entry"), Label, Cycle),
			SaveTest::DynamicCount(Fx.Env.ReadJson(SlotName)), 1);

		Fx.EndWorld();
		if (!Open()) { return; }
		IgnoreLogs();
		FSaveLoadReport Report;
		TestTrue(*FString::Printf(TEXT("%s cycle %d: LoadGame"), Label, Cycle), Fx.Env.Save->LoadGameWithReport(SlotName, Report));
		TestEqual(*FString::Printf(TEXT("%s cycle %d: DynamicRecreated"), Label, Cycle), Report.DynamicRecreated, 1);
		TestEqual(*FString::Printf(TEXT("%s cycle %d: DynamicRejected"), Label, Cycle), Report.DynamicRejected, 0);

		const AActor* Loaded = FindOnly(Class, Label);
		if (Loaded == nullptr) { return; }
		const FVector LoadedLocation = Loaded->GetActorLocation();
		const FQuat LoadedRotation = Loaded->GetActorQuat();
		TestTrue(*FString::Printf(TEXT("%s cycle %d: same location as recorded after the first spawn (got %s, recorded %s: drift %s)"), Label, Cycle,
			*LoadedLocation.ToString(), *RecordedLocation.ToString(), *(LoadedLocation - RecordedLocation).ToString()),
			LoadedLocation.Equals(RecordedLocation, LocationTolerance));
		TestTrue(*FString::Printf(TEXT("%s cycle %d: same rotation as recorded (%s vs %s)"), Label, Cycle, *LoadedRotation.Rotator().ToString(),
			*RecordedRotation.Rotator().ToString()), AngleBetweenDegrees(LoadedRotation, RecordedRotation) <= RotationToleranceDegrees);
		if (ExpectedScale != nullptr)
		{
			TestTrue(*FString::Printf(TEXT("%s cycle %d: the archetype scale %s is kept (got %s)"), Label, Cycle, *ExpectedScale->ToString(),
				*Loaded->GetActorScale3D().ToString()), Loaded->GetActorScale3D().Equals(*ExpectedScale, ScaleTolerance));
		}
	}
}

void FDynamicActorOffsetSaveSpec::Define()
{
	using namespace DynamicActorOffsetSpecPrivate;

	BeforeEach([this]()
	{
		Fx.Begin();
	});

	AfterEach([this]()
	{
		Fx.End(*this);
	});

	// C1: an actor whose root is offset by (0, 0, 100) is saved at its actor location (spawn point + 100) and recreated three times in a row. After
	// each load it is where it was recorded: the spawn of the recreation must not add the offset a second time. The Z of the point is not zero.
	// Mutation: the recreation does not set the exact saved location and rotation after SpawnActorDeferred (the engine composes the offset again) ->
	//           Z is 100 too high after the first load (200 after the second, 300 after the third), every cycle line is red; the offset is removed
	//           twice (compensated and also exact) -> Z is 100 too low, red; only the first load is corrected -> the later cycles are red.
	It("C1 a root offset does not drift over three save and load cycles", [this]()
	{
		RunCycles(TEXT("C1"), ADynamicActorOffsetActor::StaticClass(), FVector(1234.5, -678.25, 300.0), FRotator::ZeroRotator, RootOffset(), nullptr);
	});

	// C2: same with a yaw of 90 degrees (the rotation must be restored exactly, and must not change the way the offset is handled).
	// Mutation: a WRONG rotation is applied at the recreation after the spawn (identity, or the yaw with the wrong sign) -> the rotation lines are
	//           red (the spawn transform alone carries the right yaw, so merely not re-applying the saved rotation proves nothing here and stays
	//           green); the location fix is dropped -> the drift lines are red. This test does not discriminate the composition order of a
	//           horizontal offset with the rotation (the offset is vertical): that is covered on the construction side (BuildingSide test).
	It("C2 a yaw of 90 degrees and a root offset are restored exactly", [this]()
	{
		RunCycles(TEXT("C2"), ADynamicActorOffsetActor::StaticClass(), FVector(-420.0, 910.75, 250.0), FRotator(0.0, 90.0, 0.0), RootOffset(), nullptr);
	});

	// C3: the archetype scale (1, 1, 2) of the root survives the recreation: a wall does not turn into a cube of height 100. The spawn transform
	// given to the recreation has a scale of 1: the engine multiplies it with the archetype scale (SelectDefaultAtRuntime), it must not replace it.
	// Mutation: ESpawnActorScaleMethod::OverrideRootScale is used (or the scale is set to the one of the saved transform, 1) -> the scale is
	//           (1, 1, 1) after the load, red (a location or rotation fix alone leaves C1 and C2 green, only this test catches it); the scale is
	//           multiplied twice -> (1, 1, 4), red.
	It("C3 the archetype scale of the root is kept after a load", [this]()
	{
		const FVector WallScale = RootScale();
		RunCycles(TEXT("C3"), ADynamicActorOffsetActor::StaticClass(), FVector(500.0, 500.0, 0.0), FRotator(0.0, 30.0, 0.0), RootOffset(), &WallScale);
	});

	// C4: regression, an actor with NO root offset is unchanged by the same recreation (and, with a plain root, its scale stays 1).
	// Mutation: the fix subtracts a constant 100 (or the offset of one class) instead of restoring the saved pose exactly -> this actor sinks by
	//           100 after the first load, red; the scale of the recreation is forced to the wall scale -> the scale line is red.
	It("C4 an actor without a root offset is unchanged by the recreation", [this]()
	{
		const FVector PlainScale = FVector::OneVector;
		RunCycles(TEXT("C4"), ADynamicActorOffsetPlainActor::StaticClass(), FVector(-300.0, 40.0, 120.0), FRotator(0.0, 45.0, 0.0), FVector::ZeroVector, &PlainScale);
	});

	// Existing rule, that the fix touches (the spawn sequence): ReadSave reaches the actor BEFORE BeginPlay (deferred spawn), so a value read from
	// the file is already there when BeginPlay runs. Exactly one ReadSave.
	// Mutation: the recreated actor is finished (FinishSpawning) before ReadSave, or spawned with SpawnActor and moved afterwards -> BeginPlay has
	//           run at the time of ReadSave (the flag line is red) and ValueAtBeginPlay is 0 instead of 42 (red); ReadSave called twice -> red.
	It("C6 ReadSave runs before BeginPlay on a recreated actor with a root offset", [this]()
	{
		if (!Open()) { return; }
		IgnoreLogs();
		ADynamicActorOffsetActor* Original = Cast<ADynamicActorOffsetActor>(
			SpawnAt(ADynamicActorOffsetActor::StaticClass(), FVector(100.0, 200.0, 300.0), FRotator::ZeroRotator));
		if (!TestNotNull(TEXT("harness: the actor spawned"), Original)) { return; }
		TestTrue(TEXT("harness: the actor registered itself"), Original->bRegistered);
		Original->Value = 42;
		TestTrue(TEXT("SaveGame returns true"), Fx.Env.Save->SaveGame(SlotName));

		Fx.EndWorld();
		if (!Open()) { return; }
		IgnoreLogs();
		FSaveLoadReport Report;
		TestTrue(TEXT("LoadGame"), Fx.Env.Save->LoadGameWithReport(SlotName, Report));
		const ADynamicActorOffsetActor* Loaded = Cast<ADynamicActorOffsetActor>(FindOnly(ADynamicActorOffsetActor::StaticClass(), TEXT("C6")));
		if (Loaded == nullptr) { return; }
		TestEqual(TEXT("ReadSave was called once"), Loaded->ReadCalls, 1);
		TestFalse(TEXT("the actor had not begun play when ReadSave reached it"), Loaded->bHadBegunPlayAtRead);
		TestEqual(TEXT("the value read from the file is already set at BeginPlay"), Loaded->ValueAtBeginPlay, 42);
		TestEqual(TEXT("and it is kept"), Loaded->Value, 42);
		TestTrue(TEXT("the recreated actor registered itself again at BeginPlay"), Loaded->bRegistered);
	});
}

// ----------------------------------------------------------------------------------------------------------------------------------
// Construction: TryRelocate composes the archetype offset like the spawn of TryPlace does
// ----------------------------------------------------------------------------------------------------------------------------------

BEGIN_DEFINE_SPEC(FDynamicActorOffsetBuildingSpec, "SpookySpores.Building.DynamicActorOffset",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

	TUniquePtr<FTestWorldWrapper> Wrapper;
	UWorld* World = nullptr;
	BuildingTest::FRig Rig;

	// World, rig (flat floor at Z = 0), a catalog entry whose building class has a root offset, and 20 wood.
	bool Open();
	void IgnoreWarnings();
	ABuilding* Place(FName Id, const FTransform& Pose);
	// Places Id at From, places Id freshly at To (recorded, then demolished), relocates the first building to To and compares it with the fresh
	// placement. ExpectedFreshOffset is the world-space vector between the pose and the actor of a fresh placement, and ExpectedFreshRotation
	// (optional) its world rotation: both computed by hand by the caller (control lines: without them a green test could be vacuous).
	void ExpectRelocationEqualsFreshPlacement(const TCHAR* Label, FName Id, const FTransform& From, const FTransform& To, const FVector& ExpectedFreshOffset,
		const FQuat* ExpectedFreshRotation = nullptr);

END_DEFINE_SPEC(FDynamicActorOffsetBuildingSpec)

bool FDynamicActorOffsetBuildingSpec::Open()
{
	using namespace DynamicActorOffsetSpecPrivate;

	Wrapper = MakeUnique<FTestWorldWrapper>();
	if (!Wrapper->CreateTestWorld(EWorldType::Game) || !Wrapper->BeginPlayInTestWorld())
	{
		AddError(TEXT("Test world could not be created or started: harness problem, the assertions of this test did not run."));
		return false;
	}
	World = Wrapper->GetTestWorld();
	if (!Rig.Init(*this, World)) { return false; }
	Rig.Catalog->AddEntry(BuildingTest::MakeEntry(OffsetWallId(), ADynamicActorOffsetBuilding::StaticClass(),
		BuildingTest::Cost({ { EResourceType::Wood, 2 } })));
	Rig.Catalog->AddEntry(BuildingTest::MakeEntry(SideWallId(), ADynamicActorOffsetBuildingSide::StaticClass(),
		BuildingTest::Cost({ { EResourceType::Wood, 2 } })));
	// Configured again, so that the subsystem certainly sees the entry added after Init.
	Rig.Buildings->Configure(Rig.Catalog.Get());
	return Rig.Give(*this, EResourceType::Wood, 20);
}

void FDynamicActorOffsetBuildingSpec::IgnoreWarnings()
{
	AddExpectedMessage(TEXT(".*"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
}

ABuilding* FDynamicActorOffsetBuildingSpec::Place(FName Id, const FTransform& Pose)
{
	EBuildRefusal Refusal = EBuildRefusal::Occupied;
	ABuilding* Building = Rig.Buildings->TryPlace(Id, Pose, Refusal);
	TestNotNull(*FString::Printf(TEXT("harness: %s placed at %s"), *Id.ToString(), *Pose.GetLocation().ToString()), Building);
	return Building;
}

void FDynamicActorOffsetBuildingSpec::ExpectRelocationEqualsFreshPlacement(const TCHAR* Label, FName Id, const FTransform& From, const FTransform& To,
	const FVector& ExpectedFreshOffset, const FQuat* ExpectedFreshRotation)
{
	using namespace DynamicActorOffsetSpecPrivate;

	ABuilding* Moved = Place(Id, From);
	ABuilding* Fresh = Place(Id, To);
	if (Moved == nullptr || Fresh == nullptr) { return; }
	const FVector FreshLocation = Fresh->GetActorLocation();
	const FQuat FreshRotation = Fresh->GetActorQuat();
	const FVector FreshScale = Fresh->GetActorScale3D();
	TestTrue(*FString::Printf(TEXT("%s: control: a fresh placement stands at its pose + %s (got %s for pose %s)"), Label,
		*ExpectedFreshOffset.ToString(), *FreshLocation.ToString(), *To.GetLocation().ToString()),
		FreshLocation.Equals(To.GetLocation() + ExpectedFreshOffset, LocationTolerance));
	if (ExpectedFreshRotation != nullptr)
	{
		TestTrue(*FString::Printf(TEXT("%s: control: a fresh placement has the rotation %s (got %s)"), Label,
			*ExpectedFreshRotation->Rotator().ToString(), *FreshRotation.Rotator().ToString()),
			AngleBetweenDegrees(FreshRotation, *ExpectedFreshRotation) <= RotationToleranceDegrees);
	}
	// The cell of the fresh placement must be free for the relocation: the fresh building is demolished (untouched: refunded).
	if (!TestTrue(TEXT("harness: the fresh building is demolished"), Rig.Buildings->TryDemolish(Fresh))) { return; }

	TestTrue(*FString::Printf(TEXT("%s: TryRelocate to the free pose"), Label), Rig.Buildings->TryRelocate(Moved, To));
	const FVector MovedLocation = Moved->GetActorLocation();
	TestTrue(*FString::Printf(TEXT("%s: the relocated building has the location of a fresh placement (got %s, fresh %s: gap %s)"), Label,
		*MovedLocation.ToString(), *FreshLocation.ToString(), *(MovedLocation - FreshLocation).ToString()), MovedLocation.Equals(FreshLocation, LocationTolerance));
	TestTrue(*FString::Printf(TEXT("%s: and its rotation (%s vs %s)"), Label, *Moved->GetActorRotation().ToString(), *FreshRotation.Rotator().ToString()),
		AngleBetweenDegrees(Moved->GetActorQuat(), FreshRotation) <= RotationToleranceDegrees);
	TestTrue(*FString::Printf(TEXT("%s: and its scale (%s vs %s)"), Label, *Moved->GetActorScale3D().ToString(), *FreshScale.ToString()),
		Moved->GetActorScale3D().Equals(FreshScale, ScaleTolerance));
}

void FDynamicActorOffsetBuildingSpec::Define()
{
	using namespace DynamicActorOffsetSpecPrivate;
	using namespace BuildingTest;

	BeforeEach([this]()
	{
		Wrapper.Reset();
		World = nullptr;
	});

	AfterEach([this]()
	{
		Rig.Reset();
		Wrapper.Reset();
		World = nullptr;
	});

	// C5 (second half of the criterion): moving a building to the pose it already has does not move it, whatever the offset of its root.
	// Mutation: TryRelocate sets the raw snapped pose without the archetype offset (state before the fix) -> the building drops by 100 in Z, the
	//           location line is red; the offset is composed twice -> it rises by 100, red; the scale is reset to 1 by the move -> the scale line is red.
	It("C5 TryRelocate onto the own pose does not move a building whose root is offset", [this]()
	{
		if (!Open()) { return; }
		IgnoreWarnings();
		const FTransform Pose = At(150.0, 150.0);
		ABuilding* Building = Place(OffsetWallId(), Pose);
		if (Building == nullptr) { return; }
		const FVector Before = Building->GetActorLocation();
		const FQuat BeforeRotation = Building->GetActorQuat();
		const FVector BeforeScale = Building->GetActorScale3D();
		TestTrue(*FString::Printf(TEXT("control: the placed building stands at its pose + (0, 0, 100) (got %s)"), *Before.ToString()),
			Before.Equals(Pose.GetLocation() + RootOffset(), LocationTolerance));
		TestTrue(*FString::Printf(TEXT("control: it has the archetype scale (got %s)"), *BeforeScale.ToString()), BeforeScale.Equals(RootScale(), ScaleTolerance));

		TestTrue(TEXT("TryRelocate onto the own pose is accepted"), Rig.Buildings->TryRelocate(Building, Pose));
		const FVector After = Building->GetActorLocation();
		TestTrue(*FString::Printf(TEXT("the building did not move (before %s, after %s)"), *Before.ToString(), *After.ToString()), After.Equals(Before, LocationTolerance));
		TestTrue(TEXT("its rotation did not change"), AngleBetweenDegrees(Building->GetActorQuat(), BeforeRotation) <= RotationToleranceDegrees);
		TestTrue(*FString::Printf(TEXT("its scale did not change (got %s)"), *Building->GetActorScale3D().ToString()),
			Building->GetActorScale3D().Equals(BeforeScale, ScaleTolerance));
	});

	// C5: relocating to P2 gives the transform of a fresh TryPlace at P2 (a quarter turn included), offset of the root included.
	// Mutation: TryRelocate with the raw pose (state before the fix) -> a gap of 100 in Z, the location line is red; the fix reads the offset of the
	//           wrong object (the live component instead of the class default, applied on top of the current offset) -> a gap of 100 or 200 after
	//           a first move, red; the rotation of the pose is dropped -> the rotation line is red.
	It("C5 TryRelocate to another pose gives the transform of a fresh placement there", [this]()
	{
		if (!Open()) { return; }
		IgnoreWarnings();
		ExpectRelocationEqualsFreshPlacement(TEXT("offset root"), OffsetWallId(), At(150.0, 150.0), At(350.0, 250.0, 90.0), FVector(0.0, 0.0, 100.0));
	});

	// C5 control: a building WITHOUT root offset (the plain ABuilding of the catalog) is relocated exactly as before: no vertical shift appears.
	// Mutation: the fix adds a constant vertical offset (or the offset of the test class) to every relocation -> this building rises by 100 above
	//           a fresh placement, the location line is red.
	It("C5 control a building without a root offset is relocated without any vertical shift", [this]()
	{
		if (!Open()) { return; }
		IgnoreWarnings();
		ExpectRelocationEqualsFreshPlacement(TEXT("plain root"), Wall(), At(150.0, 150.0), At(350.0, 250.0, 90.0), FVector::ZeroVector);
	});

	// C5 on a HORIZONTAL, rotated root offset: relative transform Rel = (location (30, 0, 100), yaw 90), spawned at the pose Pose (yaw 90). The engine
	// composes Rel * Pose (Rel first, then Pose): location = Pose.Location + Rot(Pose.Yaw) * Rel.Location, rotation = Rel.Rot * Pose.Rot.
	// By hand, for Pose yaw 90: Rot(90) * (30, 0, 100) = (0, 30, 100), so the actor stands at pose + (0, 30, 100) with yaw 90 + 90 = 180. The
	// opposite order (Pose * Rel) would give another place and the yaw 180 at a different point: the control line fixes the right one. A vertical
	// offset cannot tell the two orders apart, this one can. The move turns the building from yaw 0 (offset (30, 0, 100)) to yaw 90 (offset
	// (0, 30, 100)): TryRelocate must give what a fresh TryPlace at the target gives. 30 < half a cell: the building stays in its cell.
	// Mutation: TryRelocate composes in the wrong order (Pose * Rel instead of Rel * Pose), or applies the offset without turning it by the yaw
	//           of the pose (the offset stays (30, 0, 100)) -> a gap of 30 in X and Y, red; the rotation of the root is dropped (yaw 90 instead
	//           of 180) -> the rotation line is red; the raw pose is used -> a gap in Z, red.
	It("C5 TryRelocate composes a horizontal rotated root offset with the pose like a fresh placement", [this]()
	{
		if (!Open()) { return; }
		IgnoreWarnings();
		const FQuat ExpectedFreshRotation = FRotator(0.0, 180.0, 0.0).Quaternion();
		ExpectRelocationEqualsFreshPlacement(TEXT("side root"), SideWallId(), At(150.0, 150.0), At(350.0, 250.0, 90.0), FVector(0.0, 30.0, 100.0),
			&ExpectedFreshRotation);
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
