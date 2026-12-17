// Automation Spec for UBuildingSubsystem (placement rules, atomic spend, bar views, demolition, relocation) and for ABuilding,
// inside a minimal test world. Pass 14a of docs/specs/construction-bar.md (removed at merge).
// Written from the spec and the public headers only: no .cpp of Building/ or Base/BaseZone was read.
//
// Criteria covered: "CanPlace" (OutOfZone, OnLockedPath at PathLockHalfWidth -1 / +1, Occupied, BlockedByActor, own cells not Occupied),
// "TryPlace" (3 bar + 2 inventory, atomic), GetBarViews, demolition / relocation / death, ABuilding (IDestructible, bTouched, preview).
// The grid maths is in BuildGridSpec, the repair in BuildingRepairSpec, the save in SaveBuildingSpec.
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
}

#endif // WITH_DEV_AUTOMATION_TESTS
