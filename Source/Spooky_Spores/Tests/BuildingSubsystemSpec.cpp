// Automation Spec for UBuildingSubsystem (placement rules, atomic spend, bar views, demolition, relocation) and for ABuilding,
// inside a minimal test world. Pass 14a of docs/specs/construction-bar.md (removed at merge).
// Written from the spec and the public headers only: no .cpp of Building/ or Base/BaseZone was read.
//
// Criteria covered: "CanPlace" (OutOfZone, OnLockedPath at PathLockHalfWidth -1 / +1, Occupied, BlockedByActor, own cells not Occupied),
// "TryPlace" (3 bar + 2 inventory, atomic), GetBarViews, demolition / relocation / death, ABuilding (IDestructible, bTouched, preview).
// The grid maths is in BuildGridSpec, the repair in BuildingRepairSpec, the save in SaveBuildingSpec.
// Pass 14d (G1 to G3, P6, R4, A5 at the end of the file, docs/specs/14d.md): TraceGround, GetGroundUnderFootprint, TooSteep and its priority,
// the Z of a built or relocated building, SetMovingTint. The "8 attempts" limit of TraceGround is not tested (see the report).
//
// World: FTestWorldWrapper Game world with BeginPlay done (physics scene included: the pawn overlap runs). The default zone has a half-extent
// of 500 x 500 at the origin and the catalog a cell of 100 uu: cells 0..9 on each axis, the centre of cell (5,5) is (50,50).
// Every test lists its mutation: the change of behaviour that must turn it red.
//
// Not covered here: the real tree / rock decor of Lvl_Principal (the spec leaves it out), the NavMesh (Dynamic setting of the level),
// the exact wording of the Warnings (the spec fixes none: they are counted, not read), OnBuildingsChanged (the spec does not say when it
// fires), UI and placement mode (passes 14b and 14c).

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/BuildingTestHelpers.h"
#include "Tests/ServantFieldTestHelpers.h"
#include "Tests/AutomationCommon.h"
#include "Components/MeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Enemies/Destructible.h"
#include "Enemies/EnemyPathSpline.h"
#include "Materials/Material.h"
#include "WorldCollision.h"

namespace BuildingSubsystemSpecPrivate
{
	// World position of a point given in the local frame of a zone at (1000,2000,0) rotated by Yaw (the grid ignores any scale).
	FVector ZoneToWorld(double YawDegrees, const FVector& Local)
	{
		return FVector(1000.0, 2000.0, 0.0) + FRotator(0.0, YawDegrees, 0.0).RotateVector(Local);
	}
}

