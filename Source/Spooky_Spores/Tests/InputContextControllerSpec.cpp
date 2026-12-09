// Automation Spec for the input context wiring of ASpooky_SporesPlayerController and UInventoryScreenWidget:
// GameplayContext at SetupInputComponent, FUIWidgetEntry::Context (push at open, pop at close), exclusive screens, Escape, tab contexts.
// Reference: documentation-technique.md, section 15 ("Contextes d'input"): contexts pushed by the controller and the inventory screen.
// Every test lists its mutation: the change of behaviour that must turn it red.
//
// The controller under test is ATestUIPlayerController (Tests/PlayerUITestHelpers.h): ApplyMappingContext records its calls in MappingCalls,
// CreateUIWidget / ApplyModalState are the seams of the UI spec. RunInputSetup runs the production SetupInputComponent AFTER BeginPlay.
//
// Not automated here:
// - "GameplayContext is pushed BEFORE the widgets are created": in the harness SetupInputComponent can only run after BeginPlay (the stack
//   subscription is made in PostInitializeComponents). Test humain: a bOpenAtStart screen with a Context must end above Gameplay.
// - Real key routing (Escape, Tab, wheel), O and Enter doing nothing, bIgnoreAllPressedKeysUntilRelease, reload with Settings open.
// - "The pawn state (held object) is never consulted": the harness has no grab component, nothing to observe.

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/PlayerUITestHelpers.h"
#include "Tests/InputContextTestHelpers.h"
#include "Core/Controller/Spooky_SporesPlayerController.h"
#include "Input/InputContextDefinition.h"
#include "Input/InputContextStack.h"
#include "UI/InventoryScreenWidget.h"
#include "UI/PlayerUIWidget.h"
#include "UI/UIWidgetEntry.h"
#include "Blueprint/UserWidget.h"
#include "EnhancedInputComponent.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "Engine/World.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"
#include "Tests/AutomationCommon.h"

namespace InputCtxCtrlSpecPrivate
{
	const FName IdScreen(TEXT("Ctx_Screen"));
	const FName IdOther(TEXT("Ctx_Other"));
	const FName IdHud(TEXT("Ctx_Hud"));
	const FName IdWheel(TEXT("Ctx_Wheel"));
	const FName IdManage(TEXT("Ctx_Manage"));
	const FName IdSettings(TEXT("Ctx_Settings"));
	const FName IdInventory(TEXT("Ctx_Inventory"));

	FUIWidgetEntry MakeCtxEntry(FName Id, UInputContextDefinition* Context, bool bOpenAtStart = false, bool bPausesGame = false,
	                            TSubclassOf<UUserWidget> WidgetClass = UTestPlayerUIWidget::StaticClass())
	{
		FUIWidgetEntry Entry;
		Entry.Id = Id;
		Entry.WidgetClass = WidgetClass;
		Entry.bOpenAtStart = bOpenAtStart;
		Entry.bPausesGame = bPausesGame;
		Entry.Context = Context;
		return Entry;
	}

	void ExpectCall(FAutomationTestBase& Test, const ATestUIPlayerController* Controller, int32 Index, const UInputMappingContext* IMC,
	                int32 Priority, bool bAdd, const FString& What)
	{
		if (!Test.TestTrue(FString::Printf(TEXT("%s: call #%d exists (got %d calls)"), *What, Index, Controller->MappingCalls.Num()),
		                   Controller->MappingCalls.IsValidIndex(Index)))
		{
			return;
		}
		const ATestUIPlayerController::FMappingCall& Call = Controller->MappingCalls[Index];
		Test.TestTrue(FString::Printf(TEXT("%s: call #%d is %s of the expected mapping (priority %d)"), *What, Index, bAdd ? TEXT("add") : TEXT("remove"), Priority),
		              Call.IMC == IMC && Call.Priority == Priority && Call.bAdd == bAdd);
	}

	// The calls [Start, Start + Expected.Num()) must be exactly the expected (IMC, priority) pairs in any order, all adds or all removes.
	void ExpectCallsAnyOrder(FAutomationTestBase& Test, const ATestUIPlayerController* Controller, int32 Start,
	                         const TArray<FActiveInputMapping>& Expected, bool bAdd, const FString& What)
	{
		if (!Test.TestTrue(FString::Printf(TEXT("%s: %d calls available from #%d (got %d calls)"), *What, Expected.Num(), Start, Controller->MappingCalls.Num()),
		                   Controller->MappingCalls.Num() >= Start + Expected.Num()))
		{
			return;
		}
		TArray<FActiveInputMapping> Actual;
		bool bAllSameKind = true;
		for (int32 Index = Start; Index < Start + Expected.Num(); ++Index)
		{
			FActiveInputMapping Mapping;
			Mapping.IMC = Controller->MappingCalls[Index].IMC;
			Mapping.Priority = Controller->MappingCalls[Index].Priority;
			Actual.Add(Mapping);
			bAllSameKind &= (Controller->MappingCalls[Index].bAdd == bAdd);
		}
		Test.TestTrue(FString::Printf(TEXT("%s: calls from #%d are all %s"), *What, Start, bAdd ? TEXT("adds") : TEXT("removes")), bAllSameKind);
		InputContextTest::ExpectSameSet(Test, What, Actual, Expected);
	}

	// Forces UWorld::bIsTearingDown to true for the lifetime of the guard and restores the previous value on every exit path
	// (including an early return after a failed assertion), so a failing test cannot leave the flag set.
	struct FTearingDownGuard
	{
		explicit FTearingDownGuard(UWorld* InWorld)
			: TestWorld(InWorld)
			, bPrevious(InWorld->bIsTearingDown != 0)
		{
			TestWorld->bIsTearingDown = true;
		}

		~FTearingDownGuard()
		{
			TestWorld->bIsTearingDown = bPrevious;
		}

		FTearingDownGuard(const FTearingDownGuard&) = delete;
		FTearingDownGuard& operator=(const FTearingDownGuard&) = delete;

	private:
		UWorld* TestWorld = nullptr;
		bool bPrevious = false;
	};
}

