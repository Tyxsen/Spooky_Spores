// Automation Spec for UBuildPlacementComponent (state machine of the construction in the management view). Pass 14b of
// docs/specs/construction-bar.md (removed at merge). Written from the spec and the public headers only: no .cpp of Building/ was read.
//
// Criteria covered: "Etats" (select = Placing, left click places and stays in Placing while the cost is payable, otherwise back to Browsing,
// right click = Browsing without spending, closing the view (Deactivate) cancels), rotation (R, quarter turn, footprint swapped), refused placement
// without spending (missing resources with the ghost keeping its geometric colour, out of zone, occupied), move (right click leaves the building,
// left click moves it for free keeping health and bTouched), demolition of the hovered building (refund only if never touched).
//
// Harness: a plain test world (Game, BeginPlay done, physics scene included), the real UBuildingSubsystem, a base zone at the origin (half-extent
// 500, cells of 100 uu: the centre of cell (5,5) is (50,50)), and a UTestBuildPlacementComponent whose cursor ray is the test's own (the spec's
// GetCursorRay seam). The cursor is a ray straight down from above a world point. The component is owned by a plain actor, not by the controller:
// its rules do not depend on the controller (the controller side is in ManagementViewSpec). The placement reads the ray at HandleConfirm: most
// tests never tick the world, which is what the spec says ("pas de tick requis"); a tick is only made to look at the ghost.
//
// Not covered here (and why): the height of the cursor plane (the spec says "hauteur de la boite d'ABaseZone" without fixing the box centre or
// its top: only X and Y of the poses are asserted), the "hidden ghost when the cursor is off the plane" (no accessor in the spec), the refund
// drop at the player's feet and the transmission of RefundDropClass (needs a player pawn; the drop itself is covered by BuildingSubsystemSpec),
// the controller forwarding Confirm / Rotate / Demolish (see ManagementViewSpec: no seam to observe them there), the Repairing mode (pass 14c).
// Every test lists its mutation: the change of behaviour that must turn it red.
//
// Pass 14d (docs/specs/14d.md, removed at merge; spec and public headers only): the pose is no longer read on the plane of the zone box. The cursor
// ray must meet the terrain (the rig builds a flat floor at Z = 0, ATestBuildingGround, so every test above has its ground; the old "hidden ghost
// when the cursor is off the plane" is now "when the ray meets nothing"). New tests: Ground (oblique ray, buildings and pawns ignored, ledge:
// highest corner, no pitch / roll, turned footprint), Moving (overlay of the picked building), GhostRefusal (the last refusal and its event).
// Not covered: the hidden ghost when the ray meets nothing (no accessor on the ghost in the spec), the destroyed moved building (the pointer
// stays readable until the GC: no behaviour to observe).

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/BuildingTestHelpers.h"
#include "Tests/AutomationCommon.h"
#include "Components/MeshComponent.h"
#include "Enemies/EnemyPathSpline.h"
#include "GameFramework/Actor.h"
#include "Materials/Material.h"

namespace BuildPlacementTest
{
	constexpr float StepSeconds = 0.05f;

	// The set-up of every test: world, base zone, subsystems, a placement component with its listener, two overlay materials.
	struct FPlacementRig
	{
		TUniquePtr<FTestWorldWrapper> Wrapper;
		UWorld* World = nullptr;
		BuildingTest::FRig Base;
		AActor* Owner = nullptr;
		UTestBuildPlacementComponent* Placement = nullptr;
		TStrongObjectPtr<UTestBuildModeListener> Listener;
		TStrongObjectPtr<UMaterial> Valid;
		TStrongObjectPtr<UMaterial> Invalid;
		// Pass 14d: the overlay of the building being moved.
		TStrongObjectPtr<UMaterial> Moving;

		bool Open(FAutomationTestBase& Test, bool bStay = true, bool bActivate = true)
		{
			Wrapper = MakeUnique<FTestWorldWrapper>();
			if (!Wrapper->CreateTestWorld(EWorldType::Game) || !Wrapper->BeginPlayInTestWorld())
			{
				Test.AddError(TEXT("Test world could not be created or started: harness problem, the assertions of this test did not run."));
				return false;
			}
			World = Wrapper->GetTestWorld();
			if (!Base.Init(Test, World))
			{
				return false;
			}
			Valid.Reset(NewObject<UMaterial>(GetTransientPackage()));
			Invalid.Reset(NewObject<UMaterial>(GetTransientPackage()));
			Moving.Reset(NewObject<UMaterial>(GetTransientPackage()));
			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			Owner = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, Params);
			if (!Test.TestNotNull(TEXT("harness: the owner actor of the component spawned"), Owner))
			{
				return false;
			}
			Placement = AddComponent(bStay);
			if (!Test.TestNotNull(TEXT("harness: the placement component was created"), Placement))
			{
				return false;
			}
			Listener.Reset(NewObject<UTestBuildModeListener>(GetTransientPackage()));
			Placement->OnModeChanged.AddDynamic(Listener.Get(), &UTestBuildModeListener::HandleModeChanged);
			if (bActivate)
			{
				Placement->Activate();
				if (!Test.TestTrue(TEXT("harness: the component is active"), Placement->IsActive()))
				{
					return false;
				}
			}
			return true;
		}

		UTestBuildPlacementComponent* AddComponent(bool bStay) const
		{
			UTestBuildPlacementComponent* Component = NewObject<UTestBuildPlacementComponent>(Owner);
			Component->SetUp(Base.Catalog.Get(), bStay, Valid.Get(), Invalid.Get());
			Component->SetMovingMaterial(Moving.Get());
			Component->RegisterComponent();
			return Component;
		}

		void Close()
		{
			Listener.Reset();
			Valid.Reset();
			Invalid.Reset();
			Moving.Reset();
			Placement = nullptr;
			Owner = nullptr;
			Base.Reset();
			Wrapper.Reset();
			World = nullptr;
		}

		void Tick(int32 Frames = 1) const
		{
			for (int32 Index = 0; Index < Frames; ++Index)
			{
				Wrapper->TickTestWorld(StepSeconds);
			}
		}

		EBuildMode LastHeardMode() const
		{
			return Listener->Modes.Num() > 0 ? Listener->Modes.Last() : EBuildMode::Browsing;
		}
	};

	inline void ExpectXY(FAutomationTestBase& Test, const FString& What, const AActor* Actor, double X, double Y)
	{
		const FVector Location = Actor->GetActorLocation();
		Test.TestTrue(FString::Printf(TEXT("%s: expected (%.0f, %.0f), got (%.1f, %.1f)"), *What, X, Y, Location.X, Location.Y),
			FMath::Abs(Location.X - X) < 1.0 && FMath::Abs(Location.Y - Y) < 1.0);
	}

	inline void ExpectYaw(FAutomationTestBase& Test, const FString& What, const AActor* Actor, double ExpectedYaw)
	{
		const double Yaw = Actor->GetActorRotation().Yaw;
		Test.TestTrue(FString::Printf(TEXT("%s: expected yaw %.0f, got %.1f"), *What, ExpectedYaw, Yaw),
			FMath::Abs(FMath::FindDeltaAngleDegrees(ExpectedYaw, Yaw)) < 1.0);
	}

	inline void ExpectRefusal(FAutomationTestBase& Test, const FString& What, EBuildRefusal Expected, EBuildRefusal Actual)
	{
		const UEnum* Enum = StaticEnum<EBuildRefusal>();
		Test.TestTrue(FString::Printf(TEXT("%s: expected %s, got %s"), *What, *Enum->GetNameStringByValue(static_cast<int64>(Expected)),
			*Enum->GetNameStringByValue(static_cast<int64>(Actual))), Expected == Actual);
	}

	inline const UMaterialInterface* OverlayOf(const ABuilding* Building)
	{
		const UMeshComponent* Mesh = Building != nullptr ? Building->FindComponentByClass<UMeshComponent>() : nullptr;
		return Mesh != nullptr ? Mesh->GetOverlayMaterial() : nullptr;
	}
}