BEGIN_DEFINE_SPEC(FBuildingSubsystemSpec, "SpookySpores.Building.Subsystem",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

	TUniquePtr<FTestWorldWrapper> Wrapper;
	UWorld* World = nullptr;
	BuildingTest::FRig Rig;

	bool Open(const FTransform& ZoneTransform = FTransform::Identity, bool bWithZone = true, TSubclassOf<AResourceDrop> RefundClass = nullptr);
	// The Warnings the spec asks for (unknown id...) must not fail the test.
	void IgnoreWarnings();
	// TryPlace that must succeed (the stock must be there).
	ABuilding* Place(FName Id, const FTransform& Pose);
	void ExpectPlace(const FString& Label, FName Id, const FTransform& Pose, EBuildRefusal Expected, ABuilding* Ignored = nullptr);

END_DEFINE_SPEC(FBuildingSubsystemSpec)

bool FBuildingSubsystemSpec::Open(const FTransform& ZoneTransform, bool bWithZone, TSubclassOf<AResourceDrop> RefundClass)
{
	Wrapper = MakeUnique<FTestWorldWrapper>();
	if (!Wrapper->CreateTestWorld(EWorldType::Game) || !Wrapper->BeginPlayInTestWorld())
	{
		AddError(TEXT("Test world could not be created or started: harness problem, the assertions of this test did not run."));
		return false;
	}
	World = Wrapper->GetTestWorld();
	return Rig.Init(*this, World, ZoneTransform, bWithZone, RefundClass);
}

void FBuildingSubsystemSpec::IgnoreWarnings()
{
	AddExpectedMessage(TEXT(".*"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
}

ABuilding* FBuildingSubsystemSpec::Place(FName Id, const FTransform& Pose)
{
	EBuildRefusal Refusal = EBuildRefusal::Occupied;
	ABuilding* Building = Rig.Buildings->TryPlace(Id, Pose, Refusal);
	TestNotNull(*FString::Printf(TEXT("harness: %s placed at %s"), *Id.ToString(), *Pose.GetLocation().ToString()), Building);
	return Building;
}

void FBuildingSubsystemSpec::ExpectPlace(const FString& Label, FName Id, const FTransform& Pose, EBuildRefusal Expected, ABuilding* Ignored)
{
	const EBuildRefusal Got = Rig.Buildings->CanPlace(Id, Pose, Ignored);
	const UEnum* Enum = StaticEnum<EBuildRefusal>();
	TestTrue(FString::Printf(TEXT("%s: expected %s, got %s"), *Label, *Enum->GetNameStringByValue(static_cast<int64>(Expected)),
		*Enum->GetNameStringByValue(static_cast<int64>(Got))), Got == Expected);
}

void FBuildingSubsystemSpec::Define()
{
	using namespace BuildingTest;
	using namespace BuildingSubsystemSpecPrivate;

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

	// ------------------------------------------------------------------------------------------------------------------------------
	// CanPlace: zone
	// ------------------------------------------------------------------------------------------------------------------------------

	// Mutation: the zone test is dropped, or done on the pose centre only -> the Wide at the edge is accepted, red; the test is
	//           "inside the box including the cell" instead of "cell centre inside" -> (480,50) would be refused or (520,50) accepted, red.
	It("C1 OutOfZone: a cell whose centre is outside the zone is refused and every cell of the footprint is tested", [this]()
	{
		if (!Open()) { return; }
		ExpectPlace(TEXT("a free cell inside"), Wall(), At(50, 50), EBuildRefusal::None);
		ExpectPlace(TEXT("last column (centre 450)"), Wall(), At(480, 50), EBuildRefusal::None);
		ExpectPlace(TEXT("first column (centre -450)"), Wall(), At(-480, -450), EBuildRefusal::None);
		ExpectPlace(TEXT("beyond +X"), Wall(), At(520, 50), EBuildRefusal::OutOfZone);
		ExpectPlace(TEXT("beyond -Y"), Wall(), At(50, -520), EBuildRefusal::OutOfZone);
		ExpectPlace(TEXT("2x1 inside"), Wide(), At(400, 50), EBuildRefusal::None);
		ExpectPlace(TEXT("2x1 whose second cell has its centre outside"), Wide(), At(500, 50), EBuildRefusal::OutOfZone);
		ExpectPlace(TEXT("2x1 turned 1x2 whose second cell has its centre outside"), Wide(), At(50, 500, 90), EBuildRefusal::OutOfZone);
	});

	// A zone turned by 30 degrees: the world point (520,0) from its centre is local (450,-260), inside; an axis-aligned test says outside.
	// Mutation: CanPlace tests the world axes instead of the zone frame -> the first line is red.
	It("C1 OutOfZone follows a rotated zone", [this]()
	{
		if (!Open(FTransform(FRotator(0.0, 30.0, 0.0), FVector(1000.0, 2000.0, 0.0)))) { return; }
		const FVector Centre(1000.0, 2000.0, 0.0);
		ExpectPlace(TEXT("world (520,0) from the centre is inside the turned zone"), Wall(), FTransform(Centre + FVector(520.0, 0.0, 0.0)), EBuildRefusal::None);
		ExpectPlace(TEXT("local cell centre (450,-250)"), Wall(), FTransform(FRotator(0.0, 30.0, 0.0), ZoneToWorld(30.0, FVector(450.0, -250.0, 0.0))), EBuildRefusal::None);
		ExpectPlace(TEXT("local (550,-250) is outside"), Wall(), FTransform(FRotator(0.0, 30.0, 0.0), ZoneToWorld(30.0, FVector(550.0, -250.0, 0.0))), EBuildRefusal::OutOfZone);
	});

	// Mutation: an unknown id crashes or is accepted -> red; no Warning -> the counter line is red; an Error is logged -> the framework fails the test.
	It("C1 an unknown id is OutOfZone with a Warning (never an Error)", [this]()
	{
		if (!Open()) { return; }
		IgnoreWarnings();
		FWarningCounter Counter;
		ExpectPlace(TEXT("unknown id"), FName(TEXT("Ghost")), At(50, 50), EBuildRefusal::OutOfZone);
		Counter.Flush();
		TestTrue(TEXT("a Warning was logged"), Counter.Warnings >= 1);
	});

	// CanPlace runs at every tick of the preview: no Warning is required (nor wanted) without a zone.
	// Mutation: a missing zone is dereferenced (crash) or reads as inside, or another refusal is returned -> red.
	It("C1 without a base zone every place is OutOfZone", [this]()
	{
		if (!Open(FTransform::Identity, false)) { return; }
		IgnoreWarnings();
		ExpectPlace(TEXT("no zone in the world"), Wall(), At(50, 50), EBuildRefusal::OutOfZone);
		ExpectPlace(TEXT("a 2x1 without a zone"), Wide(), At(100, 50), EBuildRefusal::OutOfZone);
	});

	// An entry whose footprint gives no cell (0 x 2, written by code: the editor clamps at 1): OutOfZone, one Warning per id, no crash, no spawn.
	// Mutation: the guard is removed -> crash or a refusal other than OutOfZone, red; the Warning is emitted at every call -> the count is 3, red;
	//           the Warning is never emitted -> the count is 0, red; the 1x1 witness warns or is refused -> red.
	It("C1 an empty footprint is OutOfZone with exactly one Warning per id and nothing is spawned", [this]()
	{
		if (!Open()) { return; }
		const FName Flat(TEXT("Flat"));
		Rig.Catalog->AddEntry(MakeEntry(Flat, ABuilding::StaticClass(), Cost({ { EResourceType::Wood, 1 } }), FIntPoint(0, 2)));
		AddExpectedMessagePlain(TEXT("BuildingSubsystem: building 'Flat' has an empty footprint (FootprintCells must be at least 1 x 1)."),
			ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		if (!Rig.Give(*this, EResourceType::Wood, 5)) { return; }
		ExpectPlace(TEXT("empty footprint, first call"), Flat, At(50, 50), EBuildRefusal::OutOfZone);
		ExpectPlace(TEXT("empty footprint, second call"), Flat, At(50, 50), EBuildRefusal::OutOfZone);
		EBuildRefusal Refusal = EBuildRefusal::None;
		TestNull(TEXT("TryPlace builds nothing"), Rig.Buildings->TryPlace(Flat, At(50, 50), Refusal));
		TestEqual(TEXT("no building actor"), CountBuildings(World), 0);
		TestEqual(TEXT("nothing spent"), Rig.Owned(EResourceType::Wood), 5);
		// Positive witness: a valid 1x1 is not affected.
		ExpectPlace(TEXT("valid 1x1 witness"), Wall(), At(50, 50), EBuildRefusal::None);
	});

	// A zone enlarged at runtime: the grid is rebuilt from the CURRENT box (the grid accepts a cell of the new extent).
	// Mutation: the extent is cached at Configure or first use -> (950,50) stays OutOfZone, red; or the shrink is not followed -> last line red.
	It("C1 the grid follows the current extent of the zone (grown, then shrunk)", [this]()
	{
		if (!Open()) { return; }
		ExpectPlace(TEXT("before the resize"), Wall(), At(950, 50), EBuildRefusal::OutOfZone);
		Rig.Zone->GetZoneBox()->SetBoxExtent(FVector(1000.0, 500.0, 200.0));
		ExpectPlace(TEXT("after growing to 1000"), Wall(), At(950, 50), EBuildRefusal::None);
		Rig.Zone->GetZoneBox()->SetBoxExtent(FVector(200.0, 500.0, 200.0));
		ExpectPlace(TEXT("after shrinking to 200"), Wall(), At(250, 50), EBuildRefusal::OutOfZone);
		ExpectPlace(TEXT("inside the shrunk zone"), Wall(), At(50, 50), EBuildRefusal::None);
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// CanPlace: locked path
	// ------------------------------------------------------------------------------------------------------------------------------

	// Path along X, 299 uu from the centre of cell (5,5): locked; 301 uu: free. The path is 500 uu higher than the cell: the distance is 2D.
	// Mutation: the threshold is <= PathLockHalfWidth + 1 or < PathLockHalfWidth - 1 -> one of the two lines is red; the distance is 3D
	//           -> 299 in 2D becomes 580 in 3D and the locked line is red; PathLockHalfWidth is read as a full width (150) -> the 299 line is red.
	It("C2 OnLockedPath: refused at PathLockHalfWidth minus 1 and accepted at plus 1 (2D distance)", [this]()
	{
		if (!Open()) { return; }
		AEnemyPathSpline* Near = EnemyTest::SpawnSpline(World, FVector(-2000.0, 349.0, 500.0), FVector(1.0, 0.0, 0.0), 4000.0);
		if (!TestNotNull(TEXT("harness: path spawned"), Near)) { return; }
		ExpectPlace(TEXT("cell centre 299 uu from the path"), Wall(), At(50, 50), EBuildRefusal::OnLockedPath);
		Near->Destroy();
		AEnemyPathSpline* Far = EnemyTest::SpawnSpline(World, FVector(-2000.0, 351.0, 500.0), FVector(1.0, 0.0, 0.0), 4000.0);
		if (!TestNotNull(TEXT("harness: second path spawned"), Far)) { return; }
		ExpectPlace(TEXT("cell centre 301 uu from the path"), Wall(), At(50, 50), EBuildRefusal::None);
	});

	// The lock is the union of ALL the paths, whatever their order: the near path is spawned first, then last, among two far ones.
	// Mutation: only the first path found is used -> the case where the near path is not first is red (the order of the world iteration is
	//           unspecified, so one of the two arrangements exposes it).
	It("C2 OnLockedPath is the union of all the enemy paths whatever their order", [this]()
	{
		if (!Open()) { return; }
		for (int32 NearFirst = 0; NearFirst < 2; ++NearFirst)
		{
			TArray<AEnemyPathSpline*> Paths;
			const FVector NearStart(-2000.0, 349.0, 0.0);
			const FVector FarStart(-2000.0, 1500.0, 0.0);
			if (NearFirst == 1) { Paths.Add(EnemyTest::SpawnSpline(World, NearStart, FVector(1.0, 0.0, 0.0), 4000.0)); }
			Paths.Add(EnemyTest::SpawnSpline(World, FarStart, FVector(1.0, 0.0, 0.0), 4000.0));
			Paths.Add(EnemyTest::SpawnSpline(World, FarStart + FVector(0.0, 800.0, 0.0), FVector(1.0, 0.0, 0.0), 4000.0));
			if (NearFirst == 0) { Paths.Add(EnemyTest::SpawnSpline(World, NearStart, FVector(1.0, 0.0, 0.0), 4000.0)); }
			bool bAll = true;
			for (const AEnemyPathSpline* Path : Paths) { bAll = bAll && Path != nullptr; }
			if (!TestTrue(TEXT("harness: three paths spawned"), bAll)) { return; }
			ExpectPlace(FString::Printf(TEXT("near path %s"), NearFirst == 1 ? TEXT("first") : TEXT("last")), Wall(), At(50, 50), EBuildRefusal::OnLockedPath);
			for (AEnemyPathSpline* Path : Paths) { Path->Destroy(); }
		}
	});

	// A 2x1 on cells (5,5) and (6,5): a path along Y at x = 449 is 299 from the centre of the second cell (x = 150) and 399 from the first
	// (and 349 from the pose centre x = 100: free).
	// Mutation: only the first cell or only the pose centre is tested -> accepted, red.
	It("C2 OnLockedPath tests every cell of the footprint", [this]()
	{
		if (!Open()) { return; }
		AEnemyPathSpline* Path = EnemyTest::SpawnSpline(World, FVector(449.0, -2000.0, 0.0), FVector(0.0, 1.0, 0.0), 4000.0);
		if (!TestNotNull(TEXT("harness: path spawned"), Path)) { return; }
		ExpectPlace(TEXT("2x1 whose second cell is locked"), Wide(), At(100, 50), EBuildRefusal::OnLockedPath);
		ExpectPlace(TEXT("a 1x1 on the first cell only"), Wall(), At(50, 50), EBuildRefusal::None);
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// CanPlace: occupation
	// ------------------------------------------------------------------------------------------------------------------------------

	// Mutation: Occupied tests the pose centre only (the partial overlap is accepted), or the rotated footprint is not used -> red;
	//           the neighbouring cell is refused (off-by-one on the footprint) -> the None lines are red.
	It("C3 Occupied: every cell of a registered building counts, a neighbour does not", [this]()
	{
		if (!Open()) { return; }
		if (!Rig.Give(*this, EResourceType::Wood, 20)) { return; }
		if (Place(Wide(), At(100, 50)) == nullptr) { return; }
		ExpectPlace(TEXT("first cell of the 2x1"), Wall(), At(50, 50), EBuildRefusal::Occupied);
		ExpectPlace(TEXT("second cell of the 2x1"), Wall(), At(150, 50), EBuildRefusal::Occupied);
		ExpectPlace(TEXT("a 2x1 that overlaps only the second cell"), Wide(), At(200, 50), EBuildRefusal::Occupied);
		ExpectPlace(TEXT("a 1x2 that overlaps only the first cell"), Wide(), At(50, 100, 90), EBuildRefusal::Occupied);
		ExpectPlace(TEXT("the free cell right of the building"), Wall(), At(250, 50), EBuildRefusal::None);
		ExpectPlace(TEXT("the free cell below the building"), Wall(), At(50, 150), EBuildRefusal::None);
		ExpectPlace(TEXT("a 2x1 right of the building"), Wide(), At(300, 50), EBuildRefusal::None);
	});

	// The occupation is read from the buildings registered at BeginPlay: a building spawned by hand (the way the save recreates one) occupies too.
	// Mutation: the occupation is stored by TryPlace instead of deduced from the registered buildings -> the hand-spawned building is ignored, red.
	It("C3 Occupied is deduced from the registered buildings, however they were spawned", [this]()
	{
		if (!Open()) { return; }
		ABuilding* Building = SpawnBuilding(World, Wall(), FVector(250.0, 250.0, 0.0));
		if (!TestNotNull(TEXT("harness: building spawned by hand"), Building)) { return; }
		ExpectPlace(TEXT("the cell of a hand-spawned building"), Wall(), At(250, 250), EBuildRefusal::Occupied);
		Building->Destroy();
		ExpectPlace(TEXT("the cell after the building is destroyed"), Wall(), At(250, 250), EBuildRefusal::None);
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// CanPlace: pawns
	// ------------------------------------------------------------------------------------------------------------------------------

	// Mutation: the pawn test is dropped -> the blocked lines are red; the box is bigger than the footprint (a neighbour pawn blocks) or
	//           ignores the height -> the neighbour / high lines are red; the test also counts the static decor -> the decor line is red.
	It("C4 BlockedByActor: a pawn on the footprint blocks it, a pawn next to it or far above does not, decor does not", [this]()
	{
		if (!Open()) { return; }
		// Harness control: the overlap query itself sees a pawn-sized capsule of this world (otherwise nothing below proves anything).
		ATestBuildingPawn* Probe = World->SpawnActor<ATestBuildingPawn>(ATestBuildingPawn::StaticClass(), FTransform(FVector(2000.0, 2000.0, 0.0)));
		if (!TestNotNull(TEXT("harness: pawn spawned"), Probe)) { return; }
		TestTrue(TEXT("harness: the world overlap query sees the pawn capsule"),
			World->OverlapAnyTestByObjectType(FVector(2000.0, 2000.0, 0.0), FQuat::Identity, FCollisionObjectQueryParams(ECC_Pawn), FCollisionShape::MakeBox(FVector(50.0, 50.0, 100.0))));
		Probe->Destroy();

		ExpectPlace(TEXT("no pawn"), Wall(), At(50, 50), EBuildRefusal::None);
		ATestBuildingPawn* Pawn = World->SpawnActor<ATestBuildingPawn>(ATestBuildingPawn::StaticClass(), FTransform(FVector(50.0, 50.0, 0.0)));
		if (!TestNotNull(TEXT("harness: pawn spawned on the cell"), Pawn)) { return; }
		ExpectPlace(TEXT("a pawn on the cell"), Wall(), At(50, 50), EBuildRefusal::BlockedByActor);
		ExpectPlace(TEXT("a 2x1 whose first cell holds the pawn"), Wide(), At(100, 50), EBuildRefusal::BlockedByActor);
		ExpectPlace(TEXT("the neighbouring cell (the capsule stays inside its own cell)"), Wall(), At(150, 50), EBuildRefusal::None);

		Pawn->SetActorLocation(FVector(50.0, 50.0, 400.0));
		ExpectPlace(TEXT("the pawn is 400 uu above (box half-height 100)"), Wall(), At(50, 50), EBuildRefusal::None);
		Pawn->SetActorLocation(FVector(50.0, 50.0, 0.0));
		ExpectPlace(TEXT("the pawn is back"), Wall(), At(50, 50), EBuildRefusal::BlockedByActor);
		Pawn->Destroy();
		ExpectPlace(TEXT("the pawn is gone"), Wall(), At(50, 50), EBuildRefusal::None);

		ATestBuildingDecor* Decor = World->SpawnActor<ATestBuildingDecor>(ATestBuildingDecor::StaticClass(), FTransform(FVector(50.0, 50.0, 0.0)));
		if (!TestNotNull(TEXT("harness: decor spawned"), Decor)) { return; }
		ExpectPlace(TEXT("a static decor on the cell does not block (out of the spec)"), Wall(), At(50, 50), EBuildRefusal::None);
	});

	// A relocated building does not block its own destination because of a pawn it is not: the building itself is not a pawn, and the pawn
	// check must not turn a free relocation into a refusal. The pawn only blocks when it is really on the destination.
	// Mutation: TryRelocate forgets the BlockedByActor test -> the refused line is red.
	It("C4 TryRelocate is refused onto a pawn and accepted next to it", [this]()
	{
		if (!Open()) { return; }
		if (!Rig.Give(*this, EResourceType::Wood, 2)) { return; }
		ABuilding* Building = Place(Wall(), At(50, 50));
		if (Building == nullptr) { return; }
		ATestBuildingPawn* Pawn = World->SpawnActor<ATestBuildingPawn>(ATestBuildingPawn::StaticClass(), FTransform(FVector(250.0, 250.0, 0.0)));
		if (!TestNotNull(TEXT("harness: pawn spawned"), Pawn)) { return; }
		TestFalse(TEXT("relocation onto the pawn is refused"), Rig.Buildings->TryRelocate(Building, At(250, 250)));
		TestTrue(TEXT("the building stayed"), Building->GetActorLocation().Equals(FVector(50.0, 50.0, 0.0), 0.01));
		TestTrue(TEXT("relocation next to the pawn is accepted"), Rig.Buildings->TryRelocate(Building, At(350, 250)));
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// TryPlace
	// ------------------------------------------------------------------------------------------------------------------------------

	// Cost 5 wood, 3 on the bar and 2 in the inventory, plus 3 stone that must not be touched.
	// Mutation: the spend reads only the bar or only the inventory -> TryPlace refuses (red); one type is spent from the wrong container
	//           -> a stock line is red; an unrelated type is spent -> the stone line is red; the building is not spawned -> red.
	It("P1 TryPlace with a cost of 5 wood owned as 3 on the bar and 2 in the inventory succeeds and empties both", [this]()
	{
		if (!Open()) { return; }
		if (!HotbarTest::PutInHotbar(*this, World, EResourceType::Wood, 3, 0) || !HotbarTest::PutInInventory(*this, World, EResourceType::Wood, 2, 5)) { return; }
		if (!Rig.Give(*this, EResourceType::Stone, 3)) { return; }
		EBuildRefusal Refusal = EBuildRefusal::Occupied;
		ABuilding* Building = Rig.Buildings->TryPlace(Lumber(), At(50, 50), Refusal);
		if (!TestNotNull(TEXT("the building was placed"), Building)) { return; }
		TestTrue(TEXT("the refusal is None on success"), Refusal == EBuildRefusal::None);
		TestEqual(TEXT("no wood left on the bar"), Rig.OnBar(EResourceType::Wood), 0);
		TestEqual(TEXT("no wood left in the inventory"), Rig.InInventory(EResourceType::Wood), 0);
		TestEqual(TEXT("the stone is untouched"), Rig.Owned(EResourceType::Stone), 3);
		TestEqual(TEXT("exactly one building exists"), CountBuildings(World), 1);
		TestTrue(TEXT("it is the requested one"), Building->GetBuildingId() == Lumber());
		TestFalse(TEXT("it is a real building, not a preview"), Building->IsPreview());
		ExpectPlace(TEXT("its cell is occupied"), Wall(), At(50, 50), EBuildRefusal::Occupied);
	});

	// Cost {5 wood, 2 stone}. (a) wood enough, stone 0; (b) wood enough, stone 1 of 2; (c) stone enough, wood 4 of 5; (d) Lumber with 4 of 5.
	// In every case nothing is spent (the type that is available is not touched), nothing is spawned, the refusal is NotEnoughResources.
	// Mutation: the stock is checked per type while spending (wood spent first, then the stone fails) -> (a)/(b) leave 0 wood, red;
	//           the check is >= replaced by > (needs one more than the cost) -> P1 is red; or by >= Required - 1 -> (c)/(d) are red.
	It("P2 TryPlace is atomic: one missing type means nothing spent and nothing spawned", [this]()
	{
		if (!Open()) { return; }
		struct FCase { const TCHAR* Label; FName Id; int32 Wood; int32 Stone; };
		const TArray<FCase> Cases = {
			{ TEXT("wood enough, no stone"), Mixed(), 5, 0 },
			{ TEXT("wood enough, 1 stone of 2"), Mixed(), 5, 1 },
			{ TEXT("stone enough, 4 wood of 5"), Mixed(), 4, 2 },
			{ TEXT("4 wood of 5, nothing else"), Lumber(), 4, 0 },
		};
		for (const FCase& Case : Cases)
		{
			// Each case starts from an empty stock: the previous stock is spent through the subsystem-free API of the hotbar.
			Rig.Hotbar->TrySpendPlayerResource(EResourceType::Wood, Rig.Owned(EResourceType::Wood) > 0 ? Rig.Owned(EResourceType::Wood) : 1);
			Rig.Hotbar->TrySpendPlayerResource(EResourceType::Stone, Rig.Owned(EResourceType::Stone) > 0 ? Rig.Owned(EResourceType::Stone) : 1);
			if (Case.Wood > 0 && !Rig.Give(*this, EResourceType::Wood, Case.Wood)) { return; }
			if (Case.Stone > 0 && !Rig.Give(*this, EResourceType::Stone, Case.Stone)) { return; }
			EBuildRefusal Refusal = EBuildRefusal::None;
			ABuilding* Building = Rig.Buildings->TryPlace(Case.Id, At(50, 50), Refusal);
			TestNull(*FString::Printf(TEXT("%s: nothing was built"), Case.Label), Building);
			TestTrue(*FString::Printf(TEXT("%s: NotEnoughResources"), Case.Label), Refusal == EBuildRefusal::NotEnoughResources);
			TestEqual(*FString::Printf(TEXT("%s: the wood is untouched"), Case.Label), Rig.Owned(EResourceType::Wood), Case.Wood);
			TestEqual(*FString::Printf(TEXT("%s: the stone is untouched"), Case.Label), Rig.Owned(EResourceType::Stone), Case.Stone);
			TestEqual(*FString::Printf(TEXT("%s: no building actor"), Case.Label), CountBuildings(World), 0);
		}
	});

	// A refused place must not spend: the check of the place comes before the spend. Plenty of stock, place outside the zone, then on an occupied cell.
	// Mutation: the cost is spent before CanPlace -> the stock lines are red.
	It("P3 a refused place spends nothing and says why", [this]()
	{
		if (!Open()) { return; }
		if (!Rig.Give(*this, EResourceType::Wood, 20)) { return; }
		EBuildRefusal Refusal = EBuildRefusal::None;
		TestNull(TEXT("outside the zone: nothing built"), Rig.Buildings->TryPlace(Wall(), At(550, 50), Refusal));
		TestTrue(TEXT("OutOfZone"), Refusal == EBuildRefusal::OutOfZone);
		TestEqual(TEXT("the wood is untouched"), Rig.Owned(EResourceType::Wood), 20);
		if (Place(Wall(), At(50, 50)) == nullptr) { return; }
		TestEqual(TEXT("one Wall paid 2"), Rig.Owned(EResourceType::Wood), 18);
		TestNull(TEXT("on the occupied cell: nothing built"), Rig.Buildings->TryPlace(Wall(), At(50, 50), Refusal));
		TestTrue(TEXT("Occupied"), Refusal == EBuildRefusal::Occupied);
		TestEqual(TEXT("the wood is untouched by the refusal"), Rig.Owned(EResourceType::Wood), 18);
		TestEqual(TEXT("still one building"), CountBuildings(World), 1);
	});

	// Mutation: an unknown id spends or crashes -> red; the entry without class is paid before the class is found -> the stock line is red;
	//           OutRefusal is left untouched -> the None check (initialised to another value) is red.
	It("P4 an unknown id or an entry without class gives nullptr and OutRefusal None, with a Warning and no spend", [this]()
	{
		if (!Open()) { return; }
		IgnoreWarnings();
		if (!Rig.Give(*this, EResourceType::Wood, 5)) { return; }
		FWarningCounter Counter;
		EBuildRefusal Refusal = EBuildRefusal::Occupied;
		TestNull(TEXT("unknown id"), Rig.Buildings->TryPlace(FName(TEXT("Ghost")), At(50, 50), Refusal));
		TestTrue(TEXT("unknown id: OutRefusal is None"), Refusal == EBuildRefusal::None);
		Refusal = EBuildRefusal::Occupied;
		TestNull(TEXT("entry without class"), Rig.Buildings->TryPlace(NoClass(), At(50, 50), Refusal));
		TestTrue(TEXT("entry without class: OutRefusal is None"), Refusal == EBuildRefusal::None);
		Counter.Flush();
		TestTrue(TEXT("a Warning was logged"), Counter.Warnings >= 1);
		TestEqual(TEXT("nothing was spent"), Rig.Owned(EResourceType::Wood), 5);
		TestEqual(TEXT("nothing was spawned"), CountBuildings(World), 0);
	});

	// Mutation: the pose is used as is (not snapped) -> the location line is red; the rotation of the pose is dropped -> the 1x2 cells line is red.
	It("P5 TryPlace snaps the pose to the grid and keeps the quarter turn", [this]()
	{
		if (!Open()) { return; }
		if (!Rig.Give(*this, EResourceType::Wood, 20)) { return; }
		ABuilding* Snapped = Place(Wall(), At(63, 41));
		if (Snapped == nullptr) { return; }
		TestTrue(*FString::Printf(TEXT("snapped to the centre of cell (5,5), got %s"), *Snapped->GetActorLocation().ToString()),
			FMath::IsNearlyEqual(Snapped->GetActorLocation().X, 50.0, 0.01) && FMath::IsNearlyEqual(Snapped->GetActorLocation().Y, 50.0, 0.01));
		ABuilding* Turned = Place(Wide(), At(250, 300, 90));
		if (Turned == nullptr) { return; }
		TestTrue(TEXT("the building is turned by a quarter turn"), FMath::IsNearlyEqual(FMath::UnwindDegrees(Turned->GetActorRotation().Yaw), 90.0, 0.01));
		ExpectPlace(TEXT("the 1x2 covers its two cells: first"), Wall(), At(250, 250), EBuildRefusal::Occupied);
		ExpectPlace(TEXT("the 1x2 covers its two cells: second"), Wall(), At(250, 350), EBuildRefusal::Occupied);
		ExpectPlace(TEXT("and not the cell beside it"), Wall(), At(350, 250), EBuildRefusal::None);
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// Bar views and missing resources
	// ------------------------------------------------------------------------------------------------------------------------------

	// Stock: 3 wood on the bar + 1 in the inventory = 4, 2 stone in the inventory.
	// Mutation: Owned counts the bar only (3) or the inventory only (1) -> the Owned line is red; a type at 0 of the cost gets a line -> the ZeroPart
	//           line count is red; bAffordable uses > instead of >= -> ZeroPart (4 of 4) is red; a short slot is removed or made unselectable
	//           (the entry vanishes from the list) -> the count is red; the order is not the catalog order -> red.
	It("B1 GetBarViews lists every entry in catalog order with the owned quantity per type and the short ones stay in the list", [this]()
	{
		if (!Open()) { return; }
		if (!HotbarTest::PutInHotbar(*this, World, EResourceType::Wood, 3, 0) || !HotbarTest::PutInInventory(*this, World, EResourceType::Wood, 1, 4)
			|| !HotbarTest::PutInInventory(*this, World, EResourceType::Stone, 2, 6)) { return; }
		const TArray<FBuildingSlotView> Views = Rig.Buildings->GetBarViews();
		const TArray<FName> Order = { Wall(), Wide(), Lumber(), Mixed(), Round(), ZeroPart(), NoClass() };
		if (!TestEqual(TEXT("one view per catalog entry"), Views.Num(), Order.Num())) { return; }
		for (int32 Index = 0; Index < Order.Num(); ++Index)
		{
			TestTrue(*FString::Printf(TEXT("view %d is %s"), Index, *Order[Index].ToString()), Views[Index].Id == Order[Index]);
			TestEqual(*FString::Printf(TEXT("view %d keeps the display name"), Index), Views[Index].Name.ToString(), Order[Index].ToString());
		}

		const FBuildingSlotView& MixedView = Views[3];
		const FCostLine* Wood = FindLine(MixedView.Costs, EResourceType::Wood);
		const FCostLine* Stone = FindLine(MixedView.Costs, EResourceType::Stone);
		if (!TestTrue(TEXT("Mixed has a wood line and a stone line"), Wood != nullptr && Stone != nullptr && MixedView.Costs.Num() == 2)) { return; }
		TestEqual(TEXT("Mixed wood: required"), Wood->Required, 5);
		TestEqual(TEXT("Mixed wood: owned = bar 3 + inventory 1"), Wood->Owned, 4);
		TestEqual(TEXT("Mixed stone: required"), Stone->Required, 2);
		TestEqual(TEXT("Mixed stone: owned"), Stone->Owned, 2);
		TestFalse(TEXT("Mixed is not affordable (wood 4 of 5)"), MixedView.bAffordable);
		TestFalse(TEXT("Lumber (5 wood) is not affordable"), Views[2].bAffordable);
		TestTrue(TEXT("Wall (2 wood) is affordable"), Views[0].bAffordable);
		TestTrue(TEXT("ZeroPart (4 wood, owned 4) is affordable: owned = required is enough"), Views[5].bAffordable);
		TestEqual(TEXT("ZeroPart lists only the types it costs"), Views[5].Costs.Num(), 1);
		TestNull(TEXT("ZeroPart has no stone line"), FindLine(Views[5].Costs, EResourceType::Stone));
	});

	// Mutation: GetMissing lists a type with a 0 shortage -> the Num lines are red; it reports the required amount instead of the shortage -> red.
	It("B2 GetMissing gives the shortage per type and omits what is fully owned", [this]()
	{
		if (!Open()) { return; }
		if (!HotbarTest::PutInHotbar(*this, World, EResourceType::Wood, 3, 0) || !HotbarTest::PutInInventory(*this, World, EResourceType::Wood, 1, 4)
			|| !HotbarTest::PutInInventory(*this, World, EResourceType::Stone, 2, 6)) { return; }
		const TMap<EResourceType, int32> Short = Rig.Buildings->GetMissing(Cost({ { EResourceType::Wood, 5 }, { EResourceType::Stone, 2 } }));
		TestEqual(TEXT("only wood is short"), Short.Num(), 1);
		TestEqual(TEXT("wood: 5 needed, 4 owned"), Short.Contains(EResourceType::Wood) ? Short[EResourceType::Wood] : -1, 1);
		const TMap<EResourceType, int32> StoneShort = Rig.Buildings->GetMissing(Cost({ { EResourceType::Wood, 4 }, { EResourceType::Stone, 3 } }));
		TestEqual(TEXT("only stone is short"), StoneShort.Num(), 1);
		TestEqual(TEXT("stone: 3 needed, 2 owned"), StoneShort.Contains(EResourceType::Stone) ? StoneShort[EResourceType::Stone] : -1, 1);
		TestEqual(TEXT("nothing missing for what is owned"), Rig.Buildings->GetMissing(Cost({ { EResourceType::Wood, 4 }, { EResourceType::Stone, 2 } })).Num(), 0);
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// Demolition
	// ------------------------------------------------------------------------------------------------------------------------------

	// Mutation: the refund is dropped, partial (only one type) or half -> the stock lines are red; the cells are not freed -> the last line is red.
	It("D1 demolishing an untouched building refunds the whole cost, every type, and frees its cells", [this]()
	{
		if (!Open()) { return; }
		if (!Rig.Give(*this, EResourceType::Wood, 5) || !Rig.Give(*this, EResourceType::Stone, 2)) { return; }
		ABuilding* Building = Place(Mixed(), At(50, 50));
		if (Building == nullptr) { return; }
		TestEqual(TEXT("harness: the cost was spent (wood)"), Rig.Owned(EResourceType::Wood), 0);
		TestEqual(TEXT("harness: the cost was spent (stone)"), Rig.Owned(EResourceType::Stone), 0);
		TestTrue(TEXT("TryDemolish returns true"), Rig.Buildings->TryDemolish(Building));
		TestFalse(TEXT("the building is destroyed"), IsValid(Building));
		TestEqual(TEXT("the wood is refunded"), Rig.Owned(EResourceType::Wood), 5);
		TestEqual(TEXT("the stone is refunded"), Rig.Owned(EResourceType::Stone), 2);
		TestEqual(TEXT("no loose drop when everything fits in the stock"), DroppedAmount(World, EResourceType::Wood), 0);
		ExpectPlace(TEXT("the cell is free again"), Wall(), At(50, 50), EBuildRefusal::None);
	});

	// Mutation: the touched flag is ignored (refund anyway) -> the stock line is red; the refund depends on the CURRENT health instead
	//           of the flag -> the repaired variant in BuildingRepairSpec is red.
	It("D2 demolishing a touched building refunds nothing but still destroys it", [this]()
	{
		if (!Open()) { return; }
		if (!Rig.Give(*this, EResourceType::Wood, 5)) { return; }
		ABuilding* Building = Place(Lumber(), At(50, 50));
		if (Building == nullptr) { return; }
		DamageDownTo(Building, 0.9f);
		TestTrue(TEXT("harness: the building is touched"), Building->IsTouched());
		TestTrue(TEXT("TryDemolish returns true"), Rig.Buildings->TryDemolish(Building));
		TestFalse(TEXT("the building is destroyed"), IsValid(Building));
		TestEqual(TEXT("nothing is refunded"), Rig.Owned(EResourceType::Wood), 0);
		TestEqual(TEXT("nothing is dropped either"), DroppedAmount(World, EResourceType::Wood), 0);
		ExpectPlace(TEXT("the cell is free again"), Wall(), At(50, 50), EBuildRefusal::None);
	});

	// Bar and inventory both full of bones: the refund cannot enter the stock, it drops at the player's feet, nothing is lost.
	// Mutation: the remainder is lost (no drop) -> the dropped line is red; it is dropped far from the player -> the distance line is red;
	//           it is both stored and dropped (duplicated) -> impossible here, the stock is full, the dropped amount would still be 5 (covered by D1).
	It("D3 demolition with a full stock drops the refund at the player's feet", [this]()
	{
		if (!Open(FTransform::Identity, true, AResourceDrop::StaticClass())) { return; }
		ServantFieldTest::SpawnPlayer(World, false, 0, 0);
		const APawn* Player = UGameplayStatics::GetPlayerPawn(World, 0);
		if (!TestNotNull(TEXT("harness: a player pawn exists"), Player)) { return; }
		if (!Rig.Give(*this, EResourceType::Wood, 5)) { return; }
		ABuilding* Building = Place(Lumber(), At(50, 50));
		if (Building == nullptr) { return; }
		if (!HotbarTest::FillBar(*this, World, EResourceType::Bone)) { return; }
		for (int32 Index = 0; Index < Rig.Inventory->GetSlots().Num(); ++Index)
		{
			if (!TestTrue(TEXT("harness: an inventory slot filled with bones"), Rig.Inventory->TryAddToSlot(Index, EResourceType::Bone, 64))) { return; }
		}
		TestTrue(TEXT("TryDemolish returns true"), Rig.Buildings->TryDemolish(Building));
		TestEqual(TEXT("nothing entered the full stock"), Rig.Owned(EResourceType::Wood), 0);
		TestEqual(TEXT("the whole refund (5 wood) is on the ground: nothing lost"), DroppedAmount(World, EResourceType::Wood), 5);
		for (TActorIterator<AResourceDrop> Iter(World); Iter; ++Iter)
		{
			if (IsValid(*Iter) && Iter->GetDropType() == EResourceType::Wood)
			{
				const double Distance2D = FVector::Dist2D(Iter->GetActorLocation(), Player->GetActorLocation());
				TestTrue(*FString::Printf(TEXT("the drop is at the player's feet (2D distance %f)"), Distance2D), Distance2D <= 250.0);
			}
		}
	});

	// Mutation: a null pointer crashes -> red; a preview is "demolished" (refund of a cost never paid) -> the stock / validity lines are red.
	It("D4 TryDemolish refuses nullptr and a preview", [this]()
	{
		if (!Open()) { return; }
		TestFalse(TEXT("nullptr"), Rig.Buildings->TryDemolish(nullptr));
		ABuilding* Preview = SpawnPreview(World, Lumber(), nullptr, nullptr, FVector(50.0, 50.0, 0.0));
		if (!TestNotNull(TEXT("harness: preview spawned"), Preview)) { return; }
		TestFalse(TEXT("a preview"), Rig.Buildings->TryDemolish(Preview));
		TestTrue(TEXT("the preview is still there"), IsValid(Preview));
		TestEqual(TEXT("nothing was refunded"), Rig.Owned(EResourceType::Wood), 0);
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// Relocation
	// ------------------------------------------------------------------------------------------------------------------------------

	// Mutation: the move spends or refunds -> the stock line is red; the building is recreated (health reset, touched lost) -> the health /
	//           touched lines are red; the old cells stay occupied -> the None line is red; the new cells are not occupied -> the Occupied line is red.
	It("R1 TryRelocate moves a damaged building for free and keeps its health and its touched flag", [this]()
	{
		if (!Open()) { return; }
		if (!Rig.Give(*this, EResourceType::Wood, 5)) { return; }
		ABuilding* Building = Place(Wall(), At(50, 50));
		if (Building == nullptr) { return; }
		DamageDownTo(Building, 0.4f);
		const int32 WoodBefore = Rig.Owned(EResourceType::Wood);
		TestTrue(TEXT("TryRelocate to a free cell"), Rig.Buildings->TryRelocate(Building, At(250, 250)));
		TestTrue(TEXT("it is still the same actor"), IsValid(Building));
		TestTrue(*FString::Printf(TEXT("it stands on the new cell, got %s"), *Building->GetActorLocation().ToString()),
			FMath::IsNearlyEqual(Building->GetActorLocation().X, 250.0, 0.01) && FMath::IsNearlyEqual(Building->GetActorLocation().Y, 250.0, 0.01));
		TestTrue(TEXT("the health is kept"), FMath::IsNearlyEqual(HealthRatio(Building), 0.4f, 0.001f));
		TestTrue(TEXT("the touched flag is kept"), Building->IsTouched());
		TestEqual(TEXT("nothing was spent or refunded"), Rig.Owned(EResourceType::Wood), WoodBefore);
		TestEqual(TEXT("still one building"), CountBuildings(World), 1);
		ExpectPlace(TEXT("the old cell is free"), Wall(), At(50, 50), EBuildRefusal::None);
		ExpectPlace(TEXT("the new cell is occupied"), Wall(), At(250, 250), EBuildRefusal::Occupied);
	});

	// A 2x1 moved by one cell overlaps its own old cell: not Occupied. Without Ignored the same pose IS Occupied (control).
	// Mutation: the moved building is not ignored -> TryRelocate / CanPlace with Ignored refuse, red.
	It("R2 a building does not collide with its own cells when it moves or is checked with itself ignored", [this]()
	{
		if (!Open()) { return; }
		if (!Rig.Give(*this, EResourceType::Wood, 5)) { return; }
		ABuilding* Building = Place(Wide(), At(100, 50));
		if (Building == nullptr) { return; }
		ExpectPlace(TEXT("control: the overlapping pose without Ignored"), Wide(), At(200, 50), EBuildRefusal::Occupied);
		ExpectPlace(TEXT("the same pose with the building ignored"), Wide(), At(200, 50), EBuildRefusal::None, Building);
		ExpectPlace(TEXT("its own pose with the building ignored"), Wide(), At(100, 50), EBuildRefusal::None, Building);
		TestTrue(TEXT("relocation onto its own cells (same pose)"), Rig.Buildings->TryRelocate(Building, At(100, 50)));
		TestTrue(TEXT("relocation shifted by one cell over its own old cell"), Rig.Buildings->TryRelocate(Building, At(200, 50)));
		TestTrue(TEXT("it moved"), FMath::IsNearlyEqual(Building->GetActorLocation().X, 200.0, 0.01));
		ExpectPlace(TEXT("the abandoned cell is free"), Wall(), At(50, 50), EBuildRefusal::None);
	});

	// Mutation: a refused relocation moves anyway or unregisters the building -> the location / Occupied lines are red.
	It("R3 TryRelocate is refused onto another building or outside the zone and nothing changes", [this]()
	{
		if (!Open()) { return; }
		if (!Rig.Give(*this, EResourceType::Wood, 5)) { return; }
		ABuilding* First = Place(Wall(), At(50, 50));
		ABuilding* Second = Place(Wall(), At(250, 50));
		if (First == nullptr || Second == nullptr) { return; }
		TestFalse(TEXT("onto another building"), Rig.Buildings->TryRelocate(Second, At(50, 50)));
		TestFalse(TEXT("outside the zone"), Rig.Buildings->TryRelocate(Second, At(650, 50)));
		TestTrue(TEXT("the building did not move"), Second->GetActorLocation().Equals(FVector(250.0, 50.0, 0.0), 0.01));
		ExpectPlace(TEXT("its cell is still occupied"), Wall(), At(250, 50), EBuildRefusal::Occupied);
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// ABuilding
	// ------------------------------------------------------------------------------------------------------------------------------

	// Mutation: the building does not implement IDestructible or has no health -> enemies cannot target it, red; touched is set at spawn,
	//           or only when the health reaches 0, or reset by a second hit -> the three touched lines are red.
	It("A1 a building is destructible with a health component and becomes touched at its first loss of health", [this]()
	{
		if (!Open()) { return; }
		ABuilding* Building = SpawnBuilding(World, Wall(), FVector(50.0, 50.0, 0.0));
		if (!TestNotNull(TEXT("harness: building spawned"), Building)) { return; }
		TestTrue(TEXT("it implements IDestructible"), Building->Implements<UDestructible>());
		const UHealthComponent* Health = IDestructible::Execute_GetHealthComponent(Building);
		if (!TestNotNull(TEXT("its health component is not null"), Health)) { return; }
		TestTrue(TEXT("it starts at full health"), FMath::IsNearlyEqual(HealthRatio(Building), 1.0f, 0.0001f));
		TestFalse(TEXT("untouched at the start"), Building->IsTouched());
		DamageDownTo(Building, 0.9f);
		TestTrue(TEXT("the first loss of health touches it"), Building->IsTouched());
		DamageDownTo(Building, 0.5f);
		TestTrue(TEXT("it stays touched"), Building->IsTouched());
	});

	// Mutation: the death does not destroy the actor, or refunds the cost, or leaves the cells occupied -> the lines are red.
	It("A2 a building killed by damage is destroyed, refunds nothing and frees its cells", [this]()
	{
		if (!Open()) { return; }
		if (!Rig.Give(*this, EResourceType::Wood, 5)) { return; }
		ABuilding* Building = Place(Lumber(), At(50, 50));
		if (Building == nullptr) { return; }
		DamageDownTo(Building, 0.0f);
		TestFalse(TEXT("the building is destroyed"), IsValid(Building));
		TestEqual(TEXT("nothing refunded"), Rig.Owned(EResourceType::Wood), 0);
		TestEqual(TEXT("no loose drop"), DroppedAmount(World, EResourceType::Wood), 0);
		TestEqual(TEXT("no building left"), CountBuildings(World), 0);
		ExpectPlace(TEXT("the cell is free"), Wall(), At(50, 50), EBuildRefusal::None);
	});

	// Mutation: a preview has a health component (enemies target it) or collides, or occupies a cell -> the lines are red; the overlay is not
	//           the valid / invalid material per state -> the overlay lines are red; a real building takes the overlay -> the last line is red.
	It("A3 a preview has no health, no collision, occupies no cell and shows the valid or invalid overlay; a real building ignores the state", [this]()
	{
		if (!Open()) { return; }
		TStrongObjectPtr<UMaterial> Valid(NewObject<UMaterial>(GetTransientPackage()));
		TStrongObjectPtr<UMaterial> Invalid(NewObject<UMaterial>(GetTransientPackage()));
		ABuilding* Preview = SpawnPreview(World, Wall(), Valid.Get(), Invalid.Get(), FVector(50.0, 50.0, 0.0));
		if (!TestNotNull(TEXT("harness: preview spawned"), Preview)) { return; }
		TestTrue(TEXT("IsPreview"), Preview->IsPreview());
		TestNull(TEXT("no health component: enemies ignore it"), IDestructible::Execute_GetHealthComponent(Preview));
		TArray<UPrimitiveComponent*> Primitives;
		Preview->GetComponents(Primitives);
		for (const UPrimitiveComponent* Primitive : Primitives)
		{
			TestTrue(*FString::Printf(TEXT("%s has no collision"), *Primitive->GetName()), Primitive->GetCollisionEnabled() == ECollisionEnabled::NoCollision);
		}
		ExpectPlace(TEXT("a preview does not occupy its cell"), Wall(), At(50, 50), EBuildRefusal::None);

		const UMeshComponent* Mesh = Preview->FindComponentByClass<UMeshComponent>();
		if (!TestNotNull(TEXT("the preview has a mesh component"), Mesh)) { return; }
		TestTrue(TEXT("the ghost starts valid (green overlay)"), Mesh->GetOverlayMaterial() == Valid.Get());
		Preview->SetPreviewState(false);
		TestTrue(TEXT("invalid: red overlay"), Mesh->GetOverlayMaterial() == Invalid.Get());
		Preview->SetPreviewState(true);
		TestTrue(TEXT("valid again: green overlay"), Mesh->GetOverlayMaterial() == Valid.Get());

		ABuilding* Real = SpawnBuilding(World, Wall(), FVector(250.0, 250.0, 0.0));
		if (!TestNotNull(TEXT("harness: real building spawned"), Real)) { return; }
		Real->SetPreviewState(false);
		const UMeshComponent* RealMesh = Real->FindComponentByClass<UMeshComponent>();
		if (!TestNotNull(TEXT("the real building has a mesh component"), RealMesh)) { return; }
		TestNull(TEXT("SetPreviewState has no effect on a real building"), RealMesh->GetOverlayMaterial());
	});

	// The spec fixes the preset (BlockAll: the Visibility trace finds the building) and CanEverAffectNavigation(true).
	// Mutation: the mesh does not block Visibility (the player cannot select it) -> red; nothing affects navigation -> the NavMesh ignores walls, red.
	It("A4 a real building blocks the Visibility trace and can affect navigation", [this]()
	{
		if (!Open()) { return; }
		ABuilding* Building = SpawnBuilding(World, Wall(), FVector(50.0, 50.0, 0.0));
		if (!TestNotNull(TEXT("harness: building spawned"), Building)) { return; }
		TArray<UPrimitiveComponent*> Primitives;
		Building->GetComponents(Primitives);
		bool bBlocksVisibility = false;
		bool bAffectsNavigation = false;
		for (const UPrimitiveComponent* Primitive : Primitives)
		{
			bBlocksVisibility |= Primitive->GetCollisionEnabled() != ECollisionEnabled::NoCollision
				&& Primitive->GetCollisionResponseToChannel(ECC_Visibility) == ECR_Block;
			bAffectsNavigation |= Primitive->CanEverAffectNavigation();
		}
		TestTrue(TEXT("a component blocks the Visibility channel with collision enabled"), bBlocksVisibility);
		TestTrue(TEXT("a component can affect navigation"), bAffectsNavigation);
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// Pass 14d: the ground (docs/specs/14d.md, removed at merge). Written from the spec and the public headers only.
	// Terrain = ATestBuildingGround (BuildingTestHelpers.h): slab 0 is the flat floor (top Z = 0) every Open() builds; tests add bands / ledges.
	// A 1x1 pose at (X, Y) has its corners at (X -+ 50, Y -+ 50). The tests of the exact threshold use MaxGroundHeightDelta = 32 and
	// GroundTraceHalfRange = 512 so that every height and every trace parameter is a dyadic number: no float noise in "== Max" / "Max + 1".
	// ------------------------------------------------------------------------------------------------------------------------------

	// Mutation (critical): TraceGround does not ignore the buildings (the corner of a wall lands on its neighbour's roof) -> the building line
	//           is red; it does not ignore pawns (the player standing at the edge lifts the pose) -> the pawn line is red; it ignores every
	//           blocking thing, decor included (the spec counts decor as ground) -> the decor line is red; it returns true without an impact,
	//           or hits the building that is on the path of a trace that stops above the floor -> the "out of reach" line is red.
	It("G1 TraceGround: a building and a pawn on the path are ignored, a decor is ground, and a trace that ends above the ground finds nothing", [this]()
	{
		if (!Open()) { return; }
		FHitResult Hit;

		// A building seen by a Visibility trace: 300 uu cube centred on Z = 0, so its top is at 150, 150 above the floor.
		ABuilding* Building = SpawnBuilding(World, Wall(), FVector(50.0, 50.0, 0.0));
		if (!TestNotNull(TEXT("harness: building spawned"), Building) || !GiveBuildingBody(*this, Building)) { return; }
		Building->SetActorScale3D(FVector(3.0, 3.0, 3.0));
		TestTrue(TEXT("harness: a plain Visibility trace stops on the roof of the building (Z 150)"),
			World->LineTraceSingleByChannel(Hit, FVector(50.0, 50.0, 500.0), FVector(50.0, 50.0, -500.0), ECC_Visibility)
			&& Hit.GetActor() == Building && FMath::Abs(Hit.ImpactPoint.Z - 150.0) < 1.0);
		if (!TestTrue(TEXT("the trace goes through the building down to the floor"), Rig.Buildings->TraceGround(FVector(50.0, 50.0, 500.0), FVector(50.0, 50.0, -500.0), Hit))) { return; }
		TestTrue(TEXT("the impact is the floor, not the building"), Hit.GetActor() == Rig.Ground);
		ExpectGroundHeight(*this, TEXT("floor height under the building"), Hit.ImpactPoint.Z, 0.0);
		TestFalse(TEXT("a trace that ends at Z 100 (inside the building, above the floor) finds nothing"),
			Rig.Buildings->TraceGround(FVector(50.0, 50.0, 500.0), FVector(50.0, 50.0, 100.0), Hit));

		// A pawn whose capsule blocks Visibility (what a standing player does for the spec's "pawn debout au bord").
		ATestBuildingPawn* Pawn = World->SpawnActor<ATestBuildingPawn>(ATestBuildingPawn::StaticClass(), FTransform(FVector(250.0, 50.0, 0.0)));
		if (!TestNotNull(TEXT("harness: pawn spawned"), Pawn)) { return; }
		Pawn->Capsule->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
		TestTrue(TEXT("harness: a plain Visibility trace stops on the pawn (Z 88)"),
			World->LineTraceSingleByChannel(Hit, FVector(250.0, 50.0, 500.0), FVector(250.0, 50.0, -500.0), ECC_Visibility)
			&& Hit.GetActor() == Pawn && Hit.ImpactPoint.Z > 80.0);
		if (!TestTrue(TEXT("the trace goes through the pawn down to the floor"), Rig.Buildings->TraceGround(FVector(250.0, 50.0, 500.0), FVector(250.0, 50.0, -500.0), Hit))) { return; }
		TestTrue(TEXT("the impact is the floor, not the pawn"), Hit.GetActor() == Rig.Ground);
		ExpectGroundHeight(*this, TEXT("floor height under the pawn"), Hit.ImpactPoint.Z, 0.0);

		// A decor (tree, rock) is ground: 80 uu box centred on Z = 0, top at 40.
		ATestBuildingDecor* Decor = World->SpawnActor<ATestBuildingDecor>(ATestBuildingDecor::StaticClass(), FTransform(FVector(450.0, 50.0, 0.0)));
		if (!TestNotNull(TEXT("harness: decor spawned"), Decor)) { return; }
		if (!TestTrue(TEXT("the trace stops on the decor"), Rig.Buildings->TraceGround(FVector(450.0, 50.0, 500.0), FVector(450.0, 50.0, -500.0), Hit))) { return; }
		TestTrue(TEXT("the impact is the decor"), Hit.GetActor() == Decor);
		ExpectGroundHeight(*this, TEXT("decor top"), Hit.ImpactPoint.Z, 40.0);
	});

	// Mutation (critical): the Z of the pose is the height under the CENTRE of the footprint (or the minimum, or the mean of the corners) -> the
	//           step line is red (centre 0, minimum 0, mean 15, expected 30); a corner without ground counts as height 0 -> the "no ground west"
	//           line is red (spread 30); a corner stops on a building or a pawn -> the obstacle lines are red; the footprint ignores the quarter
	//           turn -> the turned line is red (the unturned 2x1 would reach the ledge at X 130); nothing touched returns true -> the last line is red.
	It("G2 GetGroundUnderFootprint: maximum of the four corners (never the centre), corners without ground ignored, obstacles ignored, quarter turn followed", [this]()
	{
		if (!Open()) { return; }
		double Max = -1000.0;
		double Spread = -1000.0;
		if (!TestTrue(TEXT("flat floor: ground found"), Rig.Buildings->GetGroundUnderFootprint(Wall(), At(50, 50), Max, Spread))) { return; }
		ExpectGroundHeight(*this, TEXT("flat floor: maximum"), Max, 0.0);
		ExpectGroundHeight(*this, TEXT("flat floor: spread"), Spread, 0.0);

		// A ledge of 30 uu east of X 130: a 2x1 at (100, 50) has its corners at X 0 and 200, its centre at X 100 (on the floor).
		const int32 Ledge = Rig.Ground->AddBand(130.0, 5000.0, 30.0);
		if (!TestTrue(TEXT("ledge: ground found"), Rig.Buildings->GetGroundUnderFootprint(Wide(), At(100, 50), Max, Spread))) { return; }
		ExpectGroundHeight(*this, TEXT("ledge: the pose height is the highest corner (30), not the centre (0)"), Max, 30.0);
		ExpectGroundHeight(*this, TEXT("ledge: spread = highest - lowest corner"), Spread, 30.0);
		// The same 2x1 turned to 1x2 at (50, 100) stands on X 0..100 only: it never reaches the ledge.
		if (!TestTrue(TEXT("turned: ground found"), Rig.Buildings->GetGroundUnderFootprint(Wide(), At(50, 100, 90), Max, Spread))) { return; }
		ExpectGroundHeight(*this, TEXT("turned footprint: maximum"), Max, 0.0);
		ExpectGroundHeight(*this, TEXT("turned footprint: spread"), Spread, 0.0);

		// No floor west: the two west corners have no impact and do not count (neither as 0 nor as the minimum).
		Rig.Ground->SetEnabled(0, false);
		if (!TestTrue(TEXT("no ground west: the east corners are enough"), Rig.Buildings->GetGroundUnderFootprint(Wide(), At(100, 50), Max, Spread))) { return; }
		ExpectGroundHeight(*this, TEXT("no ground west: maximum"), Max, 30.0);
		ExpectGroundHeight(*this, TEXT("no ground west: spread of the corners that hit (a corner without impact is ignored)"), Spread, 0.0);

		// Nothing under any corner.
		Rig.Ground->SetEnabled(Ledge, false);
		TestFalse(TEXT("no ground at all: false"), Rig.Buildings->GetGroundUnderFootprint(Wide(), At(100, 50), Max, Spread));

		// Obstacles on the corners: a 300 uu building over the whole 1x1 at (50, 50), then a pawn standing on the corner (0, 0).
		Rig.Ground->SetEnabled(0, true);
		ABuilding* Building = SpawnBuilding(World, Wall(), FVector(50.0, 50.0, 0.0));
		if (!TestNotNull(TEXT("harness: building spawned"), Building) || !GiveBuildingBody(*this, Building)) { return; }
		Building->SetActorScale3D(FVector(3.0, 3.0, 3.0));
		FHitResult RoofHit;
		TestTrue(TEXT("harness: the roof of the building (Z 150) is above the corner (0, 0)"),
			World->LineTraceSingleByChannel(RoofHit, FVector(0.0, 0.0, 500.0), FVector(0.0, 0.0, -500.0), ECC_Visibility)
			&& RoofHit.GetActor() == Building && FMath::Abs(RoofHit.ImpactPoint.Z - 150.0) < 1.0);
		if (!TestTrue(TEXT("building on the corners: ground found"), Rig.Buildings->GetGroundUnderFootprint(Wall(), At(50, 50), Max, Spread))) { return; }
		ExpectGroundHeight(*this, TEXT("building on the corners: maximum is the floor, not its roof"), Max, 0.0);
		Building->Destroy();
		ATestBuildingPawn* Pawn = World->SpawnActor<ATestBuildingPawn>(ATestBuildingPawn::StaticClass(), FTransform(FVector(0.0, 0.0, 0.0)));
		if (!TestNotNull(TEXT("harness: pawn spawned"), Pawn)) { return; }
		Pawn->Capsule->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
		FHitResult Control;
		TestTrue(TEXT("harness: a plain Visibility trace on the corner stops on the pawn"),
			World->LineTraceSingleByChannel(Control, FVector(0.0, 0.0, 500.0), FVector(0.0, 0.0, -500.0), ECC_Visibility) && Control.GetActor() == Pawn);
		if (!TestTrue(TEXT("pawn on a corner: ground found"), Rig.Buildings->GetGroundUnderFootprint(Wall(), At(50, 50), Max, Spread))) { return; }
		ExpectGroundHeight(*this, TEXT("pawn on a corner: maximum is the floor, not its head"), Max, 0.0);
		ExpectGroundHeight(*this, TEXT("pawn on a corner: spread"), Spread, 0.0);
	});

	// Mutation (critical): the test is >= instead of > (32 refused) or the threshold is +1 (33 accepted) -> the first two lines are red; the
	//           pose Z given by the caller is used in the spread (a pose lifted to Z 100 over a flat floor reads as steep) -> the lifted line is
	//           red; TooSteep is tested before the other refusals -> the four priority lines are red; the corners are not traced when the pose
	//           is out of the zone, so the control spread is never filled -> red; no ground gives a refusal -> the last two lines are red.
	It("G3 CanPlace TooSteep: spread equal to MaxGroundHeightDelta accepted, +1 uu refused, every other refusal wins, no ground is None, the pose Z is not trusted", [this]()
	{
		if (!Open()) { return; }
		Rig.Catalog->SetGround(32.0f, 512.0f);
		const double Max = Rig.Catalog->GetMaxGroundHeightDelta();
		if (!TestTrue(TEXT("harness: MaxGroundHeightDelta reads 32 and GroundTraceHalfRange 512"), FMath::IsNearlyEqual(static_cast<float>(Max), 32.0f) && FMath::IsNearlyEqual(Rig.Catalog->GetGroundTraceHalfRange(), 512.0f))) { return; }

		// A 1x1 at (50, 50): west corners (X 0) on the floor, east corners (X 100) on the ledge.
		const int32 Ledge = Rig.Ground->AddBand(60.0, 5000.0, 32.0);
		ExpectPlace(TEXT("spread = MaxGroundHeightDelta (32)"), Wall(), At(50, 50), EBuildRefusal::None);
		Rig.Ground->SetTop(Ledge, 33.0);
		ExpectPlace(TEXT("spread = MaxGroundHeightDelta + 1 uu (33)"), Wall(), At(50, 50), EBuildRefusal::TooSteep);
		// The pose Z comes from the caller (the ghost, a save): CanPlace measures the ground again from the XY of the pose.
		Rig.Ground->SetEnabled(Ledge, false);
		ExpectPlace(TEXT("flat floor, pose lifted to Z 100: the spread is read on the ground, not against the pose"), Wall(), At(50, 50, 0.0, 100.0), EBuildRefusal::None);
		Rig.Ground->SetEnabled(Ledge, true);
		Rig.Ground->SetTop(Ledge, 100.0);
		ExpectPlace(TEXT("steep ledge, pose lifted to Z 100: still TooSteep"), Wall(), At(50, 50, 0.0, 100.0), EBuildRefusal::TooSteep);
		Rig.Ground->SetEnabled(Ledge, false);

		// Priorities: each pose below stands on a ledge of 100 uu (control: the spread read by GetGroundUnderFootprint is 100), and has another fault.
		double MaxHeight = 0.0;
		double Spread = 0.0;
		const auto ExpectSteepControl = [&](const TCHAR* What, double X, double Y)
		{
			TestTrue(*FString::Printf(TEXT("%s: the ground is steep"), What), Rig.Buildings->GetGroundUnderFootprint(Wall(), At(X, Y), MaxHeight, Spread) && Spread > Max);
		};

		RaiseEastOf(Rig.Ground, 550.0, 100.0);
		ExpectSteepControl(TEXT("outside the zone"), 550.0, 50.0);
		ExpectPlace(TEXT("outside the zone and steep"), Wall(), At(550, 50), EBuildRefusal::OutOfZone);

		RaiseEastOf(Rig.Ground, 50.0, 100.0);
		AEnemyPathSpline* Path = EnemyTest::SpawnSpline(World, FVector(-2000.0, 349.0, 0.0), FVector(1.0, 0.0, 0.0), 4000.0);
		if (!TestNotNull(TEXT("harness: path spawned"), Path)) { return; }
		ExpectSteepControl(TEXT("on the locked path"), 50.0, 50.0);
		ExpectPlace(TEXT("on the locked path and steep"), Wall(), At(50, 50), EBuildRefusal::OnLockedPath);
		Path->Destroy();
		ExpectPlace(TEXT("control: the path gone, the same pose is TooSteep"), Wall(), At(50, 50), EBuildRefusal::TooSteep);

		if (!Rig.Give(*this, EResourceType::Wood, 2)) { return; }
		ABuilding* Built = Place(Wall(), At(250, 250));
		if (Built == nullptr) { return; }
		RaiseEastOf(Rig.Ground, 250.0, 100.0);
		ExpectSteepControl(TEXT("on a built cell"), 250.0, 250.0);
		ExpectPlace(TEXT("on a built cell and steep"), Wall(), At(250, 250), EBuildRefusal::Occupied);
		Built->Destroy();
		ExpectPlace(TEXT("control: the building gone, the same pose is TooSteep"), Wall(), At(250, 250), EBuildRefusal::TooSteep);

		RaiseEastOf(Rig.Ground, -350.0, 100.0);
		ATestBuildingPawn* Pawn = World->SpawnActor<ATestBuildingPawn>(ATestBuildingPawn::StaticClass(), FTransform(FVector(-350.0, 50.0, 100.0)));
		if (!TestNotNull(TEXT("harness: pawn spawned"), Pawn)) { return; }
		ExpectSteepControl(TEXT("under a pawn"), -350.0, 50.0);
		ExpectPlace(TEXT("under a pawn and steep"), Wall(), At(-350, 50), EBuildRefusal::BlockedByActor);
		Pawn->Destroy();
		ExpectPlace(TEXT("control: the pawn gone, the same pose is TooSteep"), Wall(), At(-350, 50), EBuildRefusal::TooSteep);
	});

	// "Sans sol sous l'empreinte : None" and "aucun coin touche : Z inchange, pas de refus".
	// Mutation: no ground is TooSteep, or OutOfZone, or the spread is computed from garbage -> the first line is red; TryPlace snaps the Z to 0 or to
	//           the trace range when nothing is hit -> the Z line is red; no impact refuses the building -> the "built" line is red.
	It("G3 without any ground under the footprint CanPlace is None and TryPlace keeps the Z of the pose", [this]()
	{
		if (!Open()) { return; }
		Rig.Ground->SetEnabled(0, false);
		ExpectPlace(TEXT("no ground, 1x1"), Wall(), At(50, 50), EBuildRefusal::None);
		ExpectPlace(TEXT("no ground, 2x1"), Wide(), At(100, 50), EBuildRefusal::None);
		if (!Rig.Give(*this, EResourceType::Wood, 2)) { return; }
		ABuilding* Building = Place(Wall(), At(50, 50, 0.0, 70.0));
		if (Building == nullptr) { return; }
		ExpectGroundHeight(*this, TEXT("no impact: the Z of the pose is kept"), Building->GetActorLocation().Z, 70.0);
	});

	// Mutation (critical): TryPlace spawns at the Z of the caller (the pose given has Z 0) instead of the maximum of the corners -> the Z line is red;
	//           the Z is the one of the centre or the minimum -> red; the spawned rotation takes a pitch or a roll from the slope -> the rotation
	//           line is red; the yaw is lost -> the yaw line is red; the wood is spent although the place is refused (steep) -> the wood lines are red.
	It("P6 TryPlace on a ledge: the building stands at the highest corner, level, and a pose Z given by the caller is not used", [this]()
	{
		if (!Open()) { return; }
		if (!Rig.Give(*this, EResourceType::Wood, 5)) { return; }
		Rig.Ground->AddBand(130.0, 5000.0, 30.0); // under the east corners of a 2x1 centred on X 100 (centre and west corners: floor)
		ABuilding* Building = Place(Wide(), At(100, 50));
		if (Building == nullptr) { return; }
		const FVector Location = Building->GetActorLocation();
		ExpectGroundHeight(*this, TEXT("Z = highest corner (30)"), Location.Z, 30.0);
		ExpectGroundHeight(*this, TEXT("X is the snapped centre"), Location.X, 100.0);
		ExpectGroundHeight(*this, TEXT("Y is the snapped centre"), Location.Y, 50.0);
		const FRotator Rotation = Building->GetActorRotation();
		TestTrue(*FString::Printf(TEXT("no pitch, no roll (got %s)"), *Rotation.ToString()), FMath::IsNearlyZero(Rotation.Pitch, 0.01) && FMath::IsNearlyZero(Rotation.Roll, 0.01));
		TestEqual(TEXT("one Wide paid 1 wood"), Rig.Owned(EResourceType::Wood), 4);

		// A pose whose Z is wrong (+250) on the flat floor still gives a building on the floor.
		ABuilding* Lifted = Place(Wall(), At(-250, -250, 90.0, 250.0));
		if (Lifted == nullptr) { return; }
		ExpectGroundHeight(*this, TEXT("a pose lifted by the caller: the building is on the floor"), Lifted->GetActorLocation().Z, 0.0);
		TestTrue(TEXT("the quarter turn is kept"), FMath::IsNearlyEqual(FMath::UnwindDegrees(Lifted->GetActorRotation().Yaw), 90.0, 0.01));

		// Too steep: refused, nothing spent.
		RaiseEastOf(Rig.Ground, 250.0, 100.0);
		EBuildRefusal Refusal = EBuildRefusal::None;
		TestNull(TEXT("steep ground: nothing built"), Rig.Buildings->TryPlace(Wall(), At(250, 50), Refusal));
		TestTrue(TEXT("steep ground: the refusal is TooSteep"), Refusal == EBuildRefusal::TooSteep);
		TestEqual(TEXT("steep ground: nothing spent (5 - 1 - 2 = 2 wood left)"), Rig.Owned(EResourceType::Wood), 2);
	});

	// A pose that is not on the grid: the verdict must be the one of the snapped pose (the one that is built), as TryRelocate does.
	// Pose X -165 snaps to the cell centre -150 (corners -200 / -100) but its raw corners are -215 / -115; pose X 265 snaps to 250 (200 / 300), raw 215 / 315.
	// Mutation (critical): TryPlace measures the slope on the raw pose -> case A builds on a 100 uu ledge (raw corners both on the floor), case B is
	//           refused (a raw corner on the ledge): both verdicts are inverted, red.
	It("P7 TryPlace judges the slope on the snapped pose, like CanPlace on that pose", [this]()
	{
		if (!Open()) { return; }
		Rig.Catalog->SetGround(32.0f, 512.0f);
		if (!Rig.Give(*this, EResourceType::Wood, 2)) { return; }
		Rig.Ground->AddBand(-110.0, -60.0, 100.0); // case A: lifts the snapped corner -100 only
		Rig.Ground->AddBand(305.0, 360.0, 100.0);  // case B: lifts the raw corner 315 only
		ExpectPlace(TEXT("case A, snapped pose: steep"), Wall(), At(-150, 50), EBuildRefusal::TooSteep);
		ExpectPlace(TEXT("case B, snapped pose: fine"), Wall(), At(250, 50), EBuildRefusal::None);

		EBuildRefusal Refusal = EBuildRefusal::None;
		TestNull(TEXT("case A: the raw pose looks flat but the snapped one is steep: nothing built"), Rig.Buildings->TryPlace(Wall(), At(-165, 50), Refusal));
		TestTrue(TEXT("case A: TooSteep"), Refusal == EBuildRefusal::TooSteep);
		TestEqual(TEXT("case A: nothing spent"), Rig.Owned(EResourceType::Wood), 2);
		ABuilding* Built = Rig.Buildings->TryPlace(Wall(), At(265, 50), Refusal);
		if (!TestNotNull(TEXT("case B: the raw pose touches the ledge but the snapped one is flat: built"), Built)) { return; }
		TestTrue(TEXT("case B: no refusal"), Refusal == EBuildRefusal::None);
		ExpectGroundHeight(*this, TEXT("case B: on the floor"), Built->GetActorLocation().Z, 0.0);
		ExpectGroundHeight(*this, TEXT("case B: on the snapped cell"), Built->GetActorLocation().X, 250.0);
	});

	// Mutation (critical): TryRelocate skips the slope test -> the refused line is red; a refused relocation moves anyway or unregisters the building
	//           -> the position / Occupied lines are red; the relocation keeps the old Z (or the Z of the caller) on a gentle slope -> the Z line is red.
	It("R4 TryRelocate: refused onto a slope that is too steep (the building does not move), accepted on a gentle one and lifted to its highest corner", [this]()
	{
		if (!Open()) { return; }
		if (!Rig.Give(*this, EResourceType::Wood, 2)) { return; }
		ABuilding* Building = Place(Wall(), At(50, 50));
		if (Building == nullptr) { return; }
		RaiseEastOf(Rig.Ground, 250.0, 100.0);
		TestFalse(TEXT("onto a ledge of 100 uu (max 40)"), Rig.Buildings->TryRelocate(Building, At(250, 50)));
		TestTrue(*FString::Printf(TEXT("the building did not move (%s)"), *Building->GetActorLocation().ToString()), Building->GetActorLocation().Equals(FVector(50.0, 50.0, 0.0), 0.01));
		ExpectPlace(TEXT("its cell is still occupied"), Wall(), At(50, 50), EBuildRefusal::Occupied);
		ExpectPlace(TEXT("the refused destination is still free (TooSteep, not Occupied)"), Wall(), At(250, 50), EBuildRefusal::TooSteep);

		RaiseEastOf(Rig.Ground, -250.0, 30.0);
		TestTrue(TEXT("onto a ledge of 30 uu"), Rig.Buildings->TryRelocate(Building, At(-250, 50)));
		ExpectGroundHeight(*this, TEXT("the moved building stands on the highest corner"), Building->GetActorLocation().Z, 30.0);
		ExpectGroundHeight(*this, TEXT("on the snapped X"), Building->GetActorLocation().X, -250.0);
	});

	// Mutation: SetMovingTint ignores its argument or puts it on a dynamic instance of another material -> the first line is red; nullptr does not
	//           remove it -> the second line is red; a preview takes the overlay (it would hide the green / red state) -> the preview lines are red.
	It("A5 SetMovingTint puts the given material as overlay, nullptr removes it, and a preview ignores it", [this]()
	{
		if (!Open()) { return; }
		TStrongObjectPtr<UMaterial> Moving(NewObject<UMaterial>(GetTransientPackage()));
		TStrongObjectPtr<UMaterial> Valid(NewObject<UMaterial>(GetTransientPackage()));
		TStrongObjectPtr<UMaterial> Invalid(NewObject<UMaterial>(GetTransientPackage()));
		const auto OverlayOf = [](const ABuilding* Target) -> const UMaterialInterface*
		{
			const UMeshComponent* Mesh = Target->FindComponentByClass<UMeshComponent>();
			return Mesh != nullptr ? Mesh->GetOverlayMaterial() : nullptr;
		};
		ABuilding* Real = SpawnBuilding(World, Wall(), FVector(50.0, 50.0, 0.0));
		if (!TestNotNull(TEXT("harness: building spawned"), Real)) { return; }
		TestNull(TEXT("no overlay at the start"), OverlayOf(Real));
		Real->SetMovingTint(Moving.Get());
		TestTrue(TEXT("the moving material is the overlay"), OverlayOf(Real) == Moving.Get());
		Real->SetMovingTint(nullptr);
		TestNull(TEXT("nullptr removes the overlay"), OverlayOf(Real));

		ABuilding* Preview = SpawnPreview(World, Wall(), Valid.Get(), Invalid.Get(), FVector(250.0, 250.0, 0.0));
		if (!TestNotNull(TEXT("harness: preview spawned"), Preview)) { return; }
		Preview->SetMovingTint(Moving.Get());
		TestTrue(TEXT("a preview keeps its valid overlay"), OverlayOf(Preview) == Valid.Get());
		Preview->SetPreviewState(false);
		Preview->SetMovingTint(nullptr);
		TestTrue(TEXT("a preview keeps its invalid overlay (nullptr does not clear it)"), OverlayOf(Preview) == Invalid.Get());
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
