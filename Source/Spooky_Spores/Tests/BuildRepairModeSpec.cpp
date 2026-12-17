// Automation Specs for the repair MODE of the construction (pass 14c of docs/specs/construction-bar.md, removed at merge): the Repairing state of
// UBuildPlacementComponent, the health tint of ABuilding (SetHealthTint) and the repair button / tooltip event of UBuildBarWidget.
// Written from the spec and the public headers only: no .cpp of Building/, UI/BuildBarWidget or the player controller was read.
// The repair RULES (RepairCost, TryRepair, GetRepairView) are covered by BuildingRepairSpec; the controller routing by ManagementViewSpec.
//
// Criteria covered ("Mode reparation" and the cases limites): the button switches the mode and choosing a slot leaves it; from Placing the
// placement is cancelled without spending; buildings are tinted by their health (every real building, follows the damage, removed on every
// exit, never on a ghost); the hovered building is announced with its repair view (the 40 % figures of the spec included); a left click repairs
// (bar + inventory spent, full health, bTouched kept, never moved, never Placing), refuses without spending when the stock is short, does
// nothing on an intact building; right click goes back to Browsing; demolish is off.
//
// Harness: same as BuildPlacementSpec (plain test world, real subsystems, UTestBuildPlacementComponent with its own cursor ray). The overlay
// material of the tests is a bare transient UMaterial: the building makes a MID of it and sets the scalar "HealthRatio" as an override, which is
// what is read back (a harness check proves that the read-back works on such a material, so a failure is not the material's).
// Health: DamageDownTo(Building, R) damages by (1 - R) of the MAXIMUM, not of the current health: a second call adds damage.
//
// Not covered here (and why): the look of the tint and of the tooltip, the legend, the gradient (Blueprint / material: human test in PIE); that
// the hovered tooltip is REFRESHED after a repair while the cursor stays on the same building (the spec does not say it: see the report);
// the real controller wiring of the button (WBP_BuildBar: editor-verifier); HealthOverlayMaterial unset (the spec does not say what happens).
// Every test lists its mutation: the change of behaviour that must turn it red.

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/BuildingTestHelpers.h"
#include "Tests/AutomationCommon.h"
#include "Components/MeshComponent.h"
#include "GameFramework/Actor.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UI/PlayerUIWidget.h"
#include "UI/UIWidgetEntry.h"

namespace RepairModeTest
{
	constexpr float StepSeconds = 0.05f;

	// The overlay actually shown by the mesh of the building (nullptr = none).
	inline UMaterialInterface* OverlayOf(ABuilding* Building)
	{
		UMeshComponent* Mesh = Building != nullptr ? Building->FindComponentByClass<UMeshComponent>() : nullptr;
		return Mesh != nullptr ? Mesh->GetOverlayMaterial() : nullptr;
	}

	inline UMaterialInstanceDynamic* TintOf(ABuilding* Building)
	{
		return Cast<UMaterialInstanceDynamic>(OverlayOf(Building));
	}

	// The overlay is a MID of Parent whose scalar "HealthRatio" is Ratio (a ratio 0..1: 1 = full health).
	inline void ExpectTint(FAutomationTestBase& Test, const FString& What, ABuilding* Building, const UMaterialInterface* Parent, float Ratio)
	{
		UMaterialInstanceDynamic* Tint = TintOf(Building);
		if (!Test.TestNotNull(*FString::Printf(TEXT("%s: the overlay is a dynamic material instance"), *What), Tint))
		{
			return;
		}
		Test.TestTrue(*FString::Printf(TEXT("%s: the instance is made from the HealthOverlayMaterial"), *What), Tint->Parent.Get() == Parent);
		const float Value = Tint->K2_GetScalarParameterValue(FName(TEXT("HealthRatio")));
		Test.TestTrue(*FString::Printf(TEXT("%s: HealthRatio expected %.2f, got %.3f"), *What, Ratio, Value), FMath::IsNearlyEqual(Value, Ratio, 0.01f));
	}

	inline void ExpectNoTint(FAutomationTestBase& Test, const FString& What, ABuilding* Building)
	{
		Test.TestTrue(*FString::Printf(TEXT("%s: no overlay"), *What), OverlayOf(Building) == nullptr);
	}

	// Additional damage of this fraction of the MAXIMUM health.
	inline void LoseFraction(ABuilding* Building, float Fraction)
	{
		BuildingTest::DamageDownTo(Building, 1.0f - Fraction);
	}

	inline void ExpectXY(FAutomationTestBase& Test, const FString& What, const AActor* Actor, double X, double Y)
	{
		const FVector Location = Actor->GetActorLocation();
		Test.TestTrue(FString::Printf(TEXT("%s: expected (%.0f, %.0f), got (%.1f, %.1f)"), *What, X, Y, Location.X, Location.Y),
			FMath::Abs(Location.X - X) < 1.0 && FMath::Abs(Location.Y - Y) < 1.0);
	}

	// A real building with a body that a Visibility trace finds (the repair click and the hover find it by cursor), at (X, Y).
	inline ABuilding* SpawnSolid(FAutomationTestBase& Test, UWorld* World, FName Id, double X, double Y)
	{
		ABuilding* Building = BuildingTest::SpawnBuilding(World, Id, FVector(X, Y, 0.0));
		if (!Test.TestNotNull(TEXT("harness: building spawned"), Building) || !BuildingTest::GiveBuildingBody(Test, Building))
		{
			return nullptr;
		}
		return Building;
	}

	struct FRepairRig
	{
		TUniquePtr<FTestWorldWrapper> Wrapper;
		UWorld* World = nullptr;
		BuildingTest::FRig Base;
		AActor* Owner = nullptr;
		UTestBuildPlacementComponent* Placement = nullptr;
		TStrongObjectPtr<UTestBuildModeListener> Modes;
		TStrongObjectPtr<UTestRepairHoverListener> Hover;
		TStrongObjectPtr<UMaterial> Valid;
		TStrongObjectPtr<UMaterial> Invalid;
		TStrongObjectPtr<UMaterial> Health;

