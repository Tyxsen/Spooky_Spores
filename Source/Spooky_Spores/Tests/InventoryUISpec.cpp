// Automation Spec for the inventory UI (item 7b): UInventoryGridWidget, UInventoryScreenWidget and AInventoryRemote.
// Source of truth: docs/specs/7b-inventory-ui.md (removed at merge), acceptance criteria 1 to 8 and its edge cases.
// Written from the spec only (API, criteria, edge cases), without reading the implementation.
//
// Setup: ATestUIPlayerController / UTestPlayerUIWidget (Tests/PlayerUITestHelpers.h) for the controller, UTestInventoryGridWidget /
// UTestInventoryScreenWidget (Tests/InventoryUITestHelpers.h) to count the BlueprintImplementableEvents through ProcessEvent.
// Additions go through the real UBaseInventorySubsystem, so the OnResourceChanged wiring is what is exercised, not a direct call of the event.
// The properties listed in the spec but possibly not public (ScreenId, Mesh, InventoryTab, ServantsTab) are reached by reflection: it
// also proves that the names promised by the spec exist.
// Every test lists its mutation: the change of behaviour that must turn it red.
//
// Not automated (to list in docs/DETTE_TECHNIQUE.md, "Tests non automatises"):
// - Real CreateWidget / AddToPlayerScreen of WBP_InventoryScreen (needs a LocalPlayer and a viewport): the layout, the WidgetSwitcher
//   and the Blueprint cells that react to OnInventoryRefreshRequested are checked in PIE.
// - Real pause when the screen opens (the test world has no GameMode; the controller spec only records ApplyModalState).
// - Mouse click on a tab button calling SelectTab, and the Tab key opening / closing the screen (Enhanced Input, IA_ToggleInventory in IMC_Default).
// - Placement of BP_InventoryRemote in the cabin of Lvl_Principal, and E on it with the real Character and the real interaction trace.
// - The real ASpooky_SporesCharacter is UCLASS(Abstract): ADefaultPawn stands in for "the pawn of a player" (only its controller matters here).

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/InventoryUITestHelpers.h"
#include "Tests/PlayerUITestHelpers.h"
#include "CollisionChannels.h"
#include "Core/Controller/Spooky_SporesPlayerController.h"
#include "Enemies/Destructible.h"
#include "Health/HealthComponent.h"
#include "Interaction/Grabbable.h"
#include "Interaction/Interactable.h"
#include "Inventory/BaseInventorySubsystem.h"
#include "Inventory/InventoryRemote.h"
#include "Resources/ResourceTypes.h"
#include "Servants/ServantSubsystem.h"
#include "Servants/ServantTaskMenuWidget.h"
#include "UI/InventoryGridWidget.h"
#include "UI/InventoryScreenWidget.h"
#include "UI/PlayerUIWidget.h"
#include "UI/UIWidgetEntry.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/DefaultPawn.h"
#include "GameFramework/PlayerController.h"
#include "Engine/World.h"
#include "Engine/EngineTypes.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"
#include "UObject/UObjectGlobals.h"
#include "Tests/AutomationCommon.h"

namespace InventoryUISpecPrivate
{
	const FName ScreenInventory(TEXT("Inventory"));
	const FName ScreenOther(TEXT("OtherScreen"));
	const FName GridEntryId(TEXT("GridEntry"));

	FUIWidgetEntry MakeEntry(FName Id, TSubclassOf<UUserWidget> WidgetClass, bool bPausesGame = false)
	{
		FUIWidgetEntry Entry;
		Entry.Id = Id;
		Entry.WidgetClass = WidgetClass;
		Entry.bPausesGame = bPausesGame;
		return Entry;
	}

	bool SetObjectProperty(UObject* Target, const TCHAR* PropertyName, UObject* Value)
	{
		const FObjectProperty* Property = (Target != nullptr) ? CastField<FObjectProperty>(Target->GetClass()->FindPropertyByName(PropertyName)) : nullptr;
		if (Property == nullptr)
		{
			return false;
		}
		Property->SetObjectPropertyValue_InContainer(Target, Value);
		return true;
	}

	UObject* GetObjectProperty(UObject* Target, const TCHAR* PropertyName)
	{
		const FObjectProperty* Property = (Target != nullptr) ? CastField<FObjectProperty>(Target->GetClass()->FindPropertyByName(PropertyName)) : nullptr;
		return (Property != nullptr) ? Property->GetObjectPropertyValue_InContainer(Target) : nullptr;
	}

	bool SetNameProperty(UObject* Target, const TCHAR* PropertyName, FName Value)
	{
		const FNameProperty* Property = (Target != nullptr) ? CastField<FNameProperty>(Target->GetClass()->FindPropertyByName(PropertyName)) : nullptr;
		if (Property == nullptr)
		{
			return false;
		}
		Property->SetPropertyValue_InContainer(Target, Value);
		return true;
	}

	FName GetNameProperty(UObject* Target, const TCHAR* PropertyName)
	{
		const FNameProperty* Property = (Target != nullptr) ? CastField<FNameProperty>(Target->GetClass()->FindPropertyByName(PropertyName)) : nullptr;
		return (Property != nullptr) ? Property->GetPropertyValue_InContainer(Target) : NAME_None;
	}
}

