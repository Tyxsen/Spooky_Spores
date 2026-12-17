// Automation Spec for the "hide while open" rule of the UI owned by ASpooky_SporesPlayerController (FUIWidgetEntry::HideWhileOpen,
// IsUIHidden). Item 14d of docs/specs/14d.md (removed at merge), acceptance criteria 1 to 3 and the first edge case.
// Written from the spec and the public headers only: no .cpp of the controller was read.
//
// The controller is ATestUIPlayerController (Tests/PlayerUITestHelpers.h): its widgets are created by the CreateUIWidget seam and start with a
// Hidden visibility sentinel, so Visible / Collapsed can only come from the controller. ApplyMappingContext is recorded instead of applied.
// "The context stack is unchanged" is checked on the real stack (IsActive / GetDepth) and on the recorded Enhanced Input calls.
// Every test lists its mutation: the change of behaviour that must turn it red.
//
// Not covered here: the real ids of the HUD in BP_FirstPersonPlayerController (assets: editor-verifier and the human PIE test).

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/PlayerUITestHelpers.h"
#include "Tests/BuildingTestHelpers.h"
#include "Tests/InputContextTestHelpers.h"
#include "Tests/AutomationCommon.h"
#include "Blueprint/UserWidget.h"
#include "Components/SlateWrapperTypes.h"
#include "Core/Controller/Spooky_SporesPlayerController.h"
#include "Input/InputContextDefinition.h"
#include "Input/InputContextStack.h"
#include "UI/UIWidgetEntry.h"
#include "Engine/World.h"
#include "UObject/StrongObjectPtr.h"

namespace PlayerUIVisibilityTest
{
	const FName HudA(TEXT("VisHud_A"));
	const FName HudB(TEXT("VisHud_B"));
	const FName View(TEXT("VisView"));
	const FName View2(TEXT("VisView_2"));
	const FName VisUnknownId(TEXT("VisUnknown"));

	inline FUIWidgetEntry MakeVisEntry(FName Id, bool bOpenAtStart = false, const TArray<FName>& Hides = TArray<FName>(), UInputContextDefinition* Context = nullptr)
	{
		FUIWidgetEntry Entry;
		Entry.Id = Id;
		Entry.WidgetClass = UTestPlayerUIWidget::StaticClass();
		Entry.bOpenAtStart = bOpenAtStart;
		Entry.HideWhileOpen = Hides;
		Entry.Context = Context;
		return Entry;
	}

	inline const TCHAR* VisName(ESlateVisibility Visibility)
	{
		switch (Visibility)
		{
		case ESlateVisibility::Visible: return TEXT("Visible");
		case ESlateVisibility::Collapsed: return TEXT("Collapsed");
		case ESlateVisibility::Hidden: return TEXT("Hidden");
		case ESlateVisibility::HitTestInvisible: return TEXT("HitTestInvisible");
		case ESlateVisibility::SelfHitTestInvisible: return TEXT("SelfHitTestInvisible");
		}
		return TEXT("?");
	}
}