		bool Open(FAutomationTestBase& Test, bool bActivate = true)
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
			Health.Reset(NewObject<UMaterial>(GetTransientPackage()));

			// Harness check: a MID of this bare material gives back the scalar override it was given.
			TStrongObjectPtr<UMaterialInstanceDynamic> Probe(UMaterialInstanceDynamic::Create(Health.Get(), GetTransientPackage()));
			if (!Test.TestNotNull(TEXT("harness: a MID of the test material can be created"), Probe.Get()))
			{
				return false;
			}
			Probe->SetScalarParameterValue(FName(TEXT("HealthRatio")), 0.25f);
			if (!Test.TestTrue(TEXT("harness: the HealthRatio override of a MID of the test material reads back"),
					FMath::IsNearlyEqual(Probe->K2_GetScalarParameterValue(FName(TEXT("HealthRatio"))), 0.25f, 0.001f)))
			{
				return false;
			}

			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			Owner = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, Params);
			if (!Test.TestNotNull(TEXT("harness: the owner actor of the component spawned"), Owner))
			{
				return false;
			}
			Placement = NewObject<UTestBuildPlacementComponent>(Owner);
			Placement->SetUp(Base.Catalog.Get(), true, Valid.Get(), Invalid.Get());
			Placement->SetHealthOverlay(Health.Get());
			Placement->RegisterComponent();
			Modes.Reset(NewObject<UTestBuildModeListener>(GetTransientPackage()));
			Hover.Reset(NewObject<UTestRepairHoverListener>(GetTransientPackage()));
			Placement->OnModeChanged.AddDynamic(Modes.Get(), &UTestBuildModeListener::HandleModeChanged);
			Placement->OnRepairHoverChanged.AddDynamic(Hover.Get(), &UTestRepairHoverListener::HandleRepairHover);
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

		void Close()
		{
			Modes.Reset();
			Hover.Reset();
			Valid.Reset();
			Invalid.Reset();
			Health.Reset();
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
			return Modes->Modes.Num() > 0 ? Modes->Modes.Last() : EBuildMode::Browsing;
		}
	};
}

