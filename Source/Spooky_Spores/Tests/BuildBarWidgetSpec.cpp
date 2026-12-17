// Automation Spec for UBuildBarWidget (logic of the construction bar, parent of WBP_BuildBar). Pass 14b of docs/specs/construction-bar.md
// (removed at merge). Written from the spec and the public headers only: no .cpp of UI/BuildBarWidget, Building/ or the player controller was read.
//
// Criteria covered: the bar is redrawn at every change of the player's stock (OnResourceChanged and OnHotbarChanged) with the stock of that
// moment, InitializeForPlayer is idempotent (the second call, for the same or another controller, leaves one subscription on the current one),
// SelectBuilding starts the placement (unknown id refused, missing stock accepted), the widget tells the Blueprint every mode change (the bar
// hides itself while placing), NativeDestruct / NativeConstruct unbind and rebind.
//
// Harness: CreateWidget returns nullptr without a ULocalPlayer, so the widget is a NewObject of UTestBuildBarWidget (BuildingTestHelpers.h) whose
// ProcessEvent intercepts OnBarRefreshed and OnBuildModeChanged by name. The controller is an ATestUIPlayerController whose own placement component
// received the test catalog by reflection before BeginPlay and was activated (the real controller does it when the view opens; the widget needs
// the component active for SelectBuilding to be accepted: "view not open" is a refusal of the spec's API).
// The two stock signals are also broadcast by hand to test the wiring of each one alone (a real hotbar change may broadcast both).
//
// Not covered here (and why): "does not refresh when the world is tearing down" (a test world cannot be put in that state without destroying
// the objects under test: human test, reload of a save in PIE), the slot being a non focusable Button whose OnClicked calls SelectBuilding and the
// layout (Blueprint WBP_BuildBar: editor-verifier and human test), the real banner and the hidden bar (Blueprint).
// Every test lists its mutation: the change of behaviour that must turn it red.

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/BuildingTestHelpers.h"
#include "Tests/KeyBindingsTestHelpers.h"
#include "Tests/SettingsTestHelpers.h"
#include "Tests/AutomationCommon.h"
#include "InputCoreTypes.h"
#include "UI/PlayerUIWidget.h"
#include "UI/UIWidgetEntry.h"

namespace BuildBarTest
{
	inline const FBuildingSlotView* FindView(const TArray<FBuildingSlotView>& Views, FName Id)
	{
		for (const FBuildingSlotView& View : Views)
		{
			if (View.Id == Id)
			{
				return &View;
			}
		}
		return nullptr;
	}
}

BEGIN_DEFINE_SPEC(FBuildBarWidgetSpec, "SpookySpores.Building.BarWidget",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

	TUniquePtr<FTestWorldWrapper> Wrapper;
	UWorld* World = nullptr;
	BuildingTest::FRig Base;
	// Everything created by a test is kept alive until AfterEach.
	TArray<TStrongObjectPtr<UObject>> Keep;
	// Pass 14d (demolish hint): a game instance with the real key bindings subsystem, initialised with a test catalog on a unique slot.
	FSettingsTestGameInstance GameInstance;
	KeyBindingsTestPrivate::FFixture KeyFx;
	KeyBindingsTestPrivate::FRealFileGuard KeyFileGuard;
	SettingsTestPrivate::FRealSettingsFileGuard SettingsFileGuard;
	FString SettingsSlot;
	bool bKeysUp = false;
	UKeyBindingsSubsystem* Keys = nullptr;

	bool Open();
	// Open() + a game instance whose key bindings subsystem knows a catalog (with a "BuildDemolish" row on the Delete key, or without it).
	bool OpenWithKeys(bool bWithDemolishRow);
	ATestUIPlayerController* SpawnController();
	UTestBuildBarWidget* MakeWidget(ATestUIPlayerController* Owner);

END_DEFINE_SPEC(FBuildBarWidgetSpec)

bool FBuildBarWidgetSpec::OpenWithKeys(bool bWithDemolishRow)
{
	KeyFileGuard.Capture();
	SettingsFileGuard.Capture();
	bKeysUp = true;
	KeyFx.Build();
	SettingsSlot = SettingsTestPrivate::MakeUniqueSlotName(TEXT("BuildBarHint"));
	if (!Open() || !TestTrue(TEXT("harness: a game instance was plugged into the world"), GameInstance.Setup(World)))
	{
		return false;
	}
	// The real settings subsystem of the instance must not write the player's file at teardown: unique slot.
	FSettingDefinition FovDef;
	if (USettingsSubsystem* Settings = GameInstance.GetSettings(); Settings != nullptr && SettingsTestPrivate::FindFovDefinition(FovDef))
	{
		Settings->InitializeFromDefinitions({ FovDef }, SettingsSlot);
	}
	Keys = GameInstance.Instance->GetSubsystem<UKeyBindingsSubsystem>();
	if (!TestNotNull(TEXT("harness: the game instance has a key bindings subsystem"), Keys))
	{
		return false;
	}
	if (bWithDemolishRow)
	{
		UInputAction* Demolish = KeyFx.NewAction();
		KeyFx.ImcGameplay->MapKey(Demolish, EKeys::Delete);
		KeyFx.AddRow(FName(TEXT("BuildDemolish")), true, FText::FromString(TEXT("Construction")),
			{ KeyBindingsTestPrivate::FFixture::MakeTarget(KeyFx.ImcGameplay, Demolish, EKeys::Delete, KeyBindingsTestPrivate::GroupExploration) });
	}
	Keys->InitializeFromCatalog(KeyFx.Catalog, KeyFx.SlotName);
	return true;
}

bool FBuildBarWidgetSpec::Open()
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

ATestUIPlayerController* FBuildBarWidgetSpec::SpawnController()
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
	Controller->FinishSpawning(FTransform::Identity);
	Placement->Activate();
	if (!TestTrue(TEXT("harness: the placement component of the controller is active"), Placement->IsActive()))
	{
		return nullptr;
	}
	return Controller;
}