BEGIN_DEFINE_SPEC(FPlayerUIVisibilitySpec, "SpookySpores.UI.PlayerController.Visibility",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

	TUniquePtr<FTestWorldWrapper> Wrapper;
	UWorld* World = nullptr;
	bool bWorldReady = false;
	ATestUIPlayerController* Controller = nullptr;
	TStrongObjectPtr<UPlayerUITestListener> Listener;
	InputContextTest::FKeeper Keeper;

	bool RequireWorld();
	ATestUIPlayerController* SpawnController(const TArray<FUIWidgetEntry>& Entries);
	void Listen();
	// The visibility of the widget of an entry must be Expected.
	void ExpectVisibility(const FString& What, FName Id, ESlateVisibility Expected);

END_DEFINE_SPEC(FPlayerUIVisibilitySpec)

bool FPlayerUIVisibilitySpec::RequireWorld()
{
	if (!bWorldReady)
	{
		AddError(TEXT("Test world unavailable: harness problem, the assertions of this test did not run."));
	}
	return bWorldReady;
}

ATestUIPlayerController* FPlayerUIVisibilitySpec::SpawnController(const TArray<FUIWidgetEntry>& Entries)
{
	ATestUIPlayerController* Spawned = World->SpawnActorDeferred<ATestUIPlayerController>(
		ATestUIPlayerController::StaticClass(), FTransform::Identity, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (Spawned == nullptr)
	{
		return nullptr;
	}
	Spawned->SetEntries(Entries);
	// A PlayerInput made before the world advances (CLAUDE.md, section 8): no test below ticks the world, but the rule is cheap to keep.
	Spawned->FinishSpawning(FTransform::Identity);
	Controller = Spawned;
	return Spawned;
}

void FPlayerUIVisibilitySpec::Listen()
{
	Listener.Reset(NewObject<UPlayerUITestListener>());
	Controller->OnUIOpenChanged.AddDynamic(Listener.Get(), &UPlayerUITestListener::HandleUIOpenChanged);
}

void FPlayerUIVisibilitySpec::ExpectVisibility(const FString& What, FName Id, ESlateVisibility Expected)
{
	const UUserWidget* Widget = Controller->GetUIWidget(Id);
	if (!TestNotNull(*FString::Printf(TEXT("%s: the widget of %s exists"), *What, *Id.ToString()), Widget))
	{
		return;
	}
	TestTrue(*FString::Printf(TEXT("%s: %s is %s, expected %s"), *What, *Id.ToString(), PlayerUIVisibilityTest::VisName(Widget->GetVisibility()),
		PlayerUIVisibilityTest::VisName(Expected)), Widget->GetVisibility() == Expected);
}

void FPlayerUIVisibilitySpec::Define()
{
	using namespace PlayerUIVisibilityTest;

	BeforeEach([this]()
	{
		Wrapper = MakeUnique<FTestWorldWrapper>();
		bWorldReady = Wrapper->CreateTestWorld(EWorldType::Game) && Wrapper->BeginPlayInTestWorld();
		World = Wrapper->GetTestWorld();
		Controller = nullptr;
		if (!bWorldReady)
		{
			TArray<FString> Messages;
			Wrapper->AppendErrorMessages(Messages);
			for (const FString& Message : Messages)
			{
				AddError(FString::Printf(TEXT("FTestWorldWrapper: %s"), *Message));
			}
		}
	});

	AfterEach([this]()
	{
		Listener.Reset();
		Controller = nullptr;
		Keeper.Reset();
		Wrapper.Reset();
		World = nullptr;
		bWorldReady = false;
	});

	// Hide is a state of its own, not a close: the HUD stays open for the game (IsUIOpen, its context in the stack, no OnUIOpenChanged for it).
	// Mutation (critical): the masker closes the listed entries (CloseUI) instead of hiding them -> IsUIOpen(HudA) is false, an event
	//           (HudA, false) is heard and its context is popped -> several lines are red; the end of the mask shows everything (including the
	//           HUD that was closed before) -> the HudB line is red; the end of the mask does not restore -> HudA stays Collapsed, red;
	//           the counter is not per id (a boolean) -> see the two-masker test; the masker does not appear itself -> its Visible line is red.
	It("Criterion 1: opening a HideWhileOpen entry collapses the listed widgets without closing them, closing it brings back the ones that were open", [this]()
	{
		if (!RequireWorld()) { return; }
		UInputContextDefinition* HudContext = Keeper.MakeDef(5, false, false, 1);
		TArray<FUIWidgetEntry> Entries;
		Entries.Add(MakeVisEntry(HudA, false, {}, HudContext));
		Entries.Add(MakeVisEntry(HudB));
		Entries.Add(MakeVisEntry(View, false, { HudA, HudB }));
		if (!TestNotNull(TEXT("controller spawned"), SpawnController(Entries))) { return; }
		UInputContextStack* Stack = Controller->GetInputContextStack();
		if (!TestTrue(TEXT("harness: HudA opens"), Controller->OpenUI(HudA))) { return; }
		if (!TestTrue(TEXT("harness: the HUD context is in the stack"), Stack->IsActive(HudContext))) { return; }
		ExpectVisibility(TEXT("before the view"), HudA, ESlateVisibility::Visible);
		ExpectVisibility(TEXT("before the view"), HudB, ESlateVisibility::Collapsed);
		const int32 Depth = Stack->GetDepth();
		const int32 MappingCalls = Controller->MappingCalls.Num();
		const int32 Created = Controller->CreatedIds.Num();
		Listen();

		TestTrue(TEXT("the view opens"), Controller->OpenUI(View));
		ExpectVisibility(TEXT("view open"), View, ESlateVisibility::Visible);
		ExpectVisibility(TEXT("view open"), HudA, ESlateVisibility::Collapsed);
		ExpectVisibility(TEXT("view open"), HudB, ESlateVisibility::Collapsed);
		TestTrue(TEXT("view open: HudA is still open (hidden is not closed)"), Controller->IsUIOpen(HudA));
		TestFalse(TEXT("view open: HudB was closed and is still closed"), Controller->IsUIOpen(HudB));
		TestTrue(TEXT("view open: HudA is hidden"), Controller->IsUIHidden(HudA));
		TestTrue(TEXT("view open: HudB is hidden too (the count does not depend on the entry being open)"), Controller->IsUIHidden(HudB));
		TestFalse(TEXT("view open: the view itself is not hidden"), Controller->IsUIHidden(View));
		TestEqual(TEXT("view open: only the view announced itself (no event for the hidden HUD)"), Listener->Num(), 1);
		TestTrue(TEXT("view open: the event is (View, true)"), Listener->Ids.Num() == 1 && Listener->Ids[0] == View && Listener->States[0] == true);
		TestTrue(TEXT("view open: the context of the hidden HUD is still in the stack"), Stack->IsActive(HudContext));
		TestEqual(TEXT("view open: stack depth unchanged"), Stack->GetDepth(), Depth);
		TestEqual(TEXT("view open: no mapping context added or removed in Enhanced Input"), Controller->MappingCalls.Num(), MappingCalls);
		TestEqual(TEXT("view open: no widget was created again"), Controller->CreatedIds.Num(), Created);

		TestTrue(TEXT("the view closes"), Controller->CloseUI(View));
		ExpectVisibility(TEXT("view closed"), HudA, ESlateVisibility::Visible);
		ExpectVisibility(TEXT("view closed"), HudB, ESlateVisibility::Collapsed);
		ExpectVisibility(TEXT("view closed"), View, ESlateVisibility::Collapsed);
		TestTrue(TEXT("view closed: HudA is open"), Controller->IsUIOpen(HudA));
		TestFalse(TEXT("view closed: HudB is closed"), Controller->IsUIOpen(HudB));
		TestFalse(TEXT("view closed: HudA is not hidden"), Controller->IsUIHidden(HudA));
		TestFalse(TEXT("view closed: HudB is not hidden"), Controller->IsUIHidden(HudB));
		TestEqual(TEXT("view closed: two events in all, both for the view"), Listener->Num(), 2);
		TestTrue(TEXT("view closed: the second event is (View, false)"), Listener->Num() == 2 && Listener->Ids[1] == View && Listener->States[1] == false);
		TestTrue(TEXT("view closed: the HUD context is still in the stack"), Stack->IsActive(HudContext));
		TestEqual(TEXT("view closed: stack depth unchanged"), Stack->GetDepth(), Depth);
		TestEqual(TEXT("view closed: still no mapping context call"), Controller->MappingCalls.Num(), MappingCalls);
	});

	// Mutation (critical): the hide is a boolean per id (the first masker to close shows the HUD) -> the "one masker left" line is red; a masker
	//           that closes decrements twice (or resets) -> same; an id opened during the mask is shown at once (Visible) or never shown at the
	//           end -> the matching lines are red; an id closed during the mask comes back Visible at the end (the old state, not the current one
	//           is restored) -> the last HudA line is red.
	It("Criterion 2: two entries hiding the same id (the HUD comes back with the last one), an id opened or closed during the mask follows its own state", [this]()
	{
		if (!RequireWorld()) { return; }
		TArray<FUIWidgetEntry> Entries;
		Entries.Add(MakeVisEntry(HudA));
		Entries.Add(MakeVisEntry(HudB));
		Entries.Add(MakeVisEntry(View, false, { HudA }));
		Entries.Add(MakeVisEntry(View2, false, { HudA, HudB }));
		if (!TestNotNull(TEXT("controller spawned"), SpawnController(Entries))) { return; }
		TestTrue(TEXT("harness: HudA opens"), Controller->OpenUI(HudA));

		TestTrue(TEXT("harness: View opens"), Controller->OpenUI(View));
		TestTrue(TEXT("harness: View2 opens"), Controller->OpenUI(View2));
		ExpectVisibility(TEXT("both maskers open"), HudA, ESlateVisibility::Collapsed);
		TestTrue(TEXT("both maskers open: HudA hidden"), Controller->IsUIHidden(HudA));
		TestTrue(TEXT("both maskers open: HudA still open"), Controller->IsUIOpen(HudA));

		TestTrue(TEXT("View closes"), Controller->CloseUI(View));
		ExpectVisibility(TEXT("one masker left"), HudA, ESlateVisibility::Collapsed);
		TestTrue(TEXT("one masker left: HudA still hidden"), Controller->IsUIHidden(HudA));
		TestTrue(TEXT("View2 closes"), Controller->CloseUI(View2));
		ExpectVisibility(TEXT("no masker left"), HudA, ESlateVisibility::Visible);
		TestFalse(TEXT("no masker left: HudA not hidden"), Controller->IsUIHidden(HudA));

		// An id that opens while masked stays Collapsed, then appears at the end.
		TestTrue(TEXT("View2 opens again"), Controller->OpenUI(View2));
		ExpectVisibility(TEXT("masked"), HudB, ESlateVisibility::Collapsed);
		Listen();
		TestTrue(TEXT("HudB opens during the mask (a real open)"), Controller->OpenUI(HudB));
		TestTrue(TEXT("HudB is open"), Controller->IsUIOpen(HudB));
		TestTrue(TEXT("HudB announced its opening once"), Listener->Num() == 1 && Listener->Ids[0] == HudB && Listener->States[0] == true);
		ExpectVisibility(TEXT("opened during the mask"), HudB, ESlateVisibility::Collapsed);
		TestTrue(TEXT("HudB is hidden"), Controller->IsUIHidden(HudB));
		TestTrue(TEXT("View2 closes"), Controller->CloseUI(View2));
		ExpectVisibility(TEXT("mask over"), HudB, ESlateVisibility::Visible);
		ExpectVisibility(TEXT("mask over"), HudA, ESlateVisibility::Visible);

		// An id that closes while masked stays Collapsed at the end (it is closed).
		TestTrue(TEXT("View2 opens a third time"), Controller->OpenUI(View2));
		TestTrue(TEXT("HudA closes during the mask"), Controller->CloseUI(HudA));
		ExpectVisibility(TEXT("closed during the mask"), HudA, ESlateVisibility::Collapsed);
		TestTrue(TEXT("View2 closes a third time"), Controller->CloseUI(View2));
		ExpectVisibility(TEXT("mask over, HudA was closed meanwhile"), HudA, ESlateVisibility::Collapsed);
		TestFalse(TEXT("HudA is closed"), Controller->IsUIOpen(HudA));
		ExpectVisibility(TEXT("mask over, HudB stayed open"), HudB, ESlateVisibility::Visible);
		TestFalse(TEXT("nothing is hidden any more (HudA)"), Controller->IsUIHidden(HudA));
		TestFalse(TEXT("nothing is hidden any more (HudB)"), Controller->IsUIHidden(HudB));
	});

	// The spec fixes "Warning, no Error": the Warnings are counted (their wording and their moment, at start or at the opening, are not fixed).
	// Mutation: an empty / unknown / own id is applied -> IsUIHidden of it is true, or the view hides itself (Collapsed while open) -> red; no
	//           Warning for one of the three kinds -> fewer than 3 Warnings, red; an Error is logged -> the framework fails the test; the invalid
	//           id stops the loop (return instead of continue) -> HudA, listed after them, stays Visible while the view is open, red.
	It("Criterion 3: an empty, unknown or own id in HideWhileOpen is ignored with a Warning, the valid ids of the list still work", [this]()
	{
		if (!RequireWorld()) { return; }
		AddExpectedMessage(TEXT(".*"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
		BuildingTest::FWarningCounter Counter;
		TArray<FUIWidgetEntry> Entries;
		Entries.Add(MakeVisEntry(HudA));
		Entries.Add(MakeVisEntry(View, false, { NAME_None, VisUnknownId, View, HudA }));
		if (!TestNotNull(TEXT("controller spawned"), SpawnController(Entries))) { return; }
		TestTrue(TEXT("harness: HudA opens"), Controller->OpenUI(HudA));
		Listen();

		TestTrue(TEXT("the view opens"), Controller->OpenUI(View));
		ExpectVisibility(TEXT("view open"), View, ESlateVisibility::Visible);
		TestTrue(TEXT("view open: the view is open"), Controller->IsUIOpen(View));
		TestFalse(TEXT("its own id is not hidden"), Controller->IsUIHidden(View));
		TestFalse(TEXT("the empty id is not hidden"), Controller->IsUIHidden(NAME_None));
		TestFalse(TEXT("the unknown id is not hidden"), Controller->IsUIHidden(VisUnknownId));
		ExpectVisibility(TEXT("the valid id of the same list"), HudA, ESlateVisibility::Collapsed);
		TestTrue(TEXT("the valid id is hidden"), Controller->IsUIHidden(HudA));

		TestTrue(TEXT("the view closes"), Controller->CloseUI(View));
		ExpectVisibility(TEXT("view closed"), HudA, ESlateVisibility::Visible);
		ExpectVisibility(TEXT("view closed"), View, ESlateVisibility::Collapsed);
		TestEqual(TEXT("only the view announced itself (open then close)"), Listener->Num(), 2);
		Counter.Flush();
		TestTrue(*FString::Printf(TEXT("a Warning per ignored id (3 expected at least), got %d"), Counter.Warnings), Counter.Warnings >= 3);
	});

	// Edge case: a masker open at the start while the hidden widget does not exist yet (the entries are created in order): the count exists, the
	// widget is born Collapsed.
	// Mutation (critical): the mask is only applied to the widgets that exist when the masker opens -> HudA, created after, is Visible, red;
	//           the count is lost when the widget appears -> the IsUIHidden line is red; the end of the mask does not show the late widget -> red.
	It("Edge case: a masker open at start hides a HUD that is created after it (it is born Collapsed), then shows it when the masker closes", [this]()
	{
		if (!RequireWorld()) { return; }
		TArray<FUIWidgetEntry> Entries;
		Entries.Add(MakeVisEntry(View, true, { HudA }));
		Entries.Add(MakeVisEntry(HudA, true));
		if (!TestNotNull(TEXT("controller spawned"), SpawnController(Entries))) { return; }
		TestTrue(TEXT("the view is open at start"), Controller->IsUIOpen(View));
		TestTrue(TEXT("the HUD is open at start"), Controller->IsUIOpen(HudA));
		TestTrue(TEXT("the HUD is hidden"), Controller->IsUIHidden(HudA));
		ExpectVisibility(TEXT("at start"), HudA, ESlateVisibility::Collapsed);
		ExpectVisibility(TEXT("at start"), View, ESlateVisibility::Visible);

		TestTrue(TEXT("the view closes"), Controller->CloseUI(View));
		ExpectVisibility(TEXT("view closed"), HudA, ESlateVisibility::Visible);
		TestFalse(TEXT("view closed: HudA is not hidden"), Controller->IsUIHidden(HudA));
	});

	// Control of the same case with the HUD created before the masker: the rule does not depend on the order of the entries.
	// Mutation: the mask is only applied to widgets created later (the reverse bug) -> HudA stays Visible, red.
	It("Edge case: a masker open at start also hides a HUD that was created before it", [this]()
	{
		if (!RequireWorld()) { return; }
		TArray<FUIWidgetEntry> Entries;
		Entries.Add(MakeVisEntry(HudA, true));
		Entries.Add(MakeVisEntry(View, true, { HudA }));
		if (!TestNotNull(TEXT("controller spawned"), SpawnController(Entries))) { return; }
		TestTrue(TEXT("the HUD is open at start"), Controller->IsUIOpen(HudA));
		TestTrue(TEXT("the HUD is hidden"), Controller->IsUIHidden(HudA));
		ExpectVisibility(TEXT("at start"), HudA, ESlateVisibility::Collapsed);
		TestTrue(TEXT("the view closes"), Controller->CloseUI(View));
		ExpectVisibility(TEXT("view closed"), HudA, ESlateVisibility::Visible);
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
