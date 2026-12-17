// Automation Spec for the repair rules of UBuildingSubsystem (RepairCost, TryRepair, GetRepairView). Pass 14a of docs/specs/construction-bar.md
// (removed at merge). The repair MODE (button, tooltip widget, click) is pass 14c and not covered here.
// Written from the spec and the public headers only: no .cpp of Building/ was read.
//
// Rule under test: per type ceil(Cost x (1 - health ratio)), a tolerance of 1e-4 before the rounding (against float noise), types at 0
// omitted, an intact building costs nothing. Repairing spends from the bar AND the inventory, all or nothing, restores full health and never
// resets bTouched (the demolition refund depends on it).
// Catalog of the tests: Mixed = {5 wood, 2 stone}, Round = {10 wood}, ZeroPart = {4 wood, 0 stone}.
// Every test lists its mutation: the change of behaviour that must turn it red.
//
// Not covered here: the real material tint (14c), the click that calls TryRepair (14c).

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/BuildingTestHelpers.h"
#include "Tests/AutomationCommon.h"

BEGIN_DEFINE_SPEC(FBuildingRepairSpec, "SpookySpores.Building.Repair",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

	TUniquePtr<FTestWorldWrapper> Wrapper;
	UWorld* World = nullptr;
	BuildingTest::FRig Rig;

	bool Open();
	void IgnoreWarnings();
	// Quantity of one type in a cost map (0 if absent) and "the type is a key of the map".
	static int32 Of(const TMap<EResourceType, int32>& Map, EResourceType Type);

END_DEFINE_SPEC(FBuildingRepairSpec)

bool FBuildingRepairSpec::Open()
{
	Wrapper = MakeUnique<FTestWorldWrapper>();
	if (!Wrapper->CreateTestWorld(EWorldType::Game) || !Wrapper->BeginPlayInTestWorld())
	{
		AddError(TEXT("Test world could not be created or started: harness problem, the assertions of this test did not run."));
		return false;
	}
	World = Wrapper->GetTestWorld();
	return Rig.Init(*this, World);
}

void FBuildingRepairSpec::IgnoreWarnings()
{
	AddExpectedMessage(TEXT(".*"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
}

int32 FBuildingRepairSpec::Of(const TMap<EResourceType, int32>& Map, EResourceType Type)
{
	const int32* Found = Map.Find(Type);
	return Found != nullptr ? *Found : 0;
}

void FBuildingRepairSpec::Define()
{
	using namespace BuildingTest;

	AfterEach([this]()
	{
		Rig.Reset();
		Wrapper.Reset();
		World = nullptr;
	});

	// The spec's table: cost {5 wood, 2 stone}: 50 % -> {3, 1} (2.5 rounds UP to 3), 90 % -> {1, 1} (0.5 and 0.2 round UP to 1), 100 % -> empty.
	// Mutation: round-to-nearest instead of ceil -> 50 % gives {2 or 3 by the rounding mode, 1}, 90 % gives {0, 0}: red;
	//           the cost is proportional to the health instead of the missing health ((1 - h) swapped for h) -> 50 % is fine but 90 % is red;
	//           an intact building returns its full cost -> the last line is red.
	It("RC1 RepairCost of {5 wood, 2 stone} is {3,1} at 50 percent, {1,1} at 90 percent and empty at 100 percent", [this]()
	{
		if (!Open()) { return; }
		ABuilding* Half = SpawnBuilding(World, Mixed(), FVector(50.0, 50.0, 0.0));
		ABuilding* Tenth = SpawnBuilding(World, Mixed(), FVector(150.0, 50.0, 0.0));
		ABuilding* Intact = SpawnBuilding(World, Mixed(), FVector(250.0, 50.0, 0.0));
		if (!TestTrue(TEXT("harness: three buildings"), Half != nullptr && Tenth != nullptr && Intact != nullptr)) { return; }
		DamageDownTo(Half, 0.5f);
		DamageDownTo(Tenth, 0.9f);

		const TMap<EResourceType, int32> AtHalf = Rig.Buildings->RepairCost(Half);
		TestEqual(TEXT("50 %: wood"), Of(AtHalf, EResourceType::Wood), 3);
		TestEqual(TEXT("50 %: stone"), Of(AtHalf, EResourceType::Stone), 1);
		TestEqual(TEXT("50 %: two types"), AtHalf.Num(), 2);

		const TMap<EResourceType, int32> AtNinety = Rig.Buildings->RepairCost(Tenth);
		TestEqual(TEXT("90 %: wood"), Of(AtNinety, EResourceType::Wood), 1);
		TestEqual(TEXT("90 %: stone"), Of(AtNinety, EResourceType::Stone), 1);

		TestEqual(TEXT("100 %: empty"), Rig.Buildings->RepairCost(Intact).Num(), 0);
	});

	// A hit of 1 % never makes the repair free: 0.01 x 5 = 0.05 rounds up to 1. Mutation: floor or round -> 0, the line is red.
	It("RC2 a tiny loss of health still costs one unit of every type", [this]()
	{
		if (!Open()) { return; }
		ABuilding* Building = SpawnBuilding(World, Mixed(), FVector(50.0, 50.0, 0.0));
		if (Building == nullptr) { AddError(TEXT("harness: building not spawned")); return; }
		DamageDownTo(Building, 0.99f);
		const TMap<EResourceType, int32> Cost1 = Rig.Buildings->RepairCost(Building);
		TestEqual(TEXT("99 %: wood"), Of(Cost1, EResourceType::Wood), 1);
		TestEqual(TEXT("99 %: stone"), Of(Cost1, EResourceType::Stone), 1);
	});

	// Cost {10 wood} at 90 %: 1 - 0.9f = 0.100000024 in floating point, x 10 = 1.0000002: a plain ceil gives 2. The tolerance of 1e-4 gives 1.
	// Cost {10 wood} at 70 %: same noise, expected 3 (a plain ceil gives 4).
	// Mutation: the tolerance is removed -> 2 and 4, red; the tolerance is huge (0.5) -> the 50 % case of RC1 and the 99 % case of RC2 break.
	It("RC3 the tolerance before the rounding absorbs the float noise of the health ratio", [this]()
	{
		if (!Open()) { return; }
		ABuilding* Ninety = SpawnBuilding(World, Round(), FVector(50.0, 50.0, 0.0));
		ABuilding* Seventy = SpawnBuilding(World, Round(), FVector(150.0, 50.0, 0.0));
		if (!TestTrue(TEXT("harness: two buildings"), Ninety != nullptr && Seventy != nullptr)) { return; }
		DamageDownTo(Ninety, 0.9f);
		DamageDownTo(Seventy, 0.7f);
		TestEqual(TEXT("10 wood at 90 % costs 1, not 2"), Of(Rig.Buildings->RepairCost(Ninety), EResourceType::Wood), 1);
		TestEqual(TEXT("10 wood at 70 % costs 3, not 4"), Of(Rig.Buildings->RepairCost(Seventy), EResourceType::Wood), 3);
	});

	// Mutation: a type at 0 of the entry is kept as a 0 line -> Num() is 2 and the Contains line is red.
	It("RC4 a type whose cost is 0 never appears in the repair cost", [this]()
	{
		if (!Open()) { return; }
		ABuilding* Building = SpawnBuilding(World, ZeroPart(), FVector(50.0, 50.0, 0.0));
		if (Building == nullptr) { AddError(TEXT("harness: building not spawned")); return; }
		DamageDownTo(Building, 0.5f);
		const TMap<EResourceType, int32> Repair = Rig.Buildings->RepairCost(Building);
		TestEqual(TEXT("4 wood at 50 % costs 2"), Of(Repair, EResourceType::Wood), 2);
		TestEqual(TEXT("one type only"), Repair.Num(), 1);
		TestFalse(TEXT("stone is not a key"), Repair.Contains(EResourceType::Stone));
	});

	// Mutation: a preview or a building whose id left the catalog returns a cost (a repair that spends for nothing or crashes) -> red.
	It("RC5 a preview and a building whose id is not in the catalog have an empty repair cost and cannot be repaired", [this]()
	{
		if (!Open()) { return; }
		IgnoreWarnings();
		if (!Rig.Give(*this, EResourceType::Wood, 10) || !Rig.Give(*this, EResourceType::Stone, 5)) { return; }
		ABuilding* Preview = SpawnPreview(World, Mixed(), nullptr, nullptr, FVector(50.0, 50.0, 0.0));
		ABuilding* Orphan = SpawnBuilding(World, FName(TEXT("Ghost")), FVector(150.0, 50.0, 0.0));
		if (!TestTrue(TEXT("harness: preview and orphan spawned"), Preview != nullptr && Orphan != nullptr)) { return; }
		DamageDownTo(Orphan, 0.5f);
		TestEqual(TEXT("preview: empty cost"), Rig.Buildings->RepairCost(Preview).Num(), 0);
		TestEqual(TEXT("unknown id: empty cost"), Rig.Buildings->RepairCost(Orphan).Num(), 0);
		TestFalse(TEXT("preview: TryRepair is false"), Rig.Buildings->TryRepair(Preview));
		TestFalse(TEXT("unknown id: TryRepair is false"), Rig.Buildings->TryRepair(Orphan));
		TestEqual(TEXT("nothing spent (wood)"), Rig.Owned(EResourceType::Wood), 10);
		TestEqual(TEXT("nothing spent (stone)"), Rig.Owned(EResourceType::Stone), 5);
	});

	// 50 %: cost {3 wood, 1 stone}. Stock: wood 2 on the bar + 2 in the inventory, stone 3 in the inventory.
	// Mutation: the full cost is spent (5 wood needed, 4 owned: refused) -> red; only the bar or only the inventory is read -> refused, red;
	//           the health is not restored, or restored by a fixed amount -> the health line is red; bTouched is reset -> the touched line is red;
	//           the wrong type is spent -> a stock line is red.
	It("RR1 TryRepair at 50 percent spends 3 wood and 1 stone from bar and inventory, restores full health and keeps bTouched", [this]()
	{
		if (!Open()) { return; }
		if (!HotbarTest::PutInHotbar(*this, World, EResourceType::Wood, 2, 0) || !HotbarTest::PutInInventory(*this, World, EResourceType::Wood, 2, 5)
			|| !HotbarTest::PutInInventory(*this, World, EResourceType::Stone, 3, 6)) { return; }
		ABuilding* Building = SpawnBuilding(World, Mixed(), FVector(50.0, 50.0, 0.0));
		if (Building == nullptr) { AddError(TEXT("harness: building not spawned")); return; }
		DamageDownTo(Building, 0.5f);
		TestTrue(TEXT("harness: touched by the damage"), Building->IsTouched());

		TestTrue(TEXT("TryRepair succeeds"), Rig.Buildings->TryRepair(Building));
		TestEqual(TEXT("wood: 4 owned, 3 spent"), Rig.Owned(EResourceType::Wood), 1);
		TestEqual(TEXT("stone: 3 owned, 1 spent"), Rig.Owned(EResourceType::Stone), 2);
		TestTrue(TEXT("full health"), FMath::IsNearlyEqual(HealthRatio(Building), 1.0f, 0.0001f));
		TestTrue(TEXT("still touched after the repair"), Building->IsTouched());
		TestEqual(TEXT("an intact building then costs nothing"), Rig.Buildings->RepairCost(Building).Num(), 0);
	});

	// (a) wood enough, no stone; (b) stone enough, wood one short (2 of 3): in both cases nothing is spent, the health is unchanged.
	// Mutation: the wood is spent before the stone is found short -> (a) leaves 2 wood, red; the repair is applied without paying -> the health line is red.
	It("RR2 TryRepair with one type short spends nothing and leaves the health unchanged", [this]()
	{
		if (!Open()) { return; }
		ABuilding* Building = SpawnBuilding(World, Mixed(), FVector(50.0, 50.0, 0.0));
		if (Building == nullptr) { AddError(TEXT("harness: building not spawned")); return; }
		DamageDownTo(Building, 0.5f);
		const float HealthBefore = HealthRatio(Building);

		if (!Rig.Give(*this, EResourceType::Wood, 5)) { return; }
		TestFalse(TEXT("(a) wood enough, no stone: refused"), Rig.Buildings->TryRepair(Building));
		TestEqual(TEXT("(a) the wood is untouched"), Rig.Owned(EResourceType::Wood), 5);
		TestTrue(TEXT("(a) the health is unchanged"), FMath::IsNearlyEqual(HealthRatio(Building), HealthBefore, 0.0001f));

		Rig.Hotbar->TrySpendPlayerResource(EResourceType::Wood, 3);
		if (!Rig.Give(*this, EResourceType::Stone, 3)) { return; }
		TestEqual(TEXT("harness: 2 wood left"), Rig.Owned(EResourceType::Wood), 2);
		TestFalse(TEXT("(b) stone enough, wood 2 of 3: refused"), Rig.Buildings->TryRepair(Building));
		TestEqual(TEXT("(b) the wood is untouched"), Rig.Owned(EResourceType::Wood), 2);
		TestEqual(TEXT("(b) the stone is untouched"), Rig.Owned(EResourceType::Stone), 3);
		TestTrue(TEXT("(b) the health is unchanged"), FMath::IsNearlyEqual(HealthRatio(Building), HealthBefore, 0.0001f));
	});

	// Exactly the cost (3 wood, 1 stone) is enough. Mutation: the check is > instead of >= -> refused, red.
	It("RR3 TryRepair with exactly the cost succeeds and leaves nothing", [this]()
	{
		if (!Open()) { return; }
		if (!Rig.Give(*this, EResourceType::Wood, 3) || !Rig.Give(*this, EResourceType::Stone, 1)) { return; }
		ABuilding* Building = SpawnBuilding(World, Mixed(), FVector(50.0, 50.0, 0.0));
		if (Building == nullptr) { AddError(TEXT("harness: building not spawned")); return; }
		DamageDownTo(Building, 0.5f);
		TestTrue(TEXT("TryRepair succeeds with exactly the cost"), Rig.Buildings->TryRepair(Building));
		TestEqual(TEXT("no wood left"), Rig.Owned(EResourceType::Wood), 0);
		TestEqual(TEXT("no stone left"), Rig.Owned(EResourceType::Stone), 0);
	});

	// Mutation: an intact building is "repaired" for its (empty or full) cost -> the stock lines are red, or TryRepair returns true.
	It("RR4 TryRepair of an intact building is false and spends nothing", [this]()
	{
		if (!Open()) { return; }
		if (!Rig.Give(*this, EResourceType::Wood, 10) || !Rig.Give(*this, EResourceType::Stone, 5)) { return; }
		ABuilding* Building = SpawnBuilding(World, Mixed(), FVector(50.0, 50.0, 0.0));
		if (Building == nullptr) { AddError(TEXT("harness: building not spawned")); return; }
		TestFalse(TEXT("TryRepair on an intact building"), Rig.Buildings->TryRepair(Building));
		TestEqual(TEXT("wood untouched"), Rig.Owned(EResourceType::Wood), 10);
		TestEqual(TEXT("stone untouched"), Rig.Owned(EResourceType::Stone), 5);
		TestFalse(TEXT("not touched by the attempt"), Building->IsTouched());
	});

	// Touched, then repaired to full health: the demolition still refunds nothing (the rule is the flag, not the current health).
	// Mutation: TryRepair resets bTouched, or the refund tests the health ratio instead of the flag -> the refund is paid (5 wood, 2 stone), red.
	It("RR5 a touched then repaired building still refunds nothing when demolished", [this]()
	{
		if (!Open()) { return; }
		if (!Rig.Give(*this, EResourceType::Wood, 5) || !Rig.Give(*this, EResourceType::Stone, 2)) { return; }
		EBuildRefusal Refusal = EBuildRefusal::None;
		ABuilding* Building = Rig.Buildings->TryPlace(Mixed(), At(50, 50), Refusal);
		if (!TestNotNull(TEXT("harness: placed"), Building)) { return; }
		DamageDownTo(Building, 0.5f);
		if (!Rig.Give(*this, EResourceType::Wood, 3) || !Rig.Give(*this, EResourceType::Stone, 1)) { return; }
		if (!TestTrue(TEXT("harness: repaired"), Rig.Buildings->TryRepair(Building))) { return; }
		TestTrue(TEXT("harness: full health"), FMath::IsNearlyEqual(HealthRatio(Building), 1.0f, 0.0001f));
		TestTrue(TEXT("TryDemolish returns true"), Rig.Buildings->TryDemolish(Building));
		TestEqual(TEXT("no wood refunded"), Rig.Owned(EResourceType::Wood), 0);
		TestEqual(TEXT("no stone refunded"), Rig.Owned(EResourceType::Stone), 0);
	});

	// A building at 40 %: wood ceil(0.6 x 5) = 3, stone ceil(0.6 x 2) = 2. Stock: wood 3 (2 on the bar + 1 in the inventory), stone 1.
	// Then one more stone: affordable.
	// Mutation: the percentage is given 0..100 -> red; Owned left at 0 or only the bar counted -> the Owned lines are red; bAffordable true
	//           whatever the stock (or false whatever the stock) -> one of the two affordable lines is red; the name is not the display name -> red.
	It("RV1 GetRepairView of a building at 40 percent gives the percentage, the cost with the owned quantities and bAffordable", [this]()
	{
		if (!Open()) { return; }
		if (!HotbarTest::PutInHotbar(*this, World, EResourceType::Wood, 2, 0) || !HotbarTest::PutInInventory(*this, World, EResourceType::Wood, 1, 5)
			|| !HotbarTest::PutInInventory(*this, World, EResourceType::Stone, 1, 6)) { return; }
		ABuilding* Building = SpawnBuilding(World, Mixed(), FVector(50.0, 50.0, 0.0));
		if (Building == nullptr) { AddError(TEXT("harness: building not spawned")); return; }
		DamageDownTo(Building, 0.4f);

		const FRepairView View = Rig.Buildings->GetRepairView(Building);
		TestEqual(TEXT("the name is the display name"), View.Name.ToString(), Mixed().ToString());
		TestTrue(*FString::Printf(TEXT("health percent is a ratio 0..1 (got %f)"), View.HealthPercent), FMath::IsNearlyEqual(View.HealthPercent, 0.4f, 0.001f));
		TestFalse(TEXT("not intact"), View.bIntact);
		const FCostLine* Wood = FindLine(View.Costs, EResourceType::Wood);
		const FCostLine* Stone = FindLine(View.Costs, EResourceType::Stone);
		if (!TestTrue(TEXT("a wood line and a stone line"), Wood != nullptr && Stone != nullptr && View.Costs.Num() == 2)) { return; }
		TestEqual(TEXT("wood required"), Wood->Required, 3);
		TestEqual(TEXT("wood owned (bar 2 + inventory 1)"), Wood->Owned, 3);
		TestEqual(TEXT("stone required"), Stone->Required, 2);
		TestEqual(TEXT("stone owned"), Stone->Owned, 1);
		TestFalse(TEXT("not affordable: stone 1 of 2"), View.bAffordable);

		if (!Rig.Give(*this, EResourceType::Stone, 1)) { return; }
		const FRepairView Richer = Rig.Buildings->GetRepairView(Building);
		TestTrue(TEXT("affordable once the stone is there"), Richer.bAffordable);
		const FCostLine* RicherStone = FindLine(Richer.Costs, EResourceType::Stone);
		TestEqual(TEXT("stone owned is now 2"), RicherStone != nullptr ? RicherStone->Owned : -1, 2);
	});

	// Mutation: an intact building gets cost lines (the tooltip would show a price for nothing) or bIntact false -> red.
	It("RV2 GetRepairView of an intact building says intact, with no cost line", [this]()
	{
		if (!Open()) { return; }
		ABuilding* Building = SpawnBuilding(World, Mixed(), FVector(50.0, 50.0, 0.0));
		if (Building == nullptr) { AddError(TEXT("harness: building not spawned")); return; }
		const FRepairView View = Rig.Buildings->GetRepairView(Building);
		TestTrue(TEXT("intact"), View.bIntact);
		TestEqual(TEXT("no cost line"), View.Costs.Num(), 0);
		TestTrue(TEXT("full health ratio"), FMath::IsNearlyEqual(View.HealthPercent, 1.0f, 0.0001f));
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
