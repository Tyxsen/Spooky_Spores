// Automation Spec for the pure maths of the build grid (FBuildGrid, no UWorld, no actor).
// Source of truth: docs/specs/construction-bar.md (removed at merge), section "Grille" and the first acceptance criterion (grid part):
// a world point gives the right cell for a zone rotated by 30 degrees; a 2x1 footprint becomes 1x2 after a quarter turn.
// Written from the spec and the public header only: no .cpp of Building/ was read.
//
// Convention taken from the spec: square cells in the LOCAL frame of the zone box, origin at the local minimum corner (-X, -Y of the
// half-extent), cell (0,0) touches that corner. The scale of the zone transform is ignored (the half-extent is already scaled).
// Every test lists its mutation: the change of behaviour that must turn it red.

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Building/BuildGrid.h"

namespace BuildGridSpecPrivate
{
	// Zone used by the rotated tests: yaw 60, away from the origin and from the ground, scaled (the grid must ignore the scale).
	inline FTransform RotatedZone(double YawDegrees)
	{
		return FTransform(FRotator(0.0, YawDegrees, 0.0), FVector(1000.0, 2000.0, 123.0), FVector(3.0, 3.0, 3.0));
	}

	// World position of a point given in the local frame of that zone (rotation + translation only: the scale is not part of the frame).
	inline FVector LocalToWorld(double YawDegrees, const FVector& Local)
	{
		return FVector(1000.0, 2000.0, 123.0) + FRotator(0.0, YawDegrees, 0.0).RotateVector(Local);
	}

	inline const FVector HalfExtent(500.0, 300.0, 100.0);

	bool SameCells(TArray<FIntPoint> A, TArray<FIntPoint> B)
	{
		const auto Less = [](const FIntPoint& L, const FIntPoint& R) { return L.Y != R.Y ? L.Y < R.Y : L.X < R.X; };
		A.Sort(Less);
		B.Sort(Less);
		return A == B;
	}

	FString CellsText(const TArray<FIntPoint>& Cells)
	{
		FString Text;
		for (const FIntPoint& Cell : Cells)
		{
			Text += FString::Printf(TEXT("(%d,%d) "), Cell.X, Cell.Y);
		}
		return Text;
	}
}

