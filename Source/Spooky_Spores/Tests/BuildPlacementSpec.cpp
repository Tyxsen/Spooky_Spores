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

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/BuildingTestHelpers.h"
#include "Tests/AutomationCommon.h"
#include "Components/MeshComponent.h"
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
			Component->RegisterComponent();
			return Component;
		}

		void Close()
		{
			Listener.Reset();
			Valid.Reset();
			Invalid.Reset();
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
}

#endif // WITH_DEV_AUTOMATION_TESTS
