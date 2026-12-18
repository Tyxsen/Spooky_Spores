// Automation Spec for the hotbar UI, part 8b (docs/specs/item-8-hotbar-drag-drop.md, removed at merge): UItemSlotWidget (drag and drop onto a
// cell), UItemDragDropOperation, UHotbarWidget (refresh on every signal), and the HotbarRow of UInventoryScreenWidget. Criterion 10.
// Written from the spec only (criteria, edge cases, "API exposee") plus the public headers of the new widgets for signatures and visibility.
// Never from the implementation.
//
// World: FTestWorldWrapper Game world with BeginPlay done. The cells find the bar through GetOwningPlayer() then GetHotbar() (note of the
// developer): the test cell (Tests/HotbarUITestHelpers.h) reports the ATestUIPlayerController it is given as its owner, since a test world has no
// LocalPlayer. The effects are read on the containers themselves (UHotbarSubsystem / UBaseInventorySubsystem), never on a private detail.
// OnHotbarRefreshRequested is a BlueprintImplementableEvent: it is observed by intercepting ProcessEvent in UTestHotbarWidget.
// Every test lists its mutation: the change of behaviour that must turn it red.
//
// Assumptions that the spec does not state (also listed in the report):
//   - a drop of an item operation answers true even when the transfer is refused (header of UItemSlotWidget::NativeOnDrop), any other
//     operation answers false;
//   - the widget does or does not refresh at InitializeForPlayer: not judged (the tests count from a baseline taken after the init);
//   - a drop on a cell without owning player, or whose owner is not a Spooky controller, changes nothing: its return value is not judged.
//
// Not automated (PIE): the real mouse (left button starts a drag, the other buttons do not: it needs a live Slate widget, DetectDrag returns
// nothing without one), the drag visual, closing the screen with Tab during a drag, the highlight of the active cell drawn by WBP_Hotbar, the
// HUD / screen layout. The existing Specs of the servants menu and of the inventory screen need no change (see the report).

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/HotbarUITestHelpers.h"
#include "Tests/HotbarTestHelpers.h"
#include "Tests/HotbarTestListener.h"
#include "Tests/InventoryTestListener.h"
#include "Tests/InventoryUITestHelpers.h"
#include "Tests/PlayerUITestHelpers.h"
#include "Core/Controller/Spooky_SporesPlayerController.h"
#include "Inventory/BaseInventorySubsystem.h"
#include "Inventory/HotbarSubsystem.h"
#include "Resources/ResourceTypes.h"
#include "UI/HotbarWidget.h"
#include "UI/InventoryScreenWidget.h"
#include "UI/ItemDragDropOperation.h"
#include "UI/ItemSlotWidget.h"
#include "UI/PlayerUIWidget.h"
#include "Blueprint/DragDropOperation.h"
#include "GameFramework/PlayerController.h"
#include "Engine/World.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"
#include "Tests/AutomationCommon.h"

namespace HotbarUISpecPrivate
{
	// Both containers at once: a drop is checked against the WHOLE expected state (a stray change anywhere turns it red).
	struct FUIState
	{
		TArray<FInventorySlot> Inv;
		TArray<FHotbarSlot> Bar;
	};

	FString TypeName(EResourceType Type)
	{
		return StaticEnum<EResourceType>()->GetNameStringByValue(static_cast<int64>(Type));
	}

	FString SlotText(const FInventorySlot& Slot)
	{
		return Slot.Amount > 0 ? FString::Printf(TEXT("%s x%d"), *TypeName(Slot.Type), Slot.Amount) : FString(TEXT("empty"));
	}

	FString SlotText(const FHotbarSlot& Slot)
	{
		switch (Slot.Kind)
		{
		case EHotbarItemKind::Resource: return FString::Printf(TEXT("%s x%d"), *TypeName(Slot.Type), Slot.Amount);
		case EHotbarItemKind::Remote: return FString(TEXT("Remote"));
		case EHotbarItemKind::Staff: return FString(TEXT("Staff"));
		default: return FString(TEXT("empty"));
		}
	}

	bool SameInv(const FInventorySlot& A, const FInventorySlot& B)
	{
		return A.Amount == B.Amount && (A.Amount == 0 || A.Type == B.Type);
	}

	bool SameBar(const FHotbarSlot& A, const FHotbarSlot& B)
	{
		return A.Kind == B.Kind && (A.Kind != EHotbarItemKind::Resource || (A.Type == B.Type && A.Amount == B.Amount));
	}

	// Amount <= 0 empties the slot.
	void SetInv(FUIState& State, int32 Index, EResourceType Type, int32 Amount)
	{
		FInventorySlot Slot;
		Slot.Type = Type;
		Slot.Amount = FMath::Max(Amount, 0);
		State.Inv[Index] = Slot;
	}

	void SetBar(FUIState& State, int32 Index, EResourceType Type, int32 Amount)
	{
		FHotbarSlot Slot;
		if (Amount > 0)
		{
			Slot.Kind = EHotbarItemKind::Resource;
			Slot.Type = Type;
			Slot.Amount = Amount;
		}
		State.Bar[Index] = Slot;
	}
}

