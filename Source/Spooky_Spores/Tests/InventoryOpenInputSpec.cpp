// Automation Spec for the inventory opening of item 9b: E / Tab handlers of ASpooky_SporesPlayerController (docs/specs/equippable-items-2-keys.md,
// criteria 1 to 5), OpenInventoryOnTab, the remote (in hand: UUseOpenScreenBehavior, placed: AInventoryRemote::OnSecondaryInteract) and the
// cancel of a timed use by a pausing screen (docs/specs/equippable-items-1-use.md, criteria 5 and 8). Removed at merge with the specs.
// Written from the specs only. The controller under test is ATestOpenInventoryController (Tests/ItemUseTestHelpers.h) on top of the UI
// harness of Tests/PlayerUITestHelpers.h: widgets are created by NewObject (UTestInventoryScreenWidget), the mapping contexts are recorded.
// The tab input contexts are plain definitions put in TabContexts, so the stack can be inspected like in InputContextControllerSpec.cpp.
// Every test lists its mutation: the change of behaviour that must turn it red.
//
// Not automated here (criterion 6 of the spec 2 and the edge cases): the mappings of IMC_Gameplay and IMC_InventoryScreen (assets, review),
// "E that opens does not close in the same frame" (bIgnoreAllPressedKeysUntilRelease, real key routing): human test in PIE.

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/ItemUseTestHelpers.h"
#include "Tests/PlayerUITestHelpers.h"
#include "Tests/InventoryUITestHelpers.h"
#include "Tests/InputContextTestHelpers.h"
#include "Core/Controller/Spooky_SporesPlayerController.h"
#include "Input/InputContextDefinition.h"
#include "Input/InputContextStack.h"
#include "Inventory/InventoryRemote.h"
#include "Items/ItemUseBehavior.h"
#include "Items/TimedUseComponent.h"
#include "Items/UseOpenScreenBehavior.h"
#include "UI/InventoryScreenWidget.h"
#include "UI/PlayerUIWidget.h"
#include "UI/UIWidgetEntry.h"
#include "EnhancedInputComponent.h"
#include "InputAction.h"
#include "Engine/World.h"
#include "UObject/StrongObjectPtr.h"
#include "Tests/AutomationCommon.h"

namespace OpenInvSpecPrivate
{
	const FName IdInventory(TEXT("Inventory")); // the default InventoryScreenId of the controller
	const FName IdSettings(TEXT("OpenInv_Settings"));
	const FName IdHud(TEXT("OpenInv_Hud"));

	FUIWidgetEntry MakeOpenInvEntry(FName Id, UInputContextDefinition* Context, TSubclassOf<UUserWidget> WidgetClass, bool bPausesGame)
	{
		FUIWidgetEntry Entry;
		Entry.Id = Id;
		Entry.WidgetClass = WidgetClass;
		Entry.bPausesGame = bPausesGame;
		Entry.Context = Context;
		return Entry;
	}
}

