// Automation Specs for the key remapping UI logic: UControlsPanelWidget (rows, key relay during a capture, close / destroy) and the Escape
// guard of the PlayerController while a capture is running or has just ended.
// Source of truth: docs/specs/key-remapping.md (removed at merge), acceptance criteria 9 and 10, section "Capture", "Echap" and its edge cases.
// Written from the spec only.
//
// World: FTestWorldWrapper Game world + a real UGameInstance (FSettingsTestGameInstance): the real UKeyBindingsSubsystem created by the instance
// is re-initialized with the fixture catalog and a unique slot (InitializeFromCatalog), as the settings specs do with USettingsSubsystem.
// The controller is ATestUIPlayerController (Tests/PlayerUITestHelpers.h) with one UI entry "Settings"; it is never given an input component
// (RunInputSetup would run the production SetupInputComponent, which may replace the catalog of the subsystem).
// The abstract widgets are exercised through the concrete subclasses of Tests/KeyBindingsTestHelpers.h (rows come from the CreateRowWidget seam).
// Every test lists its mutation: the change of behaviour that must turn it red.
//
// Assumptions (spec gaps, see the report): the panel builds its rows in SetupForTest; it subscribes to the controller's OnUIOpenChanged in
// InitializeForPlayer and reacts to the entry "Settings"; OnRowRefreshed / OnRowsRebuilt are Blueprint events (intercepted in ProcessEvent);
// outside a capture the panel does not consume keys; CreateRowWidget has the signature of UTestControlsPanel.
//
// Not automatable: the controller calling ResolveIMC inside ApplyMappingContext (test controllers override that seam, a real one needs a ULocalPlayer): human test.
// Not automated here: the capture start from the row button (OnClicked), the keyboard focus of the panel, the real Slate / Enhanced Input order of
// Escape, the tab change of the settings menu, the layout, the amber border, the fixed save button.

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/KeyBindingsTestHelpers.h"
#include "Tests/PlayerUITestHelpers.h"
#include "Tests/SettingsTestHelpers.h"
#include "Core/Controller/Spooky_SporesPlayerController.h"
#include "Input/Reply.h"
#include "KeyBindings/KeyBindingCatalog.h"
#include "KeyBindings/KeyBindingsSubsystem.h"
#include "Settings/ControlsPanelWidget.h"
#include "Settings/KeyBindingRowWidget.h"
#include "UI/PlayerUIWidget.h"
#include "UI/UIWidgetEntry.h"
#include "Engine/World.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"
#include "Tests/AutomationCommon.h"