BEGIN_DEFINE_SPEC(FHotbarUISpec, "SpookySpores.Inventory.HotbarUI",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

	TUniquePtr<FTestWorldWrapper> Wrapper;
	UWorld* World = nullptr;
	bool bWorldReady = false;
	UBaseInventorySubsystem* Inventory = nullptr;
	UHotbarSubsystem* Hotbar = nullptr;
	ATestUIPlayerController* Controller = nullptr;
	TStrongObjectPtr<UHotbarTestListener> BarListener;
	TStrongObjectPtr<UInventoryTestListener> InvListener;
	// Everything created by a test is kept alive until AfterEach (widgets and operations are plain UObjects without outer owner).
	TArray<TStrongObjectPtr<UObject>> Keep;

	bool RequireWorld();
	// Finds the subsystems, configures a small inventory (EMPTIED) and listens to both containers.
	bool UseWorld(int32 SlotCount, int32 DefaultStackMax);
	bool SpawnController();
	APlayerController* SpawnPlainController();
	UTestHotbarWidget* MakeRow();
	UTestItemSlotWidget* MakeCell(EItemContainer Container, int32 Index, APlayerController* Owner);
	UItemDragDropOperation* MakeOperation(EItemContainer Container, int32 Index);
	void InitWidget(UObject* Widget, APlayerController* For);
	void ClearHeard();

	HotbarUISpecPrivate::FUIState CaptureState() const;
	void ExpectState(const FString& What, const HotbarUISpecPrivate::FUIState& Expected);
	void ExpectNothingHeard(const FString& What);
	// Drops the operation (From) on a fresh cell (To) of the controller: the drop is handled, then the whole state is the expected one.
	void ExpectDrop(const FString& What, EItemContainer From, int32 FromIndex, EItemContainer To, int32 ToIndex, const HotbarUISpecPrivate::FUIState& Expected);

END_DEFINE_SPEC(FHotbarUISpec)

bool FHotbarUISpec::RequireWorld()
{
	if (!bWorldReady)
	{
		AddError(TEXT("Test world unavailable: harness problem, the assertions of this test did not run."));
	}
	return bWorldReady;
}

bool FHotbarUISpec::UseWorld(int32 SlotCount, int32 DefaultStackMax)
{
	Inventory = World != nullptr ? World->GetSubsystem<UBaseInventorySubsystem>() : nullptr;
	Hotbar = World != nullptr ? World->GetSubsystem<UHotbarSubsystem>() : nullptr;
	if (!TestNotNull(TEXT("harness: the world has a UBaseInventorySubsystem"), Inventory) || !TestNotNull(TEXT("harness: the world has a UHotbarSubsystem"), Hotbar))
	{
		return false;
	}
	Inventory->Configure(SlotCount, DefaultStackMax, TMap<EResourceType, int32>());
	InvListener->Watched = Inventory;
	Inventory->OnResourceChanged.AddDynamic(InvListener.Get(), &UInventoryTestListener::HandleChanged);
	Hotbar->OnHotbarChanged.AddDynamic(BarListener.Get(), &UHotbarTestListener::HandleSlotChanged);
	ClearHeard();
	return true;
}

bool FHotbarUISpec::SpawnController()
{
	// Deferred spawn, as in the other UI specs: the entries must be set before BeginPlay (none here: the widgets are made by the tests).
	Controller = World->SpawnActorDeferred<ATestUIPlayerController>(ATestUIPlayerController::StaticClass(), FTransform::Identity, nullptr, nullptr,
	                                                                ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!TestNotNull(TEXT("harness: controller spawned"), Controller))
	{
		return false;
	}
	Controller->SetEntries(TArray<FUIWidgetEntry>());
	Controller->FinishSpawning(FTransform::Identity);
	return TestTrue(TEXT("harness: GetHotbar() of the controller is the world's hotbar"), Controller->GetHotbar() == Hotbar);
}

APlayerController* FHotbarUISpec::SpawnPlainController()
{
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	return World->SpawnActor<APlayerController>(APlayerController::StaticClass(), FTransform::Identity, Params);
}

UTestHotbarWidget* FHotbarUISpec::MakeRow()
{
	UObject* Outer = Controller != nullptr ? static_cast<UObject*>(Controller) : static_cast<UObject*>(World);
	UTestHotbarWidget* Row = NewObject<UTestHotbarWidget>(Outer, UTestHotbarWidget::StaticClass(), NAME_None, RF_Transient);
	Keep.Add(TStrongObjectPtr<UObject>(Row));
	return Row;
}

UTestItemSlotWidget* FHotbarUISpec::MakeCell(EItemContainer Container, int32 Index, APlayerController* Owner)
{
	UTestItemSlotWidget* Cell = NewObject<UTestItemSlotWidget>(World, UTestItemSlotWidget::StaticClass(), NAME_None, RF_Transient);
	Cell->Container = Container;
	Cell->Index = Index;
	Cell->TestOwner = Owner;
	Keep.Add(TStrongObjectPtr<UObject>(Cell));
	return Cell;
}

UItemDragDropOperation* FHotbarUISpec::MakeOperation(EItemContainer Container, int32 Index)
{
	UItemDragDropOperation* Operation = NewObject<UItemDragDropOperation>(GetTransientPackage());
	Operation->Container = Container;
	Operation->Index = Index;
	Keep.Add(TStrongObjectPtr<UObject>(Operation));
	return Operation;
}

void FHotbarUISpec::InitWidget(UObject* Widget, APlayerController* For)
{
	IPlayerUIWidget::Execute_InitializeForPlayer(Widget, For, nullptr);
}

void FHotbarUISpec::ClearHeard()
{
	InvListener->Changes.Reset();
	BarListener->Reset();
}

HotbarUISpecPrivate::FUIState FHotbarUISpec::CaptureState() const
{
	HotbarUISpecPrivate::FUIState State;
	State.Inv = Inventory->GetSlots();
	for (int32 Index = 0; Index < Hotbar->GetSlotCount(); ++Index)
	{
		FHotbarSlot Slot;
		Hotbar->GetSlotAt(Index, Slot);
		State.Bar.Add(Slot);
	}
	return State;
}

void FHotbarUISpec::ExpectState(const FString& What, const HotbarUISpecPrivate::FUIState& Expected)
{
	using namespace HotbarUISpecPrivate;
	const FUIState Now = CaptureState();
	if (!TestEqual(*FString::Printf(TEXT("%s: inventory slot count"), *What), Now.Inv.Num(), Expected.Inv.Num())
		|| !TestEqual(*FString::Printf(TEXT("%s: bar slot count"), *What), Now.Bar.Num(), Expected.Bar.Num()))
	{
		return;
	}
	for (int32 Index = 0; Index < Now.Inv.Num(); ++Index)
	{
		TestTrue(*FString::Printf(TEXT("%s: inventory slot %d expected %s, found %s"), *What, Index, *SlotText(Expected.Inv[Index]), *SlotText(Now.Inv[Index])),
		         SameInv(Now.Inv[Index], Expected.Inv[Index]));
	}
	for (int32 Index = 0; Index < Now.Bar.Num(); ++Index)
	{
		TestTrue(*FString::Printf(TEXT("%s: bar slot %d expected %s, found %s"), *What, Index, *SlotText(Expected.Bar[Index]), *SlotText(Now.Bar[Index])),
		         SameBar(Now.Bar[Index], Expected.Bar[Index]));
	}
}

void FHotbarUISpec::ExpectNothingHeard(const FString& What)
{
	TestEqual(*FString::Printf(TEXT("%s: no OnHotbarChanged"), *What), BarListener->SlotChanges.Num(), 0);
	TestEqual(*FString::Printf(TEXT("%s: no OnResourceChanged"), *What), InvListener->Changes.Num(), 0);
}

void FHotbarUISpec::ExpectDrop(const FString& What, EItemContainer From, int32 FromIndex, EItemContainer To, int32 ToIndex,
                               const HotbarUISpecPrivate::FUIState& Expected)
{
	UTestItemSlotWidget* Cell = MakeCell(To, ToIndex, Controller);
	UItemDragDropOperation* Operation = MakeOperation(From, FromIndex);
	TestTrue(*FString::Printf(TEXT("%s: an item drag is handled by the cell (accepted or refused)"), *What), Cell->CallNativeOnDrop(Operation));
	ExpectState(What, Expected);
}

void FHotbarUISpec::Define()
{
	using namespace HotbarUISpecPrivate;

	BeforeEach([this]()
	{
		Wrapper = MakeUnique<FTestWorldWrapper>();
		bWorldReady = Wrapper->CreateTestWorld(EWorldType::Game) && Wrapper->BeginPlayInTestWorld();
		World = Wrapper->GetTestWorld();
		Controller = nullptr;
		Inventory = nullptr;
		Hotbar = nullptr;
		BarListener.Reset(NewObject<UHotbarTestListener>(GetTransientPackage()));
		InvListener.Reset(NewObject<UInventoryTestListener>(GetTransientPackage()));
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
		Keep.Reset(); // widgets and operations first: they hold delegates on the world's subsystems
		BarListener.Reset();
		InvListener.Reset();
		Controller = nullptr;
		Inventory = nullptr;
		Hotbar = nullptr;
		Wrapper.Reset();
		World = nullptr;
		bWorldReady = false;
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	Describe("Drop onto an item cell (criterion 10)", [this]()
	{
		// Mutation (critical): the cell swaps the roles (it moves ITS stack onto the dragged cell) or ignores the container of the operation
		//           (the source is always read in the inventory) or of the cell (the target is always the bar) -> the matching step finds the
		//           stack where it was: the slot lines red; an index off by one -> the neighbour slot changes: red;
		//           the cell moves the stack by itself instead of TryTransfer (no Remote check, no signal) -> the signal / state lines of the next test.
		It("Criterion 10: dropping an operation on a cell transfers the dragged stack to the cell for the 4 container combinations", [this]()
		{
			if (!RequireWorld() || !UseWorld(4, 10) || !SpawnController()) { return; }
			// The bar first: parking a bar stack needs a free scratch inventory slot.
			if (!HotbarTest::PutInHotbar(*this, World, EResourceType::Wood, 6, 2) || !HotbarTest::PutInHotbar(*this, World, EResourceType::Seed, 4, 5)) { return; }
			if (!HotbarTest::PutInInventory(*this, World, EResourceType::Wheat, 5, 1) || !HotbarTest::PutInInventory(*this, World, EResourceType::Stone, 3, 2)) { return; }
			FUIState Expected = CaptureState();

			SetInv(Expected, 1, EResourceType::Wheat, 0);
			SetBar(Expected, 4, EResourceType::Wheat, 5);
			ExpectDrop(TEXT("inventory 1 onto bar 4"), EItemContainer::Inventory, 1, EItemContainer::Hotbar, 4, Expected);

			SetBar(Expected, 2, EResourceType::Wood, 0);
			SetInv(Expected, 3, EResourceType::Wood, 6);
			ExpectDrop(TEXT("bar 2 onto inventory 3"), EItemContainer::Hotbar, 2, EItemContainer::Inventory, 3, Expected);

			SetBar(Expected, 5, EResourceType::Seed, 0);
			SetBar(Expected, 0, EResourceType::Seed, 4);
			ExpectDrop(TEXT("bar 5 onto bar 0"), EItemContainer::Hotbar, 5, EItemContainer::Hotbar, 0, Expected);

			SetInv(Expected, 2, EResourceType::Stone, 0);
			SetInv(Expected, 0, EResourceType::Stone, 3);
			ExpectDrop(TEXT("inventory 2 onto inventory 0"), EItemContainer::Inventory, 2, EItemContainer::Inventory, 0, Expected);
		});

		// Mutation: the amount is copied into the operation when the drag starts (the stale 5 is moved, or the move is refused as "more than the
		//           slot holds") -> the bar slot 4 line red; the cell moves a fixed amount or the whole of the target -> red.
		It("Criterion 10: the amount moved by a drop is the one of the source at drop time and not at drag time", [this]()
		{
			if (!RequireWorld() || !UseWorld(4, 10) || !SpawnController()) { return; }
			if (!HotbarTest::PutInInventory(*this, World, EResourceType::Wheat, 5, 1)) { return; }
			UItemDragDropOperation* Operation = MakeOperation(EItemContainer::Inventory, 1); // the drag starts with 5 Wheat in the cell
			TestTrue(TEXT("harness: 2 Wheat spent after the drag started (the bar has none: the inventory pays)"), Hotbar->TrySpendPlayerResource(EResourceType::Wheat, 2));
			FUIState Expected = CaptureState();
			SetInv(Expected, 1, EResourceType::Wheat, 0);
			SetBar(Expected, 4, EResourceType::Wheat, 3);

			UTestItemSlotWidget* Cell = MakeCell(EItemContainer::Hotbar, 4, Controller);
			TestTrue(TEXT("the drop is handled"), Cell->CallNativeOnDrop(Operation));
			ExpectState(TEXT("the 3 Wheat left are moved"), Expected);
		});

		// Mutation: the cell bypasses the merge rule of TryTransfer (it adds the whole stack: 13 in the target, or it keeps the rest nowhere)
		//           -> the bar 1 / inventory 0 lines red.
		It("Criterion 10: a drop on a stack of the same type merges and leaves the rest in the dragged cell", [this]()
		{
			if (!RequireWorld() || !UseWorld(4, 10) || !SpawnController()) { return; }
			if (!HotbarTest::PutInHotbar(*this, World, EResourceType::Wheat, 6, 1) || !HotbarTest::PutInInventory(*this, World, EResourceType::Wheat, 7, 0)) { return; }
			FUIState Expected = CaptureState();
			SetBar(Expected, 1, EResourceType::Wheat, 10);
			SetInv(Expected, 0, EResourceType::Wheat, 3);
			ExpectDrop(TEXT("merge 7 onto 6 with a stack max of 10"), EItemContainer::Inventory, 0, EItemContainer::Hotbar, 1, Expected);
		});

		// Mutation (critical): the cell does not use the swap of TryTransfer (it refuses a different type, or moves the stack by itself and
		//           overwrites the target) -> the state lines red; the cell swaps with the Remote slot across containers -> the refusal test red.
		It("Criterion 10: dropping on a stack of a different type swaps the two stacks and the Remote swaps with a bar stack", [this]()
		{
			if (!RequireWorld() || !UseWorld(4, 10) || !SpawnController()) { return; }
			if (!HotbarTest::PutInHotbar(*this, World, EResourceType::Seed, 3, 0) || !HotbarTest::PutInHotbar(*this, World, EResourceType::Wood, 7, 2)) { return; }
			if (!HotbarTest::PutInInventory(*this, World, EResourceType::Wheat, 5, 0)) { return; }
			FUIState Expected = CaptureState();

			SetInv(Expected, 0, EResourceType::Seed, 3);
			SetBar(Expected, 0, EResourceType::Wheat, 5);
			ExpectDrop(TEXT("inventory Wheat 5 onto bar Seed 3"), EItemContainer::Inventory, 0, EItemContainer::Hotbar, 0, Expected);

			SetBar(Expected, 0, EResourceType::Wood, 7);
			SetBar(Expected, 2, EResourceType::Wheat, 5);
			ExpectDrop(TEXT("bar Wood 7 onto bar Wheat 5"), EItemContainer::Hotbar, 2, EItemContainer::Hotbar, 0, Expected);

			// The Remote (bar index 8) dropped on the bar stack of slot 2: the stack goes to the old slot of the Remote.
			Expected.Bar[2] = FHotbarSlot();
			Expected.Bar[2].Kind = EHotbarItemKind::Remote;
			SetBar(Expected, 8, EResourceType::Wheat, 5);
			ExpectDrop(TEXT("Remote cell onto the bar Wheat 5"), EItemContainer::Hotbar, 8, EItemContainer::Hotbar, 2, Expected);
		});

		// Mutation (critical): a refusal of the subsystem is not respected (the cell forces the move, swaps the stacks or lets the item vanish)
		//           -> the state lines red; a refusal that broadcasts a signal -> the "nothing heard" lines red;
		//           the cell answers false on a refused item drag (the item then "falls" on the parent widget) -> the "handled" line red.
		It("Criterion 10: every transfer refused by the subsystem leaves both containers unchanged and silent through the cell", [this]()
		{
			if (!RequireWorld() || !UseWorld(4, 10) || !SpawnController()) { return; }
			if (!HotbarTest::PutInHotbar(*this, World, EResourceType::Seed, 3, 0) || !HotbarTest::PutInHotbar(*this, World, EResourceType::Stone, 10, 3)) { return; }
			if (!HotbarTest::PutInInventory(*this, World, EResourceType::Wheat, 5, 0) || !HotbarTest::PutInInventory(*this, World, EResourceType::Stone, 10, 1)) { return; }
			const FUIState Before = CaptureState();
			ClearHeard();

			ExpectDrop(TEXT("full target (Stone 10 onto Stone 10)"), EItemContainer::Inventory, 1, EItemContainer::Hotbar, 3, Before);
			ExpectDrop(TEXT("the Remote onto an empty inventory cell"), EItemContainer::Hotbar, 8, EItemContainer::Inventory, 2, Before);
			ExpectDrop(TEXT("a resource onto the Remote cell"), EItemContainer::Inventory, 0, EItemContainer::Hotbar, 8, Before);
			ExpectDrop(TEXT("the Staff onto an empty inventory cell"), EItemContainer::Hotbar, 7, EItemContainer::Inventory, 2, Before);
			ExpectDrop(TEXT("a resource onto the Staff cell"), EItemContainer::Inventory, 0, EItemContainer::Hotbar, 7, Before);
			ExpectDrop(TEXT("an empty source cell"), EItemContainer::Hotbar, 6, EItemContainer::Hotbar, 7, Before);
			ExpectDrop(TEXT("a cell dropped on itself"), EItemContainer::Hotbar, 0, EItemContainer::Hotbar, 0, Before);
			ExpectDrop(TEXT("an operation whose index does not exist"), EItemContainer::Inventory, 99, EItemContainer::Hotbar, 1, Before);
			ExpectNothingHeard(TEXT("the refused drops"));
		});

		// Mutation (critical): the cell treats any operation as an item drag (it reads Container / Index of a plain operation: default Inventory 0
		//           would move the Wheat of inventory slot 0) -> the state / "not handled" lines red; no type check before the cast -> a crash.
		It("Criterion 10: an operation of another type or no operation is ignored by the cell", [this]()
		{
			if (!RequireWorld() || !UseWorld(4, 10) || !SpawnController()) { return; }
			// Inventory slot 0 holds a stack: a cell that confused the foreign operation with an item one (Container Inventory, Index 0 by default)
			// would move it to the bar.
			if (!HotbarTest::PutInInventory(*this, World, EResourceType::Wheat, 5, 0)) { return; }
			const FUIState Before = CaptureState();
			ClearHeard();
			UTestItemSlotWidget* Cell = MakeCell(EItemContainer::Hotbar, 0, Controller);
			UDragDropOperation* Foreign = NewObject<UDragDropOperation>(GetTransientPackage());
			Keep.Add(TStrongObjectPtr<UObject>(Foreign));

			TestFalse(TEXT("a plain UDragDropOperation is not handled"), Cell->CallNativeOnDrop(Foreign));
			TestFalse(TEXT("a null operation is not handled"), Cell->CallNativeOnDrop(nullptr));
			ExpectState(TEXT("after the ignored operations"), Before);
			ExpectNothingHeard(TEXT("the ignored operations"));
		});

		// Mutation (critical): a missing owner is dereferenced -> a crash; a cell without owner (or with a foreign one) falls back on another way to
		//           find the bar (a lookup by world) and moves the stack anyway -> the state lines red;
		//           the owner is ignored for the success case (the control below does not move) -> the control lines red.
		It("Criterion 10: a cell without owning player or with a non Spooky owner refuses silently and the same drop moves with the right owner", [this]()
		{
			if (!RequireWorld() || !UseWorld(4, 10) || !SpawnController()) { return; }
			if (!HotbarTest::PutInInventory(*this, World, EResourceType::Wheat, 5, 1)) { return; }
			const FUIState Before = CaptureState();
			ClearHeard();

			UItemDragDropOperation* Operation = MakeOperation(EItemContainer::Inventory, 1);
			UTestItemSlotWidget* Orphan = MakeCell(EItemContainer::Hotbar, 4, nullptr);
			Orphan->CallNativeOnDrop(Operation); // the return value is not specified (see the report)
			ExpectState(TEXT("a cell without owning player"), Before);

			APlayerController* Plain = SpawnPlainController();
			if (!TestNotNull(TEXT("harness: plain controller"), Plain)) { return; }
			UTestItemSlotWidget* Foreign = MakeCell(EItemContainer::Hotbar, 4, Plain);
			Foreign->CallNativeOnDrop(Operation);
			ExpectState(TEXT("a cell owned by a controller that is not a Spooky one"), Before);
			ExpectNothingHeard(TEXT("the ownerless drops"));

			FUIState Expected = Before;
			SetInv(Expected, 1, EResourceType::Wheat, 0);
			SetBar(Expected, 4, EResourceType::Wheat, 5);
			ExpectDrop(TEXT("control: the same operation on a cell of the Spooky controller"), EItemContainer::Inventory, 1, EItemContainer::Hotbar, 4, Expected);
		});

		// Mutation: the operation is built with the cell's container swapped or an index of 0 -> the type / index lines red;
		//           the drag of the bar cell loses the container (always Inventory) -> the follow-up drop moves nothing: the last lines red.
		It("Criterion 10: a drag detected on a cell builds an item operation holding its container and index and the drop of it works", [this]()
		{
			if (!RequireWorld() || !UseWorld(4, 10) || !SpawnController()) { return; }
			if (!HotbarTest::PutInHotbar(*this, World, EResourceType::Wood, 6, 6)) { return; }
			if (!HotbarTest::PutInInventory(*this, World, EResourceType::Stone, 3, 2)) { return; }

			UTestItemSlotWidget* BarCell = MakeCell(EItemContainer::Hotbar, 6, Controller);
			UTestItemSlotWidget* InvCell = MakeCell(EItemContainer::Inventory, 2, Controller);
			UItemDragDropOperation* FromBar = Cast<UItemDragDropOperation>(BarCell->CallNativeOnDragDetected());
			UItemDragDropOperation* FromInventory = Cast<UItemDragDropOperation>(InvCell->CallNativeOnDragDetected());
			if (!TestNotNull(TEXT("the bar cell starts a UItemDragDropOperation"), FromBar) || !TestNotNull(TEXT("the inventory cell starts a UItemDragDropOperation"), FromInventory)) { return; }
			Keep.Add(TStrongObjectPtr<UObject>(FromBar));
			Keep.Add(TStrongObjectPtr<UObject>(FromInventory));
			TestTrue(TEXT("bar cell: Container is Hotbar"), FromBar->Container == EItemContainer::Hotbar);
			TestEqual(TEXT("bar cell: Index is 6"), FromBar->Index, 6);
			TestTrue(TEXT("inventory cell: Container is Inventory"), FromInventory->Container == EItemContainer::Inventory);
			TestEqual(TEXT("inventory cell: Index is 2"), FromInventory->Index, 2);

			FUIState Expected = CaptureState();
			SetBar(Expected, 6, EResourceType::Wood, 0);
			SetInv(Expected, 0, EResourceType::Wood, 6);
			UTestItemSlotWidget* Target = MakeCell(EItemContainer::Inventory, 0, Controller);
			TestTrue(TEXT("the drop of the operation made by the drag is handled"), Target->CallNativeOnDrop(FromBar));
			ExpectState(TEXT("end to end: the Wood of bar 6 reached inventory 0"), Expected);
		});
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// Complements 8b (Timeo: the content follows the mouse with its count, an empty cell is not draggable, closing the screen cancels the drag).
	Describe("Drag start (complements 8b)", [this]()
	{
		// Mutation (critical): the empty-cell guard is missing (an operation is built for an empty cell, bar or inventory) -> the "no operation"
		//           lines red; the guard is too wide (every cell refused, or only the bar ones) -> the control lines red (an occupied cell must
		//           still start a drag, with the right container and index).
		It("Criterion 10: an empty cell starts no drag and the same cell once occupied starts one", [this]()
		{
			if (!RequireWorld() || !UseWorld(4, 10) || !SpawnController()) { return; }
			UTestItemSlotWidget* EmptyBar = MakeCell(EItemContainer::Hotbar, 3, Controller);
			UTestItemSlotWidget* EmptyInventory = MakeCell(EItemContainer::Inventory, 2, Controller);
			TestNull(TEXT("an empty bar cell creates no operation"), EmptyBar->CallNativeOnDragDetected());
			TestNull(TEXT("an empty inventory cell creates no operation"), EmptyInventory->CallNativeOnDragDetected());

			// Controls: the very same cells, now holding something. The Remote cell (bar index 8) is occupied from the start.
			if (!HotbarTest::PutInHotbar(*this, World, EResourceType::Wood, 6, 3) || !HotbarTest::PutInInventory(*this, World, EResourceType::Stone, 3, 2)) { return; }
			UItemDragDropOperation* FromBar = Cast<UItemDragDropOperation>(EmptyBar->CallNativeOnDragDetected());
			UItemDragDropOperation* FromInventory = Cast<UItemDragDropOperation>(EmptyInventory->CallNativeOnDragDetected());
			UItemDragDropOperation* FromRemote = Cast<UItemDragDropOperation>(MakeCell(EItemContainer::Hotbar, 8, Controller)->CallNativeOnDragDetected());
			if (!TestNotNull(TEXT("control: the occupied bar cell starts a drag"), FromBar)
				|| !TestNotNull(TEXT("control: the occupied inventory cell starts a drag"), FromInventory)
				|| !TestNotNull(TEXT("control: the Remote cell starts a drag"), FromRemote)) { return; }
			Keep.Add(TStrongObjectPtr<UObject>(FromBar));
			Keep.Add(TStrongObjectPtr<UObject>(FromInventory));
			Keep.Add(TStrongObjectPtr<UObject>(FromRemote));
			TestTrue(TEXT("control: bar operation holds Hotbar 3"), FromBar->Container == EItemContainer::Hotbar && FromBar->Index == 3);
			TestTrue(TEXT("control: inventory operation holds Inventory 2"), FromInventory->Container == EItemContainer::Inventory && FromInventory->Index == 2);
			TestTrue(TEXT("control: Remote operation holds Hotbar 8"), FromRemote->Container == EItemContainer::Hotbar && FromRemote->Index == 8);
		});

		// Mutation (critical): the visual is not created, or is created but not set as DefaultDragVisual -> the "visual" line red;
		//           SetDraggedContent is not called, or called with a constant / a stale amount or the wrong type -> the Type / Amount lines red;
		//           Kind always Resource (the Staff or the Remote shown as a stack), or the Staff and the Remote swapped -> the Kind lines red.
		It("Criterion 10: the drag visual receives the type and the amount of the dragged cell and its kind (resource, Remote or Staff)", [this]()
		{
			if (!RequireWorld() || !UseWorld(4, 10) || !SpawnController()) { return; }
			if (!HotbarTest::PutInHotbar(*this, World, EResourceType::Wood, 6, 3) || !HotbarTest::PutInInventory(*this, World, EResourceType::Stone, 3, 2)) { return; }

			const struct { EItemContainer Where; int32 At; EHotbarItemKind Kind; EResourceType What; int32 HowMany; const TCHAR* Label; } Cases[] = {
				{ EItemContainer::Hotbar, 3, EHotbarItemKind::Resource, EResourceType::Wood, 6, TEXT("bar stack") },
				{ EItemContainer::Inventory, 2, EHotbarItemKind::Resource, EResourceType::Stone, 3, TEXT("inventory stack") },
				{ EItemContainer::Hotbar, 8, EHotbarItemKind::Remote, EResourceType::Seed, 0, TEXT("Remote") },
				{ EItemContainer::Hotbar, 7, EHotbarItemKind::Staff, EResourceType::Seed, 0, TEXT("Staff") },
			};
			for (const auto& Case : Cases)
			{
				UTestItemSlotWidget* Cell = MakeCell(Case.Where, Case.At, Controller);
				Cell->DragVisualClass = UTestItemDragVisualWidget::StaticClass();
				UDragDropOperation* Operation = Cell->CallNativeOnDragDetected();
				if (!TestNotNull(*FString::Printf(TEXT("%s: an operation is created"), Case.Label), Operation)) { continue; }
				Keep.Add(TStrongObjectPtr<UObject>(Operation));
				UTestItemDragVisualWidget* Visual = Cast<UTestItemDragVisualWidget>(Operation->DefaultDragVisual);
				if (!TestNotNull(*FString::Printf(TEXT("%s: the operation carries a visual of DragVisualClass"), Case.Label), Visual)) { continue; }
				Keep.Add(TStrongObjectPtr<UObject>(Visual));
				if (!TestEqual(*FString::Printf(TEXT("%s: SetDraggedContent called once"), Case.Label), Visual->Calls.Num(), 1)) { continue; }
				TestTrue(*FString::Printf(TEXT("%s: Kind"), Case.Label), Visual->Calls[0].DraggedKind == Case.Kind);
				if (Case.Kind == EHotbarItemKind::Resource)
				{
					// Type and Amount are meaningless for a unique item (header): only checked for a resource.
					TestTrue(*FString::Printf(TEXT("%s: type"), Case.Label), Visual->Calls[0].DraggedType == Case.What);
					TestEqual(*FString::Printf(TEXT("%s: amount"), Case.Label), Visual->Calls[0].DraggedAmount, Case.HowMany);
				}
			}
		});

		// Mutation: a missing class is dereferenced (crash) or the operation is not created without a visual -> the "operation" line red;
		//           a default visual is invented -> the "no visual" line red.
		// The second half (cell without owner) is weak: the content cannot even be read without an owning player, so the drag is refused before
		// any visual is considered. It only proves that nothing crashes and nothing moves; it cannot tell a missing owner check at the visual
		// creation from a refusal upstream.
		It("Criterion 10: without DragVisualClass the drag has no visual and a cell without owning player does not crash", [this]()
		{
			if (!RequireWorld() || !UseWorld(4, 10) || !SpawnController()) { return; }
			if (!HotbarTest::PutInHotbar(*this, World, EResourceType::Wood, 6, 3)) { return; }

			UTestItemSlotWidget* NoClass = MakeCell(EItemContainer::Hotbar, 3, Controller);
			UDragDropOperation* Operation = NoClass->CallNativeOnDragDetected();
			if (TestNotNull(TEXT("no DragVisualClass: the operation is still created"), Operation))
			{
				Keep.Add(TStrongObjectPtr<UObject>(Operation));
				TestNull(TEXT("no DragVisualClass: no visual"), Operation->DefaultDragVisual.Get());
			}

			// No owning player: the outcome (operation or not, visual or not) is not specified, only that nothing crashes and nothing moves.
			const FUIState Before = CaptureState();
			UTestItemSlotWidget* Orphan = MakeCell(EItemContainer::Hotbar, 3, nullptr);
			Orphan->DragVisualClass = UTestItemDragVisualWidget::StaticClass();
			if (UDragDropOperation* OrphanOperation = Orphan->CallNativeOnDragDetected())
			{
				Keep.Add(TStrongObjectPtr<UObject>(OrphanOperation));
			}
			ExpectState(TEXT("after the drag attempt of a cell without owner"), Before);
		});

		// Mutation (critical): starting the drag already moves or empties the source (the cell "follows the mouse" by taking its stack: a
		//           TryTransfer or a removal at the drag start) -> the state / signal lines red.
		It("Criterion 10: starting a drag does not move the source and only the drop calls the transfer", [this]()
		{
			if (!RequireWorld() || !UseWorld(4, 10) || !SpawnController()) { return; }
			if (!HotbarTest::PutInHotbar(*this, World, EResourceType::Wood, 6, 3) || !HotbarTest::PutInInventory(*this, World, EResourceType::Stone, 3, 2)) { return; }
			const FUIState Before = CaptureState();
			ClearHeard();

			const int32 Wheres[] = { 3, 2, 8 };
			const EItemContainer Containers[] = { EItemContainer::Hotbar, EItemContainer::Inventory, EItemContainer::Hotbar };
			for (int32 Case = 0; Case < 3; ++Case)
			{
				UTestItemSlotWidget* Cell = MakeCell(Containers[Case], Wheres[Case], Controller);
				Cell->DragVisualClass = UTestItemDragVisualWidget::StaticClass();
				UDragDropOperation* Operation = Cell->CallNativeOnDragDetected();
				if (TestNotNull(TEXT("harness: a drag was started"), Operation)) { Keep.Add(TStrongObjectPtr<UObject>(Operation)); }
			}
			ExpectState(TEXT("after three drag starts"), Before);
			ExpectNothingHeard(TEXT("the drag starts"));

			// The drop is what moves it (the stack was read at the drop): the Wood goes to the empty inventory slot 0.
			FUIState Expected = Before;
			SetBar(Expected, 3, EResourceType::Wood, 0);
			SetInv(Expected, 0, EResourceType::Wood, 6);
			ExpectDrop(TEXT("the drop after the drag"), EItemContainer::Hotbar, 3, EItemContainer::Inventory, 0, Expected);
		});

		// Honest scope: the ONLY mutation detected here is an override that forgets Super::SetVisibility (the visibility lines stay unset).
		// The calls with no drag in progress and with bIsTearingDown set merely show that nothing crashes: they do not prove that the teardown
		// guard exists, nor that a drag is cancelled. Both, plus the real cancel (FSlateApplication::CancelDragDrop needs a live drag started by
		// the mouse), the item staying in place on screen and the Tab key, are checked in PIE. No cancel test is written: it could not fail.
		It("Criterion 10: closing the inventory screen sets its visibility without a drag and in a world that is tearing down", [this]()
		{
			if (!RequireWorld() || !UseWorld(4, 10) || !SpawnController()) { return; }
			if (!HotbarTest::PutInInventory(*this, World, EResourceType::Wheat, 5, 1)) { return; }
			UTestInventoryScreenWidget* Screen = NewObject<UTestInventoryScreenWidget>(Controller, UTestInventoryScreenWidget::StaticClass(), NAME_None, RF_Transient);
			Keep.Add(TStrongObjectPtr<UObject>(Screen));
			UItemDragDropOperation* Pending = MakeOperation(EItemContainer::Inventory, 1); // a drag "in progress" as far as the data goes
			const FUIState Before = CaptureState();

			Screen->SetVisibility(ESlateVisibility::Visible);
			TestTrue(TEXT("Visible is set"), Screen->GetVisibility() == ESlateVisibility::Visible);
			Screen->SetVisibility(ESlateVisibility::Collapsed);
			TestTrue(TEXT("Collapsed is set"), Screen->GetVisibility() == ESlateVisibility::Collapsed);
			Screen->SetVisibility(ESlateVisibility::Visible);
			Screen->SetVisibility(ESlateVisibility::Hidden);
			TestTrue(TEXT("Hidden is set"), Screen->GetVisibility() == ESlateVisibility::Hidden);
			ExpectState(TEXT("closing the screen moves nothing"), Before);
			TestNotNull(TEXT("the pending operation is untouched"), Pending);

			World->bIsTearingDown = true;
			Screen->SetVisibility(ESlateVisibility::Visible);
			Screen->SetVisibility(ESlateVisibility::Collapsed);
			World->bIsTearingDown = false;
			TestTrue(TEXT("Collapsed is still set while the world is tearing down"), Screen->GetVisibility() == ESlateVisibility::Collapsed);
			ExpectState(TEXT("nothing moved while tearing down either"), Before);
		});
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	Describe("UHotbarWidget (criterion 10)", [this]()
	{
		// Mutation (critical): the widget is not bound to OnHotbarChanged (the content refresh never comes) or to OnActiveSlotChanged (the
		//           highlight never moves) -> the matching lines red; the refresh is coalesced or sent once per call instead of once per signal
		//           (the Remote move touches two slots) -> the count lines red; the event is sent BEFORE the state is read (a stale copy) -> the
		//           "Seen" lines red.
		It("Criterion 10: the widget requests a refresh at every OnHotbarChanged and at every OnActiveSlotChanged", [this]()
		{
			if (!RequireWorld() || !UseWorld(4, 10) || !SpawnController()) { return; }
			UTestHotbarWidget* Row = MakeRow();
			InitWidget(Row, Controller);
			const int32 Base = Row->RefreshCount; // an initial refresh at init is allowed, not required

			TestTrue(TEXT("harness: 3 Wheat picked up (first empty bar slot: slot 0, one signal)"), Hotbar->TryAddPlayerResource(EResourceType::Wheat, 3));
			TestEqual(TEXT("a content change: one refresh"), Row->RefreshCount, Base + 1);
			if (TestTrue(TEXT("the refresh saw the new content of slot 0"), Row->SeenSlotZero.Num() > 0))
			{
				TestTrue(TEXT("slot 0 held Wheat 3 at the refresh"), Row->SeenSlotZero.Last().Kind == EHotbarItemKind::Resource
					&& Row->SeenSlotZero.Last().Type == EResourceType::Wheat && Row->SeenSlotZero.Last().Amount == 3);
			}

			Hotbar->StepActiveSlot(1);
			TestEqual(TEXT("an active slot change: one more refresh"), Row->RefreshCount, Base + 2);
			if (TestTrue(TEXT("the refresh saw the new active slot"), Row->SeenActiveSlots.Num() > 0))
			{
				TestEqual(TEXT("the active slot read at the refresh is 1"), Row->SeenActiveSlots.Last(), 1);
			}

			TestTrue(TEXT("harness: the Remote moves to bar slot 4 (two slot signals)"), Hotbar->TryTransfer(EItemContainer::Hotbar, 8, EItemContainer::Hotbar, 4));
			TestEqual(TEXT("one refresh per signal: two more"), Row->RefreshCount, Base + 4);

			Hotbar->StepActiveSlot(-1);
			TestEqual(TEXT("and the active slot going back: one more"), Row->RefreshCount, Base + 5);
			TestEqual(TEXT("the active slot read at that refresh is 0"), Row->SeenActiveSlots.Last(), 0);
		});

		// Mutation: GetSlotAt / GetSlotCount / GetActiveSlot return fixed values, read the inventory or shift the index -> the lines red;
		//           GetSlotAt overwrites Out on a failure -> the sentinel lines red; the widget keeps the controller's hotbar but another one is
		//           returned by GetHotbar -> the harness line of SpawnController.
		It("Criterion 10: the widget exposes the bar of the controller and refuses an invalid index without touching the output", [this]()
		{
			if (!RequireWorld() || !UseWorld(4, 10) || !SpawnController()) { return; }
			TestTrue(TEXT("harness: 3 Wheat in bar slot 0"), Hotbar->TryAddPlayerResource(EResourceType::Wheat, 3));
			UTestHotbarWidget* Row = MakeRow();
			InitWidget(Row, Controller);

			TestEqual(TEXT("GetSlotCount is the bar's 9"), Row->GetSlotCount(), 9);
			FHotbarSlot Slot;
			TestTrue(TEXT("GetSlotAt(0) succeeds"), Row->GetSlotAt(0, Slot));
			TestTrue(TEXT("slot 0 is Wheat 3"), Slot.Kind == EHotbarItemKind::Resource && Slot.Type == EResourceType::Wheat && Slot.Amount == 3);
			TestTrue(TEXT("GetSlotAt(8) succeeds"), Row->GetSlotAt(8, Slot));
			TestTrue(TEXT("slot 8 is the Remote"), Slot.Kind == EHotbarItemKind::Remote);
			TestTrue(TEXT("GetSlotAt(7) succeeds"), Row->GetSlotAt(7, Slot));
			TestTrue(TEXT("slot 7 is the Staff"), Slot.Kind == EHotbarItemKind::Staff);
			TestEqual(TEXT("GetActiveSlot starts at 0"), Row->GetActiveSlot(), 0);
			Hotbar->StepActiveSlot(1);
			TestEqual(TEXT("GetActiveSlot follows the bar"), Row->GetActiveSlot(), 1);

			FHotbarSlot Out;
			Out.Kind = EHotbarItemKind::Resource;
			Out.Type = EResourceType::Bone; // sentinel: neither the default Kind nor the default Type
			Out.Amount = 999;
			TestFalse(TEXT("GetSlotAt(-1) is false"), Row->GetSlotAt(-1, Out));
			TestFalse(TEXT("GetSlotAt(9) is false"), Row->GetSlotAt(9, Out));
			TestTrue(TEXT("Out untouched (Kind and Type)"), Out.Kind == EHotbarItemKind::Resource && Out.Type == EResourceType::Bone);
			TestEqual(TEXT("Out untouched (Amount)"), Out.Amount, 999);
		});

		// Mutation (critical): a widget without hotbar dereferences it (a crash at GetSlotCount or at the init) -> the test dies;
		//           the widget re-initialised without a bar keeps the old subscription (the refresh still comes) or the old bar (GetSlotCount
		//           stays 9) -> the matching lines red; a widget initialised without a bar subscribes anyway to a global hotbar -> red.
		It("Criterion 10: a widget without hotbar is silent and a widget re-initialised without one forgets the old bar", [this]()
		{
			if (!RequireWorld() || !UseWorld(4, 10) || !SpawnController()) { return; }
			APlayerController* Plain = SpawnPlainController();
			if (!TestNotNull(TEXT("harness: plain controller (no GetHotbar)"), Plain)) { return; }

			UTestHotbarWidget* NoController = MakeRow();
			UTestHotbarWidget* NotSpooky = MakeRow();
			UTestHotbarWidget* WasBound = MakeRow();
			InitWidget(NoController, nullptr);
			InitWidget(NotSpooky, Plain);
			InitWidget(WasBound, Controller);
			TestTrue(TEXT("harness: the third widget starts with a bar"), WasBound->GetSlotCount() == 9);
			InitWidget(WasBound, nullptr);

			const int32 Bases[] = { NoController->RefreshCount, NotSpooky->RefreshCount, WasBound->RefreshCount };
			UTestHotbarWidget* const Rows[] = { NoController, NotSpooky, WasBound };
			const TCHAR* Names[] = { TEXT("no controller"), TEXT("a non Spooky controller"), TEXT("re-initialised without controller") };
			for (int32 Index = 0; Index < 3; ++Index)
			{
				FHotbarSlot Out;
				Out.Kind = EHotbarItemKind::Remote; // sentinel
				TestEqual(*FString::Printf(TEXT("%s: GetSlotCount is 0"), Names[Index]), Rows[Index]->GetSlotCount(), 0);
				TestEqual(*FString::Printf(TEXT("%s: GetActiveSlot is 0"), Names[Index]), Rows[Index]->GetActiveSlot(), 0);
				TestFalse(*FString::Printf(TEXT("%s: GetSlotAt(0) is false"), Names[Index]), Rows[Index]->GetSlotAt(0, Out));
				TestTrue(*FString::Printf(TEXT("%s: Out untouched"), Names[Index]), Out.Kind == EHotbarItemKind::Remote);
			}

			TestTrue(TEXT("harness: a pickup changes the real bar"), Hotbar->TryAddPlayerResource(EResourceType::Wheat, 3));
			Hotbar->StepActiveSlot(1);
			for (int32 Index = 0; Index < 3; ++Index)
			{
				TestEqual(*FString::Printf(TEXT("%s: no refresh from a bar it does not hold"), Names[Index]), Rows[Index]->RefreshCount, Bases[Index]);
			}
		});

		// Mutation (critical): the widget never subscribes, or subscribes to only one of the two signals -> the count lines red.
		// NOT detected here: a missing unbind before a rebind on the SAME bar. UHotbarWidget subscribes with AddUniqueDynamic, which drops the
		// duplicate, so the count stays right. The unbind itself is checked by the test "a widget without hotbar ... forgets the old bar".
		It("Criterion 10: InitializeForPlayer called several times leaves one subscription and a single refresh per signal", [this]()
		{
			if (!RequireWorld() || !UseWorld(4, 10) || !SpawnController()) { return; }
			UTestHotbarWidget* Row = MakeRow();
			InitWidget(Row, Controller);
			InitWidget(Row, Controller);
			InitWidget(Row, Controller);
			const int32 Base = Row->RefreshCount;

			TestTrue(TEXT("harness: 3 Wheat picked up (one slot signal)"), Hotbar->TryAddPlayerResource(EResourceType::Wheat, 3));
			TestEqual(TEXT("three inits: still one refresh for one OnHotbarChanged"), Row->RefreshCount, Base + 1);
			Hotbar->StepActiveSlot(1);
			TestEqual(TEXT("three inits: still one refresh for one OnActiveSlotChanged"), Row->RefreshCount, Base + 2);
		});

		// Header contract (NativeDestruct unbinds, NativeConstruct rebinds after RemoveFromParent + AddToViewport; not stated in the spec).
		// Mutation: NativeDestruct does not unbind (a removed widget keeps refreshing) -> the "+0" line red; NativeConstruct does not rebind
		//           (a widget put back on the screen stays frozen) -> the rebind lines red.
		// NOT detected: NativeConstruct subscribing again without unbinding first (AddUniqueDynamic dedups on the same bar: still one refresh).
		It("Criterion 10: the widget stops refreshing when destroyed on screen and refreshes once per signal when constructed again", [this]()
		{
			if (!RequireWorld() || !UseWorld(4, 10) || !SpawnController()) { return; }
			UTestHotbarWidget* Row = MakeRow();
			InitWidget(Row, Controller);
			Row->CallNativeConstruct(); // init then added to the viewport: must not double the subscription
			int32 Base = Row->RefreshCount;
			Hotbar->StepActiveSlot(1);
			TestEqual(TEXT("init then construct: one refresh per signal"), Row->RefreshCount, Base + 1);

			Row->CallNativeDestruct();
			Base = Row->RefreshCount;
			Hotbar->StepActiveSlot(1);
			TestEqual(TEXT("after NativeDestruct: no refresh"), Row->RefreshCount, Base);

			Row->CallNativeConstruct();
			Base = Row->RefreshCount;
			Hotbar->StepActiveSlot(1);
			TestEqual(TEXT("after NativeConstruct again: refresh once per signal"), Row->RefreshCount, Base + 1);
		});

		// Spec: "meme classe en rangee HotbarRow de UInventoryScreenWidget". That the screen forwards InitializeForPlayer to this row is the
		// reading of the spec and of the header ("forwards the player dependencies"): if the implementation does not, the row would stay empty.
		// Mutation: the screen does not forward to HotbarRow (the row never gets its bar: the refresh line red); it forwards to a stale row only.
		It("Criterion 10: the inventory screen initialises its HotbarRow and works without one", [this]()
		{
			if (!RequireWorld() || !UseWorld(4, 10) || !SpawnController()) { return; }
			UTestInventoryScreenWidget* WithRow = NewObject<UTestInventoryScreenWidget>(Controller, UTestInventoryScreenWidget::StaticClass(), NAME_None, RF_Transient);
			UTestInventoryScreenWidget* WithoutRow = NewObject<UTestInventoryScreenWidget>(Controller, UTestInventoryScreenWidget::StaticClass(), NAME_None, RF_Transient);
			Keep.Add(TStrongObjectPtr<UObject>(WithRow));
			Keep.Add(TStrongObjectPtr<UObject>(WithoutRow));
			UTestHotbarWidget* Row = MakeRow();
			WithRow->HotbarRow = Row;

			InitWidget(WithoutRow, Controller); // BindWidgetOptional: no row, no crash (the existing screen Specs rely on it too)
			InitWidget(WithRow, Controller);
			TestEqual(TEXT("the row got the bar of the controller"), Row->GetSlotCount(), 9);
			const int32 Base = Row->RefreshCount;
			Hotbar->StepActiveSlot(1);
			TestEqual(TEXT("and refreshes at the bar signals"), Row->RefreshCount, Base + 1);
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