BEGIN_DEFINE_SPEC(FInputContextControllerSpec, "SpookySpores.Input.Controller",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

	TUniquePtr<FTestWorldWrapper> Wrapper;
	UWorld* World = nullptr;
	bool bWorldReady = false;
	ATestUIPlayerController* Controller = nullptr;
	TStrongObjectPtr<UPlayerUITestListener> Listener;
	TStrongObjectPtr<UInputAction> EscapeAction;
	InputContextTest::FKeeper Keep;

	bool RequireWorld();
	// Deferred spawn: entries and settings are set BEFORE BeginPlay. EscapeId none = keep the controller default.
	ATestUIPlayerController* SpawnController(const TArray<FUIWidgetEntry>& Entries, UInputContextDefinition* Gameplay = nullptr,
	                                         FName EscapeId = NAME_None, bool bLocal = true, UInputAction* InEscapeAction = nullptr);
	// SpawnController + RunInputSetup + forgets the calls of the setup (tests then look at the delta).
	bool SpawnReady(const TArray<FUIWidgetEntry>& Entries, UInputContextDefinition* Gameplay, FName EscapeId = NAME_None);
	void Listen();

END_DEFINE_SPEC(FInputContextControllerSpec)

bool FInputContextControllerSpec::RequireWorld()
{
	if (!bWorldReady)
	{
		AddError(TEXT("Test world unavailable: harness problem, the assertions of this test did not run."));
	}
	return bWorldReady;
}

ATestUIPlayerController* FInputContextControllerSpec::SpawnController(const TArray<FUIWidgetEntry>& Entries, UInputContextDefinition* Gameplay,
                                                                      FName EscapeId, bool bLocal, UInputAction* InEscapeAction)
{
	ATestUIPlayerController* Spawned = World->SpawnActorDeferred<ATestUIPlayerController>(
		ATestUIPlayerController::StaticClass(), FTransform::Identity, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (Spawned == nullptr)
	{
		return nullptr;
	}
	Spawned->SetEntries(Entries);
	Spawned->SetGameplayContext(Gameplay);
	if (!EscapeId.IsNone())
	{
		Spawned->SetEscapeMenuId(EscapeId);
	}
	Spawned->SetEscapeAction(InEscapeAction);
	Spawned->bReportLocal = bLocal;
	Spawned->FinishSpawning(FTransform::Identity);
	Controller = Spawned;
	return Spawned;
}

bool FInputContextControllerSpec::SpawnReady(const TArray<FUIWidgetEntry>& Entries, UInputContextDefinition* Gameplay, FName EscapeId)
{
	if (!TestNotNull(TEXT("controller spawned"), SpawnController(Entries, Gameplay, EscapeId)))
	{
		return false;
	}
	if (!TestNotNull(TEXT("harness: Enhanced Input component after SetupInputComponent"), Controller->RunInputSetup()))
	{
		return false;
	}
	Controller->MappingCalls.Reset();
	return true;
}

void FInputContextControllerSpec::Listen()
{
	Listener.Reset(NewObject<UPlayerUITestListener>());
	Controller->OnUIOpenChanged.AddDynamic(Listener.Get(), &UPlayerUITestListener::HandleUIOpenChanged);
}

void FInputContextControllerSpec::Define()
{
	using namespace InputCtxCtrlSpecPrivate;
	using namespace InputContextTest;

	BeforeEach([this]()
	{
		Keep.Reset();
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
		EscapeAction.Reset();
		Controller = nullptr;
		Wrapper.Reset();
		World = nullptr;
		bWorldReady = false;
		Keep.Reset();
	});

	// Mutation: SetupInputComponent does not push GameplayContext (or pushes it without applying: the stack is not subscribed) -> red;
	//           the priority is hard-coded (0) instead of read from the definition -> the priority line turns red;
	//           only the first IMC is applied -> the call count turns red.
	It("Criterion 4: SetupInputComponent pushes GameplayContext and applies all its mappings", [this]()
	{
		if (!RequireWorld()) { return; }
		UInputContextDefinition* Gameplay = Keep.MakeDef(3, true, false, 2);
		if (!TestNotNull(TEXT("controller spawned"), SpawnController({}, Gameplay))) { return; }
		UInputContextStack* Stack = Controller->GetInputContextStack();
		if (!TestNotNull(TEXT("the controller owns a stack right after construction"), Stack)) { return; }
		TestEqual(TEXT("precondition: stack empty before the input setup"), Stack->GetDepth(), 0);

		if (!TestNotNull(TEXT("harness: Enhanced Input component"), Controller->RunInputSetup())) { return; }
		TestTrue(TEXT("GameplayContext is on the stack"), Stack->IsActive(Gameplay));
		TestTrue(TEXT("and it is the top"), Stack->GetTop() == Gameplay);
		TestEqual(TEXT("depth 1"), Stack->GetDepth(), 1);
		ExpectCallsAnyOrder(*this, Controller, 0, { Map(Gameplay, 0), Map(Gameplay, 1) }, true, TEXT("setup applies the gameplay mappings"));
		TestEqual(TEXT("and nothing else was applied"), Controller->MappingCalls.Num(), 2);
	});

	// Mutation: the IsLocalController guard is removed -> the context is pushed and applied for a non local controller, red.
	It("Edge case: a non local controller pushes no context", [this]()
	{
		if (!RequireWorld()) { return; }
		UInputContextDefinition* Gameplay = Keep.MakeDef(0, true, false, 1);
		if (!TestNotNull(TEXT("controller spawned"), SpawnController({}, Gameplay, NAME_None, false))) { return; }
		Controller->RunInputSetup();
		TestEqual(TEXT("stack stays empty"), Controller->GetInputContextStack()->GetDepth(), 0);
		TestEqual(TEXT("no mapping applied"), Controller->MappingCalls.Num(), 0);
	});

	// Mutation: the controller applies Added before Removed (or in an arbitrary order) -> the call order lines turn red;
	//           OpenUI does not push the entry Context -> no call at all, red; CloseUI does not pop it -> no restoration, red;
	//           the diff re-adds an IMC that did not change (applies the whole active set) -> the call counts turn red.
	It("Criterion 4 and 6: opening a blocking screen removes the gameplay mappings then adds the screen ones and closing reverses it", [this]()
	{
		if (!RequireWorld()) { return; }
		UInputContextDefinition* Gameplay = Keep.MakeDef(0, true, false, 1);
		UInputContextDefinition* Screen = Keep.MakeDef(10, true, true, 1);
		if (!SpawnReady({ MakeCtxEntry(IdScreen, Screen) }, Gameplay)) { return; }
		UInputContextStack* Stack = Controller->GetInputContextStack();

		TestTrue(TEXT("OpenUI succeeds"), Controller->OpenUI(IdScreen));
		TestTrue(TEXT("the entry Context is on the stack"), Stack->IsActive(Screen));
		TestTrue(TEXT("it is the top"), Stack->GetTop() == Screen);
		TestEqual(TEXT("depth 2"), Stack->GetDepth(), 2);
		TestEqual(TEXT("exactly one remove and one add"), Controller->MappingCalls.Num(), 2);
		ExpectCall(*this, Controller, 0, Map(Gameplay).IMC, 0, false, TEXT("open: removal first"));
		ExpectCall(*this, Controller, 1, Map(Screen).IMC, 10, true, TEXT("open: addition second"));

		Controller->MappingCalls.Reset();
		TestTrue(TEXT("CloseUI succeeds"), Controller->CloseUI(IdScreen));
		TestFalse(TEXT("the entry Context left the stack"), Stack->IsActive(Screen));
		TestEqual(TEXT("depth 1"), Stack->GetDepth(), 1);
		TestTrue(TEXT("gameplay is the top again"), Stack->GetTop() == Gameplay);
		TestEqual(TEXT("exactly one remove and one add"), Controller->MappingCalls.Num(), 2);
		ExpectCall(*this, Controller, 0, Map(Screen).IMC, 10, false, TEXT("close: removal first"));
		ExpectCall(*this, Controller, 1, Map(Gameplay).IMC, 0, true, TEXT("close: addition second"));
	});

	// Mutation: the Context is pushed only for exclusive screens / only for pausing entries -> the non exclusive entry line turns red;
	//           CloseUI only pops the top -> closing the first opened entry leaves its context (or removes the other one), red;
	//           an entry without Context pushes something (a default context) -> the depth line turns red;
	//           a no-op OpenUI (already open) pushes again -> warning + depth, red.
	It("Criterion 6: each open entry owns its context and closing in any order pops the right one", [this]()
	{
		if (!RequireWorld()) { return; }
		UInputContextDefinition* Gameplay = Keep.MakeDef(0, true, false, 1);
		UInputContextDefinition* Wheel = Keep.MakeDef(15, false, false, 1);
		UInputContextDefinition* Hud = nullptr; // an entry without Context
		UInputContextDefinition* Aim = Keep.MakeDef(16, false, false, 1);
		if (!SpawnReady({ MakeCtxEntry(IdWheel, Wheel), MakeCtxEntry(IdHud, Hud), MakeCtxEntry(IdOther, Aim) }, Gameplay)) { return; }
		UInputContextStack* Stack = Controller->GetInputContextStack();

		Controller->OpenUI(IdWheel);
		Controller->OpenUI(IdHud);
		TestEqual(TEXT("an entry without Context does not touch the stack"), Stack->GetDepth(), 2);
		Controller->OpenUI(IdOther);
		TestEqual(TEXT("depth 3"), Stack->GetDepth(), 3);
		TestFalse(TEXT("OpenUI on an open entry is a no-op"), Controller->OpenUI(IdWheel));
		TestEqual(TEXT("and does not push again"), Stack->GetDepth(), 3);

		Controller->CloseUI(IdWheel); // opened first, closed first: not the top
		TestFalse(TEXT("Wheel context popped"), Stack->IsActive(Wheel));
		TestTrue(TEXT("the other context is untouched and still the top"), Stack->IsActive(Aim) && Stack->GetTop() == Aim);
		TestEqual(TEXT("depth 2"), Stack->GetDepth(), 2);

		Controller->CloseUI(IdHud);
		TestEqual(TEXT("closing an entry without Context does not pop anything"), Stack->GetDepth(), 2);
		TestFalse(TEXT("CloseUI on a closed entry"), Controller->CloseUI(IdWheel));
		TestEqual(TEXT("a no-op close does not pop anything"), Stack->GetDepth(), 2);
	});

	// Mutation: an entry pausing without Context pushes a context or loses its modal state -> the lines turn red.
	It("Edge case: a pausing entry without Context behaves as before and never touches the stack", [this]()
	{
		if (!RequireWorld()) { return; }
		UInputContextDefinition* Gameplay = Keep.MakeDef(0, true, false, 1);
		if (!SpawnReady({ MakeCtxEntry(IdHud, nullptr, false, true) }, Gameplay)) { return; }
		TestTrue(TEXT("open"), Controller->OpenUI(IdHud));
		TestTrue(TEXT("modal state applied"), Controller->ModalCalls == TArray<bool>({ true }));
		TestEqual(TEXT("no push"), Controller->GetInputContextStack()->GetDepth(), 1);
		TestEqual(TEXT("no mapping change"), Controller->MappingCalls.Num(), 0);
		Controller->CloseUI(IdHud);
		TestTrue(TEXT("modal state released"), Controller->ModalCalls == TArray<bool>({ true, false }));
		TestEqual(TEXT("no pop"), Controller->GetInputContextStack()->GetDepth(), 1);
	});

	// Mutation: the exclusivity check is removed -> the second screen opens, red; it is done after the Push / the visibility change -> the
	//           refused context stays stacked or an event is emitted, red; the check looks at the top only -> the "below a wheel" lines turn red;
	//           a refused screen returns true -> red.
	It("Criterion 5: a second exclusive screen is refused without any change or event and opens once the first is closed", [this]()
	{
		// The spec does not say whether the refusal logs: tolerate a warning, do not require it.
		AddExpectedMessage(TEXT(".*"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
		if (!RequireWorld()) { return; }
		UInputContextDefinition* Gameplay = Keep.MakeDef(0, true, false, 1);
		UInputContextDefinition* Screen = Keep.MakeDef(10, true, true, 1);
		UInputContextDefinition* Other = Keep.MakeDef(10, true, true, 1);
		UInputContextDefinition* Wheel = Keep.MakeDef(15, false, false, 1);
		if (!SpawnReady({ MakeCtxEntry(IdScreen, Screen, false, true), MakeCtxEntry(IdOther, Other, false, true), MakeCtxEntry(IdWheel, Wheel) }, Gameplay)) { return; }
		UInputContextStack* Stack = Controller->GetInputContextStack();

		Controller->OpenUI(IdScreen);
		Controller->OpenUI(IdWheel); // a non exclusive context now sits on top of the exclusive one
		Listen();
		const int32 DepthBefore = Stack->GetDepth();
		const int32 CallsBefore = Controller->MappingCalls.Num();
		const int32 ModalBefore = Controller->ModalCalls.Num();

		TestFalse(TEXT("OpenUI of a second exclusive screen returns false"), Controller->OpenUI(IdOther));
		TestFalse(TEXT("it is not open"), Controller->IsUIOpen(IdOther));
		TestTrue(TEXT("the first one is still open"), Controller->IsUIOpen(IdScreen));
		TestEqual(TEXT("no OnUIOpenChanged"), Listener->Num(), 0);
		TestEqual(TEXT("stack depth unchanged"), Stack->GetDepth(), DepthBefore);
		TestFalse(TEXT("the refused context is not stacked"), Stack->IsActive(Other));
		TestEqual(TEXT("no mapping applied"), Controller->MappingCalls.Num(), CallsBefore);
		TestEqual(TEXT("no modal change"), Controller->ModalCalls.Num(), ModalBefore);

		Controller->CloseUI(IdWheel);
		Controller->CloseUI(IdScreen);
		TestTrue(TEXT("with the first one closed the second opens"), Controller->OpenUI(IdOther));
		TestTrue(TEXT("and its context is stacked"), Stack->IsActive(Other));
		TestEqual(TEXT("(depth: gameplay and the second screen)"), Stack->GetDepth(), 2);
	});

	// Mutation: the exclusivity check applies to every entry with a Context, or to every entry -> the HUD / wheel lines turn red;
	//           it applies to entries without Context -> the HUD line turns red; the entry's own flag is ignored (the stack decides) -> red.
	It("Criterion 5: entries without an exclusive context open while an exclusive screen is open", [this]()
	{
		if (!RequireWorld()) { return; }
		UInputContextDefinition* Gameplay = Keep.MakeDef(0, true, false, 1);
		UInputContextDefinition* Screen = Keep.MakeDef(10, true, true, 1);
		UInputContextDefinition* Wheel = Keep.MakeDef(15, false, false, 1);
		if (!SpawnReady({ MakeCtxEntry(IdScreen, Screen), MakeCtxEntry(IdHud, nullptr), MakeCtxEntry(IdWheel, Wheel) }, Gameplay)) { return; }
		Controller->OpenUI(IdScreen);
		TestTrue(TEXT("HUD / bar entry (no Context) opens"), Controller->OpenUI(IdHud));
		TestTrue(TEXT("non exclusive context entry opens"), Controller->OpenUI(IdWheel));
		TestTrue(TEXT("both are open"), Controller->IsUIOpen(IdHud) && Controller->IsUIOpen(IdWheel));
		TestTrue(TEXT("the exclusive screen was not disturbed"), Controller->IsUIOpen(IdScreen));
	});

	// Mutation: bOpenAtStart does not go through the Push (visibility only) -> IsActive false and no call, red;
	//           every Context is pushed at start, opened or not -> the "closed entry" line turns red.
	It("Criterion 6: a bOpenAtStart entry with a Context is stacked at startup and a closed one is not", [this]()
	{
		if (!RequireWorld()) { return; }
		UInputContextDefinition* Screen = Keep.MakeDef(10, true, true, 1);
		UInputContextDefinition* Other = Keep.MakeDef(10, true, true, 1);
		if (!TestNotNull(TEXT("controller spawned"), SpawnController({ MakeCtxEntry(IdScreen, Screen, true), MakeCtxEntry(IdOther, Other) }))) { return; }
		UInputContextStack* Stack = Controller->GetInputContextStack();
		TestTrue(TEXT("the entry is open"), Controller->IsUIOpen(IdScreen));
		TestTrue(TEXT("its context is stacked"), Stack->IsActive(Screen));
		TestFalse(TEXT("the closed entry context is not stacked"), Stack->IsActive(Other));
		TestEqual(TEXT("only one context stacked"), Stack->GetDepth(), 1);
		if (TestEqual(TEXT("its mapping was applied"), Controller->MappingCalls.Num(), 1))
		{
			ExpectCall(*this, Controller, 0, Map(Screen).IMC, 10, true, TEXT("open at start"));
		}
		TestFalse(TEXT("a second exclusive screen is refused after the start"), Controller->OpenUI(IdOther));
	});

	// Mutation: HandleEscapeInput always toggles the menu -> the closing tests turn red; it opens without checking an exclusive screen -> red.
	It("Criterion 7: Escape from the gameplay opens the menu and a second Escape closes it", [this]()
	{
		if (!RequireWorld()) { return; }
		UInputContextDefinition* Gameplay = Keep.MakeDef(0, true, false, 1);
		UInputContextDefinition* Settings = Keep.MakeDef(10, true, true, 0);
		UInputContextDefinition* Inventory = Keep.MakeDef(10, true, true, 1);
		if (!SpawnReady({ MakeCtxEntry(IdSettings, Settings, false, true), MakeCtxEntry(IdInventory, Inventory, false, true) }, Gameplay, IdSettings)) { return; }
		Listen();

		Controller->PressEscape();
		TestTrue(TEXT("EscapeMenuId is open"), Controller->IsUIOpen(IdSettings));
		TestFalse(TEXT("the other screen is not"), Controller->IsUIOpen(IdInventory));
		TestTrue(TEXT("its context is stacked"), Controller->GetInputContextStack()->IsActive(Settings));
		TestTrue(TEXT("the pause was requested"), Controller->ModalCalls == TArray<bool>({ true }));

		Controller->PressEscape();
		TestFalse(TEXT("the second press closes it"), Controller->IsUIOpen(IdSettings));
		TestEqual(TEXT("depth back to gameplay"), Controller->GetInputContextStack()->GetDepth(), 1);
		TestTrue(TEXT("the pause was released"), Controller->ModalCalls == TArray<bool>({ true, false }));
		TestEqual(TEXT("exactly two events: open then close"), Listener->Num(), 2);
	});

	// Mutation: after CloseUI the handler falls through to OpenUI(EscapeMenuId) -> Settings opens, one extra event, red.
	It("Criterion 7: Escape with an exclusive screen open closes it and opens nothing in the same call", [this]()
	{
		if (!RequireWorld()) { return; }
		UInputContextDefinition* Gameplay = Keep.MakeDef(0, true, false, 1);
		UInputContextDefinition* Settings = Keep.MakeDef(10, true, true, 0);
		UInputContextDefinition* Inventory = Keep.MakeDef(10, true, true, 1);
		if (!SpawnReady({ MakeCtxEntry(IdSettings, Settings), MakeCtxEntry(IdInventory, Inventory) }, Gameplay, IdSettings)) { return; }
		Controller->OpenUI(IdInventory);
		Listen();

		Controller->PressEscape();
		TestFalse(TEXT("the inventory is closed"), Controller->IsUIOpen(IdInventory));
		TestFalse(TEXT("the menu was NOT opened by the same press"), Controller->IsUIOpen(IdSettings));
		if (TestEqual(TEXT("exactly one event"), Listener->Num(), 1))
		{
			TestTrue(TEXT("it is the inventory closing"), Listener->Ids[0] == IdInventory && Listener->States[0] == false);
		}
		TestEqual(TEXT("only gameplay is left on the stack"), Controller->GetInputContextStack()->GetDepth(), 1);
	});

	// Mutation: Escape closes any open entry (or the top context) -> the wheel / HUD closes, red;
	//           Escape ignores non exclusive entries but closes nothing and opens nothing while they are open -> the menu lines turn red.
	It("Criterion 7: Escape never closes a non exclusive entry and opens the menu when no exclusive screen is open", [this]()
	{
		if (!RequireWorld()) { return; }
		UInputContextDefinition* Gameplay = Keep.MakeDef(0, true, false, 1);
		UInputContextDefinition* Settings = Keep.MakeDef(10, true, true, 0);
		UInputContextDefinition* Inventory = Keep.MakeDef(10, true, true, 1);
		UInputContextDefinition* Wheel = Keep.MakeDef(15, false, false, 1);
		if (!SpawnReady({ MakeCtxEntry(IdSettings, Settings), MakeCtxEntry(IdInventory, Inventory), MakeCtxEntry(IdWheel, Wheel), MakeCtxEntry(IdHud, nullptr) }, Gameplay, IdSettings)) { return; }

		// 1) wheel and HUD open, no exclusive screen: Escape opens the menu and closes neither.
		Controller->OpenUI(IdWheel);
		Controller->OpenUI(IdHud);
		Controller->PressEscape();
		TestTrue(TEXT("menu opened"), Controller->IsUIOpen(IdSettings));
		TestTrue(TEXT("wheel still open"), Controller->IsUIOpen(IdWheel));
		TestTrue(TEXT("HUD still open"), Controller->IsUIOpen(IdHud));
		Controller->CloseUI(IdSettings);

		// 2) exclusive screen below the wheel: Escape closes the screen only.
		// The stack is ordered by pushing order (the last pushed is the top): the wheel, open since step 1, would end BELOW the inventory.
		// It is closed, the inventory is opened, then the wheel is reopened so that it really sits above the exclusive screen.
		Controller->CloseUI(IdWheel);
		Controller->OpenUI(IdInventory);
		Controller->OpenUI(IdWheel);
		TestTrue(TEXT("precondition: the non exclusive wheel is the top context"), Controller->GetInputContextStack()->GetTop() == Wheel);
		Controller->PressEscape();
		TestFalse(TEXT("the exclusive screen is closed even though the wheel is above"), Controller->IsUIOpen(IdInventory));
		TestTrue(TEXT("the wheel is not closed"), Controller->IsUIOpen(IdWheel));
		TestFalse(TEXT("the menu is not opened by the same press"), Controller->IsUIOpen(IdSettings));
	});

	// Mutation: EscapeAction is not bound, bound on several trigger events (double action per press) or bound to another handler -> red.
	It("Criterion 7: the Escape Input Action is bound once and triggers the Escape handler", [this]()
	{
		if (!RequireWorld()) { return; }
		EscapeAction.Reset(NewObject<UInputAction>(GetTransientPackage(), NAME_None, RF_Transient));
		UInputContextDefinition* Gameplay = Keep.MakeDef(0, true, false, 1);
		UInputContextDefinition* Settings = Keep.MakeDef(10, true, true, 0);
		if (!TestNotNull(TEXT("controller spawned"), SpawnController({ MakeCtxEntry(IdSettings, Settings) }, Gameplay, IdSettings, true, EscapeAction.Get()))) { return; }
		UEnhancedInputComponent* Input = Controller->RunInputSetup();
		if (!TestNotNull(TEXT("harness: Enhanced Input component"), Input)) { return; }

		int32 BindingCount = 0;
		FEnhancedInputActionEventBinding* Found = nullptr;
		for (const TUniquePtr<FEnhancedInputActionEventBinding>& Binding : Input->GetActionEventBindings())
		{
			if (Binding->GetAction() == EscapeAction.Get())
			{
				++BindingCount;
				Found = Binding.Get();
			}
		}
		if (!TestEqual(TEXT("one binding on the Escape action (one press = one action)"), BindingCount, 1)) { return; }
		Found->Execute(FInputActionInstance(EscapeAction.Get()));
		TestTrue(TEXT("the binding opens the menu"), Controller->IsUIOpen(IdSettings));
	});

	// Mutation: the screen pushes its tab context before the screen context (or never) -> the top / depth lines turn red;
	//           the controller is not kept by InitializeForPlayer -> nothing is pushed, red; a second InitializeForPlayer (OnPossess) breaks
	//           the push (duplicate push warning = unexpected message, or a lost reference so the pop never happens) -> red.
	It("Criterion 8: opening the screen stacks Gameplay then the screen then the tab and closing leaves no tab context", [this]()
	{
		if (!RequireWorld()) { return; }
		UInputContextDefinition* Gameplay = Keep.MakeDef(0, true, false, 1);
		UInputContextDefinition* Screen = Keep.MakeDef(10, true, true, 0);
		UInputContextDefinition* TabInventory = Keep.MakeDef(20, false, false, 1);
		UInputContextDefinition* TabServants = Keep.MakeDef(20, false, false, 0);
		if (!SpawnReady({ MakeCtxEntry(IdInventory, Screen, false, true, UInventoryScreenWidget::StaticClass()) }, Gameplay)) { return; }
		UInventoryScreenWidget* Widget = Cast<UInventoryScreenWidget>(Controller->GetUIWidget(IdInventory));
		if (!TestNotNull(TEXT("inventory screen widget created"), Widget)) { return; }
		Widget->TabContexts.Add(EInventoryTab::Inventory, TabInventory);
		Widget->TabContexts.Add(EInventoryTab::Servants, TabServants);
		UInputContextStack* Stack = Controller->GetInputContextStack();

		// What OnPossess / OnUnPossess do: InitializeForPlayer is called again, it must stay idempotent.
		IPlayerUIWidget::Execute_InitializeForPlayer(Widget, Controller, nullptr);
		IPlayerUIWidget::Execute_InitializeForPlayer(Widget, Controller, nullptr);
		TestEqual(TEXT("a closed screen holds no tab context"), Stack->GetDepth(), 1);

		for (int32 Cycle = 0; Cycle < 2; ++Cycle)
		{
			const FString Label = FString::Printf(TEXT("cycle %d"), Cycle);
			TestTrue(*(Label + TEXT(": open")), Controller->OpenUI(IdInventory));
			TestEqual(*(Label + TEXT(": depth 3 (gameplay, screen, tab)")), Stack->GetDepth(), 3);
			TestTrue(*(Label + TEXT(": the tab context is the top")), Stack->GetTop() == TabInventory);
			TestTrue(*(Label + TEXT(": the screen context is stacked")), Stack->IsActive(Screen));
			IPlayerUIWidget::Execute_InitializeForPlayer(Widget, Controller, nullptr); // possession change while open
			TestEqual(*(Label + TEXT(": InitializeForPlayer while open changes nothing")), Stack->GetDepth(), 3);

			TestTrue(*(Label + TEXT(": close")), Controller->CloseUI(IdInventory));
			TestEqual(*(Label + TEXT(": only gameplay is left (no tab context)")), Stack->GetDepth(), 1);
			TestFalse(*(Label + TEXT(": tab context gone")), Stack->IsActive(TabInventory));
			TestFalse(*(Label + TEXT(": screen context gone")), Stack->IsActive(Screen));
		}
	});

	// Mutation: SelectTab pushes the new context before popping the old one -> the call order (add before remove) turns red;
	//           the old context is not popped -> depth 4 and IsActive(old), red; SelectTab does nothing while visible -> red.
	It("Criterion 8: SelectTab on an open screen pops the old tab context then pushes the new one", [this]()
	{
		if (!RequireWorld()) { return; }
		UInputContextDefinition* Gameplay = Keep.MakeDef(0, true, false, 1);
		UInputContextDefinition* Screen = Keep.MakeDef(10, true, true, 0);
		UInputContextDefinition* TabInventory = Keep.MakeDef(20, false, false, 1);
		UInputContextDefinition* TabServants = Keep.MakeDef(21, false, false, 1);
		if (!SpawnReady({ MakeCtxEntry(IdInventory, Screen, false, true, UInventoryScreenWidget::StaticClass()) }, Gameplay)) { return; }
		UInventoryScreenWidget* Widget = Cast<UInventoryScreenWidget>(Controller->GetUIWidget(IdInventory));
		if (!TestNotNull(TEXT("inventory screen widget created"), Widget)) { return; }
		Widget->TabContexts.Add(EInventoryTab::Inventory, TabInventory);
		Widget->TabContexts.Add(EInventoryTab::Servants, TabServants);
		Controller->OpenUI(IdInventory);
		Controller->MappingCalls.Reset();
		UInputContextStack* Stack = Controller->GetInputContextStack();

		Widget->SelectTab(EInventoryTab::Servants);
		TestTrue(TEXT("the new tab context is the top"), Stack->GetTop() == TabServants);
		TestFalse(TEXT("the old tab context is gone"), Stack->IsActive(TabInventory));
		TestEqual(TEXT("stack = gameplay, screen, tab"), Stack->GetDepth(), 3);
		TestEqual(TEXT("one removal and one addition"), Controller->MappingCalls.Num(), 2);
		ExpectCall(*this, Controller, 0, Map(TabInventory).IMC, 20, false, TEXT("old tab removed first"));
		ExpectCall(*this, Controller, 1, Map(TabServants).IMC, 21, true, TEXT("new tab added second"));

		Widget->SelectTab(EInventoryTab::Inventory);
		TestTrue(TEXT("back to the first tab"), Stack->GetTop() == TabInventory && !Stack->IsActive(TabServants));
		TestEqual(TEXT("still three contexts"), Stack->GetDepth(), 3);
	});

	// Mutation: SelectTab pushes the context of the tab even when the screen is closed -> the depth line turns red;
	//           reopening ignores the tab selected while closed (pushes the default tab) -> the top line turns red;
	//           a tab without context (missing in TabContexts) pushes something or leaves the previous one stacked -> the last lines turn red.
	It("Criterion 8: SelectTab on a closed screen never stacks a tab context and a tab without context leaves none", [this]()
	{
		if (!RequireWorld()) { return; }
		UInputContextDefinition* Gameplay = Keep.MakeDef(0, true, false, 1);
		UInputContextDefinition* Screen = Keep.MakeDef(10, true, true, 0);
		UInputContextDefinition* TabInventory = Keep.MakeDef(20, false, false, 1);
		UInputContextDefinition* TabServants = Keep.MakeDef(20, false, false, 0);
		if (!SpawnReady({ MakeCtxEntry(IdInventory, Screen, false, true, UInventoryScreenWidget::StaticClass()) }, Gameplay)) { return; }
		UInventoryScreenWidget* Widget = Cast<UInventoryScreenWidget>(Controller->GetUIWidget(IdInventory));
		if (!TestNotNull(TEXT("inventory screen widget created"), Widget)) { return; }
		Widget->TabContexts.Add(EInventoryTab::Inventory, TabInventory);
		Widget->TabContexts.Add(EInventoryTab::Servants, TabServants);
		UInputContextStack* Stack = Controller->GetInputContextStack();

		Widget->SelectTab(EInventoryTab::Servants);
		TestEqual(TEXT("closed screen: SelectTab pushes nothing"), Stack->GetDepth(), 1);
		TestFalse(TEXT("closed screen: no tab context"), Stack->IsActive(TabServants) || Stack->IsActive(TabInventory));

		Controller->OpenUI(IdInventory);
		TestTrue(TEXT("opening pushes the tab selected while closed"), Stack->GetTop() == TabServants);
		TestFalse(TEXT("and not the default one"), Stack->IsActive(TabInventory));
		Controller->CloseUI(IdInventory);
		TestEqual(TEXT("closed again: no tab context"), Stack->GetDepth(), 1);

		// A tab missing from TabContexts has no context: swapping to it only pops the old one.
		Widget->TabContexts.Remove(EInventoryTab::Servants);
		Controller->OpenUI(IdInventory);
		TestEqual(TEXT("selected tab has no context: gameplay and screen only"), Stack->GetDepth(), 2);
		Widget->SelectTab(EInventoryTab::Inventory);
		TestTrue(TEXT("a tab with a context pushes it"), Stack->GetTop() == TabInventory && Stack->GetDepth() == 3);
		Widget->SelectTab(EInventoryTab::Servants);
		TestFalse(TEXT("swapping to a tab without context pops the old one"), Stack->IsActive(TabInventory));
		TestEqual(TEXT("and pushes nothing"), Stack->GetDepth(), 2);
	});

	// Mutation: SelectTab of the current tab pops without re-pushing (or the reverse) -> depth / top change, red.
	It("Criterion 8: SelectTab of the current tab leaves the stack unchanged", [this]()
	{
		if (!RequireWorld()) { return; }
		UInputContextDefinition* Gameplay = Keep.MakeDef(0, true, false, 1);
		UInputContextDefinition* Screen = Keep.MakeDef(10, true, true, 0);
		UInputContextDefinition* TabInventory = Keep.MakeDef(20, false, false, 1);
		if (!SpawnReady({ MakeCtxEntry(IdInventory, Screen, false, true, UInventoryScreenWidget::StaticClass()) }, Gameplay)) { return; }
		UInventoryScreenWidget* Widget = Cast<UInventoryScreenWidget>(Controller->GetUIWidget(IdInventory));
		if (!TestNotNull(TEXT("inventory screen widget created"), Widget)) { return; }
		Widget->TabContexts.Add(EInventoryTab::Inventory, TabInventory);
		Controller->OpenUI(IdInventory);
		Widget->SelectTab(EInventoryTab::Inventory);
		TestEqual(TEXT("depth unchanged"), Controller->GetInputContextStack()->GetDepth(), 3);
		TestTrue(TEXT("tab context still the top"), Controller->GetInputContextStack()->GetTop() == TabInventory);
	});

	// Extensibility (criterion 9): two definitions created in the Spec, two entries, no change in Input/ nor in the controller.
	// Mutation: the controller special-cases the known contexts (names, enum) -> the new ones misbehave, red;
	//           the removals of a blocking exclusive screen are not applied before its additions -> the call order lines turn red.
	It("Criterion 9: new contexts wheel and management go through the controller with the same guarantees", [this]()
	{
		AddExpectedMessage(TEXT(".*"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1); // a refusal may log
		if (!RequireWorld()) { return; }
		UInputContextDefinition* Gameplay = Keep.MakeDef(3, true, false, 1);
		UInputContextDefinition* Wheel = Keep.MakeDef(15, false, false, 1);
		UInputContextDefinition* Management = Keep.MakeDef(12, true, true, 1);
		UInputContextDefinition* Settings = Keep.MakeDef(10, true, true, 0);
		if (!SpawnReady({ MakeCtxEntry(IdWheel, Wheel), MakeCtxEntry(IdManage, Management), MakeCtxEntry(IdSettings, Settings) }, Gameplay, IdSettings)) { return; }
		UInputContextStack* Stack = Controller->GetInputContextStack();

		Controller->OpenUI(IdWheel);
		TestEqual(TEXT("wheel: only an addition (gameplay is kept)"), Controller->MappingCalls.Num(), 1);
		ExpectCall(*this, Controller, 0, Map(Wheel).IMC, 15, true, TEXT("wheel opened"));

		Controller->MappingCalls.Reset();
		TestTrue(TEXT("management opens (nothing exclusive yet)"), Controller->OpenUI(IdManage));
		ExpectCallsAnyOrder(*this, Controller, 0, { Map(Wheel), Map(Gameplay) }, false, TEXT("management removes wheel and gameplay"));
		ExpectCall(*this, Controller, 2, Map(Management).IMC, 12, true, TEXT("management adds its own after the removals"));
		TestEqual(TEXT("three calls in total"), Controller->MappingCalls.Num(), 3);

		TestFalse(TEXT("another exclusive screen is refused"), Controller->OpenUI(IdSettings));
		Controller->PressEscape();
		TestFalse(TEXT("Escape closes the management screen"), Controller->IsUIOpen(IdManage));
		TestTrue(TEXT("Escape did not close the wheel"), Controller->IsUIOpen(IdWheel));
		TestFalse(TEXT("Escape did not open the menu in the same call"), Controller->IsUIOpen(IdSettings));

		Controller->MappingCalls.Reset();
		Controller->PressEscape(); // nothing exclusive open any more: opens the menu
		TestTrue(TEXT("next Escape opens the menu"), Controller->IsUIOpen(IdSettings));
		TestTrue(TEXT("and its blocking hides the wheel and gameplay"), Stack->GetDepth() == 3 && Stack->GetTop() == Settings);
	});

	// ---- Robustness (criterion added after review) ----

	// Criterion (a), refused push: two entries share one non exclusive Context. The second Push is refused (duplicate).
	// Mutation: closing the entry whose Push was refused still pops (CloseUI pops unconditionally) -> the context of the other entry
	//           disappears: the "still active" / depth 2 lines turn red; a refused open applies mappings -> the call count line turns red.
	It("Robustness a: closing the entry whose push was refused leaves the shared context of the other entry", [this]()
	{
		AddExpectedMessage(TEXT(".*"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1); // the duplicate push logs
		if (!RequireWorld()) { return; }
		UInputContextDefinition* Gameplay = Keep.MakeDef(0, true, false, 1);
		UInputContextDefinition* Shared = Keep.MakeDef(15, false, false, 1);
		if (!SpawnReady({ MakeCtxEntry(IdWheel, Shared), MakeCtxEntry(IdOther, Shared) }, Gameplay)) { return; }
		UInputContextStack* Stack = Controller->GetInputContextStack();

		Controller->OpenUI(IdWheel);
		TestTrue(TEXT("first entry: its context is stacked"), Stack->IsActive(Shared));
		const int32 CallsAfterFirst = Controller->MappingCalls.Num();
		Controller->OpenUI(IdOther);
		TestTrue(TEXT("both entries are open (the entry is not exclusive)"), Controller->IsUIOpen(IdWheel) && Controller->IsUIOpen(IdOther));
		TestEqual(TEXT("the refused push did not stack a second copy"), Stack->GetDepth(), 2);
		TestEqual(TEXT("the refused push applied no mapping"), Controller->MappingCalls.Num(), CallsAfterFirst);

		Controller->CloseUI(IdOther); // its Push was refused: it owns nothing
		TestTrue(TEXT("closing the refused entry keeps the context of the entry that pushed it"), Stack->IsActive(Shared));
		TestEqual(TEXT("depth still 2"), Stack->GetDepth(), 2);
		TestEqual(TEXT("and no mapping was removed"), Controller->MappingCalls.Num(), CallsAfterFirst);

		Controller->CloseUI(IdWheel);
		TestFalse(TEXT("closing the entry that pushed it releases the context"), Stack->IsActive(Shared));
		TestEqual(TEXT("only gameplay is left"), Stack->GetDepth(), 1);

		// Reopen in the other order: the roles swap (the previous refusal must not stick to the entry).
		Controller->OpenUI(IdOther);
		Controller->OpenUI(IdWheel);
		TestEqual(TEXT("reopened: one copy"), Stack->GetDepth(), 2);
		Controller->CloseUI(IdWheel); // now the refused one
		TestTrue(TEXT("reopened: closing the refused entry keeps the context"), Stack->IsActive(Shared));
		Controller->CloseUI(IdOther);
		TestFalse(TEXT("reopened: closing the owner releases it"), Stack->IsActive(Shared));
		TestEqual(TEXT("reopened: only gameplay is left"), Stack->GetDepth(), 1);
	});

	// Criterion (a), pushing entry closed first: the context stays (ownership passes to the other open entry), the second closing removes it.
	// Mutation: closing the pushing entry pops the context while the other entry is open -> "stays while the other entry is open" red;
	//           ownership does not pass (the second closing does not pop) -> "the shared context is gone" red (leak);
	//           a stale ownership state survives the closings -> the reopening does not stack the context: the last lines turn red.
	It("Robustness a: closing the pushing entry first then the other leaks nothing and a reopening stacks the context again", [this]()
	{
		AddExpectedMessage(TEXT(".*"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1); // duplicate push / absent pop may log
		if (!RequireWorld()) { return; }
		UInputContextDefinition* Gameplay = Keep.MakeDef(0, true, false, 1);
		UInputContextDefinition* Shared = Keep.MakeDef(15, false, false, 1);
		UInputContextDefinition* Unrelated = Keep.MakeDef(16, false, false, 1);
		if (!SpawnReady({ MakeCtxEntry(IdWheel, Shared), MakeCtxEntry(IdOther, Shared), MakeCtxEntry(IdHud, Unrelated) }, Gameplay)) { return; }
		UInputContextStack* Stack = Controller->GetInputContextStack();

		Controller->OpenUI(IdWheel);
		Controller->OpenUI(IdOther);
		Controller->OpenUI(IdHud); // an unrelated context above: a wrong Pop must not take it away
		Controller->CloseUI(IdWheel); // the pushing entry closes first: ownership passes to the other open entry
		TestTrue(TEXT("the shared context stays while the other entry is open"), Stack->IsActive(Shared));
		TestEqual(TEXT("depth still 3"), Stack->GetDepth(), 3);
		TestTrue(TEXT("the unrelated context is untouched by the closing"), Stack->IsActive(Unrelated));
		Controller->CloseUI(IdOther);
		TestFalse(TEXT("both entries closed: the shared context is gone"), Stack->IsActive(Shared));
		TestTrue(TEXT("the unrelated context is still there"), Stack->IsActive(Unrelated));
		TestEqual(TEXT("depth: gameplay and the unrelated context"), Stack->GetDepth(), 2);

		TestTrue(TEXT("reopening the second entry"), Controller->OpenUI(IdOther));
		TestTrue(TEXT("its push succeeds again (no stale state)"), Stack->IsActive(Shared));
		TestEqual(TEXT("depth 3"), Stack->GetDepth(), 3);
		Controller->CloseUI(IdOther);
		TestFalse(TEXT("and its close releases the context"), Stack->IsActive(Shared));
		TestEqual(TEXT("depth back to 2"), Stack->GetDepth(), 2);
	});

	// Criterion (b): EscapeMenuId designates an entry whose Context is not exclusive. The press that opens it must be followed by a press that closes it,
	// never "close then reopen" within one call. Shared body for the two variants (non exclusive Context / no Context).
	// Mutation: HandleEscapeInput only closes entries with an exclusive context -> the 2nd press leaves it open (or reopens it): the closing lines turn red;
	//           after CloseUI it falls through to OpenUI(EscapeMenuId) -> the entry ends open and an extra event is received: red.
	It("Robustness b: Escape toggles an EscapeMenuId entry whose context is not exclusive", [this]()
	{
		if (!RequireWorld()) { return; }
		UInputContextDefinition* Gameplay = Keep.MakeDef(0, true, false, 1);
		UInputContextDefinition* MenuContext = Keep.MakeDef(10, false, false, 1);
		if (!SpawnReady({ MakeCtxEntry(IdSettings, MenuContext, false, true) }, Gameplay, IdSettings)) { return; }
		UInputContextStack* Stack = Controller->GetInputContextStack();
		Listen();

		Controller->PressEscape();
		TestTrue(TEXT("1st Escape opens the menu"), Controller->IsUIOpen(IdSettings));
		TestTrue(TEXT("its context is stacked"), Stack->IsActive(MenuContext));
		TestTrue(TEXT("the pause was requested"), Controller->ModalCalls == TArray<bool>({ true }));

		Controller->PressEscape();
		TestFalse(TEXT("2nd Escape closes it (and does not reopen it in the same call)"), Controller->IsUIOpen(IdSettings));
		TestFalse(TEXT("its context is gone"), Stack->IsActive(MenuContext));
		TestEqual(TEXT("depth back to gameplay"), Stack->GetDepth(), 1);
		TestTrue(TEXT("the pause follows: requested then released, nothing more"), Controller->ModalCalls == TArray<bool>({ true, false }));
		if (TestEqual(TEXT("exactly two events (open, close), none for a reopening"), Listener->Num(), 2))
		{
			TestTrue(TEXT("open then close"), Listener->States[0] == true && Listener->States[1] == false);
		}

		Controller->PressEscape();
		TestTrue(TEXT("3rd Escape opens it again (not stuck)"), Controller->IsUIOpen(IdSettings));
	});

	// Mutation: same as above for an entry with no Context at all: the "is it open" test relies on the stack -> the 2nd press does nothing, red;
	//           the entry without Context pushes something -> the depth lines turn red.
	It("Robustness b: Escape toggles an EscapeMenuId entry that has no context", [this]()
	{
		if (!RequireWorld()) { return; }
		UInputContextDefinition* Gameplay = Keep.MakeDef(0, true, false, 1);
		if (!SpawnReady({ MakeCtxEntry(IdSettings, nullptr, false, true) }, Gameplay, IdSettings)) { return; }
		Listen();

		Controller->PressEscape();
		TestTrue(TEXT("1st Escape opens the menu"), Controller->IsUIOpen(IdSettings));
		TestEqual(TEXT("no context pushed"), Controller->GetInputContextStack()->GetDepth(), 1);
		TestTrue(TEXT("the pause was requested"), Controller->ModalCalls == TArray<bool>({ true }));

		Controller->PressEscape();
		TestFalse(TEXT("2nd Escape closes it"), Controller->IsUIOpen(IdSettings));
		TestEqual(TEXT("still no context"), Controller->GetInputContextStack()->GetDepth(), 1);
		TestTrue(TEXT("the pause was released"), Controller->ModalCalls == TArray<bool>({ true, false }));
		TestEqual(TEXT("exactly two events"), Listener->Num(), 2);
		TestEqual(TEXT("no mapping was ever applied"), Controller->MappingCalls.Num(), 0);
	});

	// Criterion (c), showing: in a tearing down world a screen made visible must not push its tab context.
	// Mutation: the bIsTearingDown guard is removed from SetVisibility -> the tab context is pushed (depth 2, one mapping call): red;
	//           the guard is left on permanently (state kept across the flag) -> the final OpenUI does not stack the tab: last lines red.
	It("Robustness c: showing the inventory screen in a world being torn down pushes nothing", [this]()
	{
		if (!RequireWorld()) { return; }
		UInputContextDefinition* Gameplay = Keep.MakeDef(0, true, false, 1);
		UInputContextDefinition* Screen = Keep.MakeDef(10, true, true, 0);
		UInputContextDefinition* TabInventory = Keep.MakeDef(20, false, false, 1);
		if (!SpawnReady({ MakeCtxEntry(IdInventory, Screen, false, true, UInventoryScreenWidget::StaticClass()) }, Gameplay)) { return; }
		UInventoryScreenWidget* Widget = Cast<UInventoryScreenWidget>(Controller->GetUIWidget(IdInventory));
		if (!TestNotNull(TEXT("inventory screen widget created"), Widget)) { return; }
		Widget->TabContexts.Add(EInventoryTab::Inventory, TabInventory);
		UInputContextStack* Stack = Controller->GetInputContextStack();
		FChangeRecorder Recorder;
		Recorder.Bind(Stack);

		{
			FTearingDownGuard TearingDown(World);
			Widget->SetVisibility(ESlateVisibility::Visible);
			TestFalse(TEXT("no tab context pushed while tearing down"), Stack->IsActive(TabInventory));
			TestEqual(TEXT("stack unchanged"), Stack->GetDepth(), 1);
			TestEqual(TEXT("no stack event"), Recorder.Num(), 0);
			TestEqual(TEXT("no mapping applied"), Controller->MappingCalls.Num(), 0);
			Widget->SetVisibility(ESlateVisibility::Hidden);
			TestEqual(TEXT("hiding does not pop anything either"), Stack->GetDepth(), 1);
			TestEqual(TEXT("still no stack event"), Recorder.Num(), 0);
		}

		// The flag is restored: the normal behaviour is back.
		TestTrue(TEXT("outside of a teardown the screen opens"), Controller->OpenUI(IdInventory));
		TestEqual(TEXT("gameplay, screen, tab"), Stack->GetDepth(), 3);
		TestTrue(TEXT("the tab context is the top"), Stack->GetTop() == TabInventory);
	});

	// Criterion (c), hiding: in a tearing down world a visible screen must not pop its tab context.
	// Mutation: the bIsTearingDown guard is removed from the Collapsed / Hidden branch -> the tab context is popped (depth 2, one event): red.
	It("Robustness c: hiding the inventory screen in a world being torn down pops nothing", [this]()
	{
		if (!RequireWorld()) { return; }
		UInputContextDefinition* Gameplay = Keep.MakeDef(0, true, false, 1);
		UInputContextDefinition* Screen = Keep.MakeDef(10, true, true, 0);
		UInputContextDefinition* TabInventory = Keep.MakeDef(20, false, false, 1);
		if (!SpawnReady({ MakeCtxEntry(IdInventory, Screen, false, true, UInventoryScreenWidget::StaticClass()) }, Gameplay)) { return; }
		UInventoryScreenWidget* Widget = Cast<UInventoryScreenWidget>(Controller->GetUIWidget(IdInventory));
		if (!TestNotNull(TEXT("inventory screen widget created"), Widget)) { return; }
		Widget->TabContexts.Add(EInventoryTab::Inventory, TabInventory);
		TestTrue(TEXT("open outside of a teardown"), Controller->OpenUI(IdInventory));
		UInputContextStack* Stack = Controller->GetInputContextStack();
		if (!TestEqual(TEXT("precondition: gameplay, screen, tab"), Stack->GetDepth(), 3)) { return; }
		Controller->MappingCalls.Reset();
		FChangeRecorder Recorder;
		Recorder.Bind(Stack);

		{
			FTearingDownGuard TearingDown(World);
			Widget->SetVisibility(ESlateVisibility::Collapsed);
			TestTrue(TEXT("the tab context is not popped while tearing down"), Stack->IsActive(TabInventory));
			TestEqual(TEXT("depth unchanged"), Stack->GetDepth(), 3);
			TestEqual(TEXT("no stack event"), Recorder.Num(), 0);
			TestEqual(TEXT("no mapping applied"), Controller->MappingCalls.Num(), 0);
		}
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
