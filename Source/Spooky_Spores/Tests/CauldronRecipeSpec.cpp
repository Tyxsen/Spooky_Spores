// Automation Spec for the cauldron recipe selection (docs/specs/15a-cauldron-recipe-ui.md, removed at merge): TryStartRecipe, MakeRecipeViews,
// the right click (OnSecondaryInteract) per state, OnInteract that only collects, the save round trip of a brew started by TryStartRecipe.
// Written from the spec and the public headers only: no .cpp of Source/ was read. The widget (ChooseRecipe) is in CauldronRecipeMenuSpec.cpp.
//
// World: SaveSpec::FFixture (temporary save folder, the real Auto.json of the developer is guarded) + CauldronRecipeTest::FRig (controller with the
// recipe menu entry, pawn, hotbar, inventory). Time only advances through Fx.Tick (steps of 0.05 s). Stock is built through the public API
// (PutBar / PutInv). Every test lists its mutation: the change of behaviour that must turn it red.
//
// Not covered here: the real Blueprint layout (WBP_CauldronRecipeMenu), the recipes of the real BP_Cauldron and of the Lvl_Principal instance
// (assets: human test), OnRecipesRefreshed (a BlueprintImplementableEvent cannot be observed from C++ without a Blueprint child).

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/CauldronRecipeTestHelpers.h"
#include "Interaction/Interactable.h"
#include "Save/SaveSection.h"