BEGIN_DEFINE_SPEC(FBuildGridSpec, "SpookySpores.Building.Grid",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

END_DEFINE_SPEC(FBuildGridSpec)

void FBuildGridSpec::Define()
{
	using namespace BuildGridSpecPrivate;

	// A point of the local cell (3,4) of a zone rotated by 30 degrees: a grid that ignored the zone rotation would read cell (2,3).
	// Mutation: WorldToCell does not rotate the point into the zone frame -> (2,3), red; the origin is the zone centre instead of the
	//           minimum corner -> (8,9), red; the scale of the transform is applied to the point -> another cell, red.
	It("G1 a world point gives the right cell for a zone rotated by 30 degrees and the scale of the zone is ignored", [this]()
	{
		const FBuildGrid Grid(RotatedZone(30.0), HalfExtent, 100.0f);
		const FVector Point = LocalToWorld(30.0, FVector(-150.0, 150.0, 0.0));
		const FIntPoint Cell = Grid.WorldToCell(Point);
		TestEqual(TEXT("cell of local (-150,150): x = (-150+500)/100 = 3"), Cell.X, 3);
		TestEqual(TEXT("cell of local (-150,150): y = (150+300)/100 = 4"), Cell.Y, 4);

		const FBuildGrid UnscaledGrid(FTransform(FRotator(0.0, 30.0, 0.0), FVector(1000.0, 2000.0, 123.0)), HalfExtent, 100.0f);
		TestTrue(TEXT("a scaled and an unscaled zone transform give the same cell"), UnscaledGrid.WorldToCell(Point) == Cell);

		TestTrue(TEXT("the height of the point is ignored"), Grid.WorldToCell(Point + FVector(0.0, 0.0, 5000.0)) == Cell);
	});

	// Mutation: a truncation toward zero (instead of a floor) -> the cell left of the zone is (0,..) instead of (-1,..), red.
	It("G1 a point left of the zone minimum corner lies in a negative cell (floor, not truncation)", [this]()
	{
		const FBuildGrid Grid(RotatedZone(30.0), HalfExtent, 100.0f);
		const FIntPoint Cell = Grid.WorldToCell(LocalToWorld(30.0, FVector(-550.0, -250.0, 0.0)));
		TestEqual(TEXT("local x = -550: (-550+500)/100 = -0.5 -> cell -1"), Cell.X, -1);
		TestEqual(TEXT("local y = -250: (-250+300)/100 = 0.5 -> cell 0"), Cell.Y, 0);
		const FIntPoint Below = Grid.WorldToCell(LocalToWorld(30.0, FVector(-499.0, -301.0, 0.0)));
		TestEqual(TEXT("one uu below the minimum corner: row -1"), Below.Y, -1);
		TestEqual(TEXT("one uu above the minimum corner: column 0"), Below.X, 0);
	});

	// Mutation: CellToWorld forgets the zone rotation or the half-cell offset to the centre, or drops the height -> red.
	It("G1 CellToWorld gives the centre of the cell at the height of the zone and WorldToCell gives the cell back", [this]()
	{
		const FBuildGrid Grid(RotatedZone(30.0), HalfExtent, 100.0f);
		const TArray<FIntPoint> Cells = { FIntPoint(0, 0), FIntPoint(3, 4), FIntPoint(9, 5), FIntPoint(-1, 2) };
		for (const FIntPoint& Cell : Cells)
		{
			const FVector Local(-500.0 + 100.0 * Cell.X + 50.0, -300.0 + 100.0 * Cell.Y + 50.0, 0.0);
			const FVector Expected = LocalToWorld(30.0, Local);
			const FVector Got = Grid.CellToWorld(Cell);
			TestTrue(*FString::Printf(TEXT("centre of cell (%d,%d): expected %s, got %s"), Cell.X, Cell.Y, *Expected.ToString(), *Got.ToString()),
				Got.Equals(Expected, 0.01));
			TestTrue(*FString::Printf(TEXT("round trip of cell (%d,%d)"), Cell.X, Cell.Y), Grid.WorldToCell(Got) == Cell);
		}
		TestTrue(TEXT("the height is the height of the zone transform"), FMath::IsNearlyEqual(Grid.CellToWorld(FIntPoint(1, 1)).Z, 123.0, 0.01));
	});

	// Quarter turns are relative to the zone: the zone is at 30 degrees.
	// Mutation: the zone yaw is not subtracted -> 30 + 90 reads as 1 turn only by luck, but 30 alone reads as 0 and 210 as 2 (red at 120/300);
	//           the result is not normalised to 0..3 -> -90 gives -1 and the 3 case is red; the rounding is a truncation -> 74 degrees reads 0.
	It("G2 GetQuarterTurns counts the quarter turns relative to the zone and normalises them to 0..3", [this]()
	{
		const FBuildGrid Grid(RotatedZone(30.0), HalfExtent, 100.0f);
		const auto Turns = [&Grid](double YawDegrees) { return Grid.GetQuarterTurns(FRotator(0.0, YawDegrees, 0.0).Quaternion()); };
		TestEqual(TEXT("the zone yaw itself is 0 turns"), Turns(30.0), 0);
		TestEqual(TEXT("zone + 90 is 1 turn"), Turns(120.0), 1);
		TestEqual(TEXT("zone + 180 is 2 turns"), Turns(210.0), 2);
		TestEqual(TEXT("zone + 270 is 3 turns"), Turns(300.0), 3);
		TestEqual(TEXT("zone - 90 is 3 turns (not -1)"), Turns(-60.0), 3);
		TestEqual(TEXT("44 degrees past the zone still rounds to 0"), Turns(74.0), 0);
		TestEqual(TEXT("46 degrees past the zone rounds to 1"), Turns(76.0), 1);
		TestEqual(TEXT("zone + 90 + 44 rounds to 1"), Turns(164.0), 1);
	});

	// Mutation: the footprint is never swapped, or swapped at 180 too -> red.
	It("G3 a 2x1 footprint becomes 1x2 after a quarter turn and comes back after two or four", [this]()
	{
		TestTrue(TEXT("0 turns: 2x1"), FBuildGrid::RotateFootprint(FIntPoint(2, 1), 0) == FIntPoint(2, 1));
		TestTrue(TEXT("1 turn: 1x2"), FBuildGrid::RotateFootprint(FIntPoint(2, 1), 1) == FIntPoint(1, 2));
		TestTrue(TEXT("2 turns: 2x1"), FBuildGrid::RotateFootprint(FIntPoint(2, 1), 2) == FIntPoint(2, 1));
		TestTrue(TEXT("3 turns: 1x2"), FBuildGrid::RotateFootprint(FIntPoint(2, 1), 3) == FIntPoint(1, 2));
		TestTrue(TEXT("a square never changes"), FBuildGrid::RotateFootprint(FIntPoint(3, 3), 1) == FIntPoint(3, 3));
		TestTrue(TEXT("a 3x2 swaps its two different sides"), FBuildGrid::RotateFootprint(FIntPoint(3, 2), 1) == FIntPoint(2, 3));
	});

	// Zone at yaw 60: a pose at yaw 150 is ONE quarter turn relative to the zone (a footprint 1x2), whatever its absolute yaw rounds to.
	// Mutation: the quarter turns are taken from the absolute yaw (150 -> 2 turns -> 2x1 -> cells (0,0),(1,0)), red;
	//           the footprint is not rotated -> same red; the cells are not row by row from the minimum corner -> the set differs, red.
	It("G3 the cells of a 2x1 footprint after a quarter turn in a rotated zone are the 1x2 column", [this]()
	{
		const FBuildGrid Grid(RotatedZone(60.0), HalfExtent, 100.0f);
		// 1x2 starting at cell (0,0): local x in [-500,-400], y in [-300,-100] -> centre (-450,-200).
		const FTransform Pose(FRotator(0.0, 150.0, 0.0), LocalToWorld(60.0, FVector(-450.0, -200.0, 0.0)));
		TArray<FIntPoint> Cells;
		Grid.GetFootprintCells(FIntPoint(2, 1), Pose, Cells);
		const TArray<FIntPoint> Expected = { FIntPoint(0, 0), FIntPoint(0, 1) };
		TestTrue(*FString::Printf(TEXT("the footprint turned 1x2 covers (0,0) and (0,1), got %s"), *CellsText(Cells)), SameCells(Cells, Expected));
	});

	// Axis-aligned zone: the 2x1 at yaw 0 and the same footprint after a quarter turn.
	// Mutation: the cell count follows the unrotated footprint -> the second block is red; GetFootprintCells returns the cells of the centre
	//           only -> red; the minimum corner is truncated instead of rounded -> the unsnapped pose gives other cells, red.
	It("G3 GetFootprintCells covers every cell of the footprint and tolerates a slightly unsnapped pose", [this]()
	{
		const FBuildGrid Grid(FTransform::Identity, FVector(500.0, 500.0, 100.0), 100.0f);
		TArray<FIntPoint> Cells;

		// 2x1: centre on the line between cells 0 and 1, on the centre line of row 0.
		Grid.GetFootprintCells(FIntPoint(2, 1), FTransform(FVector(-400.0, -450.0, 0.0)), Cells);
		TestTrue(*FString::Printf(TEXT("2x1 at yaw 0 covers (0,0),(1,0), got %s"), *CellsText(Cells)),
			SameCells(Cells, { FIntPoint(0, 0), FIntPoint(1, 0) }));

		// Same footprint after a quarter turn: 1x2, centre on the centre line of column 0 and the line between rows 0 and 1.
		Grid.GetFootprintCells(FIntPoint(2, 1), FTransform(FRotator(0.0, 90.0, 0.0), FVector(-450.0, -400.0, 0.0)), Cells);
		TestTrue(*FString::Printf(TEXT("2x1 at yaw 90 covers (0,0),(0,1), got %s"), *CellsText(Cells)),
			SameCells(Cells, { FIntPoint(0, 0), FIntPoint(0, 1) }));

		// A pose off the grid by less than half a cell: the minimum corner is rounded to the nearest line, the cells are whole.
		Grid.GetFootprintCells(FIntPoint(2, 1), FTransform(FVector(-390.0, -445.0, 0.0)), Cells);
		TestTrue(*FString::Printf(TEXT("an unsnapped pose still covers (0,0),(1,0), got %s"), *CellsText(Cells)),
			SameCells(Cells, { FIntPoint(0, 0), FIntPoint(1, 0) }));

		// A 3x2 footprint: 6 cells.
		Grid.GetFootprintCells(FIntPoint(3, 2), FTransform(FVector(-350.0, -400.0, 0.0)), Cells);
		TestEqual(TEXT("3x2 covers six cells"), Cells.Num(), 6);
	});

	// 2x1, no turn: x is even -> the centre is on a grid line (-500 + 100k), y is odd -> on a cell centre (-450 + 100k).
	// WorldPoint (-372,-130): x -> -400, y -> -150 ; with one quarter turn the footprint is 1x2: x -> -350 (cell centre), y -> -100 (line).
	// Mutation: the centre is always snapped to a cell centre (or always to a line) -> one of the two blocks is red; the rotation is not
	//           zone + quarter turns -> the yaw line is red; the height of the point is replaced by the zone height -> the Z line is red;
	//           the snap is not idempotent (the footprint offset is applied twice) -> the last line is red.
	It("G4 SnapPose centres the footprint on a grid line for an even side and on a cell centre for an odd side", [this]()
	{
		const FBuildGrid Grid(FTransform::Identity, FVector(500.0, 500.0, 100.0), 100.0f);
		const FVector Point(-372.0, -130.0, 77.0);

		const FTransform Flat = Grid.SnapPose(FIntPoint(2, 1), 0, Point);
		TestTrue(*FString::Printf(TEXT("2x1: centre (-400,-150), got %s"), *Flat.GetLocation().ToString()),
			FMath::IsNearlyEqual(Flat.GetLocation().X, -400.0, 0.01) && FMath::IsNearlyEqual(Flat.GetLocation().Y, -150.0, 0.01));
		TestTrue(TEXT("the height of the point is kept"), FMath::IsNearlyEqual(Flat.GetLocation().Z, 77.0, 0.01));
		TArray<FIntPoint> Cells;
		Grid.GetFootprintCells(FIntPoint(2, 1), Flat, Cells);
		TestTrue(*FString::Printf(TEXT("the snapped 2x1 covers (0,3),(1,3), got %s"), *CellsText(Cells)), SameCells(Cells, { FIntPoint(0, 3), FIntPoint(1, 3) }));

		const FTransform Turned = Grid.SnapPose(FIntPoint(2, 1), 1, Point);
		TestTrue(*FString::Printf(TEXT("1x2: centre (-350,-100), got %s"), *Turned.GetLocation().ToString()),
			FMath::IsNearlyEqual(Turned.GetLocation().X, -350.0, 0.01) && FMath::IsNearlyEqual(Turned.GetLocation().Y, -100.0, 0.01));
		TestTrue(TEXT("one quarter turn = yaw 90"), FMath::IsNearlyEqual(FMath::UnwindDegrees(Turned.Rotator().Yaw), 90.0, 0.01));

		TestTrue(TEXT("snapping an already snapped centre changes nothing"),
			Grid.SnapPose(FIntPoint(2, 1), 1, Turned.GetLocation()).GetLocation().Equals(Turned.GetLocation(), 0.01));
	});

	// Mutation: the rotation of the zone is not added to the quarter turns -> the yaw line is red (60 instead of 150);
	//           the snap is done in the world frame instead of the zone frame -> the local centre is off, red.
	It("G4 SnapPose in a rotated zone snaps in the zone frame and rotates the pose by zone yaw plus the quarter turns", [this]()
	{
		const FBuildGrid Grid(RotatedZone(60.0), HalfExtent, 100.0f);
		const FVector WorldPoint = LocalToWorld(60.0, FVector(-372.0, -130.0, 0.0));
		const FTransform Snapped = Grid.SnapPose(FIntPoint(2, 1), 1, WorldPoint);
		const FVector ExpectedCentre = LocalToWorld(60.0, FVector(-350.0, -100.0, 0.0));
		TestTrue(*FString::Printf(TEXT("centre: expected %s, got %s"), *ExpectedCentre.ToString(), *Snapped.GetLocation().ToString()),
			Snapped.GetLocation().Equals(ExpectedCentre, 0.01));
		TestTrue(*FString::Printf(TEXT("yaw is zone 60 + 90 = 150, got %f"), Snapped.Rotator().Yaw),
			FMath::IsNearlyEqual(FMath::UnwindDegrees(Snapped.Rotator().Yaw), 150.0, 0.01));
		TArray<FIntPoint> Cells;
		Grid.GetFootprintCells(FIntPoint(2, 1), Snapped, Cells);
		TestTrue(*FString::Printf(TEXT("the snapped 1x2 covers (1,1),(1,2), got %s"), *CellsText(Cells)),
			SameCells(Cells, { FIntPoint(1, 1), FIntPoint(1, 2) }));
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