UTestBuildBarWidget* FBuildBarWidgetSpec::MakeWidget(ATestUIPlayerController* Owner)
{
	UTestBuildBarWidget* Widget = NewObject<UTestBuildBarWidget>(Owner, UTestBuildBarWidget::StaticClass(), NAME_None, RF_Transient);
	Keep.Add(TStrongObjectPtr<UObject>(Widget));
	return Widget;
}

void FBuildBarWidgetSpec::Define()
{
	using namespace BuildingTest;
	using namespace BuildBarTest;

	BeforeEach([this]()
	{
		Keep.Reset();
		Base.Reset();
		Wrapper.Reset();
		World = nullptr;
		bKeysUp = false;
		Keys = nullptr;
	});

	AfterEach([this]()
	{
		Keep.Reset();
		Keys = nullptr;
		GameInstance.Teardown(); // Deinitialize of the subsystems may write: only to the unique test slots, deleted below
		Base.Reset();
		Wrapper.Reset();
		World = nullptr;
		if (bKeysUp)
		{
			KeyFx.Cleanup();
			SettingsTestPrivate::DeleteSlot(SettingsSlot);
			KeyFileGuard.Verify(*this);
			SettingsFileGuard.Verify(*this);
			bKeysUp = false;
		}
	});

	// Mutation (critical): the widget does not subscribe to OnResourceChanged -> the inventory lines are red; not to OnHotbarChanged -> the
	//           hotbar line is red (a stock held on the bar would never redraw the slots); the refresh runs BEFORE the stock is updated or reads a
	//           cached snapshot -> the Owned values are stale, red; the views are not the subsystem's (one per catalog entry) -> the count is red;
	//           a slot whose cost is short is marked affordable (or the reverse) -> the bAffordable lines are red.
	It("Refresh: every change of the player's stock redraws the slots with the stock of that moment", [this]()
	{
		if (!Open()) { return; }
		ATestUIPlayerController* Controller = SpawnController();
		if (Controller == nullptr) { return; }
		UTestBuildBarWidget* Widget = MakeWidget(Controller);
		IPlayerUIWidget::Execute_InitializeForPlayer(Widget, Controller, nullptr);

		// Wiring of each signal alone (the baseline is taken after the init: whether it refreshes at once is not judged).
		int32 Count = Widget->RefreshCount;
		Base.Inventory->OnResourceChanged.Broadcast(EResourceType::Wood, 0);
		TestEqual(TEXT("one OnResourceChanged = one refresh"), Widget->RefreshCount, Count + 1);
		Count = Widget->RefreshCount;
		Base.Hotbar->OnHotbarChanged.Broadcast(0);
		TestEqual(TEXT("one OnHotbarChanged = one refresh"), Widget->RefreshCount, Count + 1);

		// Content: the real inventory change, seen from the event.
		Count = Widget->RefreshCount;
		TestTrue(TEXT("harness: 3 wood into the inventory"), Base.Inventory->TryAddResource(EResourceType::Wood, 3));
		TestEqual(TEXT("an inventory change = one refresh"), Widget->RefreshCount, Count + 1);
		TestEqual(TEXT("one view per catalog entry"), Widget->LastViews.Num(), 7);
		const FBuildingSlotView* Wall = FindView(Widget->LastViews, BuildingTest::Wall());
		const FBuildingSlotView* Lumber = FindView(Widget->LastViews, BuildingTest::Lumber());
		if (!TestTrue(TEXT("the Wall and Lumber views are there"), Wall != nullptr && Lumber != nullptr)) { return; }
		const FCostLine* WallWood = FindLine(Wall->Costs, EResourceType::Wood);
		const FCostLine* LumberWood = FindLine(Lumber->Costs, EResourceType::Wood);
		if (!TestTrue(TEXT("both cost lines exist"), WallWood != nullptr && LumberWood != nullptr)) { return; }
		TestEqual(TEXT("Wall: 3 wood owned at the moment of the refresh"), WallWood->Owned, 3);
		TestEqual(TEXT("Wall: 2 wood required"), WallWood->Required, 2);
		TestTrue(TEXT("Wall (2 wood) is affordable with 3"), Wall->bAffordable);
		TestEqual(TEXT("Lumber: 5 wood required"), LumberWood->Required, 5);
		TestFalse(TEXT("Lumber (5 wood) is not affordable with 3"), Lumber->bAffordable);

		// A stock that arrives through the bar (the player's pickups go to the bar first).
		Count = Widget->RefreshCount;
		TestTrue(TEXT("harness: 2 more wood for the player"), Base.Hotbar->TryAddPlayerResource(EResourceType::Wood, 2));
		TestTrue(TEXT("a change of the bar redraws the slots"), Widget->RefreshCount > Count);
		Lumber = FindView(Widget->LastViews, BuildingTest::Lumber());
		if (!TestNotNull(TEXT("the Lumber view is there"), Lumber)) { return; }
		TestTrue(TEXT("Lumber (5 wood) is affordable with 5 (bar + inventory)"), Lumber->bAffordable);
		TestEqual(TEXT("Lumber: 5 wood owned"), FindLine(Lumber->Costs, EResourceType::Wood)->Owned, 5);
	});

	// Mutation: InitializeForPlayer does not unbind first -> a second call doubles the refreshes (the subscription of the old call stays) or,
	//           on another controller, the mode events of the OLD placement component still reach the widget -> red.
	It("InitializeForPlayer is idempotent: called again, for the same or another controller, one subscription remains and it is the current one", [this]()
	{
		if (!Open()) { return; }
		ATestUIPlayerController* First = SpawnController();
		ATestUIPlayerController* Second = SpawnController();
		if (First == nullptr || Second == nullptr) { return; }
		UTestBuildBarWidget* Widget = MakeWidget(First);
		IPlayerUIWidget::Execute_InitializeForPlayer(Widget, First, nullptr);
		IPlayerUIWidget::Execute_InitializeForPlayer(Widget, First, nullptr);
		IPlayerUIWidget::Execute_InitializeForPlayer(Widget, First, nullptr);

		int32 Count = Widget->RefreshCount;
		Base.Inventory->OnResourceChanged.Broadcast(EResourceType::Wood, 0);
		TestEqual(TEXT("three inits: one refresh per OnResourceChanged"), Widget->RefreshCount, Count + 1);
		Count = Widget->RefreshCount;
		Base.Hotbar->OnHotbarChanged.Broadcast(0);
		TestEqual(TEXT("three inits: one refresh per OnHotbarChanged"), Widget->RefreshCount, Count + 1);
		const int32 ModesBefore = Widget->Modes.Num(); // whether the init announces the current mode is not judged
		TestTrue(TEXT("harness: SelectEntry on the first controller"), First->GetBuildPlacement()->SelectEntry(Wall()));
		TestEqual(TEXT("three inits: one mode event for one change"), Widget->Modes.Num(), ModesBefore + 1);
		First->GetBuildPlacement()->HandleCancel();

		// Possession of another pawn / controller: the widget now follows the second placement component.
		IPlayerUIWidget::Execute_InitializeForPlayer(Widget, Second, nullptr);
		const int32 Heard = Widget->Modes.Num();
		TestTrue(TEXT("harness: SelectEntry on the first (old) controller"), First->GetBuildPlacement()->SelectEntry(Wall()));
		TestEqual(TEXT("the old controller's mode changes no longer reach the widget"), Widget->Modes.Num(), Heard);
		ExpectMode(*this, TEXT("the widget does not report the old controller's mode"), Widget->GetBuildMode(), EBuildMode::Browsing);
		TestTrue(TEXT("harness: SelectEntry on the second controller"), Second->GetBuildPlacement()->SelectEntry(Lumber()));
		TestEqual(TEXT("the new controller's mode change reaches the widget once"), Widget->Modes.Num(), Heard + 1);
		ExpectMode(*this, TEXT("the widget reports the new controller's mode"), Widget->GetBuildMode(), EBuildMode::Placing);

		Count = Widget->RefreshCount;
		Base.Inventory->OnResourceChanged.Broadcast(EResourceType::Wood, 0);
		TestEqual(TEXT("after the re-init: still one refresh per signal"), Widget->RefreshCount, Count + 1);
	});

	// Mutation: SelectBuilding does not go through the placement component (the mode stays Browsing) -> red; an unknown id is accepted -> red;
	//           a slot whose cost is not owned is refused (the spec: selectable, only the pose is refused) -> the Lumber line is red; the
	//           widget does not announce the change to the Blueprint (the bar is not hidden) -> the mode event lines are red; the id getter is
	//           not the placement's -> red; an inactive component (view closed) is accepted -> red.
	It("SelectBuilding: unknown id refused, a slot whose cost is missing accepted, the Blueprint is told Placing then Browsing, a closed view refuses", [this]()
	{
		// The unknown id may log a Warning (the spec fixes none).
		AddExpectedMessage(TEXT(".*"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
		if (!Open()) { return; }
		ATestUIPlayerController* Controller = SpawnController();
		if (Controller == nullptr) { return; }
		UTestBuildBarWidget* Widget = MakeWidget(Controller);

		TestFalse(TEXT("a widget that was never initialised refuses"), Widget->SelectBuilding(Wall()));
		ExpectMode(*this, TEXT("never initialised"), Widget->GetBuildMode(), EBuildMode::Browsing);
		TestTrue(TEXT("never initialised: no selected id"), Widget->GetSelectedBuildingId() == NAME_None);

		IPlayerUIWidget::Execute_InitializeForPlayer(Widget, Controller, nullptr);
		const int32 ModesBefore = Widget->Modes.Num(); // whether the init announces the current mode is not judged
		TestFalse(TEXT("an unknown id is refused"), Widget->SelectBuilding(FName(TEXT("Nope"))));
		ExpectMode(*this, TEXT("after the unknown id"), Widget->GetBuildMode(), EBuildMode::Browsing);
		TestEqual(TEXT("no mode event"), Widget->Modes.Num(), ModesBefore);

		if (!TestEqual(TEXT("harness: the player owns no wood"), Base.Owned(EResourceType::Wood), 0)) { return; }
		TestTrue(TEXT("Lumber (5 wood, none owned) is selectable"), Widget->SelectBuilding(Lumber()));
		ExpectMode(*this, TEXT("the widget reports Placing"), Widget->GetBuildMode(), EBuildMode::Placing);
		TestTrue(TEXT("the widget reports the selected id"), Widget->GetSelectedBuildingId() == Lumber());
		ExpectMode(*this, TEXT("the placement component is in Placing"), Controller->GetBuildPlacement()->GetMode(), EBuildMode::Placing);
		if (!TestEqual(TEXT("one mode event"), Widget->Modes.Num(), ModesBefore + 1)) { return; }
		ExpectMode(*this, TEXT("the event says Placing"), Widget->Modes[ModesBefore], EBuildMode::Placing);

		Controller->GetBuildPlacement()->HandleCancel();
		ExpectMode(*this, TEXT("after the right click the widget reports Browsing"), Widget->GetBuildMode(), EBuildMode::Browsing);
		TestTrue(TEXT("no selected id any more"), Widget->GetSelectedBuildingId() == NAME_None);
		if (!TestEqual(TEXT("a second mode event"), Widget->Modes.Num(), ModesBefore + 2)) { return; }
		ExpectMode(*this, TEXT("the event says Browsing (the bar is shown again)"), Widget->Modes[ModesBefore + 1], EBuildMode::Browsing);

		Controller->GetBuildPlacement()->Deactivate();
		TestFalse(TEXT("view closed (component inactive): the selection is refused"), Widget->SelectBuilding(Wall()));
		ExpectMode(*this, TEXT("view closed: still Browsing"), Widget->GetBuildMode(), EBuildMode::Browsing);
	});

	// Header contract (NativeDestruct unbinds, NativeConstruct rebinds after RemoveFromParent + AddToViewport; not stated in the spec).
	// Mutation: NativeDestruct does not unbind (a removed widget keeps redrawing, possibly in a dying world) -> the "+0" lines are red;
	//           NativeConstruct does not rebind (a widget put back on the screen stays frozen) -> the last lines are red.
	It("NativeDestruct stops the refreshes and the mode events, NativeConstruct brings them back", [this]()
	{
		if (!Open()) { return; }
		ATestUIPlayerController* Controller = SpawnController();
		if (Controller == nullptr) { return; }
		UTestBuildBarWidget* Widget = MakeWidget(Controller);
		IPlayerUIWidget::Execute_InitializeForPlayer(Widget, Controller, nullptr);
		Widget->CallNativeConstruct(); // init then added to the viewport: must not double the subscription
		int32 Count = Widget->RefreshCount;
		Base.Inventory->OnResourceChanged.Broadcast(EResourceType::Wood, 0);
		TestEqual(TEXT("init then construct: one refresh per signal"), Widget->RefreshCount, Count + 1);

		Widget->CallNativeDestruct();
		Count = Widget->RefreshCount;
		const int32 Heard = Widget->Modes.Num();
		Base.Inventory->OnResourceChanged.Broadcast(EResourceType::Wood, 0);
		Base.Hotbar->OnHotbarChanged.Broadcast(0);
		TestTrue(TEXT("harness: SelectEntry on the controller"), Controller->GetBuildPlacement()->SelectEntry(Wall()));
		TestEqual(TEXT("after NativeDestruct: no refresh"), Widget->RefreshCount, Count);
		TestEqual(TEXT("after NativeDestruct: no mode event"), Widget->Modes.Num(), Heard);
		Controller->GetBuildPlacement()->HandleCancel();

		Widget->CallNativeConstruct();
		Count = Widget->RefreshCount;
		Base.Inventory->OnResourceChanged.Broadcast(EResourceType::Wood, 0);
		TestEqual(TEXT("after NativeConstruct again: one refresh per signal"), Widget->RefreshCount, Count + 1);
		const int32 HeardAgain = Widget->Modes.Num();
		TestTrue(TEXT("harness: SelectEntry on the controller again"), Controller->GetBuildPlacement()->SelectEntry(Wall()));
		TestEqual(TEXT("after NativeConstruct again: the mode event is back"), Widget->Modes.Num(), HeardAgain + 1);
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// Pass 14d (docs/specs/14d.md, removed at merge; spec and public headers only)
	// ------------------------------------------------------------------------------------------------------------------------------

	// The wording is not asserted (the spec marks it "a valider"): only that each refusal has its own readable text.
	// Mutation: two refusals share a text (a copy-paste in the switch) -> the distinct line is red; TooSteep has no text (the new enum value falls
	//           in the default branch) -> its non empty line is red; None or NotEnoughResources shows a text (the banner would show a refusal
	//           when there is none) -> the last two lines are red.
	It("GetRefusalText: five distinct non empty texts, nothing for None and NotEnoughResources", [this]()
	{
		if (!Open()) { return; }
		ATestUIPlayerController* Controller = SpawnController();
		if (Controller == nullptr) { return; }
		const UTestBuildBarWidget* Widget = MakeWidget(Controller);
		const TArray<EBuildRefusal> Refusals = { EBuildRefusal::OnLockedPath, EBuildRefusal::OutOfZone, EBuildRefusal::Occupied,
			EBuildRefusal::BlockedByActor, EBuildRefusal::TooSteep };
		TSet<FString> Seen;
		for (const EBuildRefusal Refusal : Refusals)
		{
			const FString Name = StaticEnum<EBuildRefusal>()->GetNameStringByValue(static_cast<int64>(Refusal));
			const FString Text = Widget->GetRefusalText(Refusal).ToString();
			TestFalse(*FString::Printf(TEXT("%s has a text"), *Name), Text.IsEmpty());
			TestFalse(*FString::Printf(TEXT("the text of %s ('%s') is not the one of another refusal"), *Name, *Text), Seen.Contains(Text));
			Seen.Add(Text);
		}
		TestTrue(TEXT("None: no text"), Widget->GetRefusalText(EBuildRefusal::None).IsEmpty());
		TestTrue(TEXT("NotEnoughResources: no text (the cost has its own display)"), Widget->GetRefusalText(EBuildRefusal::NotEnoughResources).IsEmpty());
	});

	// The relay of the event of the component to the Blueprint (the banner text). The component is driven by hand (its ghost needs a viewport here:
	// the real refusals are in BuildPlacementSpec).
	// Mutation: the widget never subscribes -> the first line is red; the relayed value is not the one received (None, or the previous one) -> the
	//           value lines are red; InitializeForPlayer does not unbind first -> three inits double the events, red; NativeDestruct does not
	//           unbind -> the "+0" line is red; NativeConstruct does not rebind -> the last line is red.
	It("OnGhostRefusalChanged: the widget relays each refusal of the placement component to the Blueprint, once, until it is destroyed", [this]()
	{
		if (!Open()) { return; }
		ATestUIPlayerController* Controller = SpawnController();
		if (Controller == nullptr) { return; }
		UTestBuildBarWidget* Widget = MakeWidget(Controller);
		IPlayerUIWidget::Execute_InitializeForPlayer(Widget, Controller, nullptr);
		IPlayerUIWidget::Execute_InitializeForPlayer(Widget, Controller, nullptr);
		IPlayerUIWidget::Execute_InitializeForPlayer(Widget, Controller, nullptr);
		UBuildPlacementComponent* Placement = Controller->GetBuildPlacement();

		const int32 Baseline = Widget->GhostRefusals.Num(); // whether the init announces the current refusal is not judged
		Placement->OnGhostRefusalChanged.Broadcast(EBuildRefusal::Occupied);
		if (!TestEqual(TEXT("three inits: one event for one refusal"), Widget->GhostRefusals.Num(), Baseline + 1)) { return; }
		TestTrue(TEXT("the event carries Occupied"), Widget->GhostRefusals.Last() == EBuildRefusal::Occupied);
		Placement->OnGhostRefusalChanged.Broadcast(EBuildRefusal::TooSteep);
		if (!TestEqual(TEXT("a second refusal: a second event"), Widget->GhostRefusals.Num(), Baseline + 2)) { return; }
		TestTrue(TEXT("the event carries TooSteep"), Widget->GhostRefusals.Last() == EBuildRefusal::TooSteep);

		Widget->CallNativeDestruct();
		Placement->OnGhostRefusalChanged.Broadcast(EBuildRefusal::OnLockedPath);
		TestEqual(TEXT("after NativeDestruct: no event"), Widget->GhostRefusals.Num(), Baseline + 2);
		Widget->CallNativeConstruct();
		Placement->OnGhostRefusalChanged.Broadcast(EBuildRefusal::OutOfZone);
		if (!TestEqual(TEXT("after NativeConstruct: the event is back, once"), Widget->GhostRefusals.Num(), Baseline + 3)) { return; }
		TestTrue(TEXT("and it carries OutOfZone"), Widget->GhostRefusals.Last() == EBuildRefusal::OutOfZone);
	});

	// The hint is "<key> : demolir" where the key is the committed key of the row "BuildDemolish": the display name of the key is what is checked.
	// Case sensitive on purpose (FString::Contains ignores the case by default): the remapped key is K, which "demolir" cannot contain.
	// Mutation (critical): the key is hard-coded (Delete) or read from the default / pending key instead of the committed one -> the remapped
	//           line is red; the hint is not gated by the mode (shown while placing or repairing, where Delete does nothing) -> the empty lines
	//           are red; the hint is computed once (at init) -> the remapped line is red; it is empty in Browsing -> the first line is red.
	It("GetDemolishHint: the key of BuildDemolish in Browsing (the new one after a remap), nothing while Placing or Repairing", [this]()
	{
		if (!OpenWithKeys(true)) { return; }
		ATestUIPlayerController* Controller = SpawnController();
		if (Controller == nullptr) { return; }
		UTestBuildBarWidget* Widget = MakeWidget(Controller);
		IPlayerUIWidget::Execute_InitializeForPlayer(Widget, Controller, nullptr);
		UBuildPlacementComponent* Placement = Controller->GetBuildPlacement();
		const FString DeleteName = EKeys::Delete.GetDisplayName().ToString();
		const FString RemappedName = EKeys::K.GetDisplayName().ToString();
		if (!TestTrue(TEXT("harness: the two key names are not the same"), DeleteName != RemappedName)) { return; }
		const auto Hint = [Widget]() { return Widget->GetDemolishHint().ToString(); };

		TestTrue(*FString::Printf(TEXT("Browsing: the hint names the key (%s), got '%s'"), *DeleteName, *Hint()), Hint().Contains(DeleteName, ESearchCase::CaseSensitive));

		TestTrue(TEXT("harness: SelectEntry(Wall)"), Placement->SelectEntry(Wall()));
		TestTrue(*FString::Printf(TEXT("Placing: no hint, got '%s'"), *Hint()), Hint().IsEmpty());
		Placement->HandleCancel();
		TestTrue(TEXT("back to Browsing: the hint is back"), Hint().Contains(DeleteName, ESearchCase::CaseSensitive));

		Placement->SetRepairMode(true);
		if (!TestTrue(TEXT("harness: Repairing"), Placement->GetMode() == EBuildMode::Repairing)) { return; }
		TestTrue(*FString::Printf(TEXT("Repairing: no hint, got '%s'"), *Hint()), Hint().IsEmpty());
		Placement->SetRepairMode(false);

		FText Refusal;
		if (!TestTrue(TEXT("harness: the row is remapped to K"), Keys->TrySetPendingKey(FName(TEXT("BuildDemolish")), EKeys::K, Refusal) && Keys->SaveAndApply(Refusal))) { return; }
		const FString Remapped = Hint();
		TestTrue(*FString::Printf(TEXT("after the remap the hint names the new key (%s), got '%s'"), *RemappedName, *Remapped), Remapped.Contains(RemappedName, ESearchCase::CaseSensitive));
		TestFalse(TEXT("and no longer the old one"), Remapped.Contains(DeleteName, ESearchCase::CaseSensitive));
	});

	// Mutation: no subsystem is dereferenced (crash) or the hint shows a placeholder ("??", "None", only " : demolir") -> red.
	It("GetDemolishHint: empty without a key bindings subsystem", [this]()
	{
		AddExpectedMessage(TEXT(".*"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
		if (!Open()) { return; }
		TestNull(TEXT("harness: this world has no game instance, hence no key bindings subsystem"), World->GetGameInstance());
		ATestUIPlayerController* Controller = SpawnController();
		if (Controller == nullptr) { return; }
		UTestBuildBarWidget* Widget = MakeWidget(Controller);
		IPlayerUIWidget::Execute_InitializeForPlayer(Widget, Controller, nullptr);
		ExpectMode(*this, TEXT("harness"), Widget->GetBuildMode(), EBuildMode::Browsing);
		TestTrue(*FString::Printf(TEXT("Browsing without subsystem: empty, got '%s'"), *Widget->GetDemolishHint().ToString()), Widget->GetDemolishHint().IsEmpty());
	});

	// Mutation: a row without key shows a placeholder or only the text without a key (" : demolir") -> red.
	It("GetDemolishHint: empty when the catalog has no BuildDemolish row", [this]()
	{
		// GetCommittedKey of an unknown row logs a Warning (never an Error).
		AddExpectedMessage(TEXT(".*"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
		if (!OpenWithKeys(false)) { return; }
		ATestUIPlayerController* Controller = SpawnController();
		if (Controller == nullptr) { return; }
		UTestBuildBarWidget* Widget = MakeWidget(Controller);
		IPlayerUIWidget::Execute_InitializeForPlayer(Widget, Controller, nullptr);
		ExpectMode(*this, TEXT("harness"), Widget->GetBuildMode(), EBuildMode::Browsing);
		TestTrue(*FString::Printf(TEXT("Browsing, row without key: empty, got '%s'"), *Widget->GetDemolishHint().ToString()), Widget->GetDemolishHint().IsEmpty());
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