BEGIN_DEFINE_SPEC(FBuildPlacementSpec, "SpookySpores.Building.Placement",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

	BuildPlacementTest::FPlacementRig R;

END_DEFINE_SPEC(FBuildPlacementSpec)

void FBuildPlacementSpec::Define()
{
	using namespace BuildingTest;
	using namespace BuildPlacementTest;

	BeforeEach([this]()
	{
		R.Close();
	});

	AfterEach([this]()
	{
		R.Close();
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// States
	// ------------------------------------------------------------------------------------------------------------------------------

	// Mutation: SelectEntry is accepted while the component is inactive (outside the view) -> the first line is red; an unknown id changes the mode
	//           -> red; a missing stock refuses the selection (the spec: "batiment selectionnable") -> the Lumber line is red; the previous ghost
	//           is not destroyed when the entry changes -> the "one ghost" line is red; right click does not go back to Browsing, does not clear
	//           the selected id, does not destroy the ghost or does not announce Browsing (the bar stays hidden) -> red; a cancel in Browsing
	//           announces a mode change -> the last line is red.
	It("States: an inactive component refuses, a slot gives Placing (missing stock or not), another slot changes the entry, an unknown id changes nothing and right click gives Browsing", [this]()
	{
		// The unknown id may log a Warning (the spec fixes none).
		AddExpectedMessage(TEXT(".*"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
		if (!R.Open(*this, true, false)) { return; }
		TestFalse(TEXT("an inactive component refuses SelectEntry"), R.Placement->SelectEntry(Wall()));
		ExpectMode(*this, TEXT("inactive, after the refusal"), R.Placement->GetMode(), EBuildMode::Browsing);
		TestEqual(TEXT("inactive: no mode change announced"), R.Listener->Modes.Num(), 0);
		TestEqual(TEXT("inactive: no ghost"), CountGhosts(R.World), 0);

		R.Placement->Activate();
		TestFalse(TEXT("an unknown id is refused"), R.Placement->SelectEntry(FName(TEXT("Nope"))));
		ExpectMode(*this, TEXT("after the unknown id"), R.Placement->GetMode(), EBuildMode::Browsing);
		TestEqual(TEXT("unknown id: no mode change announced"), R.Listener->Modes.Num(), 0);

		if (!TestEqual(TEXT("harness: the player owns no wood at all"), R.Base.Owned(EResourceType::Wood), 0)) { return; }
		TestTrue(TEXT("a slot whose cost is not owned is still selectable"), R.Placement->SelectEntry(Lumber()));
		ExpectMode(*this, TEXT("after SelectEntry(Lumber)"), R.Placement->GetMode(), EBuildMode::Placing);
		TestTrue(TEXT("the selected id is Lumber"), R.Placement->GetSelectedId() == Lumber());
		ExpectMode(*this, TEXT("last announced mode"), R.LastHeardMode(), EBuildMode::Placing);
		TestEqual(TEXT("one ghost while placing"), CountGhosts(R.World), 1);

		TestTrue(TEXT("SelectEntry from Placing changes the entry"), R.Placement->SelectEntry(Wide()));
		ExpectMode(*this, TEXT("after changing the entry"), R.Placement->GetMode(), EBuildMode::Placing);
		TestTrue(TEXT("the selected id is Wide"), R.Placement->GetSelectedId() == Wide());
		TestEqual(TEXT("still one ghost (the old one is gone)"), CountGhosts(R.World), 1);

		R.Placement->HandleCancel();
		ExpectMode(*this, TEXT("after the right click"), R.Placement->GetMode(), EBuildMode::Browsing);
		TestTrue(TEXT("the selection is cleared"), R.Placement->GetSelectedId() == NAME_None);
		ExpectMode(*this, TEXT("last announced mode (the bar is shown again)"), R.LastHeardMode(), EBuildMode::Browsing);
		TestEqual(TEXT("no ghost left"), CountGhosts(R.World), 0);
		TestEqual(TEXT("no building"), CountReal(R.World), 0);
		TestEqual(TEXT("nothing spent"), R.Base.Owned(EResourceType::Wood), 0);

		const int32 Announced = R.Listener->Modes.Num();
		R.Placement->HandleCancel();
		TestEqual(TEXT("a right click in Browsing announces nothing"), R.Listener->Modes.Num(), Announced);
	});

	// "Reste en Placing tant que les ressources suffisent": the limit is "exactly the cost left" (2 wood left for a 2 wood wall).
	// Mutation (critical): the test to stay is "strictly more than the cost" -> after the first placement the mode is Browsing, red; the mode
	//           never goes back to Browsing when the cost is no longer payable -> the final Browsing / ghost lines are red; the placement does not
	//           spend (or spends twice) -> the wood lines are red; the pose is not snapped to the cell centre -> the XY lines are red.
	It("Stay (default): after a placement the mode stays Placing while the cost is still payable and goes back to Browsing as soon as it is not", [this]()
	{
		if (!R.Open(*this, true)) { return; }
		if (!R.Base.Give(*this, EResourceType::Wood, 4)) { return; }
		TestTrue(TEXT("harness: SelectEntry(Wall)"), R.Placement->SelectEntry(Wall()));

		R.Placement->PointAt(60.0, 40.0);
		R.Placement->HandleConfirm();
		if (!TestEqual(TEXT("one building placed"), CountReal(R.World), 1)) { return; }
		ABuilding* First = FindRealAt(R.World, 50.0, 50.0);
		if (!TestNotNull(TEXT("the building stands on the snapped cell centre (50,50)"), First)) { return; }
		TestTrue(TEXT("it is a Wall"), First->GetBuildingId() == Wall());
		TestEqual(TEXT("2 wood spent"), R.Base.Owned(EResourceType::Wood), 2);
		ExpectMode(*this, TEXT("2 wood left for a 2 wood wall"), R.Placement->GetMode(), EBuildMode::Placing);
		TestTrue(TEXT("the selection is kept"), R.Placement->GetSelectedId() == Wall());
		TestEqual(TEXT("the ghost is still there"), CountGhosts(R.World), 1);

		R.Placement->PointAt(160.0, 40.0);
		R.Placement->HandleConfirm();
		TestNotNull(TEXT("the second building stands on (150,50)"), FindRealAt(R.World, 150.0, 50.0));
		TestEqual(TEXT("two buildings"), CountReal(R.World), 2);
		TestEqual(TEXT("all the wood is spent"), R.Base.Owned(EResourceType::Wood), 0);
		ExpectMode(*this, TEXT("no wood left"), R.Placement->GetMode(), EBuildMode::Browsing);
		TestTrue(TEXT("the selection is cleared"), R.Placement->GetSelectedId() == NAME_None);
		ExpectMode(*this, TEXT("last announced mode (the bar is shown again)"), R.LastHeardMode(), EBuildMode::Browsing);
		TestEqual(TEXT("no ghost left"), CountGhosts(R.World), 0);
	});

	// Mutation: bStayInPlacementAfterPlace is ignored (always stays, or always leaves) -> red (8 wood left, a Wall payable four times).
	It("Stay off: after a placement the mode goes back to Browsing even though the cost is still payable", [this]()
	{
		if (!R.Open(*this, false)) { return; }
		if (!R.Base.Give(*this, EResourceType::Wood, 10)) { return; }
		TestTrue(TEXT("harness: SelectEntry(Wall)"), R.Placement->SelectEntry(Wall()));
		R.Placement->PointAt(50.0, 50.0);
		R.Placement->HandleConfirm();
		TestEqual(TEXT("one building placed"), CountReal(R.World), 1);
		TestEqual(TEXT("2 wood spent, 8 left"), R.Base.Owned(EResourceType::Wood), 8);
		ExpectMode(*this, TEXT("bStayInPlacementAfterPlace is false"), R.Placement->GetMode(), EBuildMode::Browsing);
		TestTrue(TEXT("the selection is cleared"), R.Placement->GetSelectedId() == NAME_None);
		ExpectMode(*this, TEXT("last announced mode"), R.LastHeardMode(), EBuildMode::Browsing);
		TestEqual(TEXT("no ghost left"), CountGhosts(R.World), 0);
	});

	// Mutation: the pose is the one of the last tick instead of a recomputation from the ray at the click -> the building stands on (50,50), red;
	//           the ghost does not follow the cursor, or is not snapped to the grid -> the ghost lines are red; the snap rounds up instead of
	//           to the cell that contains the point -> (60,40) would give another cell, red.
	It("Pose: the ghost follows the cursor snapped to the grid and a click places where the cursor is now, with no tick in between", [this]()
	{
		if (!R.Open(*this, true)) { return; }
		if (!R.Base.Give(*this, EResourceType::Wood, 10)) { return; }
		TestTrue(TEXT("harness: SelectEntry(Wall)"), R.Placement->SelectEntry(Wall()));

		R.Placement->PointAt(60.0, 40.0);
		R.Tick();
		ABuilding* Ghost = FindGhost(R.World);
		if (!TestNotNull(TEXT("the ghost exists"), Ghost)) { return; }
		ExpectXY(*this, TEXT("the ghost is snapped to the cell centre"), Ghost, 50.0, 50.0);
		R.Placement->PointAt(260.0, 240.0);
		R.Tick();
		Ghost = FindGhost(R.World);
		if (!TestNotNull(TEXT("the ghost still exists"), Ghost)) { return; }
		ExpectXY(*this, TEXT("the ghost followed the cursor"), Ghost, 250.0, 250.0);

		R.Placement->PointAt(160.0, 40.0); // moved after the last tick
		R.Placement->HandleConfirm();
		TestNotNull(TEXT("the building is where the cursor is at the click"), FindRealAt(R.World, 150.0, 50.0));
		TestNull(TEXT("not where the cursor was at the last tick"), FindRealAt(R.World, 250.0, 250.0));
		TestEqual(TEXT("one building"), CountReal(R.World), 1);

		R.Placement->PointAway();
		R.Placement->HandleConfirm();
		TestEqual(TEXT("a click without cursor places nothing"), CountReal(R.World), 1);
		TestEqual(TEXT("and spends nothing more"), R.Base.Owned(EResourceType::Wood), 8);
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// Rotation
	// ------------------------------------------------------------------------------------------------------------------------------

	// The cursor (10,30) is not a tie for any snap: an even side of a footprint centres on a grid line, an odd side on a cell centre. A 2x1 gives the
	// cells (4,5)+(5,5), a 1x2 the cells (5,4)+(5,5): the cell (50,-50) is covered only when turned, the cell (-50,50) only when not.
	// Mutation (critical): HandleRotate does nothing, or turns the ghost but not the pose used at the click -> the footprint lines and the yaw
	//           are red; the footprint is not swapped (only the yaw changes) -> the Occupied / None lines are red; the turn is a toggle (0/1)
	//           or is not applied modulo 4 -> the two and three turn lines are red.
	It("Rotate: R turns the next pose by a quarter turn (ghost and building), the 2x1 footprint becomes 1x2, and two and three turns follow", [this]()
	{
		struct FCase
		{
			int32 Turns;
			double ExpectedYaw;
			bool bSwapped;
		};
		const FCase Cases[] = { { 0, 0.0, false }, { 1, 90.0, true }, { 2, 180.0, false }, { 3, -90.0, true } };
		for (const FCase& Case : Cases)
		{
			R.Close();
			if (!R.Open(*this, true)) { return; }
			if (!R.Base.Give(*this, EResourceType::Wood, 4)) { return; }
			const FString Label = FString::Printf(TEXT("%d turn(s)"), Case.Turns);
			TestTrue(TEXT("harness: SelectEntry(Wide)"), R.Placement->SelectEntry(Wide()));
			for (int32 Index = 0; Index < Case.Turns; ++Index)
			{
				R.Placement->HandleRotate();
			}
			R.Placement->PointAt(10.0, 30.0);
			R.Tick();
			ABuilding* Ghost = FindGhost(R.World);
			if (!TestNotNull(*FString::Printf(TEXT("%s: the ghost exists"), *Label), Ghost)) { return; }
			ExpectYaw(*this, Label + TEXT(": the ghost is turned"), Ghost, Case.ExpectedYaw);

			R.Placement->HandleConfirm();
			if (!TestEqual(*FString::Printf(TEXT("%s: one building"), *Label), CountReal(R.World), 1)) { return; }
			ExpectYaw(*this, Label + TEXT(": the building is turned"), FindRealBuildings(R.World)[0], Case.ExpectedYaw);
			const FVector Centre = FindRealBuildings(R.World)[0]->GetActorLocation();
			TestTrue(*FString::Printf(TEXT("%s: the cell (50,-50) is covered only when the 2x1 is turned 1x2 (building at %s)"), *Label, *Centre.ToString()),
				R.Base.Buildings->CanPlace(Wall(), At(50.0, -50.0)) == (Case.bSwapped ? EBuildRefusal::Occupied : EBuildRefusal::None));
			TestTrue(*FString::Printf(TEXT("%s: the cell (-50,50) is covered only when the 2x1 is not swapped"), *Label),
				R.Base.Buildings->CanPlace(Wall(), At(-50.0, 50.0)) == (Case.bSwapped ? EBuildRefusal::None : EBuildRefusal::Occupied));
		}
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// Refusals
	// ------------------------------------------------------------------------------------------------------------------------------

	// Mutation (critical): the placement spends the wood before checking the stone (not atomic) -> the wood line is red; the refusal for missing
	//           resources changes the mode / destroys the ghost -> the mode line is red; the ghost turns red when only the resources are short
	//           (spec: it keeps its geometric colour) -> the first overlay line is red; the place is not tested when the stock is enough (out of
	//           zone placed) or the ghost stays green out of the zone / on an occupied cell -> the matching lines are red; an occupied cell is charged
	//           again -> the last wood line is red.
	It("Refused placement: missing resources spend nothing and keep the green ghost, out of zone and occupied are red and spend nothing", [this]()
	{
		if (!R.Open(*this, true)) { return; }
		if (!R.Base.Give(*this, EResourceType::Wood, 5)) { return; }
		TestTrue(TEXT("harness: SelectEntry(Mixed): 5 wood + 2 stone"), R.Placement->SelectEntry(Mixed()));
		R.Placement->PointAt(50.0, 50.0);
		R.Tick();
		ABuilding* Ghost = FindGhost(R.World);
		if (!TestNotNull(TEXT("the ghost exists"), Ghost)) { return; }
		TestTrue(TEXT("the place is free: the ghost is green even though the stone is missing"), OverlayOf(Ghost) == R.Valid.Get());

		R.Placement->HandleConfirm();
		TestEqual(TEXT("missing stone: no building"), CountReal(R.World), 0);
		TestEqual(TEXT("missing stone: the wood is not spent either"), R.Base.Owned(EResourceType::Wood), 5);
		TestEqual(TEXT("missing stone: still no stone"), R.Base.Owned(EResourceType::Stone), 0);
		ExpectMode(*this, TEXT("a refused placement changes nothing"), R.Placement->GetMode(), EBuildMode::Placing);
		TestTrue(TEXT("the selection is kept"), R.Placement->GetSelectedId() == Mixed());
		TestEqual(TEXT("the ghost is kept"), CountGhosts(R.World), 1);

		if (!R.Base.Give(*this, EResourceType::Stone, 2)) { return; }
		R.Placement->PointAt(900.0, 50.0);
		R.Tick();
		Ghost = FindGhost(R.World);
		if (!TestNotNull(TEXT("the ghost still exists out of the zone"), Ghost)) { return; }
		TestTrue(TEXT("out of the zone: the ghost is red"), OverlayOf(Ghost) == R.Invalid.Get());
		R.Placement->HandleConfirm();
		TestEqual(TEXT("out of the zone: no building even though the stock is there"), CountReal(R.World), 0);
		TestEqual(TEXT("out of the zone: wood unchanged"), R.Base.Owned(EResourceType::Wood), 5);
		TestEqual(TEXT("out of the zone: stone unchanged"), R.Base.Owned(EResourceType::Stone), 2);

		R.Placement->PointAt(50.0, 50.0);
		R.Tick();
		Ghost = FindGhost(R.World);
		if (!TestNotNull(TEXT("the ghost still exists back in the zone"), Ghost)) { return; }
		TestTrue(TEXT("back on a free cell: the ghost is green again"), OverlayOf(Ghost) == R.Valid.Get());
		R.Placement->HandleConfirm();
		TestEqual(TEXT("placed once the cell is free and the stock complete"), CountReal(R.World), 1);
		TestEqual(TEXT("wood spent"), R.Base.Owned(EResourceType::Wood), 0);
		TestEqual(TEXT("stone spent"), R.Base.Owned(EResourceType::Stone), 0);

		// An occupied cell, with the stock of a second building.
		if (!R.Base.Give(*this, EResourceType::Wood, 5) || !R.Base.Give(*this, EResourceType::Stone, 2)) { return; }
		TestTrue(TEXT("harness: SelectEntry(Mixed) again"), R.Placement->SelectEntry(Mixed()));
		R.Placement->PointAt(50.0, 50.0);
		R.Tick();
		Ghost = FindGhost(R.World);
		if (!TestNotNull(TEXT("the ghost exists over the building"), Ghost)) { return; }
		TestTrue(TEXT("occupied cell: the ghost is red"), OverlayOf(Ghost) == R.Invalid.Get());
		R.Placement->HandleConfirm();
		TestEqual(TEXT("occupied cell: still one building"), CountReal(R.World), 1);
		TestEqual(TEXT("occupied cell: wood unchanged"), R.Base.Owned(EResourceType::Wood), 5);
		TestEqual(TEXT("occupied cell: stone unchanged"), R.Base.Owned(EResourceType::Stone), 2);
	});

	// "Fermer la vue en Placing annule" (the controller deactivates the component when the view closes).
	// Mutation: Deactivate leaves the mode in Placing, or leaves the ghost, or does not announce Browsing (the bar stays hidden when the view
	//           reopens) -> red; Deactivate places what was selected (a close = a click) -> the building / wood lines are red.
	It("Deactivate while placing cancels: Browsing, ghost gone, nothing built or spent", [this]()
	{
		if (!R.Open(*this, true)) { return; }
		if (!R.Base.Give(*this, EResourceType::Wood, 5)) { return; }
		R.Placement->PointAt(50.0, 50.0);
		TestTrue(TEXT("harness: SelectEntry(Wall)"), R.Placement->SelectEntry(Wall()));
		R.Tick();

		R.Placement->Deactivate();
		TestFalse(TEXT("the component is inactive"), R.Placement->IsActive());
		ExpectMode(*this, TEXT("after Deactivate"), R.Placement->GetMode(), EBuildMode::Browsing);
		TestTrue(TEXT("the selection is cleared"), R.Placement->GetSelectedId() == NAME_None);
		ExpectMode(*this, TEXT("last announced mode"), R.LastHeardMode(), EBuildMode::Browsing);
		TestEqual(TEXT("no ghost left"), CountGhosts(R.World), 0);
		TestEqual(TEXT("no building"), CountReal(R.World), 0);
		TestEqual(TEXT("nothing spent"), R.Base.Owned(EResourceType::Wood), 5);
		R.Tick();
		TestEqual(TEXT("a tick after the close creates no ghost again"), CountGhosts(R.World), 0);
	});

	// The component gives the catalog to the subsystem (what the bar and the rules read) at BeginPlay and at every Activate.
	// Mutation: Configure only at BeginPlay (or only at Activate) -> one of the two checks is red; Configure with the wrong catalog -> red.
	It("Configure: the catalog reaches the building subsystem at BeginPlay and at Activate", [this]()
	{
		if (!R.Open(*this, true, false)) { return; }
		R.Base.Buildings->Configure(nullptr);
		if (!TestEqual(TEXT("harness: no catalog, no bar view"), R.Base.Buildings->GetBarViews().Num(), 0)) { return; }
		UTestBuildPlacementComponent* Second = R.AddComponent(true);
		if (!TestNotNull(TEXT("harness: a second component"), Second)) { return; }
		TestEqual(TEXT("after BeginPlay of a component: one view per catalog entry (7)"), R.Base.Buildings->GetBarViews().Num(), 7);

		R.Base.Buildings->Configure(nullptr);
		if (!TestEqual(TEXT("harness: catalog removed again"), R.Base.Buildings->GetBarViews().Num(), 0)) { return; }
		R.Placement->Activate();
		TestEqual(TEXT("after Activate: one view per catalog entry (7)"), R.Base.Buildings->GetBarViews().Num(), 7);
		TestEqual(TEXT("the component's own views follow the same catalog"), R.Placement->GetBarViews().Num(), 7);
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// Move
	// ------------------------------------------------------------------------------------------------------------------------------

	// Mutation (critical): HandleCancel during a move destroys or moves the building (or leaves it unregistered: the cell is free) -> the stays-
	//           in-place lines are red; picking up refunds or spends (the move is free) -> the wood lines are red; the drop re-creates the building
	//           (demolish + place) instead of moving it -> the pointer, health or bTouched lines are red (the new actor would be at full health,
	//           untouched); the drop leaves the old cell occupied -> the last line is red; a click on bare ground picks something -> red.
	It("Move: a click picks the hovered building, right click leaves it in place, a click moves it for free keeping its health and bTouched", [this]()
	{
		if (!R.Open(*this, true)) { return; }
		if (!R.Base.Give(*this, EResourceType::Wood, 3)) { return; }
		ABuilding* Building = SpawnBuilding(R.World, Wall(), FVector(50.0, 50.0, 0.0));
		if (!TestNotNull(TEXT("harness: building spawned"), Building) || !GiveBuildingBody(*this, Building)) { return; }
		DamageDownTo(Building, 0.5f);
		if (!TestTrue(TEXT("harness: the building is damaged (50 %) and touched"), FMath::IsNearlyEqual(HealthRatio(Building), 0.5f, 0.01f) && Building->IsTouched())) { return; }

		R.Placement->PointAt(350.0, 350.0);
		R.Placement->HandleConfirm();
		ExpectMode(*this, TEXT("a click on bare ground in Browsing picks nothing"), R.Placement->GetMode(), EBuildMode::Browsing);
		TestEqual(TEXT("no ghost"), CountGhosts(R.World), 0);

		R.Placement->PointAt(50.0, 50.0);
		R.Placement->HandleConfirm();
		ExpectMode(*this, TEXT("a click on the building picks it up"), R.Placement->GetMode(), EBuildMode::Placing);
		TestTrue(TEXT("the moved entry is a Wall"), R.Placement->GetSelectedId() == Wall());
		TestEqual(TEXT("picking up spends nothing"), R.Base.Owned(EResourceType::Wood), 3);
		TestEqual(TEXT("still one real building (no copy, no refund)"), CountReal(R.World), 1);
		TestEqual(TEXT("one ghost shows where it would go"), CountGhosts(R.World), 1);

		R.Placement->PointAt(250.0, 150.0);
		R.Tick();
		ExpectXY(*this, TEXT("the building waits at its place while the ghost moves"), Building, 50.0, 50.0);
		R.Placement->HandleCancel();
		ExpectMode(*this, TEXT("right click"), R.Placement->GetMode(), EBuildMode::Browsing);
		TestTrue(TEXT("the building is still alive"), IsValid(Building));
		ExpectXY(*this, TEXT("right click: the building stays in place"), Building, 50.0, 50.0);
		TestTrue(TEXT("right click: health unchanged"), FMath::IsNearlyEqual(HealthRatio(Building), 0.5f, 0.01f));
		TestTrue(TEXT("right click: still touched"), Building->IsTouched());
		TestEqual(TEXT("right click: nothing spent or refunded"), R.Base.Owned(EResourceType::Wood), 3);
		TestEqual(TEXT("right click: no ghost left"), CountGhosts(R.World), 0);
		TestEqual(TEXT("right click: one building"), CountReal(R.World), 1);
		ExpectRefusal(*this, TEXT("right click: its cell is still occupied"), EBuildRefusal::Occupied, R.Base.Buildings->CanPlace(Wall(), At(50.0, 50.0)));
		ExpectRefusal(*this, TEXT("right click: the other cell is still free"), EBuildRefusal::None, R.Base.Buildings->CanPlace(Wall(), At(250.0, 150.0)));

		R.Placement->PointAt(50.0, 50.0);
		R.Placement->HandleConfirm();
		ExpectMode(*this, TEXT("picked up again"), R.Placement->GetMode(), EBuildMode::Placing);
		R.Placement->PointAt(260.0, 140.0);
		R.Placement->HandleConfirm();
		TestTrue(TEXT("moved: the same actor is alive (not rebuilt)"), IsValid(Building));
		ExpectXY(*this, TEXT("moved: on the snapped cell centre"), Building, 250.0, 150.0);
		TestTrue(TEXT("moved: health kept"), FMath::IsNearlyEqual(HealthRatio(Building), 0.5f, 0.01f));
		TestTrue(TEXT("moved: bTouched kept"), Building->IsTouched());
		TestEqual(TEXT("moved: free (no spend, no refund)"), R.Base.Owned(EResourceType::Wood), 3);
		TestEqual(TEXT("moved: still one building"), CountReal(R.World), 1);
		ExpectRefusal(*this, TEXT("moved: the old cell is free"), EBuildRefusal::None, R.Base.Buildings->CanPlace(Wall(), At(50.0, 50.0)));
		ExpectRefusal(*this, TEXT("moved: the new cell is occupied"), EBuildRefusal::Occupied, R.Base.Buildings->CanPlace(Wall(), At(250.0, 150.0)));
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// Demolition
	// ------------------------------------------------------------------------------------------------------------------------------

	// Mutation (critical): the refund ignores bTouched (always, or never) -> the wood lines are red (the untouched Wall gives back 2, the touched
	//           one nothing); the building under the cursor is not the one demolished (first registered, nearest to the player) -> the identity
	//           lines are red; HandleDemolish also works while placing (the spec: Browsing) -> the Placing line is red; a demolition on bare ground
	//           removes something or refunds -> the bare ground lines are red; the cell stays occupied -> the CanPlace line is red.
	It("Demolish: Browsing demolishes the hovered building only, refunds its cost if it was never touched and nothing if it was", [this]()
	{
		if (!R.Open(*this, true)) { return; }
		ABuilding* Untouched = SpawnBuilding(R.World, Wall(), FVector(50.0, 50.0, 0.0));
		ABuilding* Touched = SpawnBuilding(R.World, Wall(), FVector(150.0, 50.0, 0.0));
		ABuilding* Bystander = SpawnBuilding(R.World, Wall(), FVector(250.0, 50.0, 0.0));
		if (!TestTrue(TEXT("harness: three buildings"), Untouched != nullptr && Touched != nullptr && Bystander != nullptr)) { return; }
		if (!GiveBuildingBody(*this, Untouched) || !GiveBuildingBody(*this, Touched) || !GiveBuildingBody(*this, Bystander)) { return; }
		DamageDownTo(Touched, 0.5f);
		if (!TestTrue(TEXT("harness: only the second one is touched"), Touched->IsTouched() && !Untouched->IsTouched() && !Bystander->IsTouched())) { return; }
		if (!TestEqual(TEXT("harness: the player owns no wood"), R.Base.Owned(EResourceType::Wood), 0)) { return; }

		R.Placement->PointAt(350.0, 350.0);
		R.Placement->HandleDemolish();
		TestEqual(TEXT("bare ground: nothing demolished"), CountReal(R.World), 3);
		TestEqual(TEXT("bare ground: nothing refunded"), R.Base.Owned(EResourceType::Wood), 0);

		TestTrue(TEXT("harness: SelectEntry(Wall)"), R.Placement->SelectEntry(Wall()));
		R.Placement->PointAt(250.0, 50.0);
		R.Placement->HandleDemolish();
		TestTrue(TEXT("Placing: the hovered building is not demolished"), IsValid(Bystander));
		TestEqual(TEXT("Placing: nothing refunded"), R.Base.Owned(EResourceType::Wood), 0);
		ExpectMode(*this, TEXT("Placing: the mode is unchanged"), R.Placement->GetMode(), EBuildMode::Placing);
		R.Placement->HandleCancel();

		R.Placement->PointAt(50.0, 50.0);
		R.Placement->HandleDemolish();
		TestFalse(TEXT("the hovered untouched building is demolished"), IsValid(Untouched));
		TestTrue(TEXT("the others are untouched by it"), IsValid(Touched) && IsValid(Bystander));
		TestEqual(TEXT("untouched: the whole cost (2 wood) is refunded"), R.Base.Owned(EResourceType::Wood), 2);
		ExpectRefusal(*this, TEXT("its cell is free again"), EBuildRefusal::None, R.Base.Buildings->CanPlace(Wall(), At(50.0, 50.0)));

		R.Placement->PointAt(150.0, 50.0);
		R.Placement->HandleDemolish();
		TestFalse(TEXT("the hovered touched building is demolished"), IsValid(Touched));
		TestTrue(TEXT("the bystander is still there"), IsValid(Bystander));
		TestEqual(TEXT("touched: nothing refunded"), R.Base.Owned(EResourceType::Wood), 2);
		TestEqual(TEXT("one building left"), CountReal(R.World), 1);
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// Pass 14d: pose on the terrain
	// ------------------------------------------------------------------------------------------------------------------------------

	// The floor is raised to Z 300 (above the top of the zone box, whatever its height): the plane of the zone box would be crossed by this ray at
	// X 450 (plane Z 0) or 350 (plane Z 200) or 550, never at 250.
	// Mutation (critical): the pose is read where the ray crosses the plane of the zone box (the old behaviour, or a fallback that wins over the
	//           terrain) -> the cell is not (250, 50), red; the Z of the pose is the one of the plane or 0 -> the Z lines are red; the ray is
	//           ignored when it is oblique (only a vertical one works) -> no ghost, red.
	It("Ground: an oblique ray picks the cell under its impact on the terrain, not the one where it crosses the zone plane", [this]()
	{
		if (!R.Open(*this, true)) { return; }
		if (!R.Base.Give(*this, EResourceType::Wood, 2)) { return; }
		R.Base.Ground->SetTop(0, 300.0);
		TestTrue(TEXT("harness: SelectEntry(Wall)"), R.Placement->SelectEntry(Wall()));
		// 45 degrees, from (-450, 50, 1000): it reaches Z 300 at X = -450 + 700 = 250.
		R.Placement->PointAlong(FVector(-450.0, 50.0, 1000.0), FVector(1.0, 0.0, -1.0));
		R.Tick();
		ABuilding* Ghost = FindGhost(R.World);
		if (!TestNotNull(TEXT("the ghost exists"), Ghost)) { return; }
		ExpectXY(*this, TEXT("the ghost is on the cell under the impact"), Ghost, 250.0, 50.0);
		ExpectGroundHeight(*this, TEXT("the ghost stands on the terrain (Z 300)"), Ghost->GetActorLocation().Z, 300.0, 0.5);

		R.Placement->HandleConfirm();
		ABuilding* Built = FindRealAt(R.World, 250.0, 50.0);
		if (!TestNotNull(TEXT("the building is on the cell under the impact"), Built)) { return; }
		ExpectGroundHeight(*this, TEXT("the building stands on the terrain (Z 300)"), Built->GetActorLocation().Z, 300.0, 0.5);
		TestNull(TEXT("and not on the cell of the zone plane"), FindRealAt(R.World, 350.0, 50.0));
	});

	// Mutation (critical): the cursor trace stops on the buildings -> the ghost over the building is at its roof (Z 150), red; it stops on the
	//           pawns -> the ghost over the pawn is at its head (Z 88), red.
	It("Ground: a building or a pawn under the cursor does not lift the ghost, the ray goes through to the terrain", [this]()
	{
		if (!R.Open(*this, true)) { return; }
		ABuilding* Building = SpawnBuilding(R.World, Wall(), FVector(50.0, 50.0, 0.0));
		if (!TestNotNull(TEXT("harness: building spawned"), Building) || !GiveBuildingBody(*this, Building)) { return; }
		Building->SetActorScale3D(FVector(3.0, 3.0, 3.0)); // roof at Z 150
		ATestBuildingPawn* Pawn = R.World->SpawnActor<ATestBuildingPawn>(ATestBuildingPawn::StaticClass(), FTransform(FVector(250.0, -50.0, 0.0)));
		if (!TestNotNull(TEXT("harness: pawn spawned"), Pawn)) { return; }
		Pawn->Capsule->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block); // head at Z 88, seen by a Visibility trace
		TestTrue(TEXT("harness: SelectEntry(Wall)"), R.Placement->SelectEntry(Wall()));

		R.Placement->PointAt(50.0, 50.0);
		R.Tick();
		ABuilding* Ghost = FindGhost(R.World);
		if (!TestNotNull(TEXT("the ghost exists over the building"), Ghost)) { return; }
		ExpectXY(*this, TEXT("over the building: the cell"), Ghost, 50.0, 50.0);
		ExpectGroundHeight(*this, TEXT("over the building: the ghost is at the terrain, not on the roof"), Ghost->GetActorLocation().Z, 0.0);

		R.Placement->PointAt(250.0, -50.0);
		R.Tick();
		Ghost = FindGhost(R.World);
		if (!TestNotNull(TEXT("the ghost exists over the pawn"), Ghost)) { return; }
		ExpectXY(*this, TEXT("over the pawn: the cell"), Ghost, 250.0, -50.0);
		ExpectGroundHeight(*this, TEXT("over the pawn: the ghost is at the terrain, not on the head"), Ghost->GetActorLocation().Z, 0.0);
	});

	// A 2x1 at (100, 50): its corners are at X 0 and 200, its centre at X 100. The ledge (30 uu, under the 40 uu limit) starts at X 130.
	// Mutation (critical): the Z is the one of the cursor impact or of the centre (0) -> the first Z line is red (and the building Z); it is the
	//           mean or the minimum of the corners -> red; the ghost is tilted to the slope (pitch or roll) -> the rotation line is red; the corners
	//           are taken on the unturned footprint after a quarter turn -> the turned ghost is at 30 instead of 0, red; the ghost is red on a ledge
	//           of 30 (a spread under the limit) -> the overlay line is red.
	It("Ground: on a ledge the ghost and the building stand on the highest corner, level, and a turned footprint measures its own corners", [this]()
	{
		if (!R.Open(*this, true)) { return; }
		if (!R.Base.Give(*this, EResourceType::Wood, 2)) { return; }
		R.Base.Ground->AddBand(130.0, 5000.0, 30.0);
		TestTrue(TEXT("harness: SelectEntry(Wide)"), R.Placement->SelectEntry(Wide()));

		R.Placement->PointAt(90.0, 40.0); // on the floor (X < 130), snapped to the pose (100, 50)
		R.Tick();
		ABuilding* Ghost = FindGhost(R.World);
		if (!TestNotNull(TEXT("the ghost exists"), Ghost)) { return; }
		ExpectXY(*this, TEXT("the ghost is on the snapped pose"), Ghost, 100.0, 50.0);
		ExpectGroundHeight(*this, TEXT("the ghost is at the highest corner (30), not under the cursor (0)"), Ghost->GetActorLocation().Z, 30.0);
		const FRotator GhostRotation = Ghost->GetActorRotation();
		TestTrue(*FString::Printf(TEXT("the ghost has no pitch and no roll (got %s)"), *GhostRotation.ToString()),
			FMath::IsNearlyZero(GhostRotation.Pitch, 0.01) && FMath::IsNearlyZero(GhostRotation.Roll, 0.01));
		TestTrue(TEXT("a spread of 30 is under the limit: the ghost is green"), OverlayOf(Ghost) == R.Valid.Get());

		R.Placement->HandleConfirm();
		ABuilding* Built = FindRealAt(R.World, 100.0, 50.0);
		if (!TestNotNull(TEXT("the building is placed"), Built)) { return; }
		ExpectGroundHeight(*this, TEXT("the building is at the highest corner"), Built->GetActorLocation().Z, 30.0);
		const FRotator BuiltRotation = Built->GetActorRotation();
		TestTrue(*FString::Printf(TEXT("the building has no pitch and no roll (got %s)"), *BuiltRotation.ToString()),
			FMath::IsNearlyZero(BuiltRotation.Pitch, 0.01) && FMath::IsNearlyZero(BuiltRotation.Roll, 0.01));

		// A quarter turn: the 1x2 at (50, 0) stands on X 0..100, away from the ledge.
		R.Placement->HandleRotate();
		R.Tick();
		Ghost = FindGhost(R.World);
		if (!TestNotNull(TEXT("the turned ghost exists"), Ghost)) { return; }
		ExpectYaw(*this, TEXT("the ghost is turned"), Ghost, 90.0);
		ExpectGroundHeight(*this, TEXT("the turned footprint (1x2) does not reach the ledge: the ghost is on the floor"), Ghost->GetActorLocation().Z, 0.0);
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// Pass 14d: the moved building is tinted
	// ------------------------------------------------------------------------------------------------------------------------------

	// Mutation (critical): the overlay is never put (or put on the ghost instead of the picked building) -> the first lines are red; it is put on
	//           every building -> the bystander line is red; it is not removed by the drop, by the right click or by Deactivate -> the matching "no
	//           overlay" line is red; the ghost wears it too -> the ghost line is red.
	It("Moving: the picked building wears MovingMaterial (the ghost and the others do not) until it is dropped, cancelled or the view closes", [this]()
	{
		if (!R.Open(*this, true)) { return; }
		ABuilding* Picked = SpawnBuilding(R.World, Wall(), FVector(50.0, 50.0, 0.0));
		ABuilding* Bystander = SpawnBuilding(R.World, Wall(), FVector(250.0, 50.0, 0.0));
		if (!TestTrue(TEXT("harness: two buildings"), Picked != nullptr && Bystander != nullptr)) { return; }
		if (!GiveBuildingBody(*this, Picked) || !GiveBuildingBody(*this, Bystander)) { return; }
		TestNull(TEXT("no overlay before the pick"), OverlayOf(Picked));

		const auto Pick = [this](double X, double Y)
		{
			R.Placement->PointAt(X, Y);
			R.Placement->HandleConfirm();
		};

		Pick(50.0, 50.0);
		if (!TestTrue(TEXT("harness: the building is picked (Placing)"), R.Placement->GetMode() == EBuildMode::Placing)) { return; }
		R.Placement->PointAt(450.0, 350.0);
		R.Tick();
		TestTrue(TEXT("the picked building wears the moving material"), OverlayOf(Picked) == R.Moving.Get());
		TestNull(TEXT("the other building does not"), OverlayOf(Bystander));
		ABuilding* Ghost = FindGhost(R.World);
		if (!TestNotNull(TEXT("the ghost exists"), Ghost)) { return; }
		TestTrue(TEXT("the ghost keeps its valid / invalid overlay, not the moving one"), OverlayOf(Ghost) != R.Moving.Get() && OverlayOf(Ghost) != nullptr);

		R.Placement->HandleConfirm(); // dropped on (450, 350)
		ExpectXY(*this, TEXT("harness: the building was moved"), Picked, 450.0, 350.0);
		TestNull(TEXT("after the drop: no overlay"), OverlayOf(Picked));
		TestNull(TEXT("after the drop: the other building is still plain"), OverlayOf(Bystander));

		R.Placement->HandleCancel(); // in case the drop left the component in Placing (stay mode)
		Pick(450.0, 350.0);
		if (!TestTrue(TEXT("harness: picked again"), R.Placement->GetMode() == EBuildMode::Placing)) { return; }
		TestTrue(TEXT("picked again: the overlay is back"), OverlayOf(Picked) == R.Moving.Get());
		R.Placement->HandleCancel();
		TestNull(TEXT("after the right click: no overlay"), OverlayOf(Picked));
		ExpectXY(*this, TEXT("after the right click the building has not moved"), Picked, 450.0, 350.0);

		Pick(450.0, 350.0);
		if (!TestTrue(TEXT("harness: picked a third time"), R.Placement->GetMode() == EBuildMode::Placing)) { return; }
		TestTrue(TEXT("picked a third time: the overlay is back"), OverlayOf(Picked) == R.Moving.Get());
		R.Placement->Deactivate();
		TestNull(TEXT("after Deactivate (the view closes): no overlay"), OverlayOf(Picked));
		TestNull(TEXT("the other building was never tinted"), OverlayOf(Bystander));
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// Pass 14d: the refusal of the ghost
	// ------------------------------------------------------------------------------------------------------------------------------

	// One walk over the five refusals. Terrain: floor + a path along X at Y 349 (locks the cells with Y >= 50), a wall on (250,-250), a pawn on
	// (-350,-50), a ledge of 100 uu under the east corners of the pose (-150,-250). The cursor passes cells of the same refusal (no event) and of
	// another (one event).
	// Mutation (critical): the refusal is not memorised (None everywhere) or is the one of the click instead of the ghost -> the getter lines are
	//           red; the event is sent at every tick -> the sequence has repeats, red; it is sent at every cell change -> the (250, 50) step
	//           adds an event, red; it is not sent when the new refusal differs only by the first change (None -> OnLockedPath) -> red;
	//           TooSteep is reported as another refusal, or the ghost stays green on it -> the last lines are red.
	It("GhostRefusal: the last refusal of the ghost follows each case and OnGhostRefusalChanged fires once per change, never when it stays the same", [this]()
	{
		if (!R.Open(*this, true)) { return; }
		TStrongObjectPtr<UTestGhostRefusalListener> Heard(NewObject<UTestGhostRefusalListener>(GetTransientPackage()));
		R.Placement->OnGhostRefusalChanged.AddDynamic(Heard.Get(), &UTestGhostRefusalListener::HandleGhostRefusal);
		AEnemyPathSpline* Path = EnemyTest::SpawnSpline(R.World, FVector(-2000.0, 349.0, 0.0), FVector(1.0, 0.0, 0.0), 4000.0);
		ABuilding* Wall250 = SpawnBuilding(R.World, Wall(), FVector(250.0, -250.0, 0.0));
		ATestBuildingPawn* Pawn = R.World->SpawnActor<ATestBuildingPawn>(ATestBuildingPawn::StaticClass(), FTransform(FVector(-350.0, -50.0, 0.0)));
		if (!TestTrue(TEXT("harness: path, building and pawn spawned"), Path != nullptr && Wall250 != nullptr && Pawn != nullptr)) { return; }
		RaiseEastOf(R.Base.Ground, -150.0, 100.0);
		TestTrue(TEXT("harness: SelectEntry(Wall)"), R.Placement->SelectEntry(Wall()));
		ExpectRefusal(*this, TEXT("before any cursor"), EBuildRefusal::None, R.Placement->GetGhostRefusal());

		struct FStep
		{
			const TCHAR* Label;
			double X;
			double Y;
			EBuildRefusal Expected;
			int32 EventsAfter;
		};
		const FStep Steps[] = {
			{ TEXT("free cell"), 50.0, -50.0, EBuildRefusal::None, 0 },
			{ TEXT("locked path"), 50.0, 50.0, EBuildRefusal::OnLockedPath, 1 },
			{ TEXT("same cell, one more tick"), 50.0, 50.0, EBuildRefusal::OnLockedPath, 1 },
			{ TEXT("another locked cell"), 250.0, 50.0, EBuildRefusal::OnLockedPath, 1 },
			{ TEXT("occupied"), 250.0, -250.0, EBuildRefusal::Occupied, 2 },
			{ TEXT("out of the zone"), 900.0, -50.0, EBuildRefusal::OutOfZone, 3 },
			{ TEXT("pawn"), -350.0, -50.0, EBuildRefusal::BlockedByActor, 4 },
			{ TEXT("too steep"), -150.0, -250.0, EBuildRefusal::TooSteep, 5 },
			{ TEXT("free cell again"), 50.0, -50.0, EBuildRefusal::None, 6 },
		};
		for (const FStep& Step : Steps)
		{
			R.Placement->PointAt(Step.X, Step.Y);
			R.Tick(2);
			ExpectRefusal(*this, Step.Label, Step.Expected, R.Placement->GetGhostRefusal());
			TestEqual(*FString::Printf(TEXT("%s: events heard so far"), Step.Label), Heard->Refusals.Num(), Step.EventsAfter);
		}

		const TArray<EBuildRefusal> Expected = { EBuildRefusal::OnLockedPath, EBuildRefusal::Occupied, EBuildRefusal::OutOfZone,
			EBuildRefusal::BlockedByActor, EBuildRefusal::TooSteep, EBuildRefusal::None };
		TestTrue(TEXT("the events carry the new refusal, in order"), Heard->Refusals == Expected);
		ABuilding* Ghost = FindGhost(R.World);
		if (!TestNotNull(TEXT("the ghost exists"), Ghost)) { return; }
		TestTrue(TEXT("back on a free cell: the ghost is green"), OverlayOf(Ghost) == R.Valid.Get());
		R.Placement->PointAt(-150.0, -250.0);
		R.Tick();
		TestTrue(TEXT("on the steep cell: the ghost is red"), OverlayOf(FindGhost(R.World)) == R.Invalid.Get());
	});

	// "GetGhostRefusal cache NotEnoughResources (jamais renvoye par CanPlace)": a free cell with no stock is not a refusal of the ghost.
	// Mutation: the component reports NotEnoughResources when the cost is not owned (the ghost is geometric only) -> the getter line and the event
	//           line are red.
	It("GhostRefusal: missing resources on a free cell are not a ghost refusal (None, no event)", [this]()
	{
		if (!R.Open(*this, true)) { return; }
		TStrongObjectPtr<UTestGhostRefusalListener> Heard(NewObject<UTestGhostRefusalListener>(GetTransientPackage()));
		R.Placement->OnGhostRefusalChanged.AddDynamic(Heard.Get(), &UTestGhostRefusalListener::HandleGhostRefusal);
		if (!TestEqual(TEXT("harness: the player owns no wood"), R.Base.Owned(EResourceType::Wood), 0)) { return; }
		TestTrue(TEXT("harness: SelectEntry(Lumber)"), R.Placement->SelectEntry(Lumber()));
		R.Placement->PointAt(50.0, 50.0);
		R.Tick(2);
		ExpectRefusal(*this, TEXT("free cell, no stock"), EBuildRefusal::None, R.Placement->GetGhostRefusal());
		R.Placement->HandleConfirm(); // refused for the stock
		R.Tick();
		ExpectRefusal(*this, TEXT("after the refused click"), EBuildRefusal::None, R.Placement->GetGhostRefusal());
		TestEqual(TEXT("no event heard"), Heard->Refusals.Num(), 0);
	});

	// A ray that meets nothing: no ground under the cursor. No fallback on the plane of the zone box (decision of the owner at stop 1).
	// Control first: with a floor the same cursor shows the ghost (so IsHidden can tell the two apart), here on an OutOfZone cell.
	// Mutation (critical): a fallback on the plane of ZoneBox places the ghost when the ray meets nothing -> the ghost is visible, red;
	//           the refusal is not reset when the ghost is hidden -> the None line is red; the ghost is never shown (control) -> red.
	It("Ground: a ray that meets nothing hides the ghost, with no fallback on the zone plane, and the refusal goes back to None", [this]()
	{
		if (!R.Open(*this, true)) { return; }
		TestTrue(TEXT("harness: SelectEntry(Wall)"), R.Placement->SelectEntry(Wall()));
		R.Placement->PointAt(900.0, 50.0); // out of the zone: a refusal to be cleared
		R.Tick(2);
		ABuilding* Ghost = FindGhost(R.World);
		if (!TestNotNull(TEXT("control: the ghost exists over a floor"), Ghost)) { return; }
		TestFalse(TEXT("control: the ghost is shown over a floor"), Ghost->IsHidden());
		ExpectRefusal(*this, TEXT("control: out of the zone"), EBuildRefusal::OutOfZone, R.Placement->GetGhostRefusal());

		R.Base.Ground->SetEnabled(0, false);
		for (const double X : { 900.0, 50.0 }) // outside the zone, then right above it (where the zone plane is)
		{
			R.Placement->PointAt(X, 50.0);
			R.Tick(2);
			Ghost = FindGhost(R.World);
			TestTrue(*FString::Printf(TEXT("no ground under the cursor at X %.0f: the ghost is hidden (or gone)"), X), Ghost == nullptr || Ghost->IsHidden());
			ExpectRefusal(*this, FString::Printf(TEXT("no ground at X %.0f"), X), EBuildRefusal::None, R.Placement->GetGhostRefusal());
		}
		R.Placement->HandleConfirm();
		TestEqual(TEXT("a click with no ground places nothing"), CountReal(R.World), 0);

		R.Base.Ground->SetEnabled(0, true);
		R.Placement->PointAt(50.0, 50.0);
		R.Tick(2);
		Ghost = FindGhost(R.World);
		if (!TestNotNull(TEXT("the ground is back: the ghost exists"), Ghost)) { return; }
		TestFalse(TEXT("the ground is back: the ghost is shown again"), Ghost->IsHidden());
	});

	// Spec 5 / review: the mode must already be Placing when the refusal is announced (a widget reads GetMode in its callback).
	// Mutation (critical): the refusal is announced from the first UpdateGhost, before SetMode(Placing) -> the mode read in the callback is
	//           Browsing, red; the refusal is not announced at selection when the cursor is already on a refusal -> no event, red.
	It("GhostRefusal: when the cursor is already on a refusal at selection, the event arrives with the mode already Placing", [this]()
	{
		if (!R.Open(*this, true)) { return; }
		TStrongObjectPtr<UTestRefusalModeListener> Heard(NewObject<UTestRefusalModeListener>(GetTransientPackage()));
		Heard->Placement = R.Placement;
		R.Placement->OnGhostRefusalChanged.AddDynamic(Heard.Get(), &UTestRefusalModeListener::HandleGhostRefusal);
		R.Placement->PointAt(900.0, 50.0); // out of the zone, before any selection
		TestTrue(TEXT("harness: SelectEntry(Wall)"), R.Placement->SelectEntry(Wall()));
		R.Tick(2);
		if (!TestTrue(TEXT("one OutOfZone event"), Heard->Refusals.Num() == 1 && Heard->Refusals[0] == EBuildRefusal::OutOfZone)) { return; }
		ExpectMode(*this, TEXT("mode read inside the callback"), Heard->ModesAtCall[0], EBuildMode::Placing);
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
