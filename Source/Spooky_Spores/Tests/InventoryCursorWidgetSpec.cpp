// Automation Spec for the UI side of the inventory manipulation, (documentation-technique.md, sections 4 "UInventoryCursorSubsystem" and 15):
// UItemSlotWidget (hover, right click, Shift + click, left click with a held stack), UInventoryScreenWidget (look of the held stack, right
// click outside any slot, return of the stack when the screen closes, teardown guard) and the controller handlers of 1-9 / A / Ctrl + A.
// Written from the spec and the public headers only. Never from the implementation.
//
// World: FTestWorldWrapper Game world with BeginPlay done (Tests/InventoryCursorTestHelpers.h, CursorTest::FFixture). A test world has no
// LocalPlayer: the cells and the screen report the ATestCursorController given by the test as their owner (a Spooky controller, whose
// GetInventoryCursor() is the world's subsystem), the cursor visual is made through the CreateCursorVisual seam (UTestItemDragVisualWidget,
// which records SetDraggedContent). Slate events are built by hand (right / left button, Shift) and sent to the protected handlers
// through the wrappers of the test classes.
// Every test lists its mutation (critical ones): the change of behaviour that must turn it red.
//
// Not automated here: the real Slate routing (a right click that really reaches the screen needs a hit-testable root: Blueprint, human test),
// the real mouse position of the visual, the key bindings (the triggers of IA_DropOne / IA_DropStack: "A alone must not fire while Ctrl is
// held" lives in the Content assets, which a C++ test cannot read: human test), the left click that starts a drag (DetectDrag needs a live
// Slate widget).
//
// Assumptions that the spec does not state (also listed in the report):
//   - a closed screen hides its visual at once (not at the next tick: a collapsed screen is not ticked);
//   - Collapsed and Hidden both count as "masked"; HitTestInvisible and SelfHitTestInvisible both count as "not hit-testable".

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/InventoryCursorTestHelpers.h"
#include "Core/Controller/Spooky_SporesPlayerController.h"
#include "Inventory/BaseInventorySubsystem.h"
#include "Inventory/HotbarSubsystem.h"
#include "Inventory/InventoryCursorSubsystem.h"
#include "Resources/ResourceTypes.h"
#include "UI/InventoryScreenWidget.h"
#include "UI/ItemSlotWidget.h"
#include "UI/PlayerUIWidget.h"
#include "Components/SlateWrapperTypes.h"
#include "InputCoreTypes.h"
#include "Engine/World.h"
#include "UObject/StrongObjectPtr.h"
#include "Tests/AutomationCommon.h"

namespace InvCursorWidgetSpecPrivate
{
	constexpr EItemContainer Inv = EItemContainer::Inventory;
	constexpr EItemContainer Bar = EItemContainer::Hotbar;
	constexpr int32 StaffIndex = 7;
	constexpr int32 RemoteIndex = 8;

	bool IsMasked(ESlateVisibility Visibility)
	{
		return Visibility == ESlateVisibility::Collapsed || Visibility == ESlateVisibility::Hidden;
	}

	bool IsNotHitTestable(ESlateVisibility Visibility)
	{
		return Visibility == ESlateVisibility::HitTestInvisible || Visibility == ESlateVisibility::SelfHitTestInvisible;
	}
}