BEGIN_DEFINE_SPEC(FControlsPanelSpec, "SpookySpores.KeyBindings.Panel",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

	TUniquePtr<FTestWorldWrapper> Wrapper;
	UWorld* World = nullptr;
	FSettingsTestGameInstance GameInstance;
	KeyBindingsTestPrivate::FFixture Fx;
	KeyBindingsTestPrivate::FRealFileGuard RealFileGuard;
	SettingsTestPrivate::FRealSettingsFileGuard RealSettingsGuard;
	FString SettingsSlot;
	bool bReady = false;
	UKeyBindingsSubsystem* Sub = nullptr;
	ATestUIPlayerController* Controller = nullptr;
	TStrongObjectPtr<UTestControlsPanel> Panel;

	bool RequireHarness();
	// A panel owned by the game instance, RowClass filled, bound widgets created. Not set up yet.
	UTestControlsPanel* MakePanel();
	// TrySetPendingKey that must be accepted.
	bool Pend(FName Id, const FKey& Key);

END_DEFINE_SPEC(FControlsPanelSpec)

bool FControlsPanelSpec::RequireHarness()
{
	if (!bReady)
	{
		AddError(TEXT("Harness problem (test world, game instance, subsystem or controller unavailable): the assertions of this test did not run."));
	}
	return bReady;
}

UTestControlsPanel* FControlsPanelSpec::MakePanel()
{
	FScopedAllowAbstractClassAllocation AllowAbstract;
	UTestControlsPanel* Created = NewObject<UTestControlsPanel>(GameInstance.Instance.Get(), UTestControlsPanel::StaticClass(), NAME_None, RF_Transient);
	if (Created != nullptr)
	{
		// RowClass is a property of the spec; the seam of the test panel ignores it, but a panel may refuse to build without one.
		if (FObjectProperty* Property = FindFProperty<FObjectProperty>(Created->GetClass(), TEXT("RowClass")))
		{
			Property->SetObjectPropertyValue_InContainer(Created, UTestKeyBindingRow::StaticClass());
		}
		Created->Initialize();
	}
	Panel.Reset(Created);
	return Created;
}

bool FControlsPanelSpec::Pend(FName Id, const FKey& Key)
{
	FText Refusal;
	return TestTrue(FString::Printf(TEXT("harness: TrySetPendingKey(%s, %s) is accepted"), *Id.ToString(), *KeyBindingsTestPrivate::KeyLabel(Key)),
	                Sub->TrySetPendingKey(Id, Key, Refusal));
}

void FControlsPanelSpec::Define()
{
	using namespace KeyBindingsTestPrivate;

	BeforeEach([this]()
	{
		bReady = false;
		RealFileGuard.Capture();
		RealSettingsGuard.Capture();
		Fx.Build();
		SettingsSlot = SettingsTestPrivate::MakeUniqueSlotName(TEXT("KeyBindingsPanel"));
		Wrapper = MakeUnique<FTestWorldWrapper>();
		if (!Wrapper->CreateTestWorld(EWorldType::Game) || !Wrapper->BeginPlayInTestWorld())
		{
			return;
		}
		World = Wrapper->GetTestWorld();
		if (!GameInstance.Setup(World))
		{
			return;
		}
		// The real settings subsystem of the instance must not write the player's file at teardown: unique slot.
		FSettingDefinition FovDef;
		if (USettingsSubsystem* Settings = GameInstance.GetSettings(); Settings != nullptr && SettingsTestPrivate::FindFovDefinition(FovDef))
		{
			Settings->InitializeFromDefinitions({ FovDef }, SettingsSlot);
		}
		Sub = GameInstance.Instance->GetSubsystem<UKeyBindingsSubsystem>();
		if (Sub == nullptr)
		{
			return;
		}
		Sub->InitializeFromCatalog(Fx.Catalog, Fx.SlotName);

		FUIWidgetEntry Entry;
		Entry.Id = SettingsUIId;
		Entry.WidgetClass = UTestPlayerUIWidget::StaticClass();
		Entry.bPausesGame = true;
		TArray<FUIWidgetEntry> Entries;
		Entries.Add(Entry);
		Controller = World->SpawnActorDeferred<ATestUIPlayerController>(
			ATestUIPlayerController::StaticClass(), FTransform::Identity, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (Controller == nullptr)
		{
			return;
		}
		Controller->SetEntries(Entries);
		Controller->SetEscapeMenuId(SettingsUIId);
		Controller->FinishSpawning(FTransform::Identity);
		bReady = true;
	});

	AfterEach([this]()
	{
		Panel.Reset();
		Controller = nullptr;
		Sub = nullptr;
		GameInstance.Teardown(); // Deinitialize of the subsystems may write: only to the unique test slots, deleted below
		Wrapper.Reset();
		World = nullptr;
		bReady = false;
		Fx.Cleanup();
		SettingsTestPrivate::DeleteSlot(SettingsSlot);
		RealFileGuard.Verify(*this);
		RealSettingsGuard.Verify(*this);
	});

	// ---------------------------------------------------------------------------------------------------------------
	// Rows
	// ---------------------------------------------------------------------------------------------------------------

	// Mutation: the panel builds no row, or only some -> the counts turn red; the rows are built in another order than the catalog -> the id loop
	//           turns red; a row is created but not given its id (Setup not called) -> its id line turns red; OnRowsRebuilt never fires -> red.
	It("Behaviour: the panel builds one row widget per catalog row in catalog order", [this]()
	{
		if (!RequireHarness()) { return; }
		UTestControlsPanel* Created = MakePanel();
		if (!TestNotNull(TEXT("panel created"), Created)) { return; }
		Created->SetupForTest(Sub);

		const auto& Rows = Sub->GetRows();
		const auto& Widgets = Created->GetRowWidgets();
		TestEqual(TEXT("the subsystem exposes the whole catalog"), Rows.Num(), Fx.RowIds.Num());
		if (!TestEqual(TEXT("one row widget per catalog row"), Widgets.Num(), Rows.Num())) { return; }
		TestEqual(TEXT("each of them came from the CreateRowWidget seam"), Created->CreatedRows.Num(), Rows.Num());
		for (int32 Index = 0; Index < Rows.Num(); ++Index)
		{
			UObject* Raw = Widgets[Index];
			const UKeyBindingRowWidget* Widget = Cast<UKeyBindingRowWidget>(Raw);
			if (TestNotNull(*FString::Printf(TEXT("row widget %d"), Index), Widget))
			{
				TestTrue(*FString::Printf(TEXT("row widget %d shows %s"), Index, *Rows[Index].Id.ToString()), Widget->GetRowId() == Rows[Index].Id);
			}
		}
		TestTrue(TEXT("OnRowsRebuilt was sent to the Blueprint"), Created->RowsRebuiltEventCount >= 1);
	});

	// Mutation: the rows do not listen to the subsystem -> no refresh at all, red; only the edited row refreshes -> the other row's line turns red
	//           (the conflict of a row is shown on the OTHER row); a capture start does not refresh the row -> its line turns red.
	It("Behaviour: rows refresh when a pending key a conflict or a capture changes", [this]()
	{
		if (!RequireHarness()) { return; }
		UTestControlsPanel* Created = MakePanel();
		if (!TestNotNull(TEXT("panel created"), Created)) { return; }
		Created->SetupForTest(Sub);
		UTestKeyBindingRow* JumpRow = Created->FindCreatedRow(IdJump);
		UTestKeyBindingRow* SprintRow = Created->FindCreatedRow(IdSprint);
		UTestKeyBindingRow* UseRow = Created->FindCreatedRow(IdUseItem);
		if (!TestTrue(TEXT("harness: the rows were found"), JumpRow != nullptr && SprintRow != nullptr && UseRow != nullptr)) { return; }

		int32 JumpBefore = JumpRow->RefreshEventCount;
		if (!Pend(IdJump, EKeys::F)) { return; }
		TestTrue(TEXT("the edited row refreshed"), JumpRow->RefreshEventCount > JumpBefore);

		JumpBefore = JumpRow->RefreshEventCount;
		if (!Pend(IdSprint, EKeys::F)) { return; } // creates a conflict: Jump must show it
		TestTrue(TEXT("the row that now conflicts refreshed too"), JumpRow->RefreshEventCount > JumpBefore);

		const int32 UseBefore = UseRow->RefreshEventCount;
		TestTrue(TEXT("capture"), Sub->BeginCapture(IdUseItem));
		TestTrue(TEXT("the capturing row refreshed"), UseRow->RefreshEventCount > UseBefore);
	});

	// ---------------------------------------------------------------------------------------------------------------
	// Capture relay
	// ---------------------------------------------------------------------------------------------------------------

	// Mutation: the panel consumes keys outside a capture (Tab and others stop working) -> the first line turns red; the key is not relayed to
	//           HandleCaptureKey -> the pending line turns red; a refused key is not consumed (the key leaks to the focused button) or ends the capture
	//           -> the Tilde lines turn red; the refusal is not exposed -> its line turns red; Escape is consumed without ending the capture
	//           or resets the key -> the Escape lines turn red.
	It("Criterion 10: the panel relays keys to the capture and consumes every key while capturing", [this]()
	{
		if (!RequireHarness()) { return; }
		UTestControlsPanel* Created = MakePanel();
		if (!TestNotNull(TEXT("panel created"), Created)) { return; }
		Created->SetupForTest(Sub);

		TestFalse(TEXT("outside a capture a key is not consumed"), Created->CallPreviewKeyDown(EKeys::F).IsEventHandled());
		KeyBindingsTestPrivate::ExpectKey(*this, TEXT("outside a capture the key changed nothing"), Sub->GetPendingKey(IdJump), EKeys::SpaceBar);

		TestTrue(TEXT("capture"), Sub->BeginCapture(IdJump));
		TestTrue(TEXT("a refused key is consumed"), Created->CallPreviewKeyDown(EKeys::Tilde).IsEventHandled());
		TestTrue(TEXT("the capture goes on"), Sub->IsCapturing());
		TestFalse(TEXT("the panel exposes the reason"), Created->GetLastCaptureRefusal().IsEmpty());
		KeyBindingsTestPrivate::ExpectKey(*this, TEXT("the refused key changed nothing"), Sub->GetPendingKey(IdJump), EKeys::SpaceBar);
		TestTrue(TEXT("a valid key is consumed"), Created->CallPreviewKeyDown(EKeys::F).IsEventHandled());
		TestFalse(TEXT("the capture is over"), Sub->IsCapturing());
		KeyBindingsTestPrivate::ExpectKey(*this, TEXT("the key reached the subsystem"), Sub->GetPendingKey(IdJump), EKeys::F);

		TestTrue(TEXT("capture again"), Sub->BeginCapture(IdJump));
		TestTrue(TEXT("Escape is consumed"), Created->CallPreviewKeyDown(EKeys::Escape).IsEventHandled());
		TestFalse(TEXT("Escape ends the capture"), Sub->IsCapturing());
		KeyBindingsTestPrivate::ExpectKey(*this, TEXT("Escape changed nothing"), Sub->GetPendingKey(IdJump), EKeys::F);
		TestFalse(TEXT("after the capture keys are free again"), Created->CallPreviewKeyDown(EKeys::G).IsEventHandled());
	});

	// Mutation: the mouse is not relayed -> the right click is not captured (red); mouse buttons are accepted on an Inventory row -> the second block
	//           turns red.
	It("Criterion 10: a mouse button is captured on an Exploration row and ignored on an Inventory row", [this]()
	{
		if (!RequireHarness()) { return; }
		UTestControlsPanel* Created = MakePanel();
		if (!TestNotNull(TEXT("panel created"), Created)) { return; }
		Created->SetupForTest(Sub);

		TestTrue(TEXT("capture of an Exploration row"), Sub->BeginCapture(IdJump));
		TestTrue(TEXT("the click is consumed"), Created->CallPreviewMouseDown(EKeys::RightMouseButton).IsEventHandled());
		KeyBindingsTestPrivate::ExpectKey(*this, TEXT("the click is the new key"), Sub->GetPendingKey(IdJump), EKeys::RightMouseButton);
		TestFalse(TEXT("the capture is over"), Sub->IsCapturing());

		TestTrue(TEXT("capture of an Inventory row"), Sub->BeginCapture(IdDropOne));
		Created->CallPreviewMouseDown(EKeys::LeftMouseButton);
		KeyBindingsTestPrivate::ExpectKey(*this, TEXT("the click is ignored there"), Sub->GetPendingKey(IdDropOne), EKeys::A);
		TestTrue(TEXT("the capture goes on"), Sub->IsCapturing());
	});

	// ---------------------------------------------------------------------------------------------------------------
	// Criterion 9: closing the menu and destroying the panel
	// ---------------------------------------------------------------------------------------------------------------

	// Mutation: the panel does not listen to the controller (or not to the close) -> the capture and pending keys survive the close, red;
	//           the close restores the defaults instead of the saved keys -> the Jump line turns red; the close touches the copy -> the copy line
	//           turns red; the panel listens twice (InitializeForPlayer is called at every possession) -> not observable here.
	It("Criterion 9: closing the menu ends the capture and drops the pending keys down to the saved ones", [this]()
	{
		if (!RequireHarness()) { return; }
		UTestControlsPanel* Created = MakePanel();
		if (!TestNotNull(TEXT("panel created"), Created)) { return; }
		IPlayerUIWidget::Execute_InitializeForPlayer(Created, Controller, nullptr);

		TestTrue(TEXT("the menu opens"), Controller->OpenUI(SettingsUIId));
		if (!Pend(IdJump, EKeys::G)) { return; }
		FText Reason;
		if (!TestTrue(TEXT("harness: a first change is saved"), Sub->SaveAndApply(Reason))) { return; }
		if (!Pend(IdJump, EKeys::F) || !Pend(IdSprint, EKeys::H)) { return; }
		TestTrue(TEXT("capture"), Sub->BeginCapture(IdPrimary));

		TestTrue(TEXT("the menu closes"), Controller->CloseUI(SettingsUIId));
		TestFalse(TEXT("the capture is over"), Sub->IsCapturing());
		KeyBindingsTestPrivate::ExpectKey(*this, TEXT("Jump is back to the saved key"), Sub->GetPendingKey(IdJump), EKeys::G);
		KeyBindingsTestPrivate::ExpectKey(*this, TEXT("Sprint is back to its saved key"), Sub->GetPendingKey(IdSprint), EKeys::LeftShift);
		TestEqual(TEXT("nothing pending"), Sub->GetPendingChangeCount(), 0);
		KeyBindingsTestPrivate::ExpectKeys(*this, TEXT("the copy keeps the saved key"), Sub->ResolveIMC(Fx.ImcGameplay), Fx.Jump,
		                                   { EKeys::G, EKeys::Gamepad_FaceButton_Bottom });
	});

	// Mutation: NativeDestruct does not cancel the capture / discard the pending keys -> a level reload leaves a half edited state, red;
	//           it does not unbind the rows -> the refresh count of the destroyed rows moves after the destruct, red.
	It("Criterion 9: destroying the panel ends the capture and discards the pending keys and stops the rows reacting", [this]()
	{
		if (!RequireHarness()) { return; }
		UTestControlsPanel* Created = MakePanel();
		if (!TestNotNull(TEXT("panel created"), Created)) { return; }
		Created->SetupForTest(Sub);
		UTestKeyBindingRow* JumpRow = Created->FindCreatedRow(IdJump);
		if (!TestNotNull(TEXT("harness: the Jump row exists"), JumpRow)) { return; }

		if (!Pend(IdJump, EKeys::F)) { return; }
		TestTrue(TEXT("capture"), Sub->BeginCapture(IdSprint));
		Created->CallNativeDestruct();
		TestFalse(TEXT("the capture is over"), Sub->IsCapturing());
		KeyBindingsTestPrivate::ExpectKey(*this, TEXT("Jump is back to the saved key"), Sub->GetPendingKey(IdJump), EKeys::SpaceBar);
		TestEqual(TEXT("nothing pending"), Sub->GetPendingChangeCount(), 0);
		KeyBindingsTestPrivate::ExpectKeys(*this, TEXT("the copy did not move"), Sub->ResolveIMC(Fx.ImcGameplay), Fx.Jump,
		                                   { EKeys::SpaceBar, EKeys::Gamepad_FaceButton_Bottom });

		const int32 RefreshesAfterDestroy = JumpRow->RefreshEventCount;
		if (!Pend(IdJump, EKeys::G)) { return; }
		TestEqual(TEXT("a destroyed panel's row no longer refreshes"), JumpRow->RefreshEventCount, RefreshesAfterDestroy);
	});

	// ---------------------------------------------------------------------------------------------------------------
	// Criterion 10: Escape guard of the controller
	// ---------------------------------------------------------------------------------------------------------------

	// Mutation: the controller does not consult IsEscapeGuardActive -> the press in the frame of the capture closes the menu, red;
	//           the guard is stuck on (never expires) -> the last press does not close it, red; the guard is armed at rest -> the first two presses turn red.
	// Mutation (+1 frame): the guard lasts only the capture frame (<= 1 becomes <= 0) -> the "one frame later" press closes the menu, red.
	It("Criterion 10: Escape in the frame of a capture does not close the settings and closes them two frames later", [this]()
	{
		if (!RequireHarness()) { return; }
		Controller->PressEscape();
		TestTrue(TEXT("Escape opens the menu"), Controller->IsUIOpen(SettingsUIId));
		Controller->PressEscape();
		TestFalse(TEXT("without capture Escape closes it at once"), Controller->IsUIOpen(SettingsUIId));
		Controller->PressEscape();
		TestTrue(TEXT("and opens it again"), Controller->IsUIOpen(SettingsUIId));

		FText Refusal;
		TestTrue(TEXT("capture"), Sub->BeginCapture(IdJump));
		TestTrue(TEXT("Escape ends the capture"), Sub->HandleCaptureKey(EKeys::Escape, Refusal));
		TestFalse(TEXT("the capture is over"), Sub->IsCapturing());
		KeyBindingsTestPrivate::ExpectKey(*this, TEXT("no key changed"), Sub->GetPendingKey(IdJump), EKeys::SpaceBar);
		TestEqual(TEXT("nothing pending"), Sub->GetPendingChangeCount(), 0);

		Controller->PressEscape(); // the second handler of the same physical press, in the same frame
		TestTrue(TEXT("the settings stay open"), Controller->IsUIOpen(SettingsUIId));

		KeyBindingsTestPrivate::AdvanceFrames(1);
		Controller->PressEscape();
		TestTrue(TEXT("one frame later the settings still stay open (guard lasts +0 and +1)"), Controller->IsUIOpen(SettingsUIId));

		KeyBindingsTestPrivate::AdvanceFrames(1);
		Controller->PressEscape();
		TestFalse(TEXT("two frames later Escape closes them"), Controller->IsUIOpen(SettingsUIId));
	});

	// Mutation: the guard only covers the frame after the end, not the capture itself -> a long capture lets Escape close the menu, red;
	//           Escape (ignored by the controller) still ends the capture -> the capture line turns red.
	It("Criterion 10: Escape does not close the settings while a capture is running however long it lasts", [this]()
	{
		if (!RequireHarness()) { return; }
		Controller->PressEscape();
		if (!TestTrue(TEXT("the menu is open"), Controller->IsUIOpen(SettingsUIId))) { return; }
		TestTrue(TEXT("capture"), Sub->BeginCapture(IdJump));

		Controller->PressEscape();
		TestTrue(TEXT("Escape during the capture does not close the settings"), Controller->IsUIOpen(SettingsUIId));
		TestTrue(TEXT("the controller did not end the capture itself"), Sub->IsCapturing());
		KeyBindingsTestPrivate::AdvanceFrames(10);
		Controller->PressEscape();
		TestTrue(TEXT("still open many frames into the capture"), Controller->IsUIOpen(SettingsUIId));

		Sub->CancelCapture();
		KeyBindingsTestPrivate::AdvanceFrames(2);
		Controller->PressEscape();
		TestFalse(TEXT("once the capture is over and the guard expired Escape closes the menu"), Controller->IsUIOpen(SettingsUIId));
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
