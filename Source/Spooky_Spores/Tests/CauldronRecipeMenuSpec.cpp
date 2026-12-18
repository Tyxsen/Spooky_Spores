// Automation Spec for the logic of UCauldronRecipeMenuWidget (docs/specs/15a-cauldron-recipe-ui.md, removed at merge): SetCauldron, ChooseRecipe,
// GetCauldron. Written from the spec and the public headers only: no .cpp of Source/ was read.
//
// The widget is created by the controller through its CreateUIWidget seam (ATestUIPlayerController allocates the Abstract class with
// FScopedAllowAbstractClassAllocation; CreateWidget would return nullptr without a local player), then wired the way the game does it: the cauldron's
// own right click opens the menu (SetCauldron then OpenUI). World and rig: SaveSpec::FFixture + CauldronRecipeTest::FRig (see CauldronRecipeSpec.cpp).
// Every test lists its mutation: the change of behaviour that must turn it red.
//
// Not covered: OnRecipesRefreshed (a BlueprintImplementableEvent: it cannot be observed without a Blueprint child, human PIE test), the
// layout and the greyed rows (WBP_CauldronRecipeMenu).

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/CauldronRecipeTestHelpers.h"
#include "Interaction/Interactable.h"

BEGIN_DEFINE_SPEC(FCauldronRecipeMenuSpec, "SpookySpores.Cauldron.RecipeMenu",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

	SaveSpec::FFixture Fx;
	TUniquePtr<CauldronRecipeTest::FRig> Rig;

	bool Open();
	// Right click on the cauldron: opens the menu on it (the harness fails if it did not).
	bool OpenMenuOn(ACauldron* Cauldron);

END_DEFINE_SPEC(FCauldronRecipeMenuSpec)

bool FCauldronRecipeMenuSpec::Open()
{
	if (!Fx.StartWorld(*this))
	{
		return false;
	}
	Rig = MakeUnique<CauldronRecipeTest::FRig>();
	return Rig->Build(*this, Fx.World, 8, true);
}

bool FCauldronRecipeMenuSpec::OpenMenuOn(ACauldron* Cauldron)
{
	return TestTrue(TEXT("harness: the right click opened the menu"), IInteractable::Execute_OnSecondaryInteract(Cauldron, Rig->Pawn))
		&& TestTrue(TEXT("harness: the menu is open on this cauldron"), Rig->Controller->IsUIOpen(CauldronRecipeTest::MenuId()) && Rig->Menu() != nullptr && Rig->Menu()->GetCauldron() == Cauldron);
}

void FCauldronRecipeMenuSpec::Define()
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

	// MUTATION (critical): ChooseRecipe forwards a fixed index (0) or the first affordable one -> recipe A brews, the Seed lines red; the menu is
	//           not closed on success (no CloseUI, or the wrong id) -> the IsUIOpen line red.
	It("Criterion 8: choosing an affordable recipe brews exactly that recipe and closes the menu", [this]()
	{
		if (!Open()) { return; }
		ACauldron* Cauldron = Rig->SpawnCauldron(*this, TEXT("Cauldron1"), MakeRecipesAB(2.0f, 4.0f));
		if (Cauldron == nullptr) { return; }
		// Both recipes affordable: only the index can tell which one was chosen.
		if (!Rig->PutBar(*this, EResourceType::Wheat, 2, 0) || !Rig->PutInv(*this, EResourceType::Wheat, 2, 0) || !Rig->PutInv(*this, EResourceType::Seed, 3, 1)) { return; }
		if (!OpenMenuOn(Cauldron)) { return; }

		TestTrue(TEXT("ChooseRecipe(1) answers true"), Rig->Menu()->ChooseRecipe(1));
		TestTrue(TEXT("the cauldron is Brewing"), Cauldron->GetState() == ECauldronState::Brewing);
		TestEqual(TEXT("with recipe B"), Cauldron->GetActiveRecipeIndex(), 1);
		TestEqual(TEXT("B's Seed was spent"), Rig->Total(EResourceType::Seed), 0);
		TestEqual(TEXT("A's Wheat is intact"), Rig->Total(EResourceType::Wheat), 4);
		TestFalse(TEXT("the menu is closed"), Rig->Controller->IsUIOpen(MenuId()));
	});

	// MUTATION (critical): the menu closes whatever TryStartRecipe answered -> the IsUIOpen line red (the player would lose the menu on a
	//           refused click); the answer is always true -> the false lines red; a spend before the check -> the stock line red.
	It("Criterion 8: a recipe that cannot be paid is refused and the menu stays open", [this]()
	{
		if (!Open()) { return; }
		ACauldron* Cauldron = Rig->SpawnCauldron(*this, TEXT("Cauldron1"), MakeRecipesAB(2.0f, 4.0f));
		if (Cauldron == nullptr) { return; }
		// A: Wheat 1 of 2 (not payable). B: Seed 3 of 3 (payable, but it is not the one clicked).
		if (!Rig->PutInv(*this, EResourceType::Wheat, 1, 0) || !Rig->PutInv(*this, EResourceType::Seed, 3, 1)) { return; }
		if (!OpenMenuOn(Cauldron)) { return; }
		const TArray<int32> Before = Rig->Snapshot();

		TestFalse(TEXT("ChooseRecipe(0) answers false"), Rig->Menu()->ChooseRecipe(0));
		TestTrue(TEXT("still Idle"), Cauldron->GetState() == ECauldronState::Idle);
		TestTrue(TEXT("the menu is still open"), Rig->Controller->IsUIOpen(MenuId()));
		Rig->ExpectStock(*this, TEXT("the refused click"), Before);

		TestFalse(TEXT("an invalid index answers false"), Rig->Menu()->ChooseRecipe(7));
		TestTrue(TEXT("the menu is still open after an invalid index"), Rig->Controller->IsUIOpen(MenuId()));
		Rig->ExpectStock(*this, TEXT("the invalid index"), Before);
	});

	// MUTATION: the weak pointer is dereferenced without a check (crash) or ChooseRecipe answers true with no cauldron -> the false line red; the
	//           widget keeps the cauldron alive (strong reference) -> GetCauldron() is not null after Destroy: the null line red.
	It("Criterion 8: a destroyed cauldron makes ChooseRecipe answer false and spends nothing", [this]()
	{
		if (!Open()) { return; }
		ACauldron* Cauldron = Rig->SpawnCauldron(*this, TEXT("Cauldron1"), MakeRecipesAB(2.0f, 4.0f));
		if (Cauldron == nullptr) { return; }
		if (!Rig->PutInv(*this, EResourceType::Wheat, 4, 0)) { return; }
		if (!OpenMenuOn(Cauldron)) { return; }
		const TArray<int32> Before = Rig->Snapshot();

		Cauldron->Destroy();
		TestTrue(TEXT("GetCauldron() is null once the cauldron is destroyed"), Rig->Menu()->GetCauldron() == nullptr);
		TestFalse(TEXT("ChooseRecipe answers false"), Rig->Menu()->ChooseRecipe(0));
		Rig->ExpectStock(*this, TEXT("nothing is spent"), Before);
	});

	// MUTATION: SetCauldron keeps the first target (or adds to it) -> ChooseRecipe brews the FIRST cauldron: the "second cauldron brews" line and
	//           the "first stays Idle" line red.
	It("Criterion 8: SetCauldron replaces the previous target", [this]()
	{
		if (!Open()) { return; }
		ACauldron* First = Rig->SpawnCauldron(*this, TEXT("Cauldron1"), MakeRecipesAB(2.0f, 4.0f));
		ACauldron* Second = Rig->SpawnCauldron(*this, TEXT("Cauldron2"), MakeRecipesAB(2.0f, 4.0f));
		if (First == nullptr || Second == nullptr) { return; }
		if (!Rig->PutInv(*this, EResourceType::Wheat, 2, 0)) { return; }
		if (!OpenMenuOn(First)) { return; }

		Rig->Menu()->SetCauldron(Second);
		TestTrue(TEXT("GetCauldron() is the second cauldron"), Rig->Menu()->GetCauldron() == Second);
		TestTrue(TEXT("ChooseRecipe(0) brews"), Rig->Menu()->ChooseRecipe(0));
		TestTrue(TEXT("the second cauldron is Brewing"), Second->GetState() == ECauldronState::Brewing);
		TestTrue(TEXT("the first cauldron stays Idle"), First->GetState() == ECauldronState::Idle);
		TestEqual(TEXT("the Wheat was spent once"), Rig->Total(EResourceType::Wheat), 0);
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