BEGIN_DEFINE_SPEC(FInventoryCursorWidgetSpec, "SpookySpores.Inventory.CursorWidget",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

	CursorTest::FFixture Fx;
	bool bReady = false;
	ATestCursorController* Controller = nullptr;

	bool SpawnController();
	UTestItemSlotWidget* MakeCell(EItemContainer Container, int32 Index);
	// Visible screen, initialized for the controller, with the test visual class.
	UTestCursorScreenWidget* MakeScreen();
	// 2 inventory slots (Wheat 5 then Stone 10), the 7 free bar slots full of Bone; the half of the Wheat is taken, then the origin is full
	// again: the held stack (Wheat 3) fits nowhere.
	bool HoldStackThatFitsNowhere();

END_DEFINE_SPEC(FInventoryCursorWidgetSpec)

bool FInventoryCursorWidgetSpec::SpawnController()
{
	// Deferred spawn, as in the other UI specs: the entries are set before BeginPlay (none here).
	Controller = Fx.World->SpawnActorDeferred<ATestCursorController>(ATestCursorController::StaticClass(), FTransform::Identity, nullptr, nullptr,
	                                                                 ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!TestNotNull(TEXT("harness: controller spawned"), Controller))
	{
		return false;
	}
	Controller->SetEntries(TArray<FUIWidgetEntry>());
	Controller->FinishSpawning(FTransform::Identity);
	return TestTrue(TEXT("harness: GetInventoryCursor() of the controller is the world's cursor"), Controller->GetInventoryCursor() == Fx.Cursor);
}

UTestItemSlotWidget* FInventoryCursorWidgetSpec::MakeCell(EItemContainer Container, int32 Index)
{
	UTestItemSlotWidget* Cell = NewObject<UTestItemSlotWidget>(Fx.World, UTestItemSlotWidget::StaticClass(), NAME_None, RF_Transient);
	Cell->Container = Container;
	Cell->Index = Index;
	Cell->TestOwner = Controller;
	Fx.Keep.Add(TStrongObjectPtr<UObject>(Cell));
	return Cell;
}

UTestCursorScreenWidget* FInventoryCursorWidgetSpec::MakeScreen()
{
	UTestCursorScreenWidget* Screen = NewObject<UTestCursorScreenWidget>(Controller, UTestCursorScreenWidget::StaticClass(), NAME_None, RF_Transient);
	Fx.Keep.Add(TStrongObjectPtr<UObject>(Screen));
	Screen->TestOwner = Controller;
	Screen->CursorVisualClass = UTestItemDragVisualWidget::StaticClass();
	IPlayerUIWidget::Execute_InitializeForPlayer(Screen, Controller, nullptr);
	Screen->SetVisibility(ESlateVisibility::Visible);
	return Screen;
}

bool FInventoryCursorWidgetSpec::HoldStackThatFitsNowhere()
{
	Fx.Inventory->Configure(2, 10, TMap<EResourceType, int32>()); // EMPTIES the inventory
	for (int32 Index = 0; Index < 7; ++Index)
	{
		if (!Fx.PutBar(*this, EResourceType::Bone, 10, Index)) { return false; }
	}
	return Fx.PutInv(*this, EResourceType::Wheat, 5, 0) && Fx.PutInv(*this, EResourceType::Stone, 10, 1)
		&& TestTrue(TEXT("harness: the half (3) is taken"), Fx.Cursor->RightClickSlot(EItemContainer::Inventory, 0))
		&& Fx.PutInv(*this, EResourceType::Wheat, 8, 0);
}

void FInventoryCursorWidgetSpec::Define()
{
	using namespace CursorTest;
	using namespace InvCursorWidgetSpecPrivate;

	BeforeEach([this]()
	{
		Controller = nullptr;
		bReady = Fx.Begin(*this, 4, 10) && SpawnController();
	});

	AfterEach([this]()
	{
		Controller = nullptr;
		Fx.End();
		bReady = false;
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	Describe("UItemSlotWidget hover", [this]()
	{
		// Mutation (critical): the cell does not report itself on mouse enter (no hovered slot: A / 1-9 never work) or does not clear on leave
		//           (a stale hover: A throws from a slot the mouse left) -> the matching lines red.
		It("becomes the hovered slot on mouse enter and stops on mouse leave", [this]()
		{
			if (!bReady || !Fx.PutInv(*this, EResourceType::Wheat, 5, 0)) { return; }
			Fx.Listen();
			UTestItemSlotWidget* Cell = MakeCell(Inv, 0);
			TestFalse(TEXT("before the enter nothing is hovered"), Fx.Cursor->DropHovered(false));
			Cell->CallNativeOnMouseEnter();
			TestTrue(TEXT("after the enter the cell is the hovered slot"), Fx.Cursor->DropHovered(false));
			ExpectSlot(*this, TEXT("slot"), Fx.Read(Inv, 0), EResourceType::Wheat, 4);
			Cell->CallNativeOnMouseLeave();
			TestFalse(TEXT("after the leave nothing is hovered"), Fx.Cursor->DropHovered(false));
			ExpectSlot(*this, TEXT("slot untouched by the refused throw"), Fx.Read(Inv, 0), EResourceType::Wheat, 4);
		});

		// The enter of the next cell comes BEFORE the leave of the previous one (Slate): the late leave must not erase the new hover.
		// Mutation (critical): the leave clears the hover whatever the cell -> the "B is still hovered" line red.
		It("keeps the next cell as hovered slot when the previous cell leaves late", [this]()
		{
			if (!bReady || !Fx.PutInv(*this, EResourceType::Wheat, 5, 0) || !Fx.PutInv(*this, EResourceType::Stone, 5, 1)) { return; }
			Fx.Listen();
			UTestItemSlotWidget* CellA = MakeCell(Inv, 0);
			UTestItemSlotWidget* CellB = MakeCell(Inv, 1);
			CellA->CallNativeOnMouseEnter();
			CellB->CallNativeOnMouseEnter();
			CellA->CallNativeOnMouseLeave();
			TestTrue(TEXT("B is still hovered"), Fx.Cursor->DropHovered(false));
			ExpectSlot(*this, TEXT("B lost 1"), Fx.Read(Inv, 1), EResourceType::Stone, 4);
			ExpectSlot(*this, TEXT("A untouched"), Fx.Read(Inv, 0), EResourceType::Wheat, 5);
		});
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	Describe("UItemSlotWidget clicks", [this]()
	{
		// Mutation (critical): the right button is not forwarded (nothing happens) or forwarded as the left one -> the cursor lines red;
		//           the cell lets a right click through unhandled -> the reply line red.
		It("right click takes the half of the pile into the cursor", [this]()
		{
			if (!bReady || !Fx.PutInv(*this, EResourceType::Wheat, 5, 0)) { return; }
			UTestItemSlotWidget* Cell = MakeCell(Inv, 0);
			const FReply Reply = Cell->CallNativeOnMouseButtonDown(EKeys::RightMouseButton, false);
			TestTrue(TEXT("the click is handled"), Reply.IsEventHandled());
			ExpectSlot(*this, TEXT("cursor"), Fx.Cursor->GetCursorStack(), EResourceType::Wheat, 3);
			ExpectSlot(*this, TEXT("slot"), Fx.Read(Inv, 0), EResourceType::Wheat, 2);
		});

		// Header of UItemSlotWidget: a refused right click on a cell must not reach the screen (which throws 1 on a right click OUTSIDE a slot).
		// Mutation (critical): a refused click returns Unhandled (it bubbles up to the screen, which would throw an item) -> the reply line red.
		It("a refused right click is still handled and changes nothing", [this]()
		{
			if (!bReady || !Fx.PutInv(*this, EResourceType::Wheat, 5, 0) || !Fx.PutInv(*this, EResourceType::Stone, 4, 1)) { return; }
			Fx.Listen();
			TestTrue(TEXT("harness: the half (3) is taken"), Fx.Cursor->RightClickSlot(Inv, 0));
			const FSnapshot Before = Fx.Capture();
			UTestItemSlotWidget* StoneCell = MakeCell(Inv, 1);
			TestTrue(TEXT("a refused click (another type) is handled"), StoneCell->CallNativeOnMouseButtonDown(EKeys::RightMouseButton, false).IsEventHandled());
			UTestItemSlotWidget* RemoteCell = MakeCell(Bar, RemoteIndex);
			TestTrue(TEXT("a refused click (Remote) is handled"), RemoteCell->CallNativeOnMouseButtonDown(EKeys::RightMouseButton, false).IsEventHandled());
			Fx.ExpectSame(*this, TEXT("after the refused clicks"), Before);
			TestEqual(TEXT("nothing thrown"), Fx.Thrown->Num(), 0);
		});

		It("right click puts 1 of the held stack into the cell", [this]()
		{
			if (!bReady || !Fx.PutInv(*this, EResourceType::Wheat, 5, 0)) { return; }
			TestTrue(TEXT("harness: the half (3) is taken"), Fx.Cursor->RightClickSlot(Inv, 0));
			MakeCell(Bar, 2)->CallNativeOnMouseButtonDown(EKeys::RightMouseButton, false);
			ExpectSlot(*this, TEXT("bar slot 2"), Fx.Read(Bar, 2), EResourceType::Wheat, 1);
			ExpectSlot(*this, TEXT("cursor"), Fx.Cursor->GetCursorStack(), EResourceType::Wheat, 2);
		});

		// Mutation (critical): the left click with a held stack starts a drag / is ignored (the stack is never put down) -> the slot line red.
		It("left click puts the held stack into the cell", [this]()
		{
			if (!bReady || !Fx.PutInv(*this, EResourceType::Wheat, 5, 0)) { return; }
			TestTrue(TEXT("harness: the half (3) is taken"), Fx.Cursor->RightClickSlot(Inv, 0));
			const FReply Reply = MakeCell(Inv, 2)->CallNativeOnMouseButtonDown(EKeys::LeftMouseButton, false);
			TestTrue(TEXT("the click is handled"), Reply.IsEventHandled());
			ExpectSlot(*this, TEXT("slot 2"), Fx.Read(Inv, 2), EResourceType::Wheat, 3);
			TestTrue(TEXT("the cursor is empty"), Fx.Cursor->GetCursorStack().Kind == EHotbarItemKind::Empty);
		});

		// Mutation (critical): Shift is ignored (the click starts a drag: nothing moves) or the quick move stays in the same container
		//           (inventory -> inventory) -> the bar / inventory lines red; the Remote is quick-moved into the inventory -> the Remote lines red.
		It("Shift + left click moves the pile to the other container and refuses the Remote", [this]()
		{
			if (!bReady || !Fx.PutInv(*this, EResourceType::Wheat, 5, 0) || !Fx.PutInv(*this, EResourceType::Wheat, 3, 1)) { return; }
			MakeCell(Inv, 0)->CallNativeOnMouseButtonDown(EKeys::LeftMouseButton, true);
			ExpectSlot(*this, TEXT("bar slot 0 receives the pile"), Fx.Read(Bar, 0), EResourceType::Wheat, 5);
			ExpectSlot(*this, TEXT("inventory slot 0 is empty"), Fx.Read(Inv, 0), EResourceType::Wheat, 0);
			ExpectSlot(*this, TEXT("the other inventory pile is untouched (not merged inside the inventory)"), Fx.Read(Inv, 1), EResourceType::Wheat, 3);

			MakeCell(Bar, 0)->CallNativeOnMouseButtonDown(EKeys::LeftMouseButton, true);
			TestEqual(TEXT("the way back works: the bar pile joins the inventory (8 Wheat in the inventory)"), Fx.Inventory->GetResourceCount(EResourceType::Wheat), 8);
			ExpectSlot(*this, TEXT("bar slot 0 is empty again"), Fx.Read(Bar, 0), EResourceType::Wheat, 0);

			const FSnapshot Before = Fx.Capture();
			MakeCell(Bar, RemoteIndex)->CallNativeOnMouseButtonDown(EKeys::LeftMouseButton, true);
			Fx.ExpectSame(*this, TEXT("Shift + click on the Remote"), Before);
			TestTrue(TEXT("the Remote is still in its slot"), Fx.Read(Bar, RemoteIndex).Kind == EHotbarItemKind::Remote);
		});

		// Review criterion (b): with a held stack, Shift + left click is a plain LeftClickSlot (merge / put / swap), never a quick move.
		// The target pile (Wheat 4) would be quick-moved to the bar if Shift won over the held stack: the bar must stay untouched.
		// Mutation (critical): IsShiftDown is tested BEFORE the held stack -> the pile of the clicked cell goes to the bar: the bar / merge lines red.
		It("Shift + left click with a held stack merges like a plain click and never quick-moves", [this]()
		{
			if (!bReady || !Fx.PutInv(*this, EResourceType::Wheat, 5, 0) || !Fx.PutInv(*this, EResourceType::Wheat, 4, 1)) { return; }
			TestTrue(TEXT("harness: the half (3) is taken"), Fx.Cursor->RightClickSlot(Inv, 0));
			MakeCell(Inv, 1)->CallNativeOnMouseButtonDown(EKeys::LeftMouseButton, true);
			ExpectSlot(*this, TEXT("the clicked pile received the held stack (4 + 3)"), Fx.Read(Inv, 1), EResourceType::Wheat, 7);
			TestTrue(TEXT("the cursor is empty"), Fx.Cursor->GetCursorStack().Kind == EHotbarItemKind::Empty);
			for (int32 Index = 0; Index < 7; ++Index)
			{
				ExpectSlot(*this, FString::Printf(TEXT("bar slot %d untouched (no quick move)"), Index), Fx.Read(Bar, Index), EResourceType::Wheat, 0);
			}
			TestTrue(TEXT("the Remote is still in its slot"), Fx.Read(Bar, RemoteIndex).Kind == EHotbarItemKind::Remote);
			TestTrue(TEXT("the Staff is still in its slot"), Fx.Read(Bar, StaffIndex).Kind == EHotbarItemKind::Staff);
			ExpectSlot(*this, TEXT("the origin pile keeps what was left"), Fx.Read(Inv, 0), EResourceType::Wheat, 2);
		});

		// Mutation: a plain left click (no Shift, empty cursor) quick-moves too -> the unchanged lines red.
		It("a plain left click with an empty cursor moves nothing", [this]()
		{
			if (!bReady || !Fx.PutInv(*this, EResourceType::Wheat, 5, 0)) { return; }
			const FSnapshot Before = Fx.Capture();
			MakeCell(Inv, 0)->CallNativeOnMouseButtonDown(EKeys::LeftMouseButton, false);
			Fx.ExpectSame(*this, TEXT("plain left click"), Before);
		});
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	Describe("UInventoryScreenWidget cursor visual", [this]()
	{
		// Spec: "pile non vide -> visible, type et quantite exacts, non hit-testable ; vide -> masque".
		// Mutation (critical): the visual is hit-testable (Visible: it eats the clicks under the cursor) -> the hit-test line red; it stays shown
		//           for an empty cursor -> the masked lines red; it keeps the old amount (the content is only set once) -> the "2" line red;
		//           the type is fixed to Seed (the default) -> the type line red.
		It("shows the held stack with the exact type and amount and masks itself when the cursor is empty", [this]()
		{
			if (!bReady || !Fx.PutInv(*this, EResourceType::Wheat, 5, 0)) { return; }
			Fx.Listen();
			UTestCursorScreenWidget* Screen = MakeScreen();

			Screen->CallNativeTick();
			const UTestItemDragVisualWidget* Visual = Screen->GetTestVisual();
			TestTrue(TEXT("an empty cursor: no visual or a masked one"), Visual == nullptr || IsMasked(Visual->GetVisibility()));

			TestTrue(TEXT("harness: the half (3) is taken"), Fx.Cursor->RightClickSlot(Inv, 0));
			Screen->CallNativeTick();
			Visual = Screen->GetTestVisual();
			if (!TestNotNull(TEXT("a held stack: the visual exists"), Visual)) { return; }
			TestTrue(TEXT("it is shown but not hit-testable"), IsNotHitTestable(Visual->GetVisibility()));
			if (!TestTrue(TEXT("its content was set"), Visual->Calls.Num() > 0)) { return; }
			TestTrue(TEXT("type Wheat"), Visual->Calls.Last().DraggedType == EResourceType::Wheat);
			TestEqual(TEXT("amount 3"), Visual->Calls.Last().DraggedAmount, 3);
			TestTrue(TEXT("a resource (not a Remote nor a Staff)"), Visual->Calls.Last().DraggedKind == EHotbarItemKind::Resource);

			TestTrue(TEXT("harness: put 1 down"), Fx.Cursor->RightClickSlot(Inv, 1));
			Screen->CallNativeTick();
			TestEqual(TEXT("the amount follows the stack (2)"), Visual->Calls.Last().DraggedAmount, 2);
			TestTrue(TEXT("still shown"), IsNotHitTestable(Visual->GetVisibility()));

			TestTrue(TEXT("harness: put the rest down"), Fx.Cursor->LeftClickSlot(Inv, 2));
			Screen->CallNativeTick();
			TestTrue(TEXT("an empty cursor again: masked"), IsMasked(Visual->GetVisibility()));
		});

		// Mutation: the screen creates a visual (or crashes) when there is no class set -> red.
		It("creates no visual without CursorVisualClass", [this]()
		{
			if (!bReady || !Fx.PutInv(*this, EResourceType::Wheat, 5, 0)) { return; }
			UTestCursorScreenWidget* Screen = MakeScreen();
			Screen->CursorVisualClass = nullptr;
			TestTrue(TEXT("harness: the half (3) is taken"), Fx.Cursor->RightClickSlot(Inv, 0));
			Screen->CallNativeTick();
			TestNull(TEXT("no visual"), Screen->GetTestVisual());
		});
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	Describe("UInventoryScreenWidget closing", [this]()
	{
		const TArray<ESlateVisibility> ClosedStates = { ESlateVisibility::Collapsed, ESlateVisibility::Hidden };
		for (const ESlateVisibility Closed : ClosedStates)
		{
			// Spec: "l'ecran cache avec une pile au curseur la rend" and "ecran ferme -> masque".
			// Mutation (critical): closing does not call ReturnCursorStack (the stack stays at the cursor, or is lost with the screen) -> the
			//           origin slot / cursor lines red; the visual stays on screen -> the masked line red; the hover survives the closing (a
			//           later A throws from a slot of a closed screen) -> the last line red.
			It(*FString::Printf(TEXT("giving the screen the state %s returns the held stack hides the visual and forgets the hover"),
			                    Closed == ESlateVisibility::Collapsed ? TEXT("Collapsed") : TEXT("Hidden")), [this, Closed]()
			{
				if (!bReady || !Fx.PutInv(*this, EResourceType::Wheat, 5, 2)) { return; }
				Fx.Listen();
				UTestCursorScreenWidget* Screen = MakeScreen();
				TestTrue(TEXT("harness: the half (3) is taken"), Fx.Cursor->RightClickSlot(Inv, 2));
				Screen->CallNativeTick();
				TestNotNull(TEXT("harness: the visual is shown"), Screen->GetTestVisual());
				Fx.Cursor->SetHoveredSlot(Inv, 2);

				Screen->SetVisibility(Closed);

				ExpectSlot(*this, TEXT("origin slot has its 5 back"), Fx.Read(Inv, 2), EResourceType::Wheat, 5);
				TestTrue(TEXT("the cursor is empty"), Fx.Cursor->GetCursorStack().Kind == EHotbarItemKind::Empty);
				const UTestItemDragVisualWidget* Visual = Screen->GetTestVisual();
				TestTrue(TEXT("the visual is masked"), Visual == nullptr || IsMasked(Visual->GetVisibility()));
				TestFalse(TEXT("the hover is forgotten (A throws nothing)"), Fx.Cursor->DropHovered(false));
				ExpectSlot(*this, TEXT("origin slot untouched by the refused throw"), Fx.Read(Inv, 2), EResourceType::Wheat, 5);
				TestEqual(TEXT("nothing thrown"), Fx.Thrown->Num(), 0);
			});
		}

		// Review criterion (a): changing the tab of a VISIBLE screen with a held stack returns the stack and clears the hover first, so a right
		// click outside any slot in the other tab throws nothing.
		// Mutation (critical): SelectTab does not return the stack -> the origin slot / cursor lines red and the right click throws 1 (the
		//           "nothing thrown" line red); SelectTab keeps the hover -> the DropHovered line red.
		It("changing the tab with a held stack returns it clears the hover and a right click outside throws nothing", [this]()
		{
			if (!bReady || !Fx.PutInv(*this, EResourceType::Wheat, 5, 2)) { return; }
			Fx.Listen();
			UTestCursorScreenWidget* Screen = MakeScreen();
			TestTrue(TEXT("harness: the half (3) is taken"), Fx.Cursor->RightClickSlot(Inv, 2));
			Fx.Cursor->SetHoveredSlot(Inv, 2);

			Screen->SelectTab(EInventoryTab::Servants);

			TestTrue(TEXT("the tab did change"), Screen->GetSelectedTab() == EInventoryTab::Servants);
			ExpectSlot(*this, TEXT("origin slot has its 5 back"), Fx.Read(Inv, 2), EResourceType::Wheat, 5);
			TestTrue(TEXT("the cursor is empty"), Fx.Cursor->GetCursorStack().Kind == EHotbarItemKind::Empty);
			TestFalse(TEXT("the hover is forgotten"), Fx.Cursor->DropHovered(false));
			Screen->CallNativeMouseButtonDown(EKeys::RightMouseButton);
			TestEqual(TEXT("a right click outside any slot throws nothing"), Fx.Thrown->Num(), 0);
			ExpectSlot(*this, TEXT("origin slot untouched"), Fx.Read(Inv, 2), EResourceType::Wheat, 5);
		});

		// Mutation (critical): opening (or keeping open) also returns the stack -> the cursor line red.
		It("does not return the stack while the screen stays visible", [this]()
		{
			if (!bReady || !Fx.PutInv(*this, EResourceType::Wheat, 5, 0)) { return; }
			UTestCursorScreenWidget* Screen = MakeScreen();
			TestTrue(TEXT("harness: the half (3) is taken"), Fx.Cursor->RightClickSlot(Inv, 0));
			Screen->SetVisibility(ESlateVisibility::Visible);
			Screen->CallNativeTick();
			ExpectSlot(*this, TEXT("the stack is still held"), Fx.Cursor->GetCursorStack(), EResourceType::Wheat, 3);
		});

		// Spec: "ReturnCursorStack pendant le demontage du monde : rien n'est spawne, pas d'ensure" (CLAUDE.md section 8: bIsTearingDown).
		// Mutation (critical): the guard is removed: the stack that fits nowhere is thrown while the world dies -> the "no throw" line red.
		It("closing the screen while the world is being torn down throws nothing", [this]()
		{
			if (!bReady || !HoldStackThatFitsNowhere()) { return; }
			Fx.Listen();
			UTestCursorScreenWidget* Screen = MakeScreen();
			{
				FCursorTearingDownGuard Guard(Fx.World);
				Screen->SetVisibility(ESlateVisibility::Collapsed);
			}
			TestEqual(TEXT("no throw announced during the teardown"), Fx.Thrown->Num(), 0);
		});

		// Sanity of the setup above: outside a teardown the very same closing DOES throw (otherwise the previous test proves nothing).
		It("closing the screen with a stack that fits nowhere throws it once outside a teardown", [this]()
		{
			if (!bReady || !HoldStackThatFitsNowhere()) { return; }
			Fx.Listen();
			UTestCursorScreenWidget* Screen = MakeScreen();
			Screen->SetVisibility(ESlateVisibility::Collapsed);
			if (!TestEqual(TEXT("one throw announced"), Fx.Thrown->Num(), 1)) { return; }
			TestEqual(TEXT("the whole stack"), Fx.Thrown->Amounts[0], 3);
		});
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	Describe("UInventoryScreenWidget right click outside any slot", [this]()
	{
		// Mutation (critical): the screen ignores the right button, or throws on the left one, or throws the whole stack -> the amounts red;
		//           an empty cursor throws something -> the last lines red.
		It("throws 1 of the held stack on a right click and ignores the left button and an empty cursor", [this]()
		{
			if (!bReady || !Fx.PutInv(*this, EResourceType::Wheat, 5, 0)) { return; }
			Fx.Listen();
			UTestCursorScreenWidget* Screen = MakeScreen();

			Screen->CallNativeMouseButtonDown(EKeys::RightMouseButton);
			TestEqual(TEXT("an empty cursor: nothing thrown"), Fx.Thrown->Num(), 0);

			TestTrue(TEXT("harness: the half (3) is taken"), Fx.Cursor->RightClickSlot(Inv, 0));
			Screen->CallNativeMouseButtonDown(EKeys::LeftMouseButton);
			TestEqual(TEXT("the left button throws nothing"), Fx.Thrown->Num(), 0);
			ExpectSlot(*this, TEXT("cursor untouched by the left button"), Fx.Cursor->GetCursorStack(), EResourceType::Wheat, 3);

			Screen->CallNativeMouseButtonDown(EKeys::RightMouseButton);
			if (!TestEqual(TEXT("the right button throws"), Fx.Thrown->Num(), 1)) { return; }
			TestTrue(TEXT("a Wheat"), Fx.Thrown->Types[0] == EResourceType::Wheat);
			TestEqual(TEXT("a single item"), Fx.Thrown->Amounts[0], 1);
			ExpectSlot(*this, TEXT("cursor"), Fx.Cursor->GetCursorStack(), EResourceType::Wheat, 2);
		});
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	Describe("Controller handlers of the inventory tab actions", [this]()
	{
		// Spec: "1 a 9 echangent le slot survole avec la barre" and the 0-based index of SwapHoveredWithHotbar (key 1 = index 0).
		// Mutation (critical): the key number is passed as the index without the -1 (key 3 hits bar slot 3, key 9 is an invalid index and
		//           does nothing) -> the slot lines red; the value is ignored -> red.
		It("keys 1 3 and 9 swap the hovered slot with the bar slots 0 2 and 8", [this]()
		{
			// Bar slot 0 holds another type than slot 2 on purpose: the second swap must exchange, not merge.
			if (!bReady || !Fx.PutBar(*this, EResourceType::Bone, 2, 0) || !Fx.PutBar(*this, EResourceType::Seed, 4, 2) || !Fx.PutBar(*this, EResourceType::Wood, 9, 3)
				|| !Fx.PutBar(*this, EResourceType::Stone, 3, 1) || !Fx.PutInv(*this, EResourceType::Wheat, 5, 0)) { return; }
			Fx.Cursor->SetHoveredSlot(Inv, 0);

			Controller->PressHotbarSwap(3.0f);
			ExpectSlot(*this, TEXT("key 3: hovered slot receives bar slot 2"), Fx.Read(Inv, 0), EResourceType::Seed, 4);
			ExpectSlot(*this, TEXT("key 3: bar slot 2 receives the Wheat"), Fx.Read(Bar, 2), EResourceType::Wheat, 5);
			ExpectSlot(*this, TEXT("key 3: bar slot 3 (neighbour) untouched"), Fx.Read(Bar, 3), EResourceType::Wood, 9);

			Controller->PressHotbarSwap(1.0f);
			ExpectSlot(*this, TEXT("key 1: hovered slot receives bar slot 0"), Fx.Read(Inv, 0), EResourceType::Bone, 2);
			ExpectSlot(*this, TEXT("key 1: bar slot 0 receives the previous content"), Fx.Read(Bar, 0), EResourceType::Seed, 4);

			// Key 9 is bar slot 8, the Remote: a bar slot swaps with it (bar <-> bar), the Remote goes to the hovered bar slot.
			Fx.Cursor->SetHoveredSlot(Bar, 1);
			Controller->PressHotbarSwap(9.0f);
			TestTrue(TEXT("key 9: the Remote is now in bar slot 1"), Fx.Read(Bar, 1).Kind == EHotbarItemKind::Remote);
			ExpectSlot(*this, TEXT("key 9: bar slot 8 holds the Stone"), Fx.Read(Bar, RemoteIndex), EResourceType::Stone, 3);
		});

		// Spec 10b: the Staff (bar slot 7, key 8) never leaves the bar. Key 8 over an INVENTORY slot is refused whatever it holds (stack or empty),
		// key 8 over a BAR slot swaps the two slots (bar <-> bar).
		// Mutation (critical): key 8 treats the Staff like a resource (the exemption of unique items only covers the Remote) -> the Staff enters
		//           the inventory slot: the "unchanged" lines and the Staff lines red; key 8 over a bar slot refused -> the last lines red.
		It("key 8 never takes the Staff into the inventory and swaps it with a hovered bar slot", [this]()
		{
			if (!bReady || !Fx.PutBar(*this, EResourceType::Seed, 4, 2) || !Fx.PutInv(*this, EResourceType::Wheat, 5, 0)) { return; }
			Fx.Cursor->SetHoveredSlot(Inv, 0);
			FSnapshot Before = Fx.Capture();
			Controller->PressHotbarSwap(8.0f);
			Fx.ExpectSame(*this, TEXT("key 8 over an inventory stack"), Before);
			Fx.Cursor->SetHoveredSlot(Inv, 3);
			Controller->PressHotbarSwap(8.0f);
			Fx.ExpectSame(*this, TEXT("key 8 over an empty inventory slot"), Before);
			TestTrue(TEXT("the Staff is still in its slot"), Fx.Read(Bar, StaffIndex).Kind == EHotbarItemKind::Staff);

			Fx.Cursor->SetHoveredSlot(Bar, 2);
			Controller->PressHotbarSwap(8.0f);
			TestTrue(TEXT("key 8 over a bar slot: the Staff is now in bar slot 2"), Fx.Read(Bar, 2).Kind == EHotbarItemKind::Staff);
			ExpectSlot(*this, TEXT("key 8 over a bar slot: the Seed went to slot 7"), Fx.Read(Bar, StaffIndex), EResourceType::Seed, 4);
		});

		// Mutation: 0 or 10 are mapped to a slot (modulo / clamp) -> the unchanged lines red.
		It("a key number out of 1 to 9 does nothing", [this]()
		{
			if (!bReady || !Fx.PutBar(*this, EResourceType::Seed, 2, 0) || !Fx.PutInv(*this, EResourceType::Wheat, 5, 0)) { return; }
			Fx.Cursor->SetHoveredSlot(Inv, 0);
			const FSnapshot Before = Fx.Capture();
			Controller->PressHotbarSwap(0.0f);
			Controller->PressHotbarSwap(10.0f);
			Controller->PressHotbarSwap(-1.0f);
			Fx.ExpectSame(*this, TEXT("out of range keys"), Before);
		});

		// Mutation (critical): A and Ctrl + A are crossed (A throws the stack) or one of them is not wired -> the amounts red.
		It("A throws 1 and Ctrl + A the whole hovered pile", [this]()
		{
			if (!bReady || !Fx.PutInv(*this, EResourceType::Wheat, 5, 0)) { return; }
			Fx.Listen();
			Fx.Cursor->SetHoveredSlot(Inv, 0);
			Controller->PressDropOne();
			ExpectSlot(*this, TEXT("after A"), Fx.Read(Inv, 0), EResourceType::Wheat, 4);
			Controller->PressDropStack();
			ExpectSlot(*this, TEXT("after Ctrl + A"), Fx.Read(Inv, 0), EResourceType::Wheat, 0);
			if (!TestEqual(TEXT("two throws heard"), Fx.Thrown->Num(), 2)) { return; }
			TestEqual(TEXT("A: 1 item"), Fx.Thrown->Amounts[0], 1);
			TestEqual(TEXT("Ctrl + A: the 4 remaining at once"), Fx.Thrown->Amounts[1], 4);
		});

		// Decision 1 of Timeo: 1-9, A and Ctrl + A are ignored while a stack is held (through the controller too).
		It("1-9 A and Ctrl + A are ignored while a stack is held", [this]()
		{
			if (!bReady || !Fx.PutBar(*this, EResourceType::Seed, 2, 0) || !Fx.PutInv(*this, EResourceType::Wheat, 5, 0)
				|| !Fx.PutInv(*this, EResourceType::Stone, 4, 1)) { return; }
			Fx.Listen();
			TestTrue(TEXT("harness: the half (3) is taken"), Fx.Cursor->RightClickSlot(Inv, 0));
			Fx.Cursor->SetHoveredSlot(Inv, 1);
			const FSnapshot Before = Fx.Capture();
			Controller->PressHotbarSwap(1.0f);
			Controller->PressDropOne();
			Controller->PressDropStack();
			Fx.ExpectSame(*this, TEXT("held stack"), Before);
			TestEqual(TEXT("nothing thrown"), Fx.Thrown->Num(), 0);
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