BEGIN_DEFINE_SPEC(FCauldronRecipeSpec, "SpookySpores.Cauldron.Recipe",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

	SaveSpec::FFixture Fx;
	TUniquePtr<CauldronRecipeTest::FRig> Rig;

	bool Open(int32 InventorySlots = 8, bool bMenuEntry = true);
	// One recipe (Wheat 2 + Seed 3): the stock has enough of one type and not enough of the other, nothing may move.
	void ExpectAtomicRefusal(const FString& What, int32 WheatBar, int32 WheatInv, int32 SeedBar, int32 SeedInv);
	bool Secondary(AActor* Cauldron) const;

END_DEFINE_SPEC(FCauldronRecipeSpec)

bool FCauldronRecipeSpec::Open(int32 InventorySlots, bool bMenuEntry)
{
	if (!Fx.StartWorld(*this))
	{
		return false;
	}
	Rig = MakeUnique<CauldronRecipeTest::FRig>();
	return Rig->Build(*this, Fx.World, InventorySlots, bMenuEntry);
}

// The right click as the Character arbitrates it: OnSecondaryInteract of the aimed target, with the pawn as the interacting actor.
bool FCauldronRecipeSpec::Secondary(AActor* Cauldron) const
{
	return IInteractable::Execute_OnSecondaryInteract(Cauldron, Rig->Pawn);
}

void FCauldronRecipeSpec::ExpectAtomicRefusal(const FString& What, int32 WheatBar, int32 WheatInv, int32 SeedBar, int32 SeedInv)
{
	using namespace CauldronRecipeTest;
	if (!Open()) { return; }
	ACauldron* Cauldron = Rig->SpawnCauldron(*this, TEXT("AtomicCauldron"), { MakeRecipe({ { EResourceType::Wheat, 2 }, { EResourceType::Seed, 3 } }, EResourceType::Potion, 1, 2.0f) });
	if (Cauldron == nullptr) { return; }
	// A zero amount means "none in that container" (TryAddToSlot refuses 0).
	if ((WheatBar > 0 && !Rig->PutBar(*this, EResourceType::Wheat, WheatBar, 0)) || (SeedBar > 0 && !Rig->PutBar(*this, EResourceType::Seed, SeedBar, 1))) { return; }
	if ((WheatInv > 0 && !Rig->PutInv(*this, EResourceType::Wheat, WheatInv, 0)) || (SeedInv > 0 && !Rig->PutInv(*this, EResourceType::Seed, SeedInv, 1))) { return; }
	const TArray<int32> Before = Rig->Snapshot();

	TestFalse(*FString::Printf(TEXT("%s: refused"), *What), Cauldron->TryStartRecipe(0));
	TestTrue(*FString::Printf(TEXT("%s: still Idle"), *What), Cauldron->GetState() == ECauldronState::Idle);
	TestEqual(*FString::Printf(TEXT("%s: no active recipe"), *What), Cauldron->GetActiveRecipeIndex(), static_cast<int32>(INDEX_NONE));
	Rig->ExpectStock(*this, What + TEXT(": nothing was spent (the type that WAS enough keeps its stock)"), Before);
}

void FCauldronRecipeSpec::Define()
{
	using namespace CauldronRecipeTest;

	BeforeEach([this]()
	{
		Fx.Begin();
	});

	AfterEach([this]()
	{
		Rig.Reset();
		Fx.End(*this);
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// Criterion 1: the chosen recipe is the one that brews
	// ------------------------------------------------------------------------------------------------------------------------------

	// MUTATION (critical): the old rule "first affordable recipe" comes back (TryStartRecipe ignores its index) -> A is brewed: GetActiveRecipeIndex 0,
	//           Wheat spent, Seed intact -> the index, Seed and Wheat lines red. The duration of the recipe used instead of the chosen one -> the
	//           "still Brewing at +3 s" line (A lasts 2 s) or the Bone line red.
	It("Criterion 1: TryStartRecipe(1) brews and spends recipe B only while A is also affordable", [this]()
	{
		if (!Open()) { return; }
		ACauldron* Cauldron = Rig->SpawnCauldron(*this, TEXT("Cauldron1"), MakeRecipesAB(2.0f, 4.0f));
		if (Cauldron == nullptr) { return; }
		if (!Rig->PutBar(*this, EResourceType::Wheat, 2, 0) || !Rig->PutInv(*this, EResourceType::Wheat, 2, 0) || !Rig->PutInv(*this, EResourceType::Seed, 5, 1)) { return; }

		TestTrue(TEXT("recipe B is accepted"), Cauldron->TryStartRecipe(1));
		TestTrue(TEXT("Brewing"), Cauldron->GetState() == ECauldronState::Brewing);
		TestEqual(TEXT("the active recipe is B (index 1)"), Cauldron->GetActiveRecipeIndex(), 1);
		TestEqual(TEXT("B spent its 3 Seed"), Rig->Total(EResourceType::Seed), 2);
		TestEqual(TEXT("A's Wheat is intact (total)"), Rig->Total(EResourceType::Wheat), 4);
		TestEqual(TEXT("A's Wheat is intact (inventory part)"), Rig->Inventory->GetResourceCount(EResourceType::Wheat), 2);

		Fx.Tick(3.0);
		TestTrue(TEXT("still Brewing at +3 s: the duration is B's (4 s), not A's (2 s)"), Cauldron->GetState() == ECauldronState::Brewing);
		Fx.Tick(1.25);
		TestTrue(TEXT("Ready after B's duration"), Cauldron->GetState() == ECauldronState::Ready);
		IInteractable::Execute_OnInteract(Cauldron, Rig->Pawn);
		TestEqual(TEXT("B's output (Bone x2) was delivered"), Rig->Inventory->GetResourceCount(EResourceType::Bone), 2);
		TestEqual(TEXT("A's output (Potion) was not"), Rig->Inventory->GetResourceCount(EResourceType::Potion), 0);
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// Criterion 2: atomic spend (both orders, so the check does not depend on the iteration order of the ingredient map)
	// ------------------------------------------------------------------------------------------------------------------------------

	// MUTATION (critical): the ingredients are checked and spent one type at a time (spend Wheat, then find Seed missing) -> the Wheat stock drops
	//           while the cauldron stays Idle: the stock line red (in at least one of the two cases, whatever the map order).
	It("Criterion 2: a recipe with one type short spends nothing (Seed short)", [this]()
	{
		ExpectAtomicRefusal(TEXT("Seed 2 of 3"), 1, 4, 0, 2);
	});

	It("Criterion 2: a recipe with one type short spends nothing (Wheat short)", [this]()
	{
		ExpectAtomicRefusal(TEXT("Wheat 1 of 2"), 1, 0, 3, 2);
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// Criterion 3: bar + inventory
	// ------------------------------------------------------------------------------------------------------------------------------

	// MUTATION: the cost is checked or spent on the inventory only (the bar's 2 Wheat ignored) -> refused with 2 + 1 for 3: the accepted line red;
	//           the spend takes more than the cost, or empties the container it started with -> the "exactly 3 left" line red.
	It("Criterion 3: an ingredient split between the bar and the inventory (2 + 1 for 3) is accepted and fully spent", [this]()
	{
		if (!Open()) { return; }
		ACauldron* Cauldron = Rig->SpawnCauldron(*this, TEXT("Cauldron1"), { MakeRecipe({ { EResourceType::Wheat, 3 } }, EResourceType::Potion, 1, 2.0f) });
		ACauldron* Second = Rig->SpawnCauldron(*this, TEXT("Cauldron2"), { MakeRecipe({ { EResourceType::Wheat, 3 } }, EResourceType::Potion, 1, 2.0f) });
		if (Cauldron == nullptr || Second == nullptr) { return; }
		if (!Rig->PutBar(*this, EResourceType::Wheat, 2, 0) || !Rig->PutInv(*this, EResourceType::Wheat, 1, 0)) { return; }

		TestTrue(TEXT("2 in the bar + 1 in the inventory pays 3"), Cauldron->TryStartRecipe(0));
		TestTrue(TEXT("Brewing"), Cauldron->GetState() == ECauldronState::Brewing);
		TestEqual(TEXT("the total is 0"), Rig->Total(EResourceType::Wheat), 0);
		TestEqual(TEXT("the inventory part is 0"), Rig->Inventory->GetResourceCount(EResourceType::Wheat), 0);

		if (!Rig->PutBar(*this, EResourceType::Wheat, 1, 1) || !Rig->PutInv(*this, EResourceType::Wheat, 5, 0)) { return; }
		TestTrue(TEXT("1 in the bar + 5 in the inventory pays 3"), Second->TryStartRecipe(0));
		TestEqual(TEXT("exactly 3 were spent (6 - 3)"), Rig->Total(EResourceType::Wheat), 3);
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// Criterion 4: refusals
	// ------------------------------------------------------------------------------------------------------------------------------

	// MUTATION: the index is not range checked (-1 or Num() reads out of the array: crash or a false accept) -> the false lines red;
	//           a recipe without ingredient is startable (an empty cost is trivially affordable: a free potion) -> the third refusal red.
	It("Criterion 4: an invalid index and a recipe without ingredient are refused, nothing changes", [this]()
	{
		if (!Open()) { return; }
		TArray<FCauldronRecipe> Recipes = MakeRecipesAB(2.0f, 4.0f);
		Recipes.Add(MakeRecipe({}, EResourceType::Potion, 1, 1.0f));
		ACauldron* Cauldron = Rig->SpawnCauldron(*this, TEXT("Cauldron1"), Recipes);
		if (Cauldron == nullptr) { return; }
		if (!Rig->PutInv(*this, EResourceType::Wheat, 10, 0) || !Rig->PutInv(*this, EResourceType::Seed, 10, 1)) { return; }
		const TArray<int32> Before = Rig->Snapshot();

		TestFalse(TEXT("index -1"), Cauldron->TryStartRecipe(-1));
		TestFalse(TEXT("index Num()"), Cauldron->TryStartRecipe(Recipes.Num()));
		TestFalse(TEXT("a recipe with no ingredient"), Cauldron->TryStartRecipe(2));
		TestTrue(TEXT("still Idle"), Cauldron->GetState() == ECauldronState::Idle);
		TestEqual(TEXT("no active recipe"), Cauldron->GetActiveRecipeIndex(), static_cast<int32>(INDEX_NONE));
		Rig->ExpectStock(*this, TEXT("after the refusals"), Before);
	});

	// MUTATION (critical): the Idle guard is removed -> a second call on a Brewing cauldron is accepted and spends a second time (stock line red,
	//           the first refusal turns into a true); the guard only covers Brewing -> the Ready refusal red. A zero duration that does not reach
	//           Ready (the timer of 0 s never armed) -> the "Ready after a zero duration brew" line red.
	It("Criterion 4: a Brewing or Ready cauldron refuses a new recipe, nothing changes", [this]()
	{
		if (!Open()) { return; }
		TArray<FCauldronRecipe> Recipes = MakeRecipesAB(4.0f, 0.0f);
		ACauldron* Cauldron = Rig->SpawnCauldron(*this, TEXT("Cauldron1"), Recipes);
		if (Cauldron == nullptr) { return; }
		if (!Rig->PutInv(*this, EResourceType::Wheat, 20, 0) || !Rig->PutInv(*this, EResourceType::Seed, 20, 1)) { return; }

		// Brewing (A, 4 s).
		TestTrue(TEXT("harness: A accepted"), Cauldron->TryStartRecipe(0));
		const TArray<int32> BrewingStock = Rig->Snapshot();
		TestFalse(TEXT("Brewing: the same recipe is refused"), Cauldron->TryStartRecipe(0));
		TestFalse(TEXT("Brewing: the other recipe is refused"), Cauldron->TryStartRecipe(1));
		TestTrue(TEXT("Brewing: still Brewing"), Cauldron->GetState() == ECauldronState::Brewing);
		TestEqual(TEXT("Brewing: still recipe A"), Cauldron->GetActiveRecipeIndex(), 0);
		Rig->ExpectStock(*this, TEXT("Brewing: no second spend"), BrewingStock);

		// Ready (A finished, not collected).
		Fx.Tick(4.25);
		TestTrue(TEXT("harness: Ready"), Cauldron->GetState() == ECauldronState::Ready);
		TestFalse(TEXT("Ready: the same recipe is refused"), Cauldron->TryStartRecipe(0));
		TestFalse(TEXT("Ready: the other recipe is refused"), Cauldron->TryStartRecipe(1));
		TestTrue(TEXT("Ready: still Ready"), Cauldron->GetState() == ECauldronState::Ready);
		TestEqual(TEXT("Ready: still recipe A (its output is not lost)"), Cauldron->GetActiveRecipeIndex(), 0);
		Rig->ExpectStock(*this, TEXT("Ready: no spend"), BrewingStock);

		// Collect, then a zero duration recipe (B here) goes straight to Ready.
		IInteractable::Execute_OnInteract(Cauldron, Rig->Pawn);
		TestTrue(TEXT("harness: collected, Idle"), Cauldron->GetState() == ECauldronState::Idle);
		TestTrue(TEXT("a zero duration recipe is accepted"), Cauldron->TryStartRecipe(1));
		Fx.Tick(0.05);
		TestTrue(TEXT("Ready after a zero duration brew"), Cauldron->GetState() == ECauldronState::Ready);
		TestEqual(TEXT("recipe B active"), Cauldron->GetActiveRecipeIndex(), 1);
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// Criterion 5: MakeRecipeViews
	// ------------------------------------------------------------------------------------------------------------------------------

	// MUTATION (critical): Owned reads the inventory only (Wheat 1 instead of 2: the bar's Wheat is lost) -> the Owned and bAffordable lines red;
	//           bAffordable with ">" instead of ">=" -> view 0 (owns exactly 2 of 2) red; bAffordable true when ONE ingredient is enough (any instead of all)
	//           -> view 1 (Wood enough, Seed short) red; RecipeIndex = position in the list (1 instead of 2) -> the index line red; the empty
	//           recipe listed -> Num() 3 red.
	It("Criterion 5: MakeRecipeViews gives stock, order, original index, no empty recipe and bAffordable", [this]()
	{
		if (!Open()) { return; }
		const TArray<FCauldronRecipe> Recipes = {
			MakeRecipe({ { EResourceType::Wheat, 2 } }, EResourceType::Potion, 1, 10.0f),
			MakeRecipe({}, EResourceType::Bone, 1, 5.0f),
			MakeRecipe({ { EResourceType::Seed, 3 }, { EResourceType::Wood, 1 } }, EResourceType::Bone, 2, 20.0f)
		};
		ACauldron* Cauldron = Rig->SpawnCauldron(*this, TEXT("Cauldron1"), Recipes);
		if (Cauldron == nullptr) { return; }
		if (!Rig->PutBar(*this, EResourceType::Wheat, 1, 0) || !Rig->PutBar(*this, EResourceType::Seed, 2, 1)) { return; }
		if (!Rig->PutInv(*this, EResourceType::Wheat, 1, 0) || !Rig->PutInv(*this, EResourceType::Wood, 4, 1)) { return; }

		auto FindLine = [](const FCauldronRecipeView& View, EResourceType Type) -> const FCostLine*
		{
			return View.Ingredients.FindByPredicate([Type](const FCostLine& Line) { return Line.Type == Type; });
		};

		TArray<FCauldronRecipeView> Views = Cauldron->MakeRecipeViews();
		if (!TestEqual(TEXT("two views: the recipe without ingredient is omitted"), Views.Num(), 2)) { return; }
		TestEqual(TEXT("view 0 is recipe 0"), Views[0].RecipeIndex, 0);
		TestEqual(TEXT("view 1 keeps the ORIGINAL index 2"), Views[1].RecipeIndex, 2);
		TestTrue(TEXT("view 0 output type"), Views[0].OutputType == EResourceType::Potion);
		TestEqual(TEXT("view 0 output amount"), Views[0].OutputAmount, 1);
		TestEqual(TEXT("view 0 duration"), Views[0].BrewDuration, 10.0f);
		TestTrue(TEXT("view 1 output type"), Views[1].OutputType == EResourceType::Bone);
		TestEqual(TEXT("view 1 output amount"), Views[1].OutputAmount, 2);
		TestEqual(TEXT("view 1 duration"), Views[1].BrewDuration, 20.0f);

		TestEqual(TEXT("view 0 has one ingredient"), Views[0].Ingredients.Num(), 1);
		const FCostLine* Wheat = FindLine(Views[0], EResourceType::Wheat);
		if (TestNotNull(TEXT("view 0 lists Wheat"), Wheat))
		{
			TestEqual(TEXT("Wheat required"), Wheat->Required, 2);
			TestEqual(TEXT("Wheat owned = bar 1 + inventory 1"), Wheat->Owned, 2);
		}
		TestTrue(TEXT("view 0 affordable (owns exactly what it requires)"), Views[0].bAffordable);

		TestEqual(TEXT("view 1 has two ingredients"), Views[1].Ingredients.Num(), 2);
		const FCostLine* Seed = FindLine(Views[1], EResourceType::Seed);
		const FCostLine* Wood = FindLine(Views[1], EResourceType::Wood);
		if (TestTrue(TEXT("view 1 lists Seed and Wood"), Seed != nullptr && Wood != nullptr))
		{
			TestEqual(TEXT("Seed required"), Seed->Required, 3);
			TestEqual(TEXT("Seed owned (bar only)"), Seed->Owned, 2);
			TestEqual(TEXT("Wood required"), Wood->Required, 1);
			TestEqual(TEXT("Wood owned (inventory only)"), Wood->Owned, 4);
		}
		TestFalse(TEXT("view 1 not affordable: Seed 2 of 3 although Wood is enough"), Views[1].bAffordable);

		// The views are recomputed from the live stock at each call.
		if (!Rig->PutInv(*this, EResourceType::Seed, 1, 2)) { return; }
		Views = Cauldron->MakeRecipeViews();
		if (TestEqual(TEXT("still two views"), Views.Num(), 2))
		{
			TestTrue(TEXT("view 1 affordable once Seed reaches 3 (bar 2 + inventory 1)"), Views[1].bAffordable);
		}
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// Criterion 6: right click on an Idle cauldron
	// ------------------------------------------------------------------------------------------------------------------------------

	// MUTATION: SetCauldron is not called (or called after OpenUI is evaluated with a stale target) -> GetCauldron null or the previous cauldron:
	//           the target lines red; the result is always true -> the refusals below red; opening spends or starts something -> the Idle / stock lines.
	It("Criterion 6: the right click on an Idle cauldron opens the menu on that cauldron", [this]()
	{
		if (!Open()) { return; }
		ACauldron* First = Rig->SpawnCauldron(*this, TEXT("Cauldron1"), MakeRecipesAB(2.0f, 4.0f));
		ACauldron* Second = Rig->SpawnCauldron(*this, TEXT("Cauldron2"), MakeRecipesAB(2.0f, 4.0f));
		if (First == nullptr || Second == nullptr || Rig->Menu() == nullptr) { return; }
		if (!Rig->PutInv(*this, EResourceType::Wheat, 4, 0)) { return; }
		const TArray<int32> Before = Rig->Snapshot();

		TestTrue(TEXT("the click opened the screen"), Secondary(First));
		TestTrue(TEXT("the menu is open"), Rig->Controller->IsUIOpen(MenuId()));
		TestTrue(TEXT("the menu targets this cauldron"), Rig->Menu()->GetCauldron() == First);
		TestTrue(TEXT("opening the menu starts nothing"), First->GetState() == ECauldronState::Idle);
		Rig->ExpectStock(*this, TEXT("opening the menu"), Before);

		// Next opening on another cauldron: the target is replaced, not kept.
		Rig->Controller->CloseUI(MenuId());
		TestTrue(TEXT("the click on the second cauldron opened the screen"), Secondary(Second));
		TestTrue(TEXT("the menu now targets the second cauldron"), Rig->Menu()->GetCauldron() == Second);
	});

	// MUTATION: the result is true whatever OpenUI answered (or the cauldron opens without checking the entry) -> both lines red.
	It("Criterion 6: without a registered entry the right click does nothing", [this]()
	{
		if (!Open(8, false)) { return; }
		ACauldron* Cauldron = Rig->SpawnCauldron(*this, TEXT("Cauldron1"), MakeRecipesAB(2.0f, 4.0f));
		if (Cauldron == nullptr) { return; }
		TestFalse(TEXT("no recipe menu entry: false"), Secondary(Cauldron));
		TestTrue(TEXT("still Idle"), Cauldron->GetState() == ECauldronState::Idle);
		TestFalse(TEXT("no menu open"), Rig->Controller->IsUIOpen(MenuId()));
	});

	It("Criterion 6: with another exclusive screen open the right click does nothing", [this]()
	{
		if (!Open()) { return; }
		ACauldron* Cauldron = Rig->SpawnCauldron(*this, TEXT("Cauldron1"), MakeRecipesAB(2.0f, 4.0f));
		if (Cauldron == nullptr) { return; }
		if (!TestTrue(TEXT("harness: the other exclusive screen opens"), Rig->Controller->OpenUI(OtherScreenId()))) { return; }
		TestFalse(TEXT("the menu refused to open: false"), Secondary(Cauldron));
		TestFalse(TEXT("the menu is not open"), Rig->Controller->IsUIOpen(MenuId()));
		TestTrue(TEXT("the other screen is still open"), Rig->Controller->IsUIOpen(OtherScreenId()));
		TestTrue(TEXT("still Idle"), Cauldron->GetState() == ECauldronState::Idle);
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// Criterion 7: right click on a Brewing or Ready cauldron
	// ------------------------------------------------------------------------------------------------------------------------------

	// MUTATION: a Brewing cauldron opens the menu or answers true -> the false / IsUIOpen lines red; the click cancels or restarts the brew
	//           -> the state, index and stock lines red.
	It("Criterion 7: the right click on a Brewing cauldron does nothing", [this]()
	{
		if (!Open()) { return; }
		ACauldron* Cauldron = Rig->SpawnCauldron(*this, TEXT("Cauldron1"), MakeRecipesAB(4.0f, 4.0f));
		if (Cauldron == nullptr) { return; }
		if (!Rig->PutInv(*this, EResourceType::Wheat, 4, 0)) { return; }
		TestTrue(TEXT("harness: A accepted"), Cauldron->TryStartRecipe(0));
		const TArray<int32> Before = Rig->Snapshot();

		TestFalse(TEXT("false"), Secondary(Cauldron));
		TestFalse(TEXT("the menu is not open"), Rig->Controller->IsUIOpen(MenuId()));
		TestTrue(TEXT("still Brewing"), Cauldron->GetState() == ECauldronState::Brewing);
		TestEqual(TEXT("still recipe A"), Cauldron->GetActiveRecipeIndex(), 0);
		Rig->ExpectStock(*this, TEXT("Brewing click"), Before);
	});

	// MUTATION: Ready opens the menu instead of collecting -> the Idle / Bone lines red; the output is not credited or the state not reset -> same.
	It("Criterion 7: the right click on a Ready cauldron collects the output directly", [this]()
	{
		if (!Open()) { return; }
		ACauldron* Cauldron = Rig->SpawnCauldron(*this, TEXT("Cauldron1"), MakeRecipesAB(2.0f, 1.0f));
		if (Cauldron == nullptr) { return; }
		if (!Rig->PutInv(*this, EResourceType::Seed, 3, 0)) { return; }
		TestTrue(TEXT("harness: B accepted"), Cauldron->TryStartRecipe(1));
		Fx.Tick(1.25);
		if (!TestTrue(TEXT("harness: Ready"), Cauldron->GetState() == ECauldronState::Ready)) { return; }

		TestTrue(TEXT("collected: true"), Secondary(Cauldron));
		TestTrue(TEXT("Idle again"), Cauldron->GetState() == ECauldronState::Idle);
		TestEqual(TEXT("no active recipe"), Cauldron->GetActiveRecipeIndex(), static_cast<int32>(INDEX_NONE));
		TestEqual(TEXT("Bone x2 in the inventory"), Rig->Inventory->GetResourceCount(EResourceType::Bone), 2);
		TestFalse(TEXT("no menu opened"), Rig->Controller->IsUIOpen(MenuId()));
	});

	// MUTATION (critical): the result of the credit is ignored (the cauldron goes Idle and the output is lost, or the click answers true) -> the
	//           first block red; the output credited partially -> the count lines red.
	It("Criterion 7: with no room the right click on a Ready cauldron changes nothing and the output is kept", [this]()
	{
		if (!Open(1)) { return; }
		ACauldron* Cauldron = Rig->SpawnCauldron(*this, TEXT("Cauldron1"), MakeRecipesAB(2.0f, 1.0f));
		if (Cauldron == nullptr) { return; }
		// The ingredients come from the bar so that the only inventory slot is free to be filled afterwards.
		if (!Rig->PutBar(*this, EResourceType::Seed, 3, 0)) { return; }
		TestTrue(TEXT("harness: B accepted"), Cauldron->TryStartRecipe(1));
		TestTrue(TEXT("harness: Stone takes the only inventory slot"), Rig->Inventory->TryAddResource(EResourceType::Stone, 1));
		Fx.Tick(1.25);
		if (!TestTrue(TEXT("harness: Ready"), Cauldron->GetState() == ECauldronState::Ready)) { return; }

		TestFalse(TEXT("no room: false"), Secondary(Cauldron));
		TestTrue(TEXT("still Ready"), Cauldron->GetState() == ECauldronState::Ready);
		TestEqual(TEXT("no Bone credited"), Rig->Inventory->GetResourceCount(EResourceType::Bone), 0);
		TestEqual(TEXT("Stone untouched"), Rig->Inventory->GetResourceCount(EResourceType::Stone), 1);
		TestFalse(TEXT("no menu opened"), Rig->Controller->IsUIOpen(MenuId()));

		TestTrue(TEXT("harness: the slot is freed"), Rig->Inventory->TrySpendResource(EResourceType::Stone, 1));
		TestTrue(TEXT("room now: collected"), Secondary(Cauldron));
		TestEqual(TEXT("the kept output is delivered (Bone x2)"), Rig->Inventory->GetResourceCount(EResourceType::Bone), 2);
		TestTrue(TEXT("Idle"), Cauldron->GetState() == ECauldronState::Idle);
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// Criterion 9: save round trip
	// ------------------------------------------------------------------------------------------------------------------------------

	// MUTATION (critical): the writer does not write RecipeIndex (or writes the first affordable recipe's) -> the index lines red; the reader spends
	//           or refunds the ingredients (a restore that re-runs the start) -> the stock line red; the remaining time is not restored (the full
	//           duration, or 0) -> the progress and the "still Brewing at +14 s" / "Ready at +15.5 s" lines red.
	It("Criterion 9: a brew started by TryStartRecipe(1) survives WriteSave then ReadSave on a fresh cauldron without any spend or refund", [this]()
	{
		if (!Open()) { return; }
		const TArray<FCauldronRecipe> Recipes = MakeRecipesAB(2.0f, 20.0f);
		ACauldron* Source = Rig->SpawnCauldron(*this, TEXT("CauldronSource"), Recipes);
		ACauldron* Fresh = Rig->SpawnCauldron(*this, TEXT("CauldronFresh"), Recipes);
		if (Source == nullptr || Fresh == nullptr) { return; }
		// Seed 5 (bar 3 + inventory 2) for a cost of 3: a second spend or a refund would change the remaining 2.
		if (!Rig->PutBar(*this, EResourceType::Seed, 3, 0) || !Rig->PutInv(*this, EResourceType::Seed, 2, 0) || !Rig->PutInv(*this, EResourceType::Wheat, 2, 1)) { return; }
		TestTrue(TEXT("harness: B accepted"), Source->TryStartRecipe(1));
		Fx.Tick(5.0);
		const TArray<int32> AfterStart = Rig->Snapshot();

		FSaveSection Section;
		Source->WriteSave(Section);
		int32 SavedIndex = INDEX_NONE;
		float SavedRemaining = -1.0f;
		TestTrue(TEXT("RecipeIndex is written"), Section.TryGetInt(TEXT("RecipeIndex"), SavedIndex, 0, 1000));
		TestEqual(TEXT("RecipeIndex is 1"), SavedIndex, 1);
		TestTrue(TEXT("BrewRemaining is written"), Section.TryGetFloat(TEXT("BrewRemaining"), SavedRemaining, 0.0f, 100000.0f));
		SaveSpec::ExpectNear(*this, TEXT("BrewRemaining is the REMAINING time (20 - 5), not the duration"), SavedRemaining, 15.0, 0.25);
		Rig->ExpectStock(*this, TEXT("writing the save"), AfterStart);

		TestTrue(TEXT("harness: the fresh cauldron is Idle"), Fresh->GetState() == ECauldronState::Idle);
		TestTrue(TEXT("ReadSave accepts the section"), Fresh->ReadSave(Section, Source->GetSaveVersion()));
		TestTrue(TEXT("restored as Brewing"), Fresh->GetState() == ECauldronState::Brewing);
		TestEqual(TEXT("restored recipe index 1"), Fresh->GetActiveRecipeIndex(), 1);
		SaveSpec::ExpectNear(*this, TEXT("progress is (20 - 15) / 20"), Fresh->GetBrewProgress(), 0.25, 0.03);
		Rig->ExpectStock(*this, TEXT("reading the save: no spend, no refund"), AfterStart);

		Fx.Tick(14.0);
		TestTrue(TEXT("still Brewing at +14 s"), Fresh->GetState() == ECauldronState::Brewing);
		Fx.Tick(1.5);
		TestTrue(TEXT("Ready at +15.5 s (the saved remaining time)"), Fresh->GetState() == ECauldronState::Ready);
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// Criterion 10: OnInteract no longer starts a brew
	// ------------------------------------------------------------------------------------------------------------------------------

	// MUTATION (critical): OnInteract still starts the first affordable recipe (the old behaviour) -> the Idle and stock lines red; OnInteract no
	//           longer collects a Ready cauldron -> the Ready block red; the left click does something -> the Ignored line red.
	It("Criterion 10: OnInteract on an Idle cauldron starts nothing, on a Ready cauldron it collects", [this]()
	{
		if (!Open()) { return; }
		ACauldron* Cauldron = Rig->SpawnCauldron(*this, TEXT("Cauldron1"), MakeRecipesAB(1.0f, 4.0f));
		if (Cauldron == nullptr) { return; }
		if (!Rig->PutInv(*this, EResourceType::Wheat, 4, 0) || !Rig->PutInv(*this, EResourceType::Seed, 4, 1)) { return; }
		const TArray<int32> Before = Rig->Snapshot();

		IInteractable::Execute_OnInteract(Cauldron, Rig->Pawn);
		TestTrue(TEXT("Idle: OnInteract starts nothing"), Cauldron->GetState() == ECauldronState::Idle);
		TestEqual(TEXT("Idle: no active recipe"), Cauldron->GetActiveRecipeIndex(), static_cast<int32>(INDEX_NONE));
		Rig->ExpectStock(*this, TEXT("Idle: OnInteract spends nothing"), Before);
		TestTrue(TEXT("the left click is still Ignored"), IInteractable::Execute_OnPrimaryInteract(Cauldron, Rig->Pawn) == EPrimaryInteractResult::Ignored);
		TestTrue(TEXT("the left click starts nothing"), Cauldron->GetState() == ECauldronState::Idle);

		TestTrue(TEXT("harness: A accepted"), Cauldron->TryStartRecipe(0));
		Fx.Tick(1.25);
		if (!TestTrue(TEXT("harness: Ready"), Cauldron->GetState() == ECauldronState::Ready)) { return; }
		IInteractable::Execute_OnInteract(Cauldron, Rig->Pawn);
		TestTrue(TEXT("Ready: OnInteract collects"), Cauldron->GetState() == ECauldronState::Idle);
		TestEqual(TEXT("Ready: the Potion is in the inventory"), Rig->Inventory->GetResourceCount(EResourceType::Potion), 1);
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