BEGIN_DEFINE_SPEC(FInventoryUISpec, "SpookySpores.Inventory.UI",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

	TUniquePtr<FTestWorldWrapper> Wrapper;
	UWorld* World = nullptr;
	UBaseInventorySubsystem* Inventory = nullptr;
	ATestUIPlayerController* Controller = nullptr;
	bool bWorldReady = false;
	int32 PawnCounter = 0;
	TStrongObjectPtr<UTestInventoryGridWidget> Grid;
	TStrongObjectPtr<UTestInventoryScreenWidget> Screen;
	TStrongObjectPtr<UServantTaskMenuWidget> Menu;
	TStrongObjectPtr<UPlayerUITestListener> Listener;
	TStrongObjectPtr<ATestUIPlayerController> OffWorldController;

	bool RequireWorld();
	ADefaultPawn* SpawnPawn();
	ATestUIPlayerController* SpawnController(const TArray<FUIWidgetEntry>& Entries);
	APlayerController* SpawnPlainController();
	UTestInventoryGridWidget* MakeGrid();
	UTestInventoryScreenWidget* MakeScreen();
	UServantTaskMenuWidget* MakeMenu();
	AInventoryRemote* SpawnRemote();
	void InitWidget(UObject* Widget, APlayerController* For, APawn* Pawn = nullptr);
	void Listen();
	// Every slot of the grid equals the slot of the subsystem (Type only compared when the slot is not empty: spec).
	void ExpectGridMirrorsInventory(const UInventoryGridWidget* Widget, const FString& What);
	void ExpectGridHasNoInventory(const UInventoryGridWidget* Widget, const FString& What);

END_DEFINE_SPEC(FInventoryUISpec)

bool FInventoryUISpec::RequireWorld()
{
	if (!bWorldReady)
	{
		AddError(TEXT("Test world or UBaseInventorySubsystem unavailable: harness problem, the assertions of this test did not run."));
	}
	return bWorldReady;
}

ADefaultPawn* FInventoryUISpec::SpawnPawn()
{
	FActorSpawnParameters Params;
	Params.Name = FName(*FString::Printf(TEXT("InventoryUIPawn_%d"), PawnCounter++));
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	return World->SpawnActor<ADefaultPawn>(ADefaultPawn::StaticClass(), FTransform(FVector(0.0, 0.0, 5000.0 + 500.0 * PawnCounter)), Params);
}

ATestUIPlayerController* FInventoryUISpec::SpawnController(const TArray<FUIWidgetEntry>& Entries)
{
	// Deferred spawn: the entries must be set before BeginPlay, which creates the widgets.
	ATestUIPlayerController* Spawned = World->SpawnActorDeferred<ATestUIPlayerController>(
		ATestUIPlayerController::StaticClass(), FTransform::Identity, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (Spawned == nullptr)
	{
		return nullptr;
	}
	Spawned->SetEntries(Entries);
	Spawned->FinishSpawning(FTransform::Identity);
	Controller = Spawned;
	return Spawned;
}

APlayerController* FInventoryUISpec::SpawnPlainController()
{
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	return World->SpawnActor<APlayerController>(APlayerController::StaticClass(), FTransform::Identity, Params);
}

UTestInventoryGridWidget* FInventoryUISpec::MakeGrid()
{
	UObject* Outer = (Controller != nullptr) ? static_cast<UObject*>(Controller) : static_cast<UObject*>(World);
	Grid.Reset(NewObject<UTestInventoryGridWidget>(Outer, UTestInventoryGridWidget::StaticClass(), NAME_None, RF_Transient));
	return Grid.Get();
}

UTestInventoryScreenWidget* FInventoryUISpec::MakeScreen()
{
	UObject* Outer = (Controller != nullptr) ? static_cast<UObject*>(Controller) : static_cast<UObject*>(World);
	Screen.Reset(NewObject<UTestInventoryScreenWidget>(Outer, UTestInventoryScreenWidget::StaticClass(), NAME_None, RF_Transient));
	return Screen.Get();
}

UServantTaskMenuWidget* FInventoryUISpec::MakeMenu()
{
	UObject* Outer = (Controller != nullptr) ? static_cast<UObject*>(Controller) : static_cast<UObject*>(World);
	// UServantTaskMenuWidget is UCLASS(Abstract): the flag is lifted only for this allocation (same as ServantTaskMenuWidgetSpec).
	FScopedAllowAbstractClassAllocation AllowAbstract;
	Menu.Reset(NewObject<UServantTaskMenuWidget>(Outer, UServantTaskMenuWidget::StaticClass(), NAME_None, RF_Transient));
	return Menu.Get();
}

AInventoryRemote* FInventoryUISpec::SpawnRemote()
{
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	return World->SpawnActor<AInventoryRemote>(AInventoryRemote::StaticClass(), FTransform::Identity, Params);
}

void FInventoryUISpec::InitWidget(UObject* Widget, APlayerController* For, APawn* Pawn)
{
	IPlayerUIWidget::Execute_InitializeForPlayer(Widget, For, Pawn);
}

void FInventoryUISpec::Listen()
{
	Listener.Reset(NewObject<UPlayerUITestListener>());
	Controller->OnUIOpenChanged.AddDynamic(Listener.Get(), &UPlayerUITestListener::HandleUIOpenChanged);
}

void FInventoryUISpec::ExpectGridMirrorsInventory(const UInventoryGridWidget* Widget, const FString& What)
{
	const TArray<FInventorySlot>& Slots = Inventory->GetSlots();
	TestEqual(*FString::Printf(TEXT("%s: GetSlotCount equals the inventory slot count"), *What), Widget->GetSlotCount(), Slots.Num());
	for (int32 Index = 0; Index < Slots.Num(); ++Index)
	{
		FInventorySlot Got;
		if (!TestTrue(*FString::Printf(TEXT("%s: GetSlotAt(%d) succeeds"), *What, Index), Widget->GetSlotAt(Index, Got)))
		{
			continue;
		}
		TestEqual(*FString::Printf(TEXT("%s: slot %d amount"), *What, Index), Got.Amount, Slots[Index].Amount);
		if (Slots[Index].Amount > 0)
		{
			TestTrue(*FString::Printf(TEXT("%s: slot %d type"), *What, Index), Got.Type == Slots[Index].Type);
		}
	}
}

void FInventoryUISpec::ExpectGridHasNoInventory(const UInventoryGridWidget* Widget, const FString& What)
{
	FInventorySlot Got;
	TestEqual(*FString::Printf(TEXT("%s: GetSlotCount is 0"), *What), Widget->GetSlotCount(), 0);
	TestNull(*FString::Printf(TEXT("%s: GetInventory is null"), *What), Widget->GetInventory());
	TestFalse(*FString::Printf(TEXT("%s: GetSlotAt(0) is false"), *What), Widget->GetSlotAt(0, Got));
	TestFalse(*FString::Printf(TEXT("%s: GetSlotAt(-1) is false"), *What), Widget->GetSlotAt(-1, Got));
}

void FInventoryUISpec::Define()
{
	using namespace InventoryUISpecPrivate;

	BeforeEach([this]()
	{
		Wrapper = MakeUnique<FTestWorldWrapper>();
		bWorldReady = Wrapper->CreateTestWorld(EWorldType::Game) && Wrapper->BeginPlayInTestWorld();
		World = Wrapper->GetTestWorld();
		Controller = nullptr;
		Inventory = nullptr;
		if (!bWorldReady)
		{
			TArray<FString> Messages;
			Wrapper->AppendErrorMessages(Messages);
			for (const FString& Message : Messages)
			{
				AddError(FString::Printf(TEXT("FTestWorldWrapper: %s"), *Message));
			}
			return;
		}
		Inventory = World->GetSubsystem<UBaseInventorySubsystem>();
		bWorldReady = Inventory != nullptr;
	});

	AfterEach([this]()
	{
		Grid.Reset();
		Screen.Reset();
		Menu.Reset();
		Listener.Reset();
		OffWorldController.Reset();
		Controller = nullptr;
		Inventory = nullptr;
		Wrapper.Reset();
		World = nullptr;
		bWorldReady = false;
		PawnCounter = 0;
	});

	Describe("Grid", [this]()
	{
		// Mutation: GetSlotAt reads slot Index+1 or Index-1 (off by one) -> a slot comparison is red; GetSlotCount returns a hard-coded value
		//           or a stale copy taken before the additions -> red; the grid keeps a snapshot taken at init and never re-reads -> second
		//           ExpectGridMirrorsInventory is red. The additions make the slots distinct (Wheat over two slots, then Wood), so a
		//           shifted index or a swapped Type/Amount cannot hide behind equal empty slots.
		It("Criterion 1: slot count and every slot mirror the shared inventory after init and after additions", [this]()
		{
			if (!RequireWorld()) { return; }
			if (!TestNotNull(TEXT("controller spawned"), SpawnController({}))) { return; }
			UTestInventoryGridWidget* Widget = MakeGrid();
			InitWidget(Widget, Controller);

			TestTrue(TEXT("GetInventory is the world's shared inventory"), Widget->GetInventory() == Inventory);
			TestEqual(TEXT("spec value: 27 slots (3 bars of 9)"), Widget->GetSlotCount(), 27);
			ExpectGridMirrorsInventory(Widget, TEXT("empty inventory"));

			TestTrue(TEXT("harness: Wheat 100 added"), Inventory->TryAddResource(EResourceType::Wheat, 100));
			TestTrue(TEXT("harness: Wood 5 added"), Inventory->TryAddResource(EResourceType::Wood, 5));
			int32 NonEmpty = 0;
			for (const FInventorySlot& Slot : Inventory->GetSlots())
			{
				NonEmpty += (Slot.Amount > 0) ? 1 : 0;
			}
			TestTrue(TEXT("harness: at least two distinct slots are filled"), NonEmpty >= 2);
			ExpectGridMirrorsInventory(Widget, TEXT("after additions"));
		});

		// Mutation: the grid hard-codes 27 instead of asking the inventory -> GetSlotCount is 27 on a 3-slot inventory -> red;
		//           the bound check uses <= GetSlotCount (or no upper bound) -> GetSlotAt(Count) true or out-of-range read -> red;
		//           no lower bound (index -1 reads slot -1 / wraps) -> GetSlotAt(-1) true -> red.
		It("Criterion 3: indices -1 and GetSlotCount are refused and the last valid index works (inventory of 3 slots)", [this]()
		{
			if (!RequireWorld()) { return; }
			if (!TestNotNull(TEXT("controller spawned"), SpawnController({}))) { return; }
			Inventory->Configure(3, 10, {});
			UTestInventoryGridWidget* Widget = MakeGrid();
			InitWidget(Widget, Controller);

			const int32 Count = Widget->GetSlotCount();
			TestEqual(TEXT("slot count follows the configured inventory (not a constant)"), Count, 3);
			FInventorySlot Got;
			TestFalse(TEXT("GetSlotAt(-1) is false"), Widget->GetSlotAt(-1, Got));
			TestFalse(TEXT("GetSlotAt(GetSlotCount) is false"), Widget->GetSlotAt(Count, Got));
			TestTrue(TEXT("GetSlotAt(0) is true"), Widget->GetSlotAt(0, Got));
			TestTrue(TEXT("GetSlotAt(GetSlotCount - 1) is true"), Widget->GetSlotAt(Count - 1, Got));
		});

		// Mutation: the refresh is not sent at init -> count 0 -> red; the handler is not bound to OnResourceChanged -> stays at 1 -> red;
		//           the grid sends one refresh per AddResources call instead of per OnResourceChanged (or coalesces them) -> 2 for the
		//           two-type addition is not respected -> red; the handler sends two events -> red.
		It("Criterion 2: one refresh at init then exactly one per OnResourceChanged", [this]()
		{
			if (!RequireWorld()) { return; }
			if (!TestNotNull(TEXT("controller spawned"), SpawnController({}))) { return; }
			UTestInventoryGridWidget* Widget = MakeGrid();
			TestEqual(TEXT("no refresh before init"), Widget->RefreshCount, 0);
			InitWidget(Widget, Controller);
			TestEqual(TEXT("one refresh at init"), Widget->RefreshCount, 1);

			TestTrue(TEXT("harness: Wheat 5 added"), Inventory->TryAddResource(EResourceType::Wheat, 5));
			TestEqual(TEXT("one OnResourceChanged -> one refresh"), Widget->RefreshCount, 2);

			// TryAddResources broadcasts once per type: two types, two refreshes.
			TMap<EResourceType, int32> TwoTypes;
			TwoTypes.Add(EResourceType::Wood, 3);
			TwoTypes.Add(EResourceType::Bone, 2);
			TestTrue(TEXT("harness: two types added"), Inventory->TryAddResources(TwoTypes));
			TestEqual(TEXT("two OnResourceChanged -> two refreshes"), Widget->RefreshCount, 4);
		});

		// Mutation: the grid also refreshes on an attempt (polling, or a refresh in a wrapper around the add) -> counter moves on a
		//           refusal -> red. (A non atomic addition in the inventory would NOT turn this test red: the grid mirrors the subsystem,
		//           whatever its state; that is the job of BaseInventorySpec.)
		It("Criterion 2: a refused addition on a full inventory triggers no refresh", [this]()
		{
			if (!RequireWorld()) { return; }
			if (!TestNotNull(TEXT("controller spawned"), SpawnController({}))) { return; }
			Inventory->Configure(2, 10, {});
			UTestInventoryGridWidget* Widget = MakeGrid();
			InitWidget(Widget, Controller);
			TestTrue(TEXT("harness: the two slots are filled with Wheat"), Inventory->TryAddResource(EResourceType::Wheat, 20));
			const int32 Baseline = Widget->RefreshCount;
			TestEqual(TEXT("the successful addition refreshed once"), Baseline, 2);

			TestFalse(TEXT("harness: another type is refused (no free slot)"), Inventory->TryAddResource(EResourceType::Wood, 1));
			TestFalse(TEXT("harness: same type is refused (stacks full)"), Inventory->TryAddResource(EResourceType::Wheat, 1));
			TMap<EResourceType, int32> Entries;
			Entries.Add(EResourceType::Wood, 1);
			Entries.Add(EResourceType::Bone, 1);
			TestFalse(TEXT("harness: multi-type addition is refused as a whole"), Inventory->TryAddResources(Entries));
			TestEqual(TEXT("no refresh on any refusal"), Widget->RefreshCount, Baseline);
			ExpectGridMirrorsInventory(Widget, TEXT("after refusals"));
		});

		// Mutation: GetSlotAt returns false (or the last non-empty content) for a slot whose Amount fell to 0 -> red;
		//           the grid ignores OnResourceChanged of a removal (only subscribes to additions) -> refresh counter stays -> red.
		It("Edge case: a slot freed by a spend is still reported by GetSlotAt with Amount 0 and refreshes once", [this]()
		{
			if (!RequireWorld()) { return; }
			if (!TestNotNull(TEXT("controller spawned"), SpawnController({}))) { return; }
			Inventory->Configure(3, 10, {});
			UTestInventoryGridWidget* Widget = MakeGrid();
			InitWidget(Widget, Controller);
			TestTrue(TEXT("harness: Wheat 12 added (two slots)"), Inventory->TryAddResource(EResourceType::Wheat, 12));
			FInventorySlot Got;
			TestTrue(TEXT("slot 0 filled"), Widget->GetSlotAt(0, Got) && Got.Amount > 0);

			const int32 Baseline = Widget->RefreshCount;
			TestTrue(TEXT("harness: all the Wheat is spent"), Inventory->TrySpendResource(EResourceType::Wheat, 12));
			TestEqual(TEXT("the spend refreshed once"), Widget->RefreshCount, Baseline + 1);
			for (int32 Index = 0; Index < Widget->GetSlotCount(); ++Index)
			{
				TestTrue(*FString::Printf(TEXT("GetSlotAt(%d) still succeeds"), Index), Widget->GetSlotAt(Index, Got));
				TestEqual(*FString::Printf(TEXT("slot %d is empty (Amount 0)"), Index), Got.Amount, 0);
			}
		});

		// Mutation: InitializeForPlayer with Pawn = nullptr unbinds the grid and does not rebind (or returns early) -> delta 0 -> red;
		//           InitializeForPlayer binds a second handler (a lambda or a distinct UFUNCTION, not AddUniqueDynamic) -> delta 2 -> red.
		//           Not detected here: forgetting to unbind the previous inventory (same inventory both times, so AddUniqueDynamic hides
		//           it); that one is covered by the re-initialisation test below.
		It("Criterion 2: two successive InitializeForPlayer (the second with Pawn nullptr) do not double the refreshes", [this]()
		{
			if (!RequireWorld()) { return; }
			if (!TestNotNull(TEXT("controller spawned"), SpawnController({}))) { return; }
			ADefaultPawn* Pawn = SpawnPawn();
			if (!TestNotNull(TEXT("pawn spawned"), Pawn)) { return; }
			UTestInventoryGridWidget* Widget = MakeGrid();
			InitWidget(Widget, Controller, Pawn);
			InitWidget(Widget, Controller, nullptr);
			TestTrue(TEXT("at least the first init refreshed"), Widget->RefreshCount >= 1);

			const int32 Baseline = Widget->RefreshCount;
			TestTrue(TEXT("harness: Stone 1 added"), Inventory->TryAddResource(EResourceType::Stone, 1));
			TestEqual(TEXT("exactly one refresh for one OnResourceChanged"), Widget->RefreshCount, Baseline + 1);
		});

		// Mutation: the grid is bound to the pawn (rebinds or unbinds at OnPossess / OnUnPossess) instead of the controller's inventory -> delta 0 or 2 -> red;
		//           OnPossess re-init adds a second binding -> delta >= 2 -> red. This is the real production sequence: the
		//           controller itself creates the widget and calls InitializeForPlayer at creation, at OnPossess and at OnUnPossess.
		It("Edge case: pawn replaced then released by the controller keeps the grid linked with one refresh per addition", [this]()
		{
			if (!RequireWorld()) { return; }
			if (!TestNotNull(TEXT("controller spawned"), SpawnController({ MakeEntry(GridEntryId, UTestInventoryGridWidget::StaticClass()) }))) { return; }
			UTestInventoryGridWidget* Widget = Cast<UTestInventoryGridWidget>(Controller->GetUIWidget(GridEntryId));
			if (!TestNotNull(TEXT("grid created by the controller"), Widget)) { return; }
			TestTrue(TEXT("the controller initialised the grid at creation"), Widget->RefreshCount >= 1);

			ADefaultPawn* PawnA = SpawnPawn();
			ADefaultPawn* PawnB = SpawnPawn();
			if (!TestTrue(TEXT("pawns spawned"), PawnA != nullptr && PawnB != nullptr)) { return; }
			Controller->Possess(PawnA);
			Controller->Possess(PawnB);
			TestTrue(TEXT("harness: the second pawn is possessed"), Controller->GetPawn() == PawnB);
			Controller->UnPossess();
			TestTrue(TEXT("harness: no pawn anymore"), Controller->GetPawn() == nullptr);

			const int32 Baseline = Widget->RefreshCount;
			TestTrue(TEXT("harness: Seed 3 added"), Inventory->TryAddResource(EResourceType::Seed, 3));
			TestEqual(TEXT("exactly one refresh after two possessions and an unpossess"), Widget->RefreshCount, Baseline + 1);
			ExpectGridMirrorsInventory(Widget, TEXT("after possession changes"));
		});

		// Mutation: the grid falls back to
		//           the first inventory it finds in the world (GetSubsystem on its own world) -> GetInventory not null -> red;
		//           the empty-inventory refresh is not sent (decision of the orchestrator: the BP must empty its cells) -> red.
		It("Criterion 3: a controller of another type gives no inventory (count 0 and refresh sent so the BP empties its cells)", [this]()
		{
			if (!RequireWorld()) { return; }
			APlayerController* Plain = SpawnPlainController();
			if (!TestNotNull(TEXT("plain controller spawned"), Plain)) { return; }
			UTestInventoryGridWidget* Widget = MakeGrid();
			TestTrue(TEXT("harness: the world does have an inventory the grid must not find by itself"), Inventory != nullptr);
			InitWidget(Widget, Plain);

			ExpectGridHasNoInventory(Widget, TEXT("plain APlayerController"));
			TestEqual(TEXT("one refresh at init even without inventory"), Widget->RefreshCount, 1);
		});

		// Mutation: GetBaseInventory result not null-checked -> crash -> red; the grid falls back on its own world's subsystem -> not 0 -> red.
		It("Criterion 3: a project controller outside any world gives no inventory and does not crash", [this]()
		{
			if (!RequireWorld()) { return; }
			OffWorldController.Reset(NewObject<ATestUIPlayerController>(GetTransientPackage(), ATestUIPlayerController::StaticClass(), NAME_None, RF_Transient));
			if (!TestNotNull(TEXT("off-world controller created"), OffWorldController.Get())) { return; }
			TestNull(TEXT("harness: GetBaseInventory is null outside a world"), OffWorldController->GetBaseInventory());
			UTestInventoryGridWidget* Widget = MakeGrid();
			InitWidget(Widget, OffWorldController.Get());

			ExpectGridHasNoInventory(Widget, TEXT("controller outside a world"));
		});

		// Mutation: the second init forgets to unbind the previous inventory -> the add refreshes the (now inventory-less) grid -> red;
		//           the grid keeps the old inventory pointer -> GetSlotCount stays 27 -> red.
		It("Criterion 3: re-initialised with a controller without inventory the grid empties and stops listening", [this]()
		{
			if (!RequireWorld()) { return; }
			if (!TestNotNull(TEXT("controller spawned"), SpawnController({}))) { return; }
			APlayerController* Plain = SpawnPlainController();
			if (!TestNotNull(TEXT("plain controller spawned"), Plain)) { return; }
			UTestInventoryGridWidget* Widget = MakeGrid();
			InitWidget(Widget, Controller);
			TestEqual(TEXT("harness: linked first"), Widget->GetSlotCount(), Inventory->GetSlotCount());

			InitWidget(Widget, Plain);
			ExpectGridHasNoInventory(Widget, TEXT("after re-init without inventory"));
			const int32 Baseline = Widget->RefreshCount;
			TestTrue(TEXT("harness: Wheat 1 added"), Inventory->TryAddResource(EResourceType::Wheat, 1));
			TestEqual(TEXT("the unlinked grid receives nothing"), Widget->RefreshCount, Baseline);
		});

		// Mutation: NativeDestruct does not unbind -> the add after destruct refreshes -> red;
		//           NativeConstruct does not rebind after a destruct -> no refresh after reconstruction -> red;
		//           NativeConstruct binds a second time on top of InitializeForPlayer (production order: init, then added to screen)
		//           -> the first delta is 2 -> red.
		It("Criterion 4: a destroyed grid receives no event and a rebuilt grid links again", [this]()
		{
			if (!RequireWorld()) { return; }
			if (!TestNotNull(TEXT("controller spawned"), SpawnController({}))) { return; }
			UTestInventoryGridWidget* Widget = MakeGrid();
			InitWidget(Widget, Controller);
			Widget->CallNativeConstruct();

			int32 Baseline = Widget->RefreshCount;
			TestTrue(TEXT("harness: Wheat 1 added"), Inventory->TryAddResource(EResourceType::Wheat, 1));
			TestEqual(TEXT("init then construct (production order): one refresh per addition"), Widget->RefreshCount, Baseline + 1);

			Widget->CallNativeDestruct();
			Baseline = Widget->RefreshCount;
			TestTrue(TEXT("harness: Wheat 1 added again"), Inventory->TryAddResource(EResourceType::Wheat, 1));
			TestEqual(TEXT("destroyed grid: no refresh"), Widget->RefreshCount, Baseline);

			Widget->CallNativeConstruct();
			Baseline = Widget->RefreshCount;
			TestTrue(TEXT("harness: Wood 1 added"), Inventory->TryAddResource(EResourceType::Wood, 1));
			TestEqual(TEXT("rebuilt grid: linked again, one refresh"), Widget->RefreshCount, Baseline + 1);
			ExpectGridMirrorsInventory(Widget, TEXT("rebuilt grid"));
		});
	});

	Describe("Screen", [this]()
	{
		// Mutation: the default tab is Servants (or the enum is reordered and the member default not set) -> red.
		It("Criterion 5: the screen starts on the Inventory tab without emitting an event", [this]()
		{
			if (!RequireWorld()) { return; }
			UTestInventoryScreenWidget* Widget = MakeScreen();
			TestTrue(TEXT("starts on Inventory"), Widget->GetSelectedTab() == EInventoryTab::Inventory);
			TestEqual(TEXT("no OnTabChanged at creation"), Widget->TabChanges.Num(), 0);
		});

		// Mutation: SelectTab emits even when the tab does not change (no early-out) -> the second call adds an event -> red;
		//           SelectTab emits before storing the tab, or never stores it -> GetSelectedTab wrong -> red;
		//           the event carries the previous tab instead of the new one -> red.
		It("Criterion 5: SelectTab emits OnTabChanged once per real change and nothing for an identical call", [this]()
		{
			if (!RequireWorld()) { return; }
			UTestInventoryScreenWidget* Widget = MakeScreen();

			Widget->SelectTab(EInventoryTab::Inventory);
			TestEqual(TEXT("selecting the current tab emits nothing"), Widget->TabChanges.Num(), 0);

			Widget->SelectTab(EInventoryTab::Servants);
			TestTrue(TEXT("tab is Servants"), Widget->GetSelectedTab() == EInventoryTab::Servants);
			TestEqual(TEXT("one event"), Widget->TabChanges.Num(), 1);
			TestTrue(TEXT("the event carries Servants"), Widget->TabChanges.Num() == 1 && Widget->TabChanges[0] == EInventoryTab::Servants);

			Widget->SelectTab(EInventoryTab::Servants);
			TestEqual(TEXT("identical second call emits nothing"), Widget->TabChanges.Num(), 1);

			Widget->SelectTab(EInventoryTab::Inventory);
			TestTrue(TEXT("back on Inventory"), Widget->GetSelectedTab() == EInventoryTab::Inventory);
			TestEqual(TEXT("one more event for the way back"), Widget->TabChanges.Num(), 2);
			TestTrue(TEXT("the event carries Inventory"), Widget->TabChanges.Num() == 2 && Widget->TabChanges[1] == EInventoryTab::Inventory);
		});

		// Mutation: InitializeForPlayer (called again at every OnPossess) or a visibility change resets the tab to Inventory -> red;
		//           the screen emits OnTabChanged again when reopened -> event count 2 -> red.
		It("Spec: the selected tab is kept between two openings and across a possession", [this]()
		{
			if (!RequireWorld()) { return; }
			if (!TestNotNull(TEXT("controller spawned"), SpawnController({ MakeEntry(ScreenInventory, UTestInventoryScreenWidget::StaticClass(), true) }))) { return; }
			UTestInventoryScreenWidget* Widget = Cast<UTestInventoryScreenWidget>(Controller->GetUIWidget(ScreenInventory));
			if (!TestNotNull(TEXT("screen created by the controller"), Widget)) { return; }

			TestTrue(TEXT("opened"), Controller->OpenUI(ScreenInventory));
			Widget->SelectTab(EInventoryTab::Servants);
			TestTrue(TEXT("closed"), Controller->CloseUI(ScreenInventory));
			ADefaultPawn* Pawn = SpawnPawn();
			if (!TestNotNull(TEXT("pawn spawned"), Pawn)) { return; }
			Controller->Possess(Pawn);
			TestTrue(TEXT("reopened"), Controller->OpenUI(ScreenInventory));

			TestTrue(TEXT("still on Servants"), Widget->GetSelectedTab() == EInventoryTab::Servants);
			TestEqual(TEXT("no extra OnTabChanged from closing, possessing or reopening"), Widget->TabChanges.Num(), 1);
		});

		// Mutation: the screen forwards InitializeForPlayer to only one tab, or to none (the controller only calls the root widget) -> red;
		//           it forwards with nullptr instead of the received controller -> the grid has no inventory -> red;
		//           it looks the servant registry up itself without forwarding -> the Menu check can still pass, but the Grid check is red.
		It("Criterion 6: InitializeForPlayer of the screen reaches the grid and the servant menu", [this]()
		{
			if (!RequireWorld()) { return; }
			if (!TestNotNull(TEXT("controller spawned"), SpawnController({}))) { return; }
			ADefaultPawn* Pawn = SpawnPawn();
			if (!TestNotNull(TEXT("pawn spawned"), Pawn)) { return; }
			UTestInventoryScreenWidget* Widget = MakeScreen();
			UTestInventoryGridWidget* TabGrid = MakeGrid();
			UServantTaskMenuWidget* TabMenu = MakeMenu();
			if (!TestTrue(TEXT("harness: InventoryTab exists and is assigned"), SetObjectProperty(Widget, TEXT("InventoryTab"), TabGrid))) { return; }
			if (!TestTrue(TEXT("harness: ServantsTab exists and is assigned"), SetObjectProperty(Widget, TEXT("ServantsTab"), TabMenu))) { return; }
			TestNull(TEXT("precondition: the grid has no inventory yet"), TabGrid->GetInventory());
			TestNull(TEXT("precondition: the menu has no registry yet"), TabMenu->GetServantSubsystem());

			InitWidget(Widget, Controller, Pawn);

			TestTrue(TEXT("grid received the inventory"), TabGrid->GetInventory() == Inventory);
			TestEqual(TEXT("grid shows the slots"), TabGrid->GetSlotCount(), Inventory->GetSlotCount());
			TestTrue(TEXT("grid refreshed"), TabGrid->RefreshCount >= 1);
			UServantSubsystem* Registry = World->GetSubsystem<UServantSubsystem>();
			TestNotNull(TEXT("harness: the world has a servant registry"), Registry);
			TestNotNull(TEXT("the servant menu received a registry"), TabMenu->GetServantSubsystem());
			TestTrue(TEXT("it is the world's registry"), TabMenu->GetServantSubsystem() == Registry);
		});

		// Mutation: the forwarding dereferences a tab without a null check -> crash on the first, second or third scenario -> red.
		It("Criterion 6: a screen with a missing optional tab still initialises the other one and does not crash", [this]()
		{
			if (!RequireWorld()) { return; }
			if (!TestNotNull(TEXT("controller spawned"), SpawnController({}))) { return; }

			UTestInventoryScreenWidget* GridOnly = MakeScreen();
			UTestInventoryGridWidget* TabGrid = MakeGrid();
			if (!TestTrue(TEXT("harness: InventoryTab assigned"), SetObjectProperty(GridOnly, TEXT("InventoryTab"), TabGrid))) { return; }
			InitWidget(GridOnly, Controller);
			TestTrue(TEXT("grid-only screen: the grid is initialised"), TabGrid->GetInventory() == Inventory);

			UTestInventoryScreenWidget* MenuOnly = MakeScreen();
			UServantTaskMenuWidget* TabMenu = MakeMenu();
			if (!TestTrue(TEXT("harness: ServantsTab assigned"), SetObjectProperty(MenuOnly, TEXT("ServantsTab"), TabMenu))) { return; }
			InitWidget(MenuOnly, Controller);
			TestNotNull(TEXT("menu-only screen: the menu is initialised"), TabMenu->GetServantSubsystem());

			UTestInventoryScreenWidget* Bare = MakeScreen();
			InitWidget(Bare, Controller);
			TestTrue(TEXT("a screen without any tab still reports its tab"), Bare->GetSelectedTab() == EInventoryTab::Inventory);
		});
	});

	Describe("Remote", [this]()
	{
		// Mutation: the class also implements IDestructible (soldiers would target it), IGrabbable (the player could throw it), or
		//           gets a UHealthComponent -> the matching assertion is red; the interface IInteractable is dropped -> red.
		It("Criterion 8: the remote is interactable only (no Destructible no Grabbable no health)", [this]()
		{
			if (!RequireWorld()) { return; }
			AInventoryRemote* Remote = SpawnRemote();
			if (!TestNotNull(TEXT("remote spawned"), Remote)) { return; }

			TestTrue(TEXT("implements IInteractable"), Remote->Implements<UInteractable>());
			TestFalse(TEXT("does not implement IDestructible"), Remote->Implements<UDestructible>());
			TestFalse(TEXT("does not implement IGrabbable"), Remote->Implements<UGrabbable>());
			TestNull(TEXT("has no UHealthComponent"), Remote->FindComponentByClass<UHealthComponent>());
		});

		// Mutation: the mesh is attached under a separate scene root -> GetRootComponent is not the mesh -> red;
		//           collision profile left to the StaticMeshComponent default, or object type / collision enabled changed -> the interaction
		//           trace could not see it -> red; ScreenId default changed or not exposed -> red.
		//           The profile NAME is not compared: PhysicsInteractable is a redirect to PhysicsGrabbable in DefaultEngine.ini, the engine
		//           stores the new name. The object type (Interactable channel) and Query and Physics are what the trace needs.
		It("Criterion 8: the root is the mesh with the Interactable object type and the default ScreenId is Inventory", [this]()
		{
			if (!RequireWorld()) { return; }
			AInventoryRemote* Remote = SpawnRemote();
			if (!TestNotNull(TEXT("remote spawned"), Remote)) { return; }

			UObject* MeshProperty = GetObjectProperty(Remote, TEXT("Mesh"));
			if (!TestNotNull(TEXT("spec API: property Mesh exists and is set"), MeshProperty)) { return; }
			TestTrue(TEXT("GetRootComponent is the Mesh"), Remote->GetRootComponent() == MeshProperty);
			const UStaticMeshComponent* RootMesh = Cast<UStaticMeshComponent>(Remote->GetRootComponent());
			if (!TestNotNull(TEXT("the root is a UStaticMeshComponent"), RootMesh)) { return; }
			TestTrue(TEXT("object type is the Interactable channel (seen by the interaction trace)"), RootMesh->GetCollisionObjectType() == COLLISION_INTERACTABLE);
			TestTrue(TEXT("collision is Query and Physics"), RootMesh->GetCollisionEnabled() == ECollisionEnabled::QueryAndPhysics);
			TestTrue(TEXT("default ScreenId is Inventory"), GetNameProperty(Remote, TEXT("ScreenId")) == ScreenInventory);
		});

		// Mutation: OnInteract calls ToggleUI instead of OpenUI -> the second call closes the screen -> red;
		//           OnInteract does not open the screen at all, or opens it without going through the controller (no OnUIOpenChanged,
		//           no modal call) -> red; the second call re-opens twice (extra event or modal call) -> red.
		It("Criterion 7: OnInteract with a player pawn opens the screen and a second OnInteract keeps it open", [this]()
		{
			if (!RequireWorld()) { return; }
			if (!TestNotNull(TEXT("controller spawned"), SpawnController({ MakeEntry(ScreenInventory, UTestPlayerUIWidget::StaticClass(), true) }))) { return; }
			ADefaultPawn* Pawn = SpawnPawn();
			if (!TestNotNull(TEXT("pawn spawned"), Pawn)) { return; }
			Controller->Possess(Pawn);
			if (!TestTrue(TEXT("harness: the pawn is controlled by the project controller"), Pawn->GetController() == Controller)) { return; }
			AInventoryRemote* Remote = SpawnRemote();
			if (!TestNotNull(TEXT("remote spawned"), Remote)) { return; }
			Listen();
			TestFalse(TEXT("precondition: closed at start"), Controller->IsUIOpen(ScreenInventory));
			const int32 ModalBefore = Controller->ModalCalls.Num();

			IInteractable::Execute_OnInteract(Remote, Pawn);
			TestTrue(TEXT("the screen is open"), Controller->IsUIOpen(ScreenInventory));
			TestEqual(TEXT("one OnUIOpenChanged"), Listener->Num(), 1);
			TestTrue(TEXT("it is (Inventory true)"), Listener->Num() == 1 && Listener->Ids[0] == ScreenInventory && Listener->States[0]);
			TestEqual(TEXT("one modal change (pause requested)"), Controller->ModalCalls.Num(), ModalBefore + 1);

			IInteractable::Execute_OnInteract(Remote, Pawn);
			TestTrue(TEXT("a second interaction leaves it open"), Controller->IsUIOpen(ScreenInventory));
			TestEqual(TEXT("no second OnUIOpenChanged"), Listener->Num(), 1);
			TestEqual(TEXT("no second modal change"), Controller->ModalCalls.Num(), ModalBefore + 1);
		});

		// Mutation: the remote opens the hard-coded "Inventory" instead of reading ScreenId -> OtherScreen stays closed -> red.
		It("Criterion 7: OnInteract opens the screen named by ScreenId", [this]()
		{
			if (!RequireWorld()) { return; }
			if (!TestNotNull(TEXT("controller spawned"), SpawnController({ MakeEntry(ScreenInventory, UTestPlayerUIWidget::StaticClass()), MakeEntry(ScreenOther, UTestPlayerUIWidget::StaticClass()) }))) { return; }
			ADefaultPawn* Pawn = SpawnPawn();
			if (!TestNotNull(TEXT("pawn spawned"), Pawn)) { return; }
			Controller->Possess(Pawn);
			AInventoryRemote* Remote = SpawnRemote();
			if (!TestNotNull(TEXT("remote spawned"), Remote)) { return; }
			if (!TestTrue(TEXT("harness: ScreenId is settable"), SetNameProperty(Remote, TEXT("ScreenId"), ScreenOther))) { return; }

			IInteractable::Execute_OnInteract(Remote, Pawn);
			TestTrue(TEXT("the configured screen is open"), Controller->IsUIOpen(ScreenOther));
			TestFalse(TEXT("the default screen is not"), Controller->IsUIOpen(ScreenInventory));
		});

		// Mutation: nullptr is dereferenced -> crash -> red; the remote takes the first player controller of the world instead of the
		//           one of the interacting pawn -> the unpossessed pawn and the foreign actor open the screen -> red (only if the test world
		//           registers the spawned controller as a player controller; otherwise this part cannot fail); the remote opens the screen
		//           for a pawn whose controller is not the project controller (cast result not checked) -> red.
		It("Criterion 7: OnInteract with nullptr or an actor without a project player controller opens nothing", [this]()
		{
			if (!RequireWorld()) { return; }
			if (!TestNotNull(TEXT("controller spawned"), SpawnController({ MakeEntry(ScreenInventory, UTestPlayerUIWidget::StaticClass()) }))) { return; }
			AInventoryRemote* Remote = SpawnRemote();
			ADefaultPawn* Unpossessed = SpawnPawn();
			ADefaultPawn* PlainControlled = SpawnPawn();
			APlayerController* Plain = SpawnPlainController();
			AActor* NotAPawn = World->SpawnActor<AActor>();
			if (!TestTrue(TEXT("actors spawned"), Remote != nullptr && Unpossessed != nullptr && PlainControlled != nullptr && Plain != nullptr && NotAPawn != nullptr)) { return; }
			Plain->Possess(PlainControlled);
			TestTrue(TEXT("harness: the second pawn has a controller of another type"), Cast<ASpooky_SporesPlayerController>(PlainControlled->GetController()) == nullptr && PlainControlled->GetController() != nullptr);
			TestTrue(TEXT("harness: the first pawn has no controller"), Unpossessed->GetController() == nullptr);
			Listen();

			IInteractable::Execute_OnInteract(Remote, nullptr);
			IInteractable::Execute_OnInteract(Remote, NotAPawn);
			IInteractable::Execute_OnInteract(Remote, Unpossessed);
			IInteractable::Execute_OnInteract(Remote, PlainControlled);

			TestFalse(TEXT("nothing opened"), Controller->IsUIOpen(ScreenInventory));
			TestEqual(TEXT("no OnUIOpenChanged"), Listener->Num(), 0);
			TestEqual(TEXT("no modal change"), Controller->ModalCalls.Num(), 0);
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