BEGIN_DEFINE_SPEC(FBuildRepairModeSpec, "SpookySpores.Building.RepairMode",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

	RepairModeTest::FRepairRig R;

END_DEFINE_SPEC(FBuildRepairModeSpec)

void FBuildRepairModeSpec::Define()
{
	using namespace BuildingTest;
	using namespace RepairModeTest;

	BeforeEach([this]()
	{
		R.Close();
	});

	AfterEach([this]()
	{
		R.Close();
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// Entering and leaving the mode
	// ------------------------------------------------------------------------------------------------------------------------------

	// Mutation: the button does nothing, or only ever goes one way (true and false both give Repairing, or Browsing) -> the Repairing / Browsing
	//           lines are red; an inactive component (view closed) honours the button -> the first lines are red; the change is not announced (the
	//           bar and the legend never switch) -> the event lines are red; SetRepairMode(false) in Browsing enters Repairing -> red.
	It("Button: SetRepairMode switches Browsing and Repairing both ways, announces the change, and an inactive component ignores it", [this]()
	{
		if (!R.Open(*this, false)) { return; }
		R.Placement->SetRepairMode(true);
		ExpectMode(*this, TEXT("view closed (inactive component)"), R.Placement->GetMode(), EBuildMode::Browsing);
		TestEqual(TEXT("view closed: no mode announced"), R.Modes->Modes.Num(), 0);

		R.Placement->Activate();
		R.Placement->SetRepairMode(false);
		ExpectMode(*this, TEXT("false while browsing changes nothing"), R.Placement->GetMode(), EBuildMode::Browsing);

		int32 Heard = R.Modes->Modes.Num();
		R.Placement->SetRepairMode(true);
		ExpectMode(*this, TEXT("the button on"), R.Placement->GetMode(), EBuildMode::Repairing);
		TestEqual(TEXT("one mode event for the change"), R.Modes->Modes.Num(), Heard + 1);
		ExpectMode(*this, TEXT("the event says Repairing"), R.LastHeardMode(), EBuildMode::Repairing);
		TestTrue(TEXT("no entry is selected while repairing"), R.Placement->GetSelectedId() == NAME_None);

		Heard = R.Modes->Modes.Num();
		R.Placement->SetRepairMode(false);
		ExpectMode(*this, TEXT("the button off"), R.Placement->GetMode(), EBuildMode::Browsing);
		TestEqual(TEXT("one mode event for the change back"), R.Modes->Modes.Num(), Heard + 1);
		ExpectMode(*this, TEXT("the event says Browsing"), R.LastHeardMode(), EBuildMode::Browsing);
	});

	// "Depuis Placing annule d'abord la pose et detruit l'apercu" without spending, for a new building AND for a building being moved.
	// Mutation (critical): the placement is not cancelled (the ghost stays, the mode stays Placing) -> the mode / ghost lines are red; the
	//           pending placement is validated by the switch (a building is built and paid) -> the wood / CountReal lines are red; a moved
	//           building is destroyed, left unregistered or dropped on the ghost by the switch -> the move lines are red; the repair click
	//           falls back to the placement of the old selection -> the building / wood lines after the click are red.
	It("From Placing: the repair button cancels the placement (ghost gone, nothing built or spent), also when a building was being moved", [this]()
	{
		if (!R.Open(*this)) { return; }
		if (!R.Base.Give(*this, EResourceType::Wood, 5)) { return; }
		TestTrue(TEXT("harness: SelectEntry(Wall)"), R.Placement->SelectEntry(Wall()));
		R.Placement->PointAt(50.0, 50.0);
		R.Tick();
		if (!TestEqual(TEXT("harness: one ghost while placing"), CountGhosts(R.World), 1)) { return; }

		R.Placement->SetRepairMode(true);
		ExpectMode(*this, TEXT("after the button"), R.Placement->GetMode(), EBuildMode::Repairing);
		ExpectMode(*this, TEXT("last announced mode"), R.LastHeardMode(), EBuildMode::Repairing);
		TestEqual(TEXT("the ghost is destroyed"), CountGhosts(R.World), 0);
		TestTrue(TEXT("the selection is cleared"), R.Placement->GetSelectedId() == NAME_None);
		TestEqual(TEXT("nothing built"), CountReal(R.World), 0);
		TestEqual(TEXT("nothing spent"), R.Base.Owned(EResourceType::Wood), 5);
		R.Placement->HandleConfirm(); // a click on bare ground, repairing: must not place the old selection
		TestEqual(TEXT("a click while repairing places nothing"), CountReal(R.World), 0);
		TestEqual(TEXT("and spends nothing"), R.Base.Owned(EResourceType::Wood), 5);
		R.Tick();
		TestEqual(TEXT("a tick while repairing creates no ghost"), CountGhosts(R.World), 0);

		// A building being moved.
		R.Placement->SetRepairMode(false);
		ABuilding* Building = SpawnSolid(*this, R.World, Wall(), 250.0, 150.0);
		if (Building == nullptr) { return; }
		R.Placement->PointAt(250.0, 150.0);
		R.Placement->HandleConfirm();
		if (!TestTrue(TEXT("harness: a click on the building picks it up (Placing)"), R.Placement->GetMode() == EBuildMode::Placing)) { return; }
		R.Placement->PointAt(450.0, 350.0);
		R.Tick();
		R.Placement->SetRepairMode(true);
		ExpectMode(*this, TEXT("moving then the button"), R.Placement->GetMode(), EBuildMode::Repairing);
		TestEqual(TEXT("the move ghost is destroyed"), CountGhosts(R.World), 0);
		TestTrue(TEXT("the building is still alive"), IsValid(Building));
		ExpectXY(*this, TEXT("the moved building stays in place"), Building, 250.0, 150.0);
		TestTrue(TEXT("its cell is still occupied"), R.Base.Buildings->CanPlace(Wall(), At(250.0, 150.0)) == EBuildRefusal::Occupied);
		R.Placement->HandleConfirm(); // the cursor is on bare ground at (450, 350)
		ExpectXY(*this, TEXT("a click while repairing does not drop it on the old ghost place"), Building, 250.0, 150.0);
		TestEqual(TEXT("still one building"), CountReal(R.World), 1);
		TestEqual(TEXT("nothing spent by the whole sequence"), R.Base.Owned(EResourceType::Wood), 5);
	});

	// "Choisir un slot le quitte; un id inconnu laisse le mode inchange".
	// Mutation (critical): SelectEntry is refused (or ignored) in Repairing -> the Placing lines are red; the mode becomes Placing but the tints stay
	//           -> the "tint removed" line is red; an unknown id leaves the mode (back to Browsing) or removes the tints -> the Repairing / tint
	//           lines after the unknown id are red.
	It("SelectEntry leaves the repair mode (tints removed, Placing), an unknown id leaves it unchanged", [this]()
	{
		// The unknown id may log a Warning (the spec fixes none).
		AddExpectedMessage(TEXT(".*"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
		if (!R.Open(*this)) { return; }
		ABuilding* Building = SpawnBuilding(R.World, Mixed(), FVector(150.0, 50.0, 0.0));
		if (!TestNotNull(TEXT("harness: building spawned"), Building)) { return; }
		DamageDownTo(Building, 0.5f);
		R.Placement->SetRepairMode(true);
		if (!TestTrue(TEXT("harness: the building is tinted while repairing"), OverlayOf(Building) != nullptr)) { return; }

		TestFalse(TEXT("an unknown id is refused"), R.Placement->SelectEntry(FName(TEXT("Nope"))));
		ExpectMode(*this, TEXT("after the unknown id"), R.Placement->GetMode(), EBuildMode::Repairing);
		TestTrue(TEXT("after the unknown id the building is still tinted"), OverlayOf(Building) != nullptr);

		TestTrue(TEXT("SelectEntry(Wall) from Repairing"), R.Placement->SelectEntry(Wall()));
		ExpectMode(*this, TEXT("after SelectEntry"), R.Placement->GetMode(), EBuildMode::Placing);
		TestTrue(TEXT("the selected id is Wall"), R.Placement->GetSelectedId() == Wall());
		TestEqual(TEXT("one ghost"), CountGhosts(R.World), 1);
		ExpectMode(*this, TEXT("last announced mode"), R.LastHeardMode(), EBuildMode::Placing);
		ExpectNoTint(*this, TEXT("Placing: the building is no longer tinted"), Building);

		R.Placement->HandleCancel();
		ExpectMode(*this, TEXT("right click in Placing goes to Browsing, not back to Repairing"), R.Placement->GetMode(), EBuildMode::Browsing);
	});

	// "Clic droit en Repairing: retour Browsing".
	// Mutation: the right click does nothing in Repairing (the mode or the tints stay) -> red; it goes to Placing or leaves a hover tooltip shown
	//           -> the hover line is red; the event is not sent -> the heard-mode line is red; a right click in Browsing announces a change -> last line.
	It("Right click while repairing goes back to Browsing: tints and tooltip removed", [this]()
	{
		if (!R.Open(*this)) { return; }
		ABuilding* Building = SpawnSolid(*this, R.World, Mixed(), 50.0, 50.0);
		if (Building == nullptr) { return; }
		DamageDownTo(Building, 0.5f);
		R.Placement->SetRepairMode(true);
		R.Placement->PointAt(50.0, 50.0);
		R.Tick();
		if (!TestTrue(TEXT("harness: the tooltip is shown (hover announced)"), R.Hover->Shown.Num() > 0 && R.Hover->Shown.Last())) { return; }

		R.Placement->HandleCancel();
		ExpectMode(*this, TEXT("after the right click"), R.Placement->GetMode(), EBuildMode::Browsing);
		ExpectMode(*this, TEXT("last announced mode"), R.LastHeardMode(), EBuildMode::Browsing);
		ExpectNoTint(*this, TEXT("Browsing"), Building);
		TestFalse(TEXT("the tooltip is hidden on the way out"), R.Hover->Shown.Last());

		const int32 Heard = R.Modes->Modes.Num();
		R.Placement->HandleCancel();
		TestEqual(TEXT("a right click in Browsing announces nothing"), R.Modes->Modes.Num(), Heard);
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// Health tint
	// ------------------------------------------------------------------------------------------------------------------------------

	// Mutation (critical): an intact building is not tinted (only the damaged ones) -> the Intact line is red; HealthRatio is never set, set to
	//           the missing health (1 - ratio) or set once at the entry and not updated -> the 0.5 / 0.25 / 0.8 lines are red (0.5 alone would
	//           hide the inversion, 0.25 and 0.8 do not); the instance is not made from HealthOverlayMaterial -> the parent lines are red;
	//           the tint is not removed on the exit, or keeps following the damage after it -> the last lines are red.
	It("Tint: every real building is tinted by its health ratio in Repairing, the tint follows the damage and goes with the mode", [this]()
	{
		if (!R.Open(*this)) { return; }
		ABuilding* Intact = SpawnBuilding(R.World, Wall(), FVector(50.0, 50.0, 0.0));
		ABuilding* Half = SpawnBuilding(R.World, Mixed(), FVector(150.0, 50.0, 0.0));
		if (!TestTrue(TEXT("harness: two buildings"), Intact != nullptr && Half != nullptr)) { return; }
		DamageDownTo(Half, 0.5f);
		ExpectNoTint(*this, TEXT("before the mode: the intact building"), Intact);
		ExpectNoTint(*this, TEXT("before the mode: the damaged building"), Half);

		R.Placement->SetRepairMode(true);
		ExpectTint(*this, TEXT("Repairing, intact building"), Intact, R.Health.Get(), 1.0f);
		ExpectTint(*this, TEXT("Repairing, building at 50 %"), Half, R.Health.Get(), 0.5f);

		LoseFraction(Intact, 0.2f); // 1.0 -> 0.8
		LoseFraction(Half, 0.25f);  // 0.5 -> 0.25
		ExpectTint(*this, TEXT("after a hit while repairing, intact building now at 80 %"), Intact, R.Health.Get(), 0.8f);
		ExpectTint(*this, TEXT("after a hit while repairing, building now at 25 %"), Half, R.Health.Get(), 0.25f);

		R.Placement->SetRepairMode(false);
		ExpectNoTint(*this, TEXT("after the exit: the first building"), Intact);
		ExpectNoTint(*this, TEXT("after the exit: the second building"), Half);
		LoseFraction(Intact, 0.1f);
		LoseFraction(Half, 0.1f);
		ExpectNoTint(*this, TEXT("a hit after the exit does not bring the tint back: the first building"), Intact);
		ExpectNoTint(*this, TEXT("a hit after the exit does not bring the tint back: the second building"), Half);
	});

	// "retiree a Deactivate" (the view closes while repairing).
	// Mutation: Deactivate leaves the mode Repairing, the tints or the tooltip -> red; it does not announce Browsing -> the heard-mode line is red.
	It("Deactivate while repairing: Browsing, tints removed, tooltip hidden", [this]()
	{
		if (!R.Open(*this)) { return; }
		ABuilding* Building = SpawnSolid(*this, R.World, Mixed(), 50.0, 50.0);
		if (Building == nullptr) { return; }
		DamageDownTo(Building, 0.5f);
		R.Placement->SetRepairMode(true);
		R.Placement->PointAt(50.0, 50.0);
		R.Tick();
		if (!TestTrue(TEXT("harness: tinted and hovered"), OverlayOf(Building) != nullptr && R.Hover->Shown.Num() > 0 && R.Hover->Shown.Last())) { return; }

		R.Placement->Deactivate();
		TestFalse(TEXT("the component is inactive"), R.Placement->IsActive());
		ExpectMode(*this, TEXT("after Deactivate"), R.Placement->GetMode(), EBuildMode::Browsing);
		ExpectMode(*this, TEXT("last announced mode"), R.LastHeardMode(), EBuildMode::Browsing);
		ExpectNoTint(*this, TEXT("after Deactivate"), Building);
		TestFalse(TEXT("the tooltip is hidden"), R.Hover->Shown.Last());
		LoseFraction(Building, 0.1f);
		ExpectNoTint(*this, TEXT("a hit after Deactivate does not bring the tint back"), Building);
	});

	// "absente d'un apercu": the ghost keeps its own overlay. Also the direct contract of ABuilding::SetHealthTint on a real building.
	// Mutation (critical): SetHealthTint does not test IsPreview -> the ghost overlay becomes the health MID (the ghost is no longer green / red),
	//           the first lines are red; nullptr does not remove the tint -> the last line is red; the instance is not made from the given material
	//           or HealthRatio is not set at once -> the real building lines are red.
	It("SetHealthTint: no effect on a ghost, a tint on a real building at once, nullptr removes it", [this]()
	{
		if (!R.Open(*this)) { return; }
		ABuilding* Ghost = SpawnPreview(R.World, Wall(), R.Valid.Get(), R.Invalid.Get(), FVector(50.0, 50.0, 0.0));
		if (!TestTrue(TEXT("harness: a ghost"), Ghost != nullptr && Ghost->IsPreview())) { return; }
		UMaterialInterface* GhostOverlayBefore = OverlayOf(Ghost);
		Ghost->SetHealthTint(R.Health.Get());
		TestTrue(TEXT("a ghost keeps its overlay"), OverlayOf(Ghost) == GhostOverlayBefore);
		TestTrue(TEXT("a ghost never gets a health instance"), TintOf(Ghost) == nullptr || TintOf(Ghost)->Parent.Get() != R.Health.Get());

		ABuilding* Real = SpawnBuilding(R.World, Mixed(), FVector(150.0, 50.0, 0.0));
		if (!TestNotNull(TEXT("harness: a real building"), Real)) { return; }
		DamageDownTo(Real, 0.4f);
		Real->SetHealthTint(R.Health.Get());
		ExpectTint(*this, TEXT("a real building at 40 %, tinted directly"), Real, R.Health.Get(), 0.4f);
		Real->SetHealthTint(nullptr);
		ExpectNoTint(*this, TEXT("SetHealthTint(nullptr)"), Real);
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// Hover (tooltip event)
	// ------------------------------------------------------------------------------------------------------------------------------

	// Cost {5 wood, 2 stone}, building at 40 % (the spec's figures): wood ceil(0.6 x 5) = 3 (owned 3: bar 2 + inventory 1), stone ceil(0.6 x 2) = 2
	// (owned 1), so not affordable.
	// Mutation (critical): the event is also sent outside the repair mode -> the Browsing line is red; the view is not the one of the hovered building
	//           (nothing, the previous one, the cost of a full price) -> the name / percentage / cost lines are red; the percentage is 0..100 -> red;
	//           the event fires at every tick -> the "no repeat" line is red; bShown is never false when the cursor leaves the building -> red;
	//           the exit of the mode leaves the tooltip shown -> the last lines are red; an intact building announces bIntact false or a cost -> red.
	It("Hover: in Repairing the building under the cursor is announced with its repair view, hidden when none or when the mode ends", [this]()
	{
		if (!R.Open(*this)) { return; }
		if (!HotbarTest::PutInHotbar(*this, R.World, EResourceType::Wood, 2, 0) || !HotbarTest::PutInInventory(*this, R.World, EResourceType::Wood, 1, 5)
			|| !HotbarTest::PutInInventory(*this, R.World, EResourceType::Stone, 1, 6)) { return; }
		ABuilding* Damaged = SpawnSolid(*this, R.World, Mixed(), 50.0, 50.0);
		ABuilding* Intact = SpawnSolid(*this, R.World, Wall(), 150.0, 50.0);
		if (Damaged == nullptr || Intact == nullptr) { return; }
		DamageDownTo(Damaged, 0.4f);

		R.Placement->PointAt(50.0, 50.0);
		R.Tick(2);
		TestEqual(TEXT("Browsing: hovering a building announces nothing"), R.Hover->Views.Num(), 0);

		R.Placement->PointAway(); // the cursor comes onto the building only after the entry, so the entry cannot announce it
		R.Placement->SetRepairMode(true);
		R.Placement->PointAt(50.0, 50.0);
		const int32 Base = R.Hover->Views.Num(); // whether the entry itself announces "nothing" is not judged (the view of the building is not it)
		R.Tick();
		if (!TestEqual(TEXT("one event for the building under the cursor"), R.Hover->Views.Num(), Base + 1)) { return; }
		TestTrue(TEXT("shown"), R.Hover->Shown.Last());
		const FRepairView& View = R.Hover->Views.Last();
		TestEqual(TEXT("the name is the display name"), View.Name.ToString(), Mixed().ToString());
		TestTrue(*FString::Printf(TEXT("health percent is a ratio (0.4), got %f"), View.HealthPercent), FMath::IsNearlyEqual(View.HealthPercent, 0.4f, 0.001f));
		TestFalse(TEXT("not intact"), View.bIntact);
		TestFalse(TEXT("not affordable: stone 1 of 2"), View.bAffordable);
		const FCostLine* Wood = FindLine(View.Costs, EResourceType::Wood);
		const FCostLine* Stone = FindLine(View.Costs, EResourceType::Stone);
		if (!TestTrue(TEXT("a wood line and a stone line"), Wood != nullptr && Stone != nullptr && View.Costs.Num() == 2)) { return; }
		TestEqual(TEXT("wood required"), Wood->Required, 3);
		TestEqual(TEXT("wood owned (bar + inventory)"), Wood->Owned, 3);
		TestEqual(TEXT("stone required"), Stone->Required, 2);
		TestEqual(TEXT("stone owned"), Stone->Owned, 1);

		R.Tick(3);
		TestEqual(TEXT("the same building under the cursor is not announced again"), R.Hover->Views.Num(), Base + 1);

		R.Placement->PointAt(350.0, 350.0);
		R.Tick();
		if (!TestEqual(TEXT("one event when the cursor leaves the building"), R.Hover->Views.Num(), Base + 2)) { return; }
		TestFalse(TEXT("hidden: nothing under the cursor"), R.Hover->Shown.Last());

		R.Placement->PointAt(150.0, 50.0);
		R.Tick();
		if (!TestTrue(TEXT("the intact building is announced"), R.Hover->Views.Num() > Base + 2 && R.Hover->Shown.Last())) { return; }
		TestTrue(TEXT("intact"), R.Hover->Views.Last().bIntact);
		TestEqual(TEXT("an intact building has no cost line"), R.Hover->Views.Last().Costs.Num(), 0);

		R.Placement->PointAt(50.0, 50.0);
		R.Tick();
		if (!TestTrue(TEXT("the damaged building is announced again"), R.Hover->Shown.Last() && !R.Hover->Views.Last().bIntact)) { return; }
		const int32 Before = R.Hover->Views.Num();
		R.Placement->SetRepairMode(false);
		TestTrue(TEXT("leaving the mode while hovering announces an event"), R.Hover->Views.Num() > Before);
		TestFalse(TEXT("leaving the mode hides the tooltip"), R.Hover->Shown.Last());
		const int32 After = R.Hover->Views.Num();
		R.Tick(2);
		TestEqual(TEXT("after the exit the hover announces nothing"), R.Hover->Views.Num(), After);
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// Left click: repair
	// ------------------------------------------------------------------------------------------------------------------------------

	// Cost {3 wood, 1 stone} at 50 %. Stock: wood 2 on the bar + 2 in the inventory (3 needed: both are needed), stone 3 in the inventory.
	// Mutation (critical): the click does not call the repair (nothing changes) -> the health line is red; the repair is paid from the bar only or the
	//           inventory only -> the wood line is red (or the repair is refused); the health is not restored to full -> red; bTouched is reset
	//           -> the touched line is red; the click picks the building up for a move instead (Placing, ghost) -> the mode / ghost lines are red;
	//           the building is rebuilt (destroyed and placed again) -> the identity / position lines are red; the tint is not updated by the
	//           heal -> the ratio 1.0 line is red; a second click on the now intact building spends again -> the last stock lines are red.
	It("Click: a left click while repairing repairs the building (stock spent on bar and inventory, full health, bTouched kept, never moved), an intact one is left alone", [this]()
	{
		if (!R.Open(*this)) { return; }
		if (!HotbarTest::PutInHotbar(*this, R.World, EResourceType::Wood, 2, 0) || !HotbarTest::PutInInventory(*this, R.World, EResourceType::Wood, 2, 5)
			|| !HotbarTest::PutInInventory(*this, R.World, EResourceType::Stone, 3, 6)) { return; }
		ABuilding* Building = SpawnSolid(*this, R.World, Mixed(), 50.0, 50.0);
		if (Building == nullptr) { return; }
		DamageDownTo(Building, 0.5f);
		if (!TestTrue(TEXT("harness: damaged and touched"), FMath::IsNearlyEqual(HealthRatio(Building), 0.5f, 0.01f) && Building->IsTouched())) { return; }
		R.Placement->SetRepairMode(true);
		R.Placement->PointAt(50.0, 50.0);
		R.Tick();

		R.Placement->HandleConfirm();
		TestTrue(TEXT("full health"), FMath::IsNearlyEqual(HealthRatio(Building), 1.0f, 0.0001f));
		TestEqual(TEXT("wood: 4 owned, 3 spent"), R.Base.Owned(EResourceType::Wood), 1);
		TestEqual(TEXT("stone: 3 owned, 1 spent"), R.Base.Owned(EResourceType::Stone), 2);
		TestTrue(TEXT("still touched after the repair"), Building->IsTouched());
		TestTrue(TEXT("the same actor is alive (not rebuilt)"), IsValid(Building));
		ExpectXY(*this, TEXT("the building did not move"), Building, 50.0, 50.0);
		ExpectMode(*this, TEXT("the mode stays Repairing (no Placing, no pick-up)"), R.Placement->GetMode(), EBuildMode::Repairing);
		TestEqual(TEXT("no ghost"), CountGhosts(R.World), 0);
		TestEqual(TEXT("one building"), CountReal(R.World), 1);
		TestTrue(TEXT("its cell is still occupied"), R.Base.Buildings->CanPlace(Wall(), At(50.0, 50.0)) == EBuildRefusal::Occupied);
		ExpectTint(*this, TEXT("after the repair the tint shows full health"), Building, R.Health.Get(), 1.0f);

		R.Placement->HandleConfirm();
		TestEqual(TEXT("a second click on the intact building spends no wood"), R.Base.Owned(EResourceType::Wood), 1);
		TestEqual(TEXT("a second click on the intact building spends no stone"), R.Base.Owned(EResourceType::Stone), 2);
		TestTrue(TEXT("still full health"), FMath::IsNearlyEqual(HealthRatio(Building), 1.0f, 0.0001f));
		ExpectMode(*this, TEXT("still Repairing after the intact click"), R.Placement->GetMode(), EBuildMode::Repairing);
		TestEqual(TEXT("no ghost after the intact click"), CountGhosts(R.World), 0);
		ExpectXY(*this, TEXT("the intact building did not move"), Building, 50.0, 50.0);
	});

	// Wood is enough (5 of 3), stone is missing (0 of 1): refused, nothing spent. A refused click must not turn into a pick-up for a move, nor a
	// move when clicking elsewhere. Then the stone arrives and the same click works (the refusal is not sticky).
	// Mutation (critical): the repair is applied without paying or partly paid (the wood is spent before the stone is found short) -> the stock /
	//           health lines are red; a refused repair falls back to picking the building up (Placing + ghost) -> the mode / ghost lines are red;
	//           a click on bare ground drops the building there -> the position lines are red; the refusal is remembered -> the last lines are red.
	It("Click refused: missing resources spend nothing, repair nothing and never move the building", [this]()
	{
		if (!R.Open(*this)) { return; }
		if (!R.Base.Give(*this, EResourceType::Wood, 5)) { return; }
		ABuilding* Building = SpawnSolid(*this, R.World, Mixed(), 50.0, 50.0);
		if (Building == nullptr) { return; }
		DamageDownTo(Building, 0.5f);
		R.Placement->SetRepairMode(true);
		R.Placement->PointAt(50.0, 50.0);
		R.Tick();

		R.Placement->HandleConfirm();
		TestEqual(TEXT("refused: the wood is not spent"), R.Base.Owned(EResourceType::Wood), 5);
		TestEqual(TEXT("refused: still no stone"), R.Base.Owned(EResourceType::Stone), 0);
		TestTrue(TEXT("refused: health unchanged"), FMath::IsNearlyEqual(HealthRatio(Building), 0.5f, 0.01f));
		TestTrue(TEXT("refused: still touched"), Building->IsTouched());
		ExpectMode(*this, TEXT("refused: still Repairing"), R.Placement->GetMode(), EBuildMode::Repairing);
		TestEqual(TEXT("refused: no ghost (not picked up)"), CountGhosts(R.World), 0);
		ExpectXY(*this, TEXT("refused: the building did not move"), Building, 50.0, 50.0);

		R.Placement->PointAt(450.0, 350.0);
		R.Tick();
		R.Placement->HandleConfirm();
		ExpectXY(*this, TEXT("a click on bare ground does not drop the building there"), Building, 50.0, 50.0);
		TestEqual(TEXT("bare ground: still one building"), CountReal(R.World), 1);
		ExpectMode(*this, TEXT("bare ground: still Repairing"), R.Placement->GetMode(), EBuildMode::Repairing);

		if (!R.Base.Give(*this, EResourceType::Stone, 1)) { return; }
		R.Placement->PointAt(50.0, 50.0);
		R.Tick();
		R.Placement->HandleConfirm();
		TestTrue(TEXT("with the stone the same click repairs"), FMath::IsNearlyEqual(HealthRatio(Building), 1.0f, 0.0001f));
		TestEqual(TEXT("3 wood spent"), R.Base.Owned(EResourceType::Wood), 2);
		TestEqual(TEXT("1 stone spent"), R.Base.Owned(EResourceType::Stone), 0);
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// Demolish and move are off
	// ------------------------------------------------------------------------------------------------------------------------------

	// A positive control closes the test: the same Delete in Browsing demolishes and refunds the untouched Wall (2 wood), so the "nothing happened"
	// lines cannot pass because the harness could not demolish at all.
	// Mutation (critical): HandleDemolish works in Repairing -> the building is destroyed and 2 wood refunded, the first lines are red.
	It("Demolish is off while repairing (and works in Browsing)", [this]()
	{
		if (!R.Open(*this)) { return; }
		ABuilding* Building = SpawnSolid(*this, R.World, Wall(), 50.0, 50.0);
		if (Building == nullptr) { return; }
		if (!TestEqual(TEXT("harness: the player owns no wood"), R.Base.Owned(EResourceType::Wood), 0)) { return; }
		R.Placement->SetRepairMode(true);
		R.Placement->PointAt(50.0, 50.0);
		R.Tick();

		R.Placement->HandleDemolish();
		TestTrue(TEXT("the building is not demolished while repairing"), IsValid(Building));
		TestEqual(TEXT("nothing is refunded"), R.Base.Owned(EResourceType::Wood), 0);
		ExpectMode(*this, TEXT("the mode is unchanged"), R.Placement->GetMode(), EBuildMode::Repairing);
		TestEqual(TEXT("one building"), CountReal(R.World), 1);
		ExpectTint(*this, TEXT("the tint is unchanged"), Building, R.Health.Get(), 1.0f);

		R.Placement->SetRepairMode(false);
		R.Placement->HandleDemolish();
		TestFalse(TEXT("control: the same key in Browsing demolishes the building"), IsValid(Building));
		TestEqual(TEXT("control: and refunds the untouched cost"), R.Base.Owned(EResourceType::Wood), 2);
	});
}

// ----------------------------------------------------------------------------------------------------------------------------------
// The repair button and the tooltip event of the widget
// ----------------------------------------------------------------------------------------------------------------------------------

BEGIN_DEFINE_SPEC(FBuildRepairWidgetSpec, "SpookySpores.Building.RepairMode.Widget",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

	TUniquePtr<FTestWorldWrapper> Wrapper;
	UWorld* World = nullptr;
	BuildingTest::FRig Base;
	// Everything created by a test is kept alive until AfterEach.
	TArray<TStrongObjectPtr<UObject>> Keep;

	bool Open();
	ATestUIPlayerController* SpawnController();
	UTestBuildBarWidget* MakeWidget(ATestUIPlayerController* Owner);

END_DEFINE_SPEC(FBuildRepairWidgetSpec)

bool FBuildRepairWidgetSpec::Open()
{
	Wrapper = MakeUnique<FTestWorldWrapper>();
	if (!Wrapper->CreateTestWorld(EWorldType::Game) || !Wrapper->BeginPlayInTestWorld())
	{
		AddError(TEXT("Test world could not be created or started: harness problem, the assertions of this test did not run."));
		return false;
	}
	World = Wrapper->GetTestWorld();
	return Base.Init(*this, World, FTransform::Identity, false);
}

ATestUIPlayerController* FBuildRepairWidgetSpec::SpawnController()
{
	ATestUIPlayerController* Controller = World->SpawnActorDeferred<ATestUIPlayerController>(ATestUIPlayerController::StaticClass(), FTransform::Identity,
		nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!TestNotNull(TEXT("harness: controller spawned"), Controller))
	{
		return nullptr;
	}
	Controller->SetEntries(TArray<FUIWidgetEntry>());
	UBuildPlacementComponent* Placement = Controller->GetBuildPlacement();
	if (!BuildingTest::SetPlacementCatalog(*this, Placement, Base.Catalog.Get()))
	{
		return nullptr;
	}
	// HealthOverlayMaterial is a protected UPROPERTY: set by reflection before BeginPlay, with a bare material.
	const FObjectProperty* OverlayProperty = FindFProperty<FObjectProperty>(UBuildPlacementComponent::StaticClass(), TEXT("HealthOverlayMaterial"));
	if (!TestNotNull(TEXT("harness: HealthOverlayMaterial is readable by reflection"), OverlayProperty))
	{
		return nullptr;
	}
	UMaterial* Health = NewObject<UMaterial>(GetTransientPackage());
	Keep.Add(TStrongObjectPtr<UObject>(Health));
	OverlayProperty->SetObjectPropertyValue_InContainer(Placement, Health);
	Controller->FinishSpawning(FTransform::Identity);
	Placement->Activate();
	if (!TestTrue(TEXT("harness: the placement component of the controller is active"), Placement->IsActive()))
	{
		return nullptr;
	}
	return Controller;
}

UTestBuildBarWidget* FBuildRepairWidgetSpec::MakeWidget(ATestUIPlayerController* Owner)
{
	UTestBuildBarWidget* Widget = NewObject<UTestBuildBarWidget>(Owner, UTestBuildBarWidget::StaticClass(), NAME_None, RF_Transient);
	Keep.Add(TStrongObjectPtr<UObject>(Widget));
	return Widget;
}

void FBuildRepairWidgetSpec::Define()
{
	using namespace BuildingTest;

	BeforeEach([this]()
	{
		Keep.Reset();
		Base.Reset();
		Wrapper.Reset();
		World = nullptr;
	});

	AfterEach([this]()
	{
		Keep.Reset();
		Base.Reset();
		Wrapper.Reset();
		World = nullptr;
	});

	// "le bouton bascule le mode, choisir un slot le quitte": the widget side (the UMG button calls ToggleRepairMode, a slot calls SelectBuilding).
	// Mutation (critical): ToggleRepairMode does nothing, only ever enters (never leaves) or goes through another path than the component -> the
	//           Repairing / Browsing lines are red; SelectBuilding is refused from Repairing -> the Placing lines are red; the widget is not told
	//           of the change (the legend never shows) -> the mode event lines are red; a closed view (inactive component) honours the button -> last line.
	It("ToggleRepairMode: the button toggles Browsing and Repairing, a slot leaves the mode, a closed view ignores it", [this]()
	{
		if (!Open()) { return; }
		ATestUIPlayerController* Controller = SpawnController();
		if (Controller == nullptr) { return; }
		UTestBuildBarWidget* Widget = MakeWidget(Controller);
		IPlayerUIWidget::Execute_InitializeForPlayer(Widget, Controller, nullptr);
		UBuildPlacementComponent* Placement = Controller->GetBuildPlacement();

		int32 Heard = Widget->Modes.Num();
		Widget->ToggleRepairMode();
		ExpectMode(*this, TEXT("the button: the component"), Placement->GetMode(), EBuildMode::Repairing);
		ExpectMode(*this, TEXT("the button: the widget reports it"), Widget->GetBuildMode(), EBuildMode::Repairing);
		if (!TestEqual(TEXT("the button: one mode event"), Widget->Modes.Num(), Heard + 1)) { return; }
		ExpectMode(*this, TEXT("the event says Repairing (the legend is shown)"), Widget->Modes.Last(), EBuildMode::Repairing);

		Heard = Widget->Modes.Num();
		Widget->ToggleRepairMode();
		ExpectMode(*this, TEXT("the button again: back to Browsing"), Placement->GetMode(), EBuildMode::Browsing);
		if (!TestEqual(TEXT("the button again: one mode event"), Widget->Modes.Num(), Heard + 1)) { return; }
		ExpectMode(*this, TEXT("the event says Browsing"), Widget->Modes.Last(), EBuildMode::Browsing);

		Widget->ToggleRepairMode();
		TestTrue(TEXT("harness: Repairing again"), Placement->GetMode() == EBuildMode::Repairing);
		TestTrue(TEXT("a slot is selectable from Repairing"), Widget->SelectBuilding(Wall()));
		ExpectMode(*this, TEXT("a slot leaves the repair mode"), Placement->GetMode(), EBuildMode::Placing);
		ExpectMode(*this, TEXT("the widget reports Placing"), Widget->GetBuildMode(), EBuildMode::Placing);
		TestTrue(TEXT("the slot's id is the selection"), Widget->GetSelectedBuildingId() == Wall());
		Placement->HandleCancel();

		Placement->Deactivate();
		Widget->ToggleRepairMode();
		ExpectMode(*this, TEXT("view closed: the button does nothing"), Placement->GetMode(), EBuildMode::Browsing);
	});

	// "OnRepairHoverChanged(const FRepairView&, bShown) lie au delegate du composant". The widget's component has no cursor in a test world, so the
	// delegate is broadcast by hand with a recognisable view; what is tested is the wiring (content, once, idempotent init, unbind at destruct).
	// Mutation: the widget does not bind the delegate -> the first count is red; the binding is not removed by a new init (three inits, three events)
	//           or by NativeDestruct -> the counts after them are red; bShown or the view is not passed on as is -> the content lines are red.
	It("Hover event: the component's repair hover reaches the Blueprint event with its view, once, and stops after NativeDestruct", [this]()
	{
		if (!Open()) { return; }
		ATestUIPlayerController* Controller = SpawnController();
		if (Controller == nullptr) { return; }
		UTestBuildBarWidget* Widget = MakeWidget(Controller);
		IPlayerUIWidget::Execute_InitializeForPlayer(Widget, Controller, nullptr);
		IPlayerUIWidget::Execute_InitializeForPlayer(Widget, Controller, nullptr);
		IPlayerUIWidget::Execute_InitializeForPlayer(Widget, Controller, nullptr);
		UBuildPlacementComponent* Placement = Controller->GetBuildPlacement();

		FRepairView View;
		View.Name = FText::FromString(TEXT("Probe"));
		View.HealthPercent = 0.37f;
		View.bIntact = false;
		View.bAffordable = false;
		FCostLine Line;
		Line.Type = EResourceType::Stone;
		Line.Required = 4;
		Line.Owned = 1;
		View.Costs.Add(Line);

		Placement->OnRepairHoverChanged.Broadcast(View, true);
		if (!TestEqual(TEXT("three inits: one Blueprint event for one hover change"), Widget->HoverViews.Num(), 1)) { return; }
		TestTrue(TEXT("shown is passed on"), Widget->HoverShown[0]);
		TestEqual(TEXT("the name is passed on"), Widget->HoverViews[0].Name.ToString(), FString(TEXT("Probe")));
		TestTrue(TEXT("the health percent is passed on"), FMath::IsNearlyEqual(Widget->HoverViews[0].HealthPercent, 0.37f, 0.0001f));
		TestFalse(TEXT("bIntact is passed on"), Widget->HoverViews[0].bIntact);
		TestFalse(TEXT("bAffordable is passed on"), Widget->HoverViews[0].bAffordable);
		if (!TestEqual(TEXT("the cost line is passed on"), Widget->HoverViews[0].Costs.Num(), 1)) { return; }
		TestEqual(TEXT("the cost line: required"), Widget->HoverViews[0].Costs[0].Required, 4);
		TestEqual(TEXT("the cost line: owned"), Widget->HoverViews[0].Costs[0].Owned, 1);

		Placement->OnRepairHoverChanged.Broadcast(FRepairView(), false);
		if (!TestEqual(TEXT("a hide event is passed on too"), Widget->HoverViews.Num(), 2)) { return; }
		TestFalse(TEXT("shown false is passed on"), Widget->HoverShown[1]);

		Widget->CallNativeDestruct();
		Placement->OnRepairHoverChanged.Broadcast(View, true);
		TestEqual(TEXT("after NativeDestruct: no event"), Widget->HoverViews.Num(), 2);
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