BEGIN_DEFINE_SPEC(FOpenInventoryInputSpec, "SpookySpores.Input.OpenInventory",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

	TUniquePtr<FTestWorldWrapper> Wrapper;
	UWorld* World = nullptr;
	bool bWorldReady = false;
	ATestOpenInventoryController* Controller = nullptr;
	UEnhancedInputComponent* InputComp = nullptr;
	UTestInventoryScreenWidget* InventoryWidget = nullptr;
	TStrongObjectPtr<UPlayerUITestListener> UiListener;
	TStrongObjectPtr<UTimedUseTestListener> TimedListener;
	InputContextTest::FKeeper Keep;
	UInputContextDefinition* Gameplay = nullptr;
	UInputContextDefinition* ScreenContext = nullptr;
	UInputContextDefinition* TabInventory = nullptr;
	UInputContextDefinition* TabServants = nullptr;
	UInputContextDefinition* SettingsContext = nullptr;

	bool RequireWorld();
	// Controller with three entries: the inventory screen (exclusive, pausing, one tab context per tab), a settings screen (exclusive, pausing)
	// and a HUD entry (no context, not pausing). RunInputSetup is done with the given actions (null = not bound).
	bool SetupController(UInputAction* InventoryAction = nullptr, UInputAction* ServantsAction = nullptr);
	// A pawn carrying a timed use, possessed by the controller.
	ATestTimedUsePawn* PossessPawn();
	bool StackHoldsOnly(UInputContextDefinition* Wanted, UInputContextDefinition* Other) const;

END_DEFINE_SPEC(FOpenInventoryInputSpec)

bool FOpenInventoryInputSpec::RequireWorld()
{
	if (!bWorldReady)
	{
		AddError(TEXT("Test world unavailable: harness problem, the assertions of this test did not run."));
	}
	return bWorldReady;
}

bool FOpenInventoryInputSpec::SetupController(UInputAction* InventoryAction, UInputAction* ServantsAction)
{
	using namespace OpenInvSpecPrivate;
	if (!RequireWorld())
	{
		return false;
	}
	Gameplay = Keep.MakeDef(0, true, false, 1);
	ScreenContext = Keep.MakeDef(10, true, true, 0);
	TabInventory = Keep.MakeDef(20, false, false, 1);
	TabServants = Keep.MakeDef(21, false, false, 1);
	SettingsContext = Keep.MakeDef(10, true, true, 0);

	ATestOpenInventoryController* Spawned = World->SpawnActorDeferred<ATestOpenInventoryController>(
		ATestOpenInventoryController::StaticClass(), FTransform::Identity, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!TestNotNull(TEXT("harness: controller spawned"), Spawned))
	{
		return false;
	}
	Spawned->SetEntries({
		MakeOpenInvEntry(IdInventory, ScreenContext, UTestInventoryScreenWidget::StaticClass(), true),
		MakeOpenInvEntry(IdSettings, SettingsContext, UTestPlayerUIWidget::StaticClass(), true),
		MakeOpenInvEntry(IdHud, nullptr, UTestPlayerUIWidget::StaticClass(), false) });
	Spawned->SetGameplayContext(Gameplay);
	Spawned->SetEscapeMenuId(IdSettings);
	Spawned->FinishSpawning(FTransform::Identity);
	Controller = Spawned;
	Controller->SetOpenActions(InventoryAction, ServantsAction);
	InputComp = Controller->RunInputSetup();
	if (!TestNotNull(TEXT("harness: Enhanced Input component after SetupInputComponent"), InputComp))
	{
		return false;
	}
	Controller->MappingCalls.Reset();

	InventoryWidget = Cast<UTestInventoryScreenWidget>(Controller->GetUIWidget(IdInventory));
	if (!TestNotNull(TEXT("harness: inventory screen created by the controller"), InventoryWidget))
	{
		return false;
	}
	InventoryWidget->TabContexts.Add(EInventoryTab::Inventory, TabInventory);
	InventoryWidget->TabContexts.Add(EInventoryTab::Servants, TabServants);
	// What OnPossess does: the screen learns its controller (it pushes the tab contexts on its stack).
	IPlayerUIWidget::Execute_InitializeForPlayer(InventoryWidget, Controller, nullptr);

	UiListener.Reset(NewObject<UPlayerUITestListener>(GetTransientPackage()));
	Controller->OnUIOpenChanged.AddDynamic(UiListener.Get(), &UPlayerUITestListener::HandleUIOpenChanged);
	return true;
}

ATestTimedUsePawn* FOpenInventoryInputSpec::PossessPawn()
{
	ATestTimedUsePawn* Pawn = World->SpawnActor<ATestTimedUsePawn>(ATestTimedUsePawn::StaticClass(), FTransform::Identity);
	if (!TestNotNull(TEXT("harness: pawn spawned"), Pawn))
	{
		return nullptr;
	}
	Controller->Possess(Pawn);
	if (!TestTrue(TEXT("harness: the pawn is possessed by the controller"), Pawn->GetController() == Controller))
	{
		return nullptr;
	}
	return Pawn;
}

// Gameplay + screen + the Wanted tab context, and not the Other one.
bool FOpenInventoryInputSpec::StackHoldsOnly(UInputContextDefinition* Wanted, UInputContextDefinition* Other) const
{
	const UInputContextStack* Stack = Controller->GetInputContextStack();
	return Stack->GetDepth() == 3 && Stack->GetTop() == Wanted && Stack->IsActive(Wanted) && !Stack->IsActive(Other) && Stack->IsActive(ScreenContext);
}

void FOpenInventoryInputSpec::Define()
{
	using namespace OpenInvSpecPrivate;

	BeforeEach([this]()
	{
		Keep.Reset();
		Wrapper = MakeUnique<FTestWorldWrapper>();
		bWorldReady = Wrapper->CreateTestWorld(EWorldType::Game) && Wrapper->BeginPlayInTestWorld();
		World = Wrapper->GetTestWorld();
		Controller = nullptr;
		InputComp = nullptr;
		InventoryWidget = nullptr;
	});

	AfterEach([this]()
	{
		UiListener.Reset();
		TimedListener.Reset();
		InventoryWidget = nullptr;
		InputComp = nullptr;
		Controller = nullptr;
		Wrapper.Reset();
		World = nullptr;
		bWorldReady = false;
		Keep.Reset();
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	Describe("E and Tab handlers", [this]()
	{
		// Spec 2, criteria 1 and 5. The remembered tab is Servants: E must still land on Inventory.
		// Mutation (critical): the handler opens without selecting its tab (the remembered one is shown) -> the tab line turns red; the handler
		//           selects Servants (E and Tab swapped) -> the tab line turns red; the tab is selected BEFORE the screen is open and then
		//           overwritten, or the context of the old tab stays stacked -> the stack line turns red.
		It("Criterion 1: E on a closed screen opens it on Inventory even if Servants was the remembered tab", [this]()
		{
			if (!SetupController()) { return; }
			InventoryWidget->SelectTab(EInventoryTab::Servants);
			if (!TestTrue(TEXT("precondition: the remembered tab is Servants"), InventoryWidget->GetSelectedTab() == EInventoryTab::Servants)) { return; }

			Controller->PressOpenInventory();
			TestTrue(TEXT("the inventory screen is open"), Controller->IsUIOpen(IdInventory));
			TestTrue(TEXT("on the Inventory tab"), InventoryWidget->GetSelectedTab() == EInventoryTab::Inventory);
			TestTrue(TEXT("the stack holds gameplay the screen and the Inventory tab context but not the Servants one"), StackHoldsOnly(TabInventory, TabServants));
		});

		// Spec 2, criteria 2 and 5. The remembered tab is Inventory (the default): Tab must land on Servants.
		// Mutation (critical): Tab opens without selecting (Inventory is shown) or selects Inventory -> the tab line turns red.
		It("Criterion 2: Tab on a closed screen opens it on Servants even if Inventory was the remembered tab", [this]()
		{
			if (!SetupController()) { return; }
			if (!TestTrue(TEXT("precondition: the remembered tab is Inventory"), InventoryWidget->GetSelectedTab() == EInventoryTab::Inventory)) { return; }

			Controller->PressOpenServants();
			TestTrue(TEXT("the inventory screen is open"), Controller->IsUIOpen(IdInventory));
			TestTrue(TEXT("on the Servants tab"), InventoryWidget->GetSelectedTab() == EInventoryTab::Servants);
			TestTrue(TEXT("the stack holds gameplay the screen and the Servants tab context but not the Inventory one"), StackHoldsOnly(TabServants, TabInventory));
		});

		// Spec 2, criterion 3: "Menu Parametres ouvert (ecran exclusif): les deux handlers renvoient sans ouvrir ni changer l'onglet".
		// The remembered tab is set to the OPPOSITE of what the key would select, so that a tab change before the refusal is visible.
		// Mutation (critical): the handler selects its tab before knowing that the screen opens -> the tab lines turn red; the handler opens
		//           the screen over the settings (exclusivity ignored) -> the open lines turn red.
		It("Criterion 3: with the settings screen open E and Tab neither open the inventory nor change its tab", [this]()
		{
			AddExpectedMessage(TEXT(".*"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1); // a refusal may log
			if (!SetupController()) { return; }
			InventoryWidget->SelectTab(EInventoryTab::Servants);
			TestTrue(TEXT("harness: the settings screen opens"), Controller->OpenUI(IdSettings));
			const int32 EventsBefore = UiListener->Num();
			const int32 DepthBefore = Controller->GetInputContextStack()->GetDepth();

			Controller->PressOpenInventory();
			TestFalse(TEXT("E: the inventory did not open"), Controller->IsUIOpen(IdInventory));
			TestTrue(TEXT("E: the tab is unchanged (still Servants)"), InventoryWidget->GetSelectedTab() == EInventoryTab::Servants);

			Controller->CloseUI(IdSettings);
			InventoryWidget->SelectTab(EInventoryTab::Inventory);
			Controller->OpenUI(IdSettings);
			Controller->PressOpenServants();
			TestFalse(TEXT("Tab: the inventory did not open"), Controller->IsUIOpen(IdInventory));
			TestTrue(TEXT("Tab: the tab is unchanged (still Inventory)"), InventoryWidget->GetSelectedTab() == EInventoryTab::Inventory);
			TestTrue(TEXT("the settings screen is still open"), Controller->IsUIOpen(IdSettings));
			TestEqual(TEXT("no event of the inventory screen (only the settings open / close / open)"), UiListener->Num(), EventsBefore + 2);
			TestEqual(TEXT("no tab context was pushed"), Controller->GetInputContextStack()->GetDepth(), DepthBefore);
		});

		// Spec 2, criterion 4: "Ecran inventaire ouvert, handler appele de nouveau: ni fermeture ni changement d'onglet".
		// Mutation (critical): the handler toggles (closes the open screen) -> the open lines turn red; it selects its tab on an open screen
		//           -> the tab lines turn red; it re-opens (extra OnUIOpenChanged) -> the event count turns red.
		It("Criterion 4: E or Tab on an open screen neither close it nor change its tab", [this]()
		{
			AddExpectedMessage(TEXT(".*"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1); // a refusal may log
			if (!SetupController()) { return; }

			Controller->PressOpenServants();
			if (!TestTrue(TEXT("precondition: open on Servants"), Controller->IsUIOpen(IdInventory) && InventoryWidget->GetSelectedTab() == EInventoryTab::Servants)) { return; }
			const int32 EventsAfterOpen = UiListener->Num();

			Controller->PressOpenInventory();
			TestTrue(TEXT("E on the Servants tab: still open"), Controller->IsUIOpen(IdInventory));
			TestTrue(TEXT("E on the Servants tab: still on Servants"), InventoryWidget->GetSelectedTab() == EInventoryTab::Servants);
			TestEqual(TEXT("E on the open screen: no event"), UiListener->Num(), EventsAfterOpen);
			TestTrue(TEXT("E on the open screen: the stack is unchanged"), StackHoldsOnly(TabServants, TabInventory));

			Controller->CloseUI(IdInventory);
			Controller->PressOpenInventory();
			Controller->PressOpenServants();
			TestTrue(TEXT("Tab on the Inventory tab: still open"), Controller->IsUIOpen(IdInventory));
			TestTrue(TEXT("Tab on the Inventory tab: still on Inventory"), InventoryWidget->GetSelectedTab() == EInventoryTab::Inventory);
			TestTrue(TEXT("Tab on the open screen: the stack is unchanged"), StackHoldsOnly(TabInventory, TabServants));
		});

		// Spec 2, edge case: "Ecran ferme par Echap puis E: rouvre sur Inventaire (l'onglet memorise est ecrase)". The close goes through
		// the real Escape handler of the controller.
		// Mutation: the screen reopens on the remembered tab (the handler no longer selects) -> the tab line turns red.
		It("Edge case: after Escape closed the screen opened by Tab E reopens it on Inventory", [this]()
		{
			if (!SetupController()) { return; }
			Controller->PressOpenServants();
			TestTrue(TEXT("harness: opened on Servants"), Controller->IsUIOpen(IdInventory) && InventoryWidget->GetSelectedTab() == EInventoryTab::Servants);
			Controller->PressEscape();
			if (!TestFalse(TEXT("harness: Escape closed the exclusive screen"), Controller->IsUIOpen(IdInventory))) { return; }

			Controller->PressOpenInventory();
			TestTrue(TEXT("reopened"), Controller->IsUIOpen(IdInventory));
			TestTrue(TEXT("on Inventory (the remembered Servants is overwritten)"), InventoryWidget->GetSelectedTab() == EInventoryTab::Inventory);
			TestTrue(TEXT("with the Inventory tab context"), StackHoldsOnly(TabInventory, TabServants));
		});

		// Spec 2: "liees en Started dans SetupInputComponent si l'action est renseignee". Each action has one binding, on Started, that
		// opens its own tab (E = Inventory, Tab = Servants).
		// Mutation: an action bound to the other handler -> the tab lines turn red; bound on Triggered (and Started) -> the trigger line
		//           or the binding count turns red; not bound -> the binding count turns red.
		It("Spec 2: the two open actions are bound once on Started and open their own tab", [this]()
		{
			TStrongObjectPtr<UInputAction> InventoryAction(NewObject<UInputAction>(GetTransientPackage(), NAME_None, RF_Transient));
			TStrongObjectPtr<UInputAction> ServantsAction(NewObject<UInputAction>(GetTransientPackage(), NAME_None, RF_Transient));
			if (!SetupController(InventoryAction.Get(), ServantsAction.Get())) { return; }
			FEnhancedInputActionEventBinding* InventoryBinding = nullptr;
			FEnhancedInputActionEventBinding* ServantsBinding = nullptr;
			int32 InventoryCount = 0;
			int32 ServantsCount = 0;
			for (const TUniquePtr<FEnhancedInputActionEventBinding>& Binding : InputComp->GetActionEventBindings())
			{
				if (Binding->GetAction() == InventoryAction.Get()) { ++InventoryCount; InventoryBinding = Binding.Get(); }
				if (Binding->GetAction() == ServantsAction.Get()) { ++ServantsCount; ServantsBinding = Binding.Get(); }
			}
			if (!TestEqual(TEXT("one binding on the inventory action"), InventoryCount, 1) || !TestEqual(TEXT("one binding on the servants action"), ServantsCount, 1)) { return; }
			TestTrue(TEXT("the inventory action is bound on Started"), InventoryBinding->GetTriggerEvent() == ETriggerEvent::Started);
			TestTrue(TEXT("the servants action is bound on Started"), ServantsBinding->GetTriggerEvent() == ETriggerEvent::Started);

			ServantsBinding->Execute(FInputActionInstance(ServantsAction.Get()));
			TestTrue(TEXT("the servants action opens the Servants tab"), Controller->IsUIOpen(IdInventory) && InventoryWidget->GetSelectedTab() == EInventoryTab::Servants);
			Controller->CloseUI(IdInventory);
			InventoryBinding->Execute(FInputActionInstance(InventoryAction.Get()));
			TestTrue(TEXT("the inventory action opens the Inventory tab"), Controller->IsUIOpen(IdInventory) && InventoryWidget->GetSelectedTab() == EInventoryTab::Inventory);
		});
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	Describe("OpenInventoryOnTab", [this]()
	{
		// Spec 1 API: "(InventoryScreenId) puis SelectTab si l'ouverture reussit"; refused = nothing changed, false.
		// Mutation: the result is always true (or false) -> a line turns red; the tab is selected although the open was refused -> the tab
		//           lines turn red.
		It("API: OpenInventoryOnTab returns true when it opens and false with nothing changed when it is refused", [this]()
		{
			AddExpectedMessage(TEXT(".*"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1); // a refusal may log
			if (!SetupController()) { return; }

			TestTrue(TEXT("closed screen: opens"), Controller->OpenInventoryOnTab(EInventoryTab::Servants));
			TestTrue(TEXT("on Servants"), InventoryWidget->GetSelectedTab() == EInventoryTab::Servants);
			TestFalse(TEXT("already open: refused"), Controller->OpenInventoryOnTab(EInventoryTab::Inventory));
			TestTrue(TEXT("already open: the tab did not change"), InventoryWidget->GetSelectedTab() == EInventoryTab::Servants);

			Controller->CloseUI(IdInventory);
			Controller->OpenUI(IdSettings);
			TestFalse(TEXT("another exclusive screen open: refused"), Controller->OpenInventoryOnTab(EInventoryTab::Inventory));
			TestFalse(TEXT("the inventory is closed"), Controller->IsUIOpen(IdInventory));
			TestTrue(TEXT("the remembered tab did not change"), InventoryWidget->GetSelectedTab() == EInventoryTab::Servants);
		});
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	Describe("Remote", [this]()
	{
		// Spec 1: "Telecommande en main: OpenInventoryOnTab (toujours Inventaire)"; "Oui toujours" (Timéo). The remembered tab is Servants.
		// Mutation (critical): the behavior opens without selecting (it would show Servants) or remembers the last tab -> the tab line turns red;
		//           the behavior does not open the screen -> the open line turns red; it answers true when the controller refused -> the last line.
		It("Criterion 8: the remote in hand opens the screen on Inventory even if Servants was remembered and does nothing when refused", [this]()
		{
			AddExpectedMessage(TEXT(".*"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1); // a refusal may log
			if (!SetupController()) { return; }
			ATestTimedUsePawn* Pawn = PossessPawn();
			if (!Pawn) { return; }
			FItemUseContext Context;
			Context.User = Pawn;
			InventoryWidget->SelectTab(EInventoryTab::Servants);

			TestTrue(TEXT("the behavior reports that it did the use"), GetDefault<UUseOpenScreenBehavior>()->TryUse(Context));
			TestTrue(TEXT("the screen is open"), Controller->IsUIOpen(IdInventory));
			TestTrue(TEXT("on the Inventory tab"), InventoryWidget->GetSelectedTab() == EInventoryTab::Inventory);

			// Refused: the settings screen is open (exclusive).
			Controller->CloseUI(IdInventory);
			InventoryWidget->SelectTab(EInventoryTab::Servants);
			Controller->OpenUI(IdSettings);
			TestFalse(TEXT("refused by the controller: the behavior does not apply"), GetDefault<UUseOpenScreenBehavior>()->TryUse(Context));
			TestFalse(TEXT("refused: the inventory is closed"), Controller->IsUIOpen(IdInventory));
			TestTrue(TEXT("refused: the tab did not change"), InventoryWidget->GetSelectedTab() == EInventoryTab::Servants);
		});

		// A user without controller (or no user): nothing to open. Mutation: the behavior dereferences the missing controller -> crash, red;
		//           it reports true -> the click would be consumed with no effect: the line turns red.
		It("Edge case: the remote in hand with a user that has no player controller does not apply", [this]()
		{
			if (!SetupController()) { return; }
			ATestTimedUsePawn* Loose = World->SpawnActor<ATestTimedUsePawn>(ATestTimedUsePawn::StaticClass(), FTransform::Identity);
			if (!TestNotNull(TEXT("harness: pawn spawned"), Loose)) { return; }
			FItemUseContext Context;
			Context.User = Loose;
			TestFalse(TEXT("no controller: false"), GetDefault<UUseOpenScreenBehavior>()->TryUse(Context));
			TestFalse(TEXT("and nothing opened"), Controller->IsUIOpen(IdInventory));
			TestFalse(TEXT("no user at all: false"), GetDefault<UUseOpenScreenBehavior>()->TryUse(FItemUseContext()));
		});

		// Spec 1: "AInventoryRemote::OnSecondaryInteract fait la meme chose" (opens on Inventory, refused while an exclusive screen is open).
		// Mutation: the placed remote keeps the old OnInteract behavior (opens the remembered tab) -> the tab line turns red; it ignores the
		//           secondary interaction (default false) -> the open line turns red.
		It("Criterion 8: the placed remote opens the screen on Inventory on the right click even if Servants was remembered", [this]()
		{
			AddExpectedMessage(TEXT(".*"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1); // a refusal may log
			if (!SetupController()) { return; }
			ATestTimedUsePawn* Pawn = PossessPawn();
			AInventoryRemote* Remote = World->SpawnActor<AInventoryRemote>(AInventoryRemote::StaticClass(), FTransform::Identity);
			if (!Pawn || !TestNotNull(TEXT("harness: remote spawned"), Remote)) { return; }
			InventoryWidget->SelectTab(EInventoryTab::Servants);

			IInteractable::Execute_OnSecondaryInteract(Remote, Pawn);
			TestTrue(TEXT("the screen is open"), Controller->IsUIOpen(IdInventory));
			TestTrue(TEXT("on the Inventory tab"), InventoryWidget->GetSelectedTab() == EInventoryTab::Inventory);

			Controller->CloseUI(IdInventory);
			InventoryWidget->SelectTab(EInventoryTab::Servants);
			Controller->OpenUI(IdSettings);
			IInteractable::Execute_OnSecondaryInteract(Remote, Pawn);
			TestFalse(TEXT("refused while the settings screen is open: the inventory stays closed"), Controller->IsUIOpen(IdInventory));
			TestTrue(TEXT("refused: the tab did not change"), InventoryWidget->GetSelectedTab() == EInventoryTab::Servants);
		});
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	Describe("Pausing screen and timed use", [this]()
	{
		// Spec 1: "Le controleur l'annule quand un ecran bPausesGame s'ouvre (SetUIOpen, via le composant du pawn)". A screen that does not
		// pause (the HUD entry) must not cancel.
		// Mutation (critical): the controller does not cancel on a pausing screen -> the busy line turns red (the drink would resume at the
		//           end of the pause); it cancels on any screen -> the HUD line turns red; it runs the callback instead of cancelling -> the
		//           callback line turns red.
		It("Criterion 5: opening a pausing screen cancels a timed use of the pawn and a non pausing entry does not", [this]()
		{
			if (!SetupController()) { return; }
			ATestTimedUsePawn* Pawn = PossessPawn();
			if (!Pawn) { return; }
			TimedListener.Reset(NewObject<UTimedUseTestListener>(GetTransientPackage()));
			Pawn->TimedUse->OnTimedUseFinished.AddDynamic(TimedListener.Get(), &UTimedUseTestListener::HandleFinished);
			int32 Completed = 0;
			if (!TestTrue(TEXT("harness: a timed use starts"), Pawn->TimedUse->Begin(5.0f, FSimpleDelegate::CreateLambda([&Completed]() { ++Completed; }), true))) { return; }

			TestTrue(TEXT("harness: the HUD entry opens"), Controller->OpenUI(IdHud));
			TestTrue(TEXT("a screen that does not pause leaves the use running"), Pawn->TimedUse->IsBusy());

			TestTrue(TEXT("the inventory screen opens"), Controller->OpenUI(IdInventory));
			TestFalse(TEXT("a pausing screen cancelled the use"), Pawn->TimedUse->IsBusy());
			TestFalse(TEXT("and released the movement lock"), Pawn->TimedUse->IsMovementBlocked());
			TestEqual(TEXT("OnTimedUseFinished(false) once"), TimedListener->CountFinished(false), 1);
			TestEqual(TEXT("the callback did not run"), Completed, 0);
		});

		// Edge: a controller without pawn opens a pausing screen. Mutation: the cancel dereferences the missing pawn -> crash, red.
		It("Edge case: opening a pausing screen without a possessed pawn works", [this]()
		{
			if (!SetupController()) { return; }
			TestTrue(TEXT("harness: no pawn"), Controller->GetPawn() == nullptr);
			TestTrue(TEXT("the pausing screen opens"), Controller->OpenUI(IdInventory));
			TestTrue(TEXT("and is open"), Controller->IsUIOpen(IdInventory));
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
