// Automation Spec for the "Minecraft style" manipulation of the inventory, (documentation-technique.md, sections 4 "UInventoryCursorSubsystem" and 15):
// UInventoryCursorSubsystem (held stack, hover, right / left click, throws, 1-9 swap, return at closing), the throw side
// (AResourceDrop::SpawnDropAt, ASpooky_SporesCharacter::ComputeThrow and the Character that spawns the drop).
// Written from the specified behaviour (acceptance criteria, edge cases, exposed API) and the public headers only. Never from the implementation.
// The extensions of UHotbarSubsystem (SetActiveSlot, TryQuickMove, TryTakeFromSlot, TryPutIntoSlot) are in HotbarSpec.cpp.
//
// World: FTestWorldWrapper Game world with BeginPlay done (Tests/InventoryCursorTestHelpers.h, CursorTest::FFixture): a small inventory (4 slots
// of 10 unless stated), the default bar (Staff at index 7, Remote at index 8). The throw listener is bound only by the tests that want a throw to be acceptable.
// Every test lists its mutation (critical ones) : the change of behaviour that must turn it red.
//
// Not automated here (spec, "Hors perimetre"): real Slate clicks, A / Ctrl + A key routing, 1-9 on AZERTY, the impulse during the pause,
// the look of the held stack. The impulse of SpawnDropAt is not read back either (the drop adds its own random pop: only the direction
// given to ComputeThrow is testable).
//
// Assumptions that the spec does not state (also listed in the report):
//   - a merge that adds nothing (full target) and a click that changes nothing answer false ("bool = the operation took place");
//   - "premier slot libre" at closing is the player's pickup order (hotbar first): the tests only require "not thrown, not lost, not at the
//     origin", never a container;
//   - 1-9 merge: the direction of the merge is not stated, the test only requires "merged up to the stack max, total kept".

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/InventoryCursorTestHelpers.h"
#include "Tests/SettingsTestHelpers.h"
#include "Core/Character/Spooky_SporesCharacter.h"
#include "Inventory/BaseInventorySubsystem.h"
#include "Inventory/HotbarSubsystem.h"
#include "Inventory/InventoryCursorSubsystem.h"
#include "Resources/ResourceDrop.h"
#include "Resources/ResourceTypes.h"
#include "Settings/SettingsCatalog.h"
#include "Settings/SettingsSubsystem.h"
#include "Tests/SaveTestParticipants.h"
#include "Tests/ServantFieldTestHelpers.h"
#include "Components/StaticMeshComponent.h"
#include "UObject/UnrealType.h"
#include "EngineUtils.h"
#include "Engine/World.h"
#include "UObject/StrongObjectPtr.h"
#include "Tests/AutomationCommon.h"

namespace InvCursorSpecPrivate
{
	constexpr EItemContainer Inv = EItemContainer::Inventory;
	constexpr EItemContainer Bar = EItemContainer::Hotbar;
	// The Remote of a new game.
	constexpr int32 RemoteIndex = 8;

	struct FHalfCase
	{
		int32 Pile;
		int32 CursorGets;
		int32 SlotKeeps;
	};

	// The mesh of a drop (protected member MeshComponent), read by reflection like the other drop specs.
	const UStaticMeshComponent* ReadDropMeshOf(const AResourceDrop* Drop)
	{
		const FObjectProperty* Property = Drop != nullptr ? FindFProperty<FObjectProperty>(AResourceDrop::StaticClass(), TEXT("MeshComponent")) : nullptr;
		return Property != nullptr ? Cast<UStaticMeshComponent>(Property->GetObjectPropertyValue_InContainer(Drop)) : nullptr;
	}
}

BEGIN_DEFINE_SPEC(FInventoryCursorSpec, "SpookySpores.Inventory.Cursor",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

	CursorTest::FFixture Fx;
	bool bReady = false;

END_DEFINE_SPEC(FInventoryCursorSpec)

void FInventoryCursorSpec::Define()
{
	using namespace CursorTest;
	using namespace InvCursorSpecPrivate;

	BeforeEach([this]()
	{
		bReady = Fx.Begin(*this, 4, 10);
	});

	AfterEach([this]()
	{
		Fx.End();
		bReady = false;
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	Describe("RightClickSlot with an empty cursor", [this]()
	{
		const TArray<FHalfCase> Cases = { { 5, 3, 2 }, { 4, 2, 2 }, { 1, 1, 0 } };
		for (const FHalfCase& Case : Cases)
		{
			// Mutation (critical): the half is rounded DOWN (5 -> 2 in the cursor, 3 left) or to the nearest (5 -> 2 or 3 by the rule) -> the
			//           "5" line red; a pile of 1 gives 0 (floor) and the cursor stays empty -> the "1" line red; the slot is not reduced
			//           (the item is duplicated) or emptied (lost) -> the slot line red.
			It(*FString::Printf(TEXT("a pile of %d gives %d to the cursor and leaves %d in the slot"), Case.Pile, Case.CursorGets, Case.SlotKeeps), [this, Case]()
			{
				if (!bReady || !Fx.PutInv(*this, EResourceType::Wheat, Case.Pile, 1)) { return; }
				TestTrue(TEXT("the right click took place"), Fx.Cursor->RightClickSlot(Inv, 1));
				ExpectSlot(*this, TEXT("cursor"), Fx.Cursor->GetCursorStack(), EResourceType::Wheat, Case.CursorGets);
				ExpectSlot(*this, TEXT("slot"), Fx.Read(Inv, 1), EResourceType::Wheat, Case.SlotKeeps);
				TestEqual(TEXT("nothing created nor lost"), Fx.TotalOf(EResourceType::Wheat), Case.Pile);
			});
		}

		It("works on the hotbar too", [this]()
		{
			if (!bReady || !Fx.PutBar(*this, EResourceType::Seed, 5, 2)) { return; }
			TestTrue(TEXT("the right click on a bar slot took place"), Fx.Cursor->RightClickSlot(Bar, 2));
			ExpectSlot(*this, TEXT("cursor"), Fx.Cursor->GetCursorStack(), EResourceType::Seed, 3);
			ExpectSlot(*this, TEXT("bar slot 2"), Fx.Read(Bar, 2), EResourceType::Seed, 2);
		});

		// Mutation (critical): the Remote is split or taken (the cursor would hold a Remote, which is never allowed) -> the refusal / cursor lines red;
		//           an empty slot gives a ghost stack of 0 or throws -> the refusal lines red; an invalid index crashes or is accepted -> red.
		It("refuses an empty slot the Remote and an invalid index and changes nothing", [this]()
		{
			if (!bReady || !Fx.PutInv(*this, EResourceType::Wheat, 5, 0)) { return; }
			Fx.Listen();
			const FSnapshot Before = Fx.Capture();
			TestFalse(TEXT("empty inventory slot"), Fx.Cursor->RightClickSlot(Inv, 3));
			TestFalse(TEXT("empty bar slot"), Fx.Cursor->RightClickSlot(Bar, 0));
			TestFalse(TEXT("the Remote is never divided"), Fx.Cursor->RightClickSlot(Bar, RemoteIndex));
			TestFalse(TEXT("inventory index -1"), Fx.Cursor->RightClickSlot(Inv, -1));
			TestFalse(TEXT("inventory index past the end"), Fx.Cursor->RightClickSlot(Inv, 99));
			TestFalse(TEXT("bar index past the end"), Fx.Cursor->RightClickSlot(Bar, 9));
			Fx.ExpectSame(*this, TEXT("after the refused right clicks"), Before);
			TestTrue(TEXT("the Remote is still in its slot"), Fx.Read(Bar, RemoteIndex).Kind == EHotbarItemKind::Remote);
			TestEqual(TEXT("nothing was thrown"), Fx.Thrown->Num(), 0);
		});
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	Describe("RightClickSlot with a held stack", [this]()
	{
		// Mutation (critical): the click puts the whole cursor (or 2) instead of 1 -> the amounts red; it does not decrease the cursor (item
		//           duplicated) -> the cursor lines red; the last item leaves a stack of 0 instead of an empty cursor -> the Kind line red.
		It("puts 1 per click into an empty slot then into the same type until the cursor is empty", [this]()
		{
			if (!bReady || !Fx.PutInv(*this, EResourceType::Wheat, 5, 0)) { return; }
			TestTrue(TEXT("harness: the half (3) is taken"), Fx.Cursor->RightClickSlot(Inv, 0));

			TestTrue(TEXT("empty slot accepts 1"), Fx.Cursor->RightClickSlot(Inv, 1));
			ExpectSlot(*this, TEXT("slot 1"), Fx.Read(Inv, 1), EResourceType::Wheat, 1);
			ExpectSlot(*this, TEXT("cursor"), Fx.Cursor->GetCursorStack(), EResourceType::Wheat, 2);

			TestTrue(TEXT("same type with room accepts 1"), Fx.Cursor->RightClickSlot(Inv, 0));
			ExpectSlot(*this, TEXT("slot 0 (2 + 1)"), Fx.Read(Inv, 0), EResourceType::Wheat, 3);
			ExpectSlot(*this, TEXT("cursor"), Fx.Cursor->GetCursorStack(), EResourceType::Wheat, 1);

			TestTrue(TEXT("a bar slot accepts 1 too (last item)"), Fx.Cursor->RightClickSlot(Bar, 0));
			ExpectSlot(*this, TEXT("bar slot 0"), Fx.Read(Bar, 0), EResourceType::Wheat, 1);
			TestTrue(TEXT("the cursor is empty now"), Fx.Cursor->GetCursorStack().Kind == EHotbarItemKind::Empty);
			TestEqual(TEXT("nothing created nor lost"), Fx.TotalOf(EResourceType::Wheat), 5);
		});

		// Mutation (critical): a different type is accepted (swapped or merged: the item types are mixed) -> the first refusal line / unchanged red;
		//           a full pile receives 1 anyway (11 in a pile of 10) -> the second line red; the Remote slot accepts the resource -> third line red.
		It("refuses another type a full pile and the Remote and changes nothing", [this]()
		{
			if (!bReady || !Fx.PutInv(*this, EResourceType::Wheat, 5, 0) || !Fx.PutInv(*this, EResourceType::Stone, 4, 1)
				|| !Fx.PutInv(*this, EResourceType::Wheat, 10, 2)) { return; }
			TestTrue(TEXT("harness: the half (3) is taken"), Fx.Cursor->RightClickSlot(Inv, 0));
			const FSnapshot Before = Fx.Capture();

			TestFalse(TEXT("another type is refused (the spec only allows an empty slot or the same type)"), Fx.Cursor->RightClickSlot(Inv, 1));
			TestFalse(TEXT("a full pile of the same type is refused"), Fx.Cursor->RightClickSlot(Inv, 2));
			TestFalse(TEXT("the Remote slot is refused"), Fx.Cursor->RightClickSlot(Bar, RemoteIndex));
			TestFalse(TEXT("an invalid index is refused"), Fx.Cursor->RightClickSlot(Inv, 42));
			Fx.ExpectSame(*this, TEXT("after the refused right clicks"), Before);
			TestTrue(TEXT("the Remote is still in its slot"), Fx.Read(Bar, RemoteIndex).Kind == EHotbarItemKind::Remote);
		});
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	Describe("LeftClickSlot with a held stack", [this]()
	{
		// Mutation (critical): the empty slot receives only 1 (copy of the right click) or the cursor is not emptied (duplicate) -> red.
		It("puts the whole stack into an empty slot", [this]()
		{
			if (!bReady || !Fx.PutInv(*this, EResourceType::Wheat, 5, 0)) { return; }
			TestTrue(TEXT("harness: the half (3) is taken"), Fx.Cursor->RightClickSlot(Inv, 0));
			TestTrue(TEXT("the left click took place"), Fx.Cursor->LeftClickSlot(Inv, 2));
			ExpectSlot(*this, TEXT("slot 2"), Fx.Read(Inv, 2), EResourceType::Wheat, 3);
			TestTrue(TEXT("the cursor is empty"), Fx.Cursor->GetCursorStack().Kind == EHotbarItemKind::Empty);
			TestEqual(TEXT("nothing created nor lost"), Fx.TotalOf(EResourceType::Wheat), 5);
		});

		// Mutation (critical): the merge ignores the stack max (slot 13) or loses the surplus, or empties the cursor -> the amounts red;
		//           the reduced cursor is not kept (3 stays at 5) -> the cursor line red; an exact fit leaves a ghost cursor of 0 -> the Kind line red.
		It("merges the same type up to the stack max and keeps the rest at the cursor", [this]()
		{
			if (!bReady || !Fx.PutInv(*this, EResourceType::Wheat, 10, 0) || !Fx.PutInv(*this, EResourceType::Wheat, 8, 1)) { return; }
			TestTrue(TEXT("harness: the half (5) is taken"), Fx.Cursor->RightClickSlot(Inv, 0));
			TestTrue(TEXT("the merge took place"), Fx.Cursor->LeftClickSlot(Inv, 1));
			ExpectSlot(*this, TEXT("slot 1 (8 + 2 = max)"), Fx.Read(Inv, 1), EResourceType::Wheat, 10);
			ExpectSlot(*this, TEXT("cursor keeps the rest"), Fx.Cursor->GetCursorStack(), EResourceType::Wheat, 3);
			TestEqual(TEXT("nothing created nor lost"), Fx.TotalOf(EResourceType::Wheat), 18);

			// Exact fit: 3 onto a pile of 7.
			if (!Fx.PutInv(*this, EResourceType::Wheat, 7, 2)) { return; }
			TestTrue(TEXT("the exact merge took place"), Fx.Cursor->LeftClickSlot(Inv, 2));
			ExpectSlot(*this, TEXT("slot 2 (7 + 3 = max)"), Fx.Read(Inv, 2), EResourceType::Wheat, 10);
			TestTrue(TEXT("the cursor is empty after an exact fit"), Fx.Cursor->GetCursorStack().Kind == EHotbarItemKind::Empty);
		});

		// Mutation (critical): a different type is merged or refused instead of swapped -> the slot / cursor lines red; the swap loses one of
		//           the two stacks (the slot content does not come to the cursor) -> the cursor line red.
		It("swaps with another type: the slot content comes to the cursor", [this]()
		{
			if (!bReady || !Fx.PutInv(*this, EResourceType::Wheat, 5, 0) || !Fx.PutInv(*this, EResourceType::Stone, 4, 1)) { return; }
			TestTrue(TEXT("harness: the half (3) is taken"), Fx.Cursor->RightClickSlot(Inv, 0));
			TestTrue(TEXT("the swap took place"), Fx.Cursor->LeftClickSlot(Inv, 1));
			ExpectSlot(*this, TEXT("slot 1 receives the cursor"), Fx.Read(Inv, 1), EResourceType::Wheat, 3);
			ExpectSlot(*this, TEXT("cursor receives the slot content"), Fx.Cursor->GetCursorStack(), EResourceType::Stone, 4);
			TestEqual(TEXT("Wheat kept"), Fx.TotalOf(EResourceType::Wheat), 5);
			TestEqual(TEXT("Stone kept"), Fx.TotalOf(EResourceType::Stone), 4);
		});

		// Edge cases: nothing held (the drag handles that case), a full pile of the same type, the Remote (the cursor never holds it).
		It("does nothing without a held stack and refuses a full pile and the Remote", [this]()
		{
			if (!bReady || !Fx.PutInv(*this, EResourceType::Wheat, 10, 0) || !Fx.PutInv(*this, EResourceType::Wheat, 5, 1)) { return; }
			FSnapshot Before = Fx.Capture();
			TestFalse(TEXT("empty cursor: nothing to put"), Fx.Cursor->LeftClickSlot(Inv, 0));
			TestFalse(TEXT("empty cursor on the Remote"), Fx.Cursor->LeftClickSlot(Bar, RemoteIndex));
			Fx.ExpectSame(*this, TEXT("empty cursor"), Before);

			TestTrue(TEXT("harness: the half (3) is taken"), Fx.Cursor->RightClickSlot(Inv, 1));
			Before = Fx.Capture();
			TestFalse(TEXT("a full pile accepts nothing"), Fx.Cursor->LeftClickSlot(Inv, 0));
			TestFalse(TEXT("the Remote slot is refused (it would come to the cursor)"), Fx.Cursor->LeftClickSlot(Bar, RemoteIndex));
			Fx.ExpectSame(*this, TEXT("full pile and Remote"), Before);
			TestTrue(TEXT("the Remote is still in its slot"), Fx.Read(Bar, RemoteIndex).Kind == EHotbarItemKind::Remote);
		});
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	Describe("ReturnCursorStack", [this]()
	{
		// Mutation (critical): the stack is lost (the origin is not refilled: 2 left instead of 5) or the cursor is not cleared -> red;
		//           the return throws although the origin can take it -> the "nothing thrown" line red.
		It("gives the stack back to its origin slot when it can take it", [this]()
		{
			if (!bReady || !Fx.PutInv(*this, EResourceType::Wheat, 5, 2)) { return; }
			Fx.Listen();
			TestTrue(TEXT("harness: the half (3) is taken"), Fx.Cursor->RightClickSlot(Inv, 2));
			Fx.Cursor->ReturnCursorStack();
			ExpectSlot(*this, TEXT("origin slot"), Fx.Read(Inv, 2), EResourceType::Wheat, 5);
			TestTrue(TEXT("the cursor is empty"), Fx.Cursor->GetCursorStack().Kind == EHotbarItemKind::Empty);
			TestEqual(TEXT("nothing thrown"), Fx.Thrown->Num(), 0);
		});

		// Mutation (critical): the origin container is forgotten (the stack goes to the inventory or to the first free slot, bar slot 0)
		//           -> the "bar slot 3" line red.
		It("remembers the container of the origin (a bar slot 3 goes back to the bar slot 3)", [this]()
		{
			if (!bReady || !Fx.PutBar(*this, EResourceType::Seed, 5, 3)) { return; }
			Fx.Listen();
			TestTrue(TEXT("harness: the half (3) is taken from the bar"), Fx.Cursor->RightClickSlot(Bar, 3));
			Fx.Cursor->ReturnCursorStack();
			ExpectSlot(*this, TEXT("bar slot 3"), Fx.Read(Bar, 3), EResourceType::Seed, 5);
			ExpectSlot(*this, TEXT("bar slot 0 stays empty"), Fx.Read(Bar, 0), EResourceType::Seed, 0);
			TestEqual(TEXT("nothing in the inventory"), Fx.Inventory->GetResourceCount(EResourceType::Seed), 0);
		});

		// Mutation (critical): an origin slot taken by another item is overwritten (the other item is lost) -> the Stone line red; the stack is
		//           thrown although there is room -> the "nothing thrown" line red; the stack is lost -> the total line red.
		It("goes to a free slot when the origin is taken by another type: nothing is overwritten nor thrown", [this]()
		{
			if (!bReady || !Fx.PutInv(*this, EResourceType::Wheat, 1, 0)) { return; }
			Fx.Listen();
			TestTrue(TEXT("harness: the single item goes to the cursor"), Fx.Cursor->RightClickSlot(Inv, 0));
			TestTrue(TEXT("harness: the origin slot is empty now"), Fx.Read(Inv, 0).Kind == EHotbarItemKind::Empty);
			if (!Fx.PutInv(*this, EResourceType::Stone, 4, 0)) { return; }

			Fx.Cursor->ReturnCursorStack();
			ExpectSlot(*this, TEXT("origin slot keeps its new content"), Fx.Read(Inv, 0), EResourceType::Stone, 4);
			TestEqual(TEXT("the Wheat is in the stock of the player (a free slot)"), Fx.Hotbar->GetPlayerResourceCount(EResourceType::Wheat), 1);
			TestTrue(TEXT("the cursor is empty"), Fx.Cursor->GetCursorStack().Kind == EHotbarItemKind::Empty);
			TestEqual(TEXT("nothing thrown"), Fx.Thrown->Num(), 0);
		});

		// Mutation: the origin takes the whole stack without respecting the stack max (13) or the surplus is thrown/lost -> the amounts red;
		//           no fallback to the free slot -> the total line red.
		It("fills the origin up to its max then puts the rest in a free slot", [this]()
		{
			if (!bReady || !Fx.PutInv(*this, EResourceType::Wheat, 10, 0)) { return; }
			Fx.Listen();
			TestTrue(TEXT("harness: the half (5) is taken"), Fx.Cursor->RightClickSlot(Inv, 0));
			if (!Fx.PutInv(*this, EResourceType::Wheat, 3, 0)) { return; } // origin: 5 + 3 = 8, room for 2 only
			Fx.Cursor->ReturnCursorStack();
			ExpectSlot(*this, TEXT("origin slot is full"), Fx.Read(Inv, 0), EResourceType::Wheat, 10);
			TestEqual(TEXT("the 3 others are in the stock (13 in all)"), Fx.Hotbar->GetPlayerResourceCount(EResourceType::Wheat), 13);
			TestTrue(TEXT("the cursor is empty"), Fx.Cursor->GetCursorStack().Kind == EHotbarItemKind::Empty);
			TestEqual(TEXT("nothing thrown"), Fx.Thrown->Num(), 0);
		});

		// Mutation (critical): the stack is lost instead of thrown (no event) or thrown by pieces (several events) or its amount is wrong -> the
		//           heard lines red; the stack is both thrown and kept (duplicated) -> the cursor / total lines red.
		It("throws the whole stack once when it fits nowhere", [this]()
		{
			if (!bReady) { return; }
			Fx.Inventory->Configure(2, 10, TMap<EResourceType, int32>()); // 2 slots: easy to fill (EMPTIES the inventory)
			// Full bar (the 7 free slots hold Bone: the Staff and the Remote hold the others), then inventory: slot 0 Wheat, slot 1 Stone (full).
			for (int32 Index = 0; Index < 7; ++Index)
			{
				if (!Fx.PutBar(*this, EResourceType::Bone, 10, Index)) { return; }
			}
			if (!Fx.PutInv(*this, EResourceType::Wheat, 5, 0) || !Fx.PutInv(*this, EResourceType::Stone, 10, 1)) { return; }
			Fx.Listen();
			TestTrue(TEXT("harness: the half (3) is taken"), Fx.Cursor->RightClickSlot(Inv, 0));
			if (!Fx.PutInv(*this, EResourceType::Wheat, 8, 0)) { return; } // origin full again: 2 + 8
			Fx.Cursor->ReturnCursorStack();

			if (!TestEqual(TEXT("exactly one throw"), Fx.Thrown->Num(), 1)) { return; }
			TestTrue(TEXT("it is a Wheat"), Fx.Thrown->Types[0] == EResourceType::Wheat);
			TestEqual(TEXT("with the whole stack (one drop = one stack)"), Fx.Thrown->Amounts[0], 3);
			TestTrue(TEXT("the cursor is empty"), Fx.Cursor->GetCursorStack().Kind == EHotbarItemKind::Empty);
			ExpectSlot(*this, TEXT("origin slot untouched"), Fx.Read(Inv, 0), EResourceType::Wheat, 10);
			ExpectSlot(*this, TEXT("other slot untouched"), Fx.Read(Inv, 1), EResourceType::Stone, 10);
		});

		// Spec edge case: no item lost without a pawn. (Header: the stack then stays at the cursor.)
		// Mutation (critical): the stack is dropped from the cursor and thrown into the void when nobody listens -> the "kept" lines red.
		It("keeps the stack at the cursor when it fits nowhere and nobody listens", [this]()
		{
			if (!bReady) { return; }
			Fx.Inventory->Configure(2, 10, TMap<EResourceType, int32>()); // 2 slots: easy to fill (EMPTIES the inventory)
			for (int32 Index = 0; Index < 7; ++Index)
			{
				if (!Fx.PutBar(*this, EResourceType::Bone, 10, Index)) { return; }
			}
			if (!Fx.PutInv(*this, EResourceType::Wheat, 5, 0) || !Fx.PutInv(*this, EResourceType::Stone, 10, 1)) { return; }
			TestTrue(TEXT("harness: the half (3) is taken"), Fx.Cursor->RightClickSlot(Inv, 0));
			if (!Fx.PutInv(*this, EResourceType::Wheat, 8, 0)) { return; }

			Fx.Cursor->ReturnCursorStack();
			ExpectSlot(*this, TEXT("the stack is still at the cursor"), Fx.Cursor->GetCursorStack(), EResourceType::Wheat, 3);
			TestEqual(TEXT("the total of Wheat is kept"), Fx.TotalOf(EResourceType::Wheat), 13);
		});

		It("does nothing with an empty cursor", [this]()
		{
			if (!bReady || !Fx.PutInv(*this, EResourceType::Wheat, 5, 0)) { return; }
			Fx.Listen();
			const FSnapshot Before = Fx.Capture();
			Fx.Cursor->ReturnCursorStack();
			Fx.ExpectSame(*this, TEXT("empty cursor"), Before);
			TestEqual(TEXT("nothing thrown"), Fx.Thrown->Num(), 0);
		});

		// Mutation (critical): one operation creates or loses an item (a merge that drops the surplus, a swap that overwrites, a throw that
		//           does not decrease the cursor...) -> the totals line of that step red; the final return loses the stack -> last lines red.
		It("keeps the sum of every type through a chain of clicks and the final return", [this]()
		{
			if (!bReady || !Fx.PutBar(*this, EResourceType::Seed, 6, 1) || !Fx.PutBar(*this, EResourceType::Wood, 3, 4)) { return; }
			if (!Fx.PutInv(*this, EResourceType::Wheat, 10, 0) || !Fx.PutInv(*this, EResourceType::Wheat, 4, 1)
				|| !Fx.PutInv(*this, EResourceType::Stone, 7, 2)) { return; }
			Fx.Listen();
			const TMap<EResourceType, int32> Expected = { { EResourceType::Wheat, 14 }, { EResourceType::Seed, 6 }, { EResourceType::Wood, 3 },
			                                              { EResourceType::Stone, 7 } };
			auto ExpectConserved = [this, &Expected](const TCHAR* Step)
			{
				for (const TPair<EResourceType, int32>& Pair : Expected)
				{
					TestEqual(*FString::Printf(TEXT("after %s: total of resource %d (inventory + bar + cursor + thrown)"), Step, static_cast<int32>(Pair.Key)),
					          Fx.TotalOf(Pair.Key), Pair.Value);
				}
			};

			TestTrue(TEXT("1: right click takes the half of Wheat 10"), Fx.Cursor->RightClickSlot(Inv, 0));
			ExpectSlot(*this, TEXT("1: cursor"), Fx.Cursor->GetCursorStack(), EResourceType::Wheat, 5);
			ExpectConserved(TEXT("step 1"));
			TestTrue(TEXT("2: left click on Stone swaps"), Fx.Cursor->LeftClickSlot(Inv, 2));
			ExpectSlot(*this, TEXT("2: cursor"), Fx.Cursor->GetCursorStack(), EResourceType::Stone, 7);
			ExpectConserved(TEXT("step 2"));
			TestTrue(TEXT("3: right click puts 1 Stone into an empty slot"), Fx.Cursor->RightClickSlot(Inv, 3));
			ExpectConserved(TEXT("step 3"));
			TestTrue(TEXT("4: throwing one"), Fx.Cursor->ThrowOneFromCursor());
			ExpectSlot(*this, TEXT("4: cursor"), Fx.Cursor->GetCursorStack(), EResourceType::Stone, 5);
			ExpectConserved(TEXT("step 4"));
			TestTrue(TEXT("5: left click merges into the Stone pile"), Fx.Cursor->LeftClickSlot(Inv, 3));
			TestTrue(TEXT("5: the cursor is empty"), Fx.Cursor->GetCursorStack().Kind == EHotbarItemKind::Empty);
			ExpectConserved(TEXT("step 5"));
			TestTrue(TEXT("6: right click on a bar pile"), Fx.Cursor->RightClickSlot(Bar, 1));
			ExpectConserved(TEXT("step 6"));
			TestTrue(TEXT("7: left click on a bar pile of another type swaps"), Fx.Cursor->LeftClickSlot(Bar, 4));
			ExpectConserved(TEXT("step 7"));
			Fx.Cursor->ReturnCursorStack();
			TestTrue(TEXT("8: the cursor is empty after the return"), Fx.Cursor->GetCursorStack().Kind == EHotbarItemKind::Empty);
			ExpectConserved(TEXT("the return"));
			TestEqual(TEXT("only the one thrown item left the inventory (Stone)"), Fx.Thrown->Num(), 1);
		});
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	Describe("DropHovered", [this]()
	{
		// Mutation (critical): bWholeStack is inverted or ignored (A throws the stack / Ctrl + A throws 1) -> the amounts red; the slot is not
		//           reduced (duplicate) or emptied for A -> the slot lines red; the amount of the event is the whole slot instead of what was
		//           removed -> the heard line red; a pile of 1 leaves a ghost 0 -> the empty-slot line red.
		It("removes 1 then the whole pile of the hovered slot and announces what left", [this]()
		{
			if (!bReady || !Fx.PutInv(*this, EResourceType::Wheat, 3, 0)) { return; }
			Fx.Listen();
			Fx.Cursor->SetHoveredSlot(Inv, 0);
			TestTrue(TEXT("A took place"), Fx.Cursor->DropHovered(false));
			ExpectSlot(*this, TEXT("slot after A"), Fx.Read(Inv, 0), EResourceType::Wheat, 2);
			TestTrue(TEXT("Ctrl + A took place"), Fx.Cursor->DropHovered(true));
			ExpectSlot(*this, TEXT("slot after Ctrl + A"), Fx.Read(Inv, 0), EResourceType::Wheat, 0);
			if (!TestEqual(TEXT("two throws heard"), Fx.Thrown->Num(), 2)) { return; }
			TestTrue(TEXT("first: Wheat"), Fx.Thrown->Types[0] == EResourceType::Wheat);
			TestEqual(TEXT("first: 1"), Fx.Thrown->Amounts[0], 1);
			TestEqual(TEXT("second: the 2 remaining at once (one drop = one stack)"), Fx.Thrown->Amounts[1], 2);

			// A pile of 1 thrown one by one leaves an empty slot.
			if (!Fx.PutInv(*this, EResourceType::Stone, 1, 0)) { return; }
			TestTrue(TEXT("A on a pile of 1"), Fx.Cursor->DropHovered(false));
			ExpectSlot(*this, TEXT("slot after A on a pile of 1"), Fx.Read(Inv, 0), EResourceType::Stone, 0);
			TestEqual(TEXT("Stone thrown"), Fx.Thrown->TotalOf(EResourceType::Stone), 1);
		});

		It("works on a bar slot", [this]()
		{
			if (!bReady || !Fx.PutBar(*this, EResourceType::Seed, 3, 2)) { return; }
			Fx.Listen();
			Fx.Cursor->SetHoveredSlot(Bar, 2);
			TestTrue(TEXT("Ctrl + A took place"), Fx.Cursor->DropHovered(true));
			ExpectSlot(*this, TEXT("bar slot 2"), Fx.Read(Bar, 2), EResourceType::Seed, 0);
			TestEqual(TEXT("Seed thrown"), Fx.Thrown->TotalOf(EResourceType::Seed), 3);
		});

		// Mutation (critical): the Remote can be thrown (the unique item is lost into the world) -> the Remote lines red; an empty slot or no
		//           hover throws 0 / crashes -> the refusal lines red.
		It("refuses without hover an empty slot and the Remote", [this]()
		{
			if (!bReady || !Fx.PutInv(*this, EResourceType::Wheat, 3, 0)) { return; }
			Fx.Listen();
			const FSnapshot Before = Fx.Capture();
			TestFalse(TEXT("no hovered slot: A"), Fx.Cursor->DropHovered(false));
			TestFalse(TEXT("no hovered slot: Ctrl + A"), Fx.Cursor->DropHovered(true));

			Fx.Cursor->SetHoveredSlot(Inv, 2);
			TestFalse(TEXT("empty slot: A"), Fx.Cursor->DropHovered(false));
			TestFalse(TEXT("empty slot: Ctrl + A"), Fx.Cursor->DropHovered(true));

			Fx.Cursor->SetHoveredSlot(Bar, RemoteIndex);
			TestFalse(TEXT("Remote: A"), Fx.Cursor->DropHovered(false));
			TestFalse(TEXT("Remote: Ctrl + A"), Fx.Cursor->DropHovered(true));

			Fx.ExpectSame(*this, TEXT("after the refused throws"), Before);
			TestTrue(TEXT("the Remote is still in its slot"), Fx.Read(Bar, RemoteIndex).Kind == EHotbarItemKind::Remote);
			TestEqual(TEXT("nothing thrown"), Fx.Thrown->Num(), 0);
		});

		// Spec: "refuse sans ecouteur", "aucune perte d'objet sans pawn".
		// Mutation (critical): the item is removed before the absence of listener is noticed (the pile is gone, nothing is announced) -> the
		//           slot line red; the throw is announced to nobody and reported true -> the "refused" line red.
		It("is refused without listener and removes nothing", [this]()
		{
			if (!bReady || !Fx.PutInv(*this, EResourceType::Wheat, 3, 0)) { return; }
			Fx.Cursor->SetHoveredSlot(Inv, 0);
			const FSnapshot Before = Fx.Capture();
			TestFalse(TEXT("A without listener"), Fx.Cursor->DropHovered(false));
			TestFalse(TEXT("Ctrl + A without listener"), Fx.Cursor->DropHovered(true));
			Fx.ExpectSame(*this, TEXT("without listener"), Before);

			Fx.Listen();
			TestTrue(TEXT("with a listener the same throw is accepted (the refusal was about the listener only)"), Fx.Cursor->DropHovered(false));
			ExpectSlot(*this, TEXT("slot"), Fx.Read(Inv, 0), EResourceType::Wheat, 2);
		});

		// Decision 1 of Timeo: 1-9, A and Ctrl + A are ignored while a stack is held.
		// Mutation (critical): the held stack does not block the throw (the hovered pile loses items while the cursor holds others) -> red.
		It("is ignored while a stack is held at the cursor", [this]()
		{
			if (!bReady || !Fx.PutInv(*this, EResourceType::Wheat, 5, 0) || !Fx.PutInv(*this, EResourceType::Stone, 4, 1)) { return; }
			Fx.Listen();
			TestTrue(TEXT("harness: the half (3) is taken"), Fx.Cursor->RightClickSlot(Inv, 0));
			Fx.Cursor->SetHoveredSlot(Inv, 1);
			const FSnapshot Before = Fx.Capture();
			TestFalse(TEXT("A is ignored"), Fx.Cursor->DropHovered(false));
			TestFalse(TEXT("Ctrl + A is ignored"), Fx.Cursor->DropHovered(true));
			Fx.ExpectSame(*this, TEXT("held stack"), Before);
			TestEqual(TEXT("nothing thrown"), Fx.Thrown->Num(), 0);
		});

		// Mutation: ClearHoveredSlot forgets whatever is hovered (the enter of the next cell comes first: the new hover is lost) -> the B line red;
		//           ClearHoveredSlot does nothing at all (stale hover) -> the "no hover" line red; ClearHover keeps the hover -> its line red.
		It("follows the hovered slot: a stale leave is ignored a real leave and ClearHover forget it", [this]()
		{
			if (!bReady || !Fx.PutInv(*this, EResourceType::Wheat, 5, 0) || !Fx.PutInv(*this, EResourceType::Stone, 5, 1)) { return; }
			Fx.Listen();
			Fx.Cursor->SetHoveredSlot(Inv, 0);
			Fx.Cursor->SetHoveredSlot(Inv, 1);
			Fx.Cursor->ClearHoveredSlot(Inv, 0); // the leave of the previous cell arrives after the enter of the next one
			TestTrue(TEXT("B is still hovered"), Fx.Cursor->DropHovered(false));
			ExpectSlot(*this, TEXT("slot B lost 1"), Fx.Read(Inv, 1), EResourceType::Stone, 4);
			ExpectSlot(*this, TEXT("slot A untouched"), Fx.Read(Inv, 0), EResourceType::Wheat, 5);

			Fx.Cursor->ClearHoveredSlot(Bar, 1); // same index, other container: not the hovered slot either
			TestTrue(TEXT("a leave of the same index in the other container does not clear"), Fx.Cursor->DropHovered(false));

			Fx.Cursor->ClearHoveredSlot(Inv, 1);
			TestFalse(TEXT("after the real leave nothing is hovered"), Fx.Cursor->DropHovered(false));

			Fx.Cursor->SetHoveredSlot(Inv, 0);
			Fx.Cursor->ClearHover();
			TestFalse(TEXT("ClearHover forgets the hovered slot"), Fx.Cursor->DropHovered(false));
			ExpectSlot(*this, TEXT("slot A untouched"), Fx.Read(Inv, 0), EResourceType::Wheat, 5);
		});
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	Describe("ThrowOneFromCursor", [this]()
	{
		// Mutation (critical): the whole cursor is thrown at once (amount 3) or the cursor is not reduced (duplicate) -> the amount / cursor lines
		//           red; the last item leaves a ghost 0 -> the Kind line red; an empty cursor throws -> the last lines red.
		It("throws 1 per call until the cursor is empty then does nothing", [this]()
		{
			if (!bReady || !Fx.PutInv(*this, EResourceType::Wheat, 5, 0)) { return; }
			Fx.Listen();
			TestTrue(TEXT("harness: the half (3) is taken"), Fx.Cursor->RightClickSlot(Inv, 0));
			TestTrue(TEXT("first throw"), Fx.Cursor->ThrowOneFromCursor());
			ExpectSlot(*this, TEXT("cursor"), Fx.Cursor->GetCursorStack(), EResourceType::Wheat, 2);
			TestTrue(TEXT("second throw"), Fx.Cursor->ThrowOneFromCursor());
			TestTrue(TEXT("third throw"), Fx.Cursor->ThrowOneFromCursor());
			TestTrue(TEXT("the cursor is empty"), Fx.Cursor->GetCursorStack().Kind == EHotbarItemKind::Empty);
			if (!TestEqual(TEXT("three throws heard"), Fx.Thrown->Num(), 3)) { return; }
			for (int32 Index = 0; Index < 3; ++Index)
			{
				TestTrue(TEXT("each is a Wheat"), Fx.Thrown->Types[Index] == EResourceType::Wheat);
				TestEqual(TEXT("each is a single item"), Fx.Thrown->Amounts[Index], 1);
			}
			TestFalse(TEXT("an empty cursor throws nothing"), Fx.Cursor->ThrowOneFromCursor());
			TestEqual(TEXT("still three throws"), Fx.Thrown->Num(), 3);
			ExpectSlot(*this, TEXT("origin slot untouched"), Fx.Read(Inv, 0), EResourceType::Wheat, 2);
		});

		// Mutation (critical): the item leaves the cursor before the absence of listener is noticed -> the cursor line red.
		It("is refused without listener and keeps the stack", [this]()
		{
			if (!bReady || !Fx.PutInv(*this, EResourceType::Wheat, 5, 0)) { return; }
			TestTrue(TEXT("harness: the half (3) is taken"), Fx.Cursor->RightClickSlot(Inv, 0));
			TestFalse(TEXT("no listener: refused"), Fx.Cursor->ThrowOneFromCursor());
			ExpectSlot(*this, TEXT("cursor untouched"), Fx.Cursor->GetCursorStack(), EResourceType::Wheat, 3);
			TestEqual(TEXT("the total is kept"), Fx.TotalOf(EResourceType::Wheat), 5);
		});
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	Describe("SwapHoveredWithHotbar", [this]()
	{
		// Mutation (critical): the key number is used as a 1-based index by the subsystem (2 -> slot 2 instead of 1... the test passes the 0-based
		//           index, so the swap hits the slot next to it) -> the bar slot lines red; the swap copies instead of exchanging -> totals red.
		It("exchanges the hovered slot with the targeted bar slot (0-based index)", [this]()
		{
			if (!bReady || !Fx.PutBar(*this, EResourceType::Seed, 4, 2) || !Fx.PutBar(*this, EResourceType::Wood, 9, 3)
				|| !Fx.PutInv(*this, EResourceType::Wheat, 5, 0)) { return; }
			Fx.Cursor->SetHoveredSlot(Inv, 0);
			TestTrue(TEXT("the swap took place"), Fx.Cursor->SwapHoveredWithHotbar(2));
			ExpectSlot(*this, TEXT("hovered slot receives the bar item"), Fx.Read(Inv, 0), EResourceType::Seed, 4);
			ExpectSlot(*this, TEXT("bar slot 2 receives the hovered item"), Fx.Read(Bar, 2), EResourceType::Wheat, 5);
			ExpectSlot(*this, TEXT("bar slot 3 (the neighbour) untouched"), Fx.Read(Bar, 3), EResourceType::Wood, 9);
			TestTrue(TEXT("the Remote untouched"), Fx.Read(Bar, RemoteIndex).Kind == EHotbarItemKind::Remote);
		});

		// Spec: "fusion si meme type" (the direction of the merge is not stated: only the sum and the max are checked).
		// Mutation (critical): the same type is swapped instead of merged (7 and 6 stay) -> the "10" line red; the merge ignores the stack max
		//           (13) or loses the surplus -> the lines red.
		It("merges the same type up to the stack max", [this]()
		{
			if (!bReady || !Fx.PutBar(*this, EResourceType::Wheat, 6, 1) || !Fx.PutInv(*this, EResourceType::Wheat, 7, 0)) { return; }
			Fx.Cursor->SetHoveredSlot(Inv, 0);
			TestTrue(TEXT("the merge took place"), Fx.Cursor->SwapHoveredWithHotbar(1));
			const int32 InvAmount = Fx.Read(Inv, 0).Amount;
			const int32 BarAmount = Fx.Read(Bar, 1).Amount;
			TestEqual(TEXT("nothing created nor lost"), InvAmount + BarAmount, 13);
			TestEqual(TEXT("one of the two piles is full (10)"), FMath::Max(InvAmount, BarAmount), 10);
		});

		// Spec: "si le slot survole est vide, l'objet de la barre N vient s'y poser".
		It("puts the bar item into an empty hovered slot", [this]()
		{
			if (!bReady || !Fx.PutBar(*this, EResourceType::Wheat, 4, 3)) { return; }
			Fx.Cursor->SetHoveredSlot(Inv, 1);
			TestTrue(TEXT("the move took place"), Fx.Cursor->SwapHoveredWithHotbar(3));
			ExpectSlot(*this, TEXT("hovered slot"), Fx.Read(Inv, 1), EResourceType::Wheat, 4);
			ExpectSlot(*this, TEXT("bar slot 3 is empty now"), Fx.Read(Bar, 3), EResourceType::Wheat, 0);
		});

		// Mutation (critical): a swap with an empty bar slot is refused or duplicates the item -> red.
		It("moves the hovered item into an empty bar slot", [this]()
		{
			if (!bReady || !Fx.PutInv(*this, EResourceType::Wheat, 4, 1)) { return; }
			Fx.Cursor->SetHoveredSlot(Inv, 1);
			TestTrue(TEXT("the move took place"), Fx.Cursor->SwapHoveredWithHotbar(5));
			ExpectSlot(*this, TEXT("bar slot 5"), Fx.Read(Bar, 5), EResourceType::Wheat, 4);
			ExpectSlot(*this, TEXT("hovered slot is empty now"), Fx.Read(Inv, 1), EResourceType::Wheat, 0);
		});

		// Mutation (critical): the same slot is swapped with itself (item duplicated or lost) -> the unchanged lines red; the Remote is brought
		//           into the inventory (TryTransfer rule broken) -> the Remote lines red; an invalid index crashes / is accepted -> red.
		It("does nothing without hover on the same slot on an invalid index or with the Remote", [this]()
		{
			if (!bReady || !Fx.PutBar(*this, EResourceType::Seed, 3, 2) || !Fx.PutInv(*this, EResourceType::Wheat, 5, 0)) { return; }
			FSnapshot Before = Fx.Capture();
			TestFalse(TEXT("no hovered slot"), Fx.Cursor->SwapHoveredWithHotbar(2));
			Fx.ExpectSame(*this, TEXT("no hover"), Before);

			Fx.Cursor->SetHoveredSlot(Bar, 2);
			TestFalse(TEXT("the hovered slot IS the targeted bar slot"), Fx.Cursor->SwapHoveredWithHotbar(2));
			TestFalse(TEXT("index -1"), Fx.Cursor->SwapHoveredWithHotbar(-1));
			TestFalse(TEXT("index 9"), Fx.Cursor->SwapHoveredWithHotbar(9));
			Fx.ExpectSame(*this, TEXT("same slot and invalid indices"), Before);

			Fx.Cursor->SetHoveredSlot(Inv, 0);
			TestFalse(TEXT("the Remote never goes into the inventory (swap with a stack)"), Fx.Cursor->SwapHoveredWithHotbar(RemoteIndex));
			Fx.Cursor->SetHoveredSlot(Inv, 3);
			TestFalse(TEXT("the Remote never goes into an empty inventory slot"), Fx.Cursor->SwapHoveredWithHotbar(RemoteIndex));
			Before = Fx.Capture();
			TestTrue(TEXT("the Remote is still in its slot"), Before.Bar[RemoteIndex].Kind == EHotbarItemKind::Remote);
			ExpectSlot(*this, TEXT("inventory slot 0"), Before.Inv[0], EResourceType::Wheat, 5);
			ExpectSlot(*this, TEXT("inventory slot 3"), Before.Inv[3], EResourceType::Wheat, 0);
		});

		// Decision 1 of Timeo: 1-9 are ignored while a stack is held.
		// Mutation (critical): the held stack does not block the swap -> the unchanged lines red.
		It("is ignored while a stack is held at the cursor", [this]()
		{
			if (!bReady || !Fx.PutBar(*this, EResourceType::Seed, 3, 2) || !Fx.PutInv(*this, EResourceType::Wheat, 5, 0)
				|| !Fx.PutInv(*this, EResourceType::Stone, 4, 1)) { return; }
			TestTrue(TEXT("harness: the half (3) is taken"), Fx.Cursor->RightClickSlot(Inv, 0));
			Fx.Cursor->SetHoveredSlot(Inv, 1);
			const FSnapshot Before = Fx.Capture();
			TestFalse(TEXT("the swap is ignored"), Fx.Cursor->SwapHoveredWithHotbar(2));
			Fx.ExpectSame(*this, TEXT("held stack"), Before);
		});
	});
}

// ----------------------------------------------------------------------------------------------------------------------------------
// The throw side: SpawnDropAt, ComputeThrow and the Character that spawns the drop
// ----------------------------------------------------------------------------------------------------------------------------------

BEGIN_DEFINE_SPEC(FInventoryThrowSpec, "SpookySpores.Inventory.Throw",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

	CursorTest::FFixture Fx;
	FSettingsTestGameInstance GameInstance;
	FString SlotName;
	SettingsTestPrivate::FRealSettingsFileGuard RealFileGuard;
	bool bReady = false;

	int32 CountDrops() const;
	AResourceDrop* FirstDrop() const;
	// Concrete Character spawned with BeginPlay (DropClass is read there): Class is ATestThrowCharacter or ATestNoDropCharacter.
	ASpooky_SporesCharacter* SpawnCharacter(UClass* Class);
	void ExpectVector(const FString& What, const FVector& Actual, const FVector& Expected);

END_DEFINE_SPEC(FInventoryThrowSpec)

int32 FInventoryThrowSpec::CountDrops() const
{
	int32 Count = 0;
	for (TActorIterator<AResourceDrop> It(Fx.World); It; ++It)
	{
		++Count;
	}
	return Count;
}

AResourceDrop* FInventoryThrowSpec::FirstDrop() const
{
	for (TActorIterator<AResourceDrop> It(Fx.World); It; ++It)
	{
		return *It;
	}
	return nullptr;
}

ASpooky_SporesCharacter* FInventoryThrowSpec::SpawnCharacter(UClass* Class)
{
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	const FTransform Where(FVector(0.0, 0.0, 5000.0));
	// SpawnActor runs BeginPlay before returning.
	return Cast<ASpooky_SporesCharacter>(Fx.World->SpawnActor(Class, &Where, Params));
}

void FInventoryThrowSpec::ExpectVector(const FString& What, const FVector& Actual, const FVector& Expected)
{
	TestTrue(*FString::Printf(TEXT("%s: expected %s, got %s"), *What, *Expected.ToString(), *Actual.ToString()), Actual.Equals(Expected, 0.01));
}

void FInventoryThrowSpec::Define()
{
	using namespace CursorTest;
	using namespace InvCursorSpecPrivate;

	BeforeEach([this]()
	{
		bReady = false;
		SlotName = SettingsTestPrivate::MakeUniqueSlotName(TEXT("CursorThrow"));
		RealFileGuard.Capture();
		FSettingDefinition FovDef;
		if (!Fx.Begin(*this, 4, 10) || !SettingsTestPrivate::FindFovDefinition(FovDef) || !GameInstance.Setup(Fx.World))
		{
			return;
		}
		USettingsSubsystem* Settings = GameInstance.GetSettings();
		if (Settings == nullptr)
		{
			return;
		}
		// The Character reads the FOV setting at BeginPlay: the settings are initialized on a unique slot (the real file is never touched).
		Settings->InitializeFromDefinitions({ FovDef }, SlotName);
		bReady = true;
	});

	AfterEach([this]()
	{
		GameInstance.Teardown();
		Fx.End();
		bReady = false;
		SettingsTestPrivate::DeleteSlot(SlotName);
		RealFileGuard.Verify(*this);
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	Describe("AResourceDrop::SpawnDropAt", [this]()
	{
		// Mutation (critical): the type or the amount is not set before BeginPlay (default Seed x1 stays) or is hard-coded -> the type / amount
		//           lines red; the location is ignored (the drop appears at the origin) -> the location lines red.
		// Two different drops, so that a constant cannot satisfy both.
		It("creates a drop of the right type quantity and place", [this]()
		{
			if (!bReady) { return; }
			AResourceDrop* Wood = AResourceDrop::SpawnDropAt(Fx.World, AResourceDrop::StaticClass(), EResourceType::Wood, 7, FVector(120.0, -80.0, 3000.0), FVector::ZeroVector);
			AResourceDrop* Stone = AResourceDrop::SpawnDropAt(Fx.World, AResourceDrop::StaticClass(), EResourceType::Stone, 3, FVector(-500.0, 40.0, 3500.0), FVector::ZeroVector);
			if (!TestNotNull(TEXT("first drop"), Wood) || !TestNotNull(TEXT("second drop"), Stone)) { return; }
			TestTrue(TEXT("first: Wood"), Wood->GetDropType() == EResourceType::Wood);
			TestEqual(TEXT("first: the whole stack in one drop"), Wood->GetAmount(), 7);
			TestTrue(TEXT("second: Stone"), Stone->GetDropType() == EResourceType::Stone);
			TestEqual(TEXT("second amount"), Stone->GetAmount(), 3);
			ExpectVector(TEXT("first location"), Wood->GetActorLocation(), FVector(120.0, -80.0, 3000.0));
			ExpectVector(TEXT("second location"), Stone->GetActorLocation(), FVector(-500.0, 40.0, 3500.0));
			TestEqual(TEXT("exactly two drops in the world"), CountDrops(), 2);
		});

		// Mutation: a missing class falls back to a default class or a missing world to GWorld -> a drop appears / the pointer is not null -> red.
		It("returns nullptr without a world or without a class and spawns nothing", [this]()
		{
			if (!bReady) { return; }
			TestNull(TEXT("no world"), AResourceDrop::SpawnDropAt(nullptr, AResourceDrop::StaticClass(), EResourceType::Wood, 1, FVector::ZeroVector, FVector::ZeroVector));
			TestNull(TEXT("no class"), AResourceDrop::SpawnDropAt(Fx.World, TSubclassOf<AResourceDrop>(), EResourceType::Wood, 1, FVector::ZeroVector, FVector::ZeroVector));
			TestEqual(TEXT("nothing spawned"), CountDrops(), 0);
		});

		// Decision of Timeo: a thrown drop gets NO random pop at BeginPlay, only the directed throw. The velocity is read on the physics body of a
		// drop with an engine sphere mesh (ASaveTestMeshDrop: the plain class has no mesh, hence no body) after one world step (gravity only
		// bends the vertical component by a few cm/s, which the cosine tolerance absorbs). The random pop is a cone of 300 cm/s around the
		// vertical: against an impulse of 700-800 it would tilt the velocity by 15 degrees or more, far above the tolerance used here.
		// Several identical throws, so that a random pop cannot pass unnoticed by luck.
		// Mutation (critical): the random pop is applied to thrown drops too -> the velocities diverge from one throw to the next and from the
		//           impulse direction: the cosine / "same as the first" lines red.
		It("gives a thrown drop only the directed impulse: identical throws have the same velocity along the impulse", [this]()
		{
			if (!bReady) { return; }
			const FVector Impulse(700.0, 0.0, 200.0);
			TArray<AResourceDrop*> Drops;
			for (int32 Index = 0; Index < 5; ++Index)
			{
				Drops.Add(AResourceDrop::SpawnDropAt(Fx.World, ASaveTestMeshDrop::StaticClass(), EResourceType::Wheat, 1,
				                                     FVector(0.0, Index * 1500.0, 3000.0), Impulse));
			}
			AResourceDrop* Down = AResourceDrop::SpawnDropAt(Fx.World, ASaveTestMeshDrop::StaticClass(), EResourceType::Wheat, 1, FVector(5000.0, 0.0, 3000.0), FVector(0.0, -800.0, 0.0));
			AResourceDrop* Up = AResourceDrop::SpawnDropAt(Fx.World, ASaveTestMeshDrop::StaticClass(), EResourceType::Wheat, 1, FVector(5000.0, 3000.0, 3000.0), FVector(0.0, 0.0, 800.0));
			Drops.Add(Down);
			Drops.Add(Up);
			for (const AResourceDrop* Drop : Drops)
			{
				if (!TestNotNull(TEXT("harness: drop spawned"), Drop)) { return; }
			}
			ServantFieldTest::TickFor(*Fx.Wrapper, 0.05);

			TArray<FVector> Velocities;
			for (const AResourceDrop* Drop : Drops)
			{
				const UStaticMeshComponent* Mesh = InvCursorSpecPrivate::ReadDropMeshOf(Drop);
				if (!TestNotNull(TEXT("harness: the drop mesh is readable"), Mesh)) { return; }
				if (!TestTrue(TEXT("harness: the drop simulates physics in the test world"), Mesh->IsSimulatingPhysics())) { return; }
				Velocities.Add(Mesh->GetPhysicsLinearVelocity());
			}

			auto ExpectAlong = [this](const TCHAR* What, const FVector& Velocity, const FVector& Direction)
			{
				const double Cosine = Velocity.GetSafeNormal() | Direction.GetSafeNormal();
				TestTrue(*FString::Printf(TEXT("%s: velocity %s is along the impulse (cosine %f)"), What, *Velocity.ToString(), Cosine), Cosine > 0.995);
				TestTrue(*FString::Printf(TEXT("%s: velocity %s is of the order of the impulse (not zero, not doubled)"), What, *Velocity.ToString()),
				         Velocity.Size() > 0.5 * Direction.Size() && Velocity.Size() < 1.5 * Direction.Size());
			};
			for (int32 Index = 0; Index < 5; ++Index)
			{
				ExpectAlong(*FString::Printf(TEXT("identical throw %d"), Index), Velocities[Index], Impulse);
				TestTrue(*FString::Printf(TEXT("identical throw %d has the same velocity as the first one (no randomness)"), Index),
				         Velocities[Index].Equals(Velocities[0], 0.05 * Impulse.Size()));
			}
			ExpectAlong(TEXT("horizontal throw towards -Y"), Velocities[5], FVector(0.0, -800.0, 0.0));
			ExpectAlong(TEXT("vertical throw"), Velocities[6], FVector(0.0, 0.0, 800.0));
		});

		// A drop that is NOT thrown (harvest path: SpawnDrops) keeps its random pop: upward, and different from one drop to the next.
		// Mutation (critical): the pop is removed for every drop (the skip flag is always on, or the pop deleted) -> the upward velocity lines
		//           red; the pop becomes deterministic (same direction each time) -> the "not all identical" line red.
		It("keeps the random pop on a drop that is not thrown (SpawnDrops)", [this]()
		{
			if (!bReady) { return; }
			FResourceDropEntry Entry;
			Entry.DropClass = ASaveTestMeshDrop::StaticClass();
			Entry.Type = EResourceType::Wheat;
			Entry.Amount = 1;
			Entry.SpawnCount = 6;
			AResourceDrop::SpawnDrops(Fx.World, TArray<FResourceDropEntry>{ Entry }, FVector(0.0, 0.0, 3000.0), 3000.0f);
			ServantFieldTest::TickFor(*Fx.Wrapper, 0.05);

			TArray<FVector> Velocities;
			for (TActorIterator<AResourceDrop> It(Fx.World); It; ++It)
			{
				const UStaticMeshComponent* Mesh = InvCursorSpecPrivate::ReadDropMeshOf(*It);
				if (!TestNotNull(TEXT("harness: the drop mesh is readable"), Mesh)) { return; }
				if (!TestTrue(TEXT("harness: the drop simulates physics in the test world"), Mesh->IsSimulatingPhysics())) { return; }
				Velocities.Add(Mesh->GetPhysicsLinearVelocity());
			}
			if (!TestEqual(TEXT("harness: six drops"), Velocities.Num(), 6)) { return; }

			bool bAllIdentical = true;
			for (const FVector& Velocity : Velocities)
			{
				TestTrue(FString::Printf(TEXT("the drop pops upward (velocity %s)"), *Velocity.ToString()), Velocity.Z > 50.0);
				bAllIdentical = bAllIdentical && Velocity.Equals(Velocities[0], 1.0);
			}
			TestFalse(TEXT("the pops are random: the six velocities are not all the same"), bAllIdentical);
		});
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	Describe("ComputeThrow", [this]()
	{
		// Expected values are written by hand (not computed with the engine's rotator helpers).
		// Mutation (critical): the distance is applied along the world X (or Z) axis instead of the view direction -> the yaw 90 / pitch lines red;
		//           Strength is used as the distance (or the reverse) -> the 300 / 100 lines red; the point is the eye itself (under the
		//           feet of a character looking down) -> the location lines red.
		It("places the drop in front of the eye and the impulse along the view", [this]()
		{
			FVector Location;
			FVector Impulse;
			const FVector Eye(100.0, 200.0, 300.0);

			ASpooky_SporesCharacter::ComputeThrow(Eye, FRotator(0.0, 90.0, 0.0), 100.0f, 300.0f, Location, Impulse);
			ExpectVector(TEXT("yaw 90: location 100 cm along +Y"), Location, FVector(100.0, 300.0, 300.0));
			ExpectVector(TEXT("yaw 90: impulse 300 along +Y"), Impulse, FVector(0.0, 300.0, 0.0));

			ASpooky_SporesCharacter::ComputeThrow(Eye, FRotator(0.0, 180.0, 0.0), 100.0f, 300.0f, Location, Impulse);
			ExpectVector(TEXT("yaw 180: location along -X"), Location, FVector(0.0, 200.0, 300.0));
			ExpectVector(TEXT("yaw 180: impulse along -X"), Impulse, FVector(-300.0, 0.0, 0.0));

			ASpooky_SporesCharacter::ComputeThrow(Eye, FRotator(90.0, 0.0, 0.0), 100.0f, 300.0f, Location, Impulse);
			ExpectVector(TEXT("pitch 90 (looking up): location above the eye"), Location, FVector(100.0, 200.0, 400.0));
			ExpectVector(TEXT("pitch 90: impulse up"), Impulse, FVector(0.0, 0.0, 300.0));

			// Pitch 30: forward = (cos 30, 0, sin 30) = (0.8660254, 0, 0.5); distance 200, strength 10 (different values: no mix-up possible).
			ASpooky_SporesCharacter::ComputeThrow(FVector::ZeroVector, FRotator(30.0, 0.0, 0.0), 200.0f, 10.0f, Location, Impulse);
			ExpectVector(TEXT("pitch 30: location"), Location, FVector(173.20508, 0.0, 100.0));
			ExpectVector(TEXT("pitch 30: impulse"), Impulse, FVector(8.660254, 0.0, 5.0));
		});

		// Mutation: a distance of 0 still shifts the point, or a strength of 0 leaves a residual impulse -> red.
		It("gives the eye itself for a distance of 0 and no impulse for a strength of 0", [this]()
		{
			FVector Location;
			FVector Impulse;
			const FVector Eye(100.0, 200.0, 300.0);
			ASpooky_SporesCharacter::ComputeThrow(Eye, FRotator(10.0, 45.0, 0.0), 0.0f, 0.0f, Location, Impulse);
			ExpectVector(TEXT("location"), Location, Eye);
			ExpectVector(TEXT("impulse"), Impulse, FVector::ZeroVector);
		});
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	Describe("The Character that spawns the thrown drop", [this]()
	{
		// Spec: drops "apparaitre immediatement, devant le joueur (pas sous ses pieds)", "un drop = une pile entiere".
		// Mutation (critical): the Character does not listen to OnItemThrown (no drop) or spawns one drop per item (several drops) -> the count /
		//           amount lines red; the drop appears at the feet (the location of the Character) -> the distance lines red; the type or the
		//           amount of the event is not forwarded -> red.
		It("spawns one drop with the whole stack about 100 cm in front of the eye at once", [this]()
		{
			if (!bReady) { return; }
			ASpooky_SporesCharacter* Player = SpawnCharacter(ATestThrowCharacter::StaticClass());
			if (!TestNotNull(TEXT("harness: character spawned"), Player) || !Fx.PutInv(*this, EResourceType::Wheat, 5, 0)) { return; }
			FVector Eye;
			FRotator Look;
			Player->GetActorEyesViewPoint(Eye, Look);

			Fx.Cursor->SetHoveredSlot(EItemContainer::Inventory, 0);
			TestTrue(TEXT("the throw is accepted (the Character listens)"), Fx.Cursor->DropHovered(true));
			ExpectSlot(*this, TEXT("slot emptied"), Fx.Read(EItemContainer::Inventory, 0), EResourceType::Wheat, 0);

			if (!TestEqual(TEXT("exactly one drop, immediately (no tick was needed)"), CountDrops(), 1)) { return; }
			const AResourceDrop* Drop = FirstDrop();
			TestTrue(TEXT("a Wheat"), Drop->GetDropType() == EResourceType::Wheat);
			TestEqual(TEXT("the whole stack"), Drop->GetAmount(), 5);

			FVector ExpectedLocation;
			FVector ExpectedImpulse;
			ASpooky_SporesCharacter::ComputeThrow(Eye, Look, 100.0f, 300.0f, ExpectedLocation, ExpectedImpulse);
			TestTrue(TEXT("the drop is at the throw point defined by the view of the eye (within 1 cm)"), Drop->GetActorLocation().Equals(ExpectedLocation, 1.0));
			TestEqual(TEXT("100 cm from the eye"), static_cast<float>(FVector::Dist(Drop->GetActorLocation(), Eye)), 100.0f, 1.0f);
			TestTrue(TEXT("not under the feet of the player"), FVector::Dist(Drop->GetActorLocation(), Player->GetActorLocation()) > 50.0);
		});

		It("spawns a drop of 1 for each thrown item of the cursor", [this]()
		{
			if (!bReady) { return; }
			ASpooky_SporesCharacter* Player = SpawnCharacter(ATestThrowCharacter::StaticClass());
			if (!TestNotNull(TEXT("harness: character spawned"), Player) || !Fx.PutInv(*this, EResourceType::Stone, 5, 0)) { return; }
			TestTrue(TEXT("harness: the half (3) is taken"), Fx.Cursor->RightClickSlot(EItemContainer::Inventory, 0));
			TestTrue(TEXT("the throw is accepted"), Fx.Cursor->ThrowOneFromCursor());
			if (!TestEqual(TEXT("one drop"), CountDrops(), 1)) { return; }
			TestTrue(TEXT("a Stone"), FirstDrop()->GetDropType() == EResourceType::Stone);
			TestEqual(TEXT("a single item"), FirstDrop()->GetAmount(), 1);
			ExpectSlot(*this, TEXT("cursor"), Fx.Cursor->GetCursorStack(), EResourceType::Stone, 2);
		});

		// Correction of the implementation: no DropClass at BeginPlay, no subscription, so the throw is refused (nothing removed, no drop).
		// Mutation (critical): the Character subscribes without DropClass (the stack leaves the inventory and no drop can be spawned: an item
		//           lost) -> the "refused" / slot / no drop lines red.
		It("does not listen without DropClass: the throw is refused and nothing is removed", [this]()
		{
			if (!bReady) { return; }
			ASpooky_SporesCharacter* Player = SpawnCharacter(ATestNoDropCharacter::StaticClass());
			if (!TestNotNull(TEXT("harness: character spawned"), Player) || !Fx.PutInv(*this, EResourceType::Wheat, 5, 0)) { return; }
			Fx.Cursor->SetHoveredSlot(EItemContainer::Inventory, 0);
			const FSnapshot Before = Fx.Capture();
			TestFalse(TEXT("A is refused"), Fx.Cursor->DropHovered(false));
			TestFalse(TEXT("Ctrl + A is refused"), Fx.Cursor->DropHovered(true));
			Fx.ExpectSame(*this, TEXT("character without DropClass"), Before);
			TestEqual(TEXT("no drop"), CountDrops(), 0);
		});

		// Review criterion (c): a Character without a valid DropClass at BeginPlay logs at most a Warning, never an Error. The automation framework
		// fails a test on any unexpected Error log, so spawning the Character is the assertion; no AddExpectedMessage is declared on purpose
		// (a Warning does not fail a test, and declaring an Error as expected would hide exactly the regression to catch).
		// Mutation (critical): the "no DropClass" log goes back to Error level -> this test (and every other one that spawns such a Character)
		//           fails with an unexpected Error log.
		It("spawns a Character without DropClass without any Error log", [this]()
		{
			if (!bReady) { return; }
			ASpooky_SporesCharacter* Player = SpawnCharacter(ATestNoDropCharacter::StaticClass());
			TestNotNull(TEXT("the Character is spawned and its BeginPlay ran (an Error log would fail this test)"), Player);
		});

		// Spec: "aucune perte d'objet sans pawn": the subscription ends with the Character (EndPlay).
		// Mutation (critical): the Character never unsubscribes (or the delegate keeps a dead listener counted as a listener) -> the
		//           throw is accepted without anybody to spawn the drop -> the "refused" / slot lines red.
		It("stops listening when the Character is destroyed: the throw is refused again", [this]()
		{
			if (!bReady) { return; }
			ASpooky_SporesCharacter* Player = SpawnCharacter(ATestThrowCharacter::StaticClass());
			if (!TestNotNull(TEXT("harness: character spawned"), Player) || !Fx.PutInv(*this, EResourceType::Wheat, 5, 0)) { return; }
			Fx.Cursor->SetHoveredSlot(EItemContainer::Inventory, 0);
			TestTrue(TEXT("harness: with the Character alive the throw is accepted"), Fx.Cursor->DropHovered(false));
			TestEqual(TEXT("harness: one drop"), CountDrops(), 1);

			Player->Destroy();
			const FSnapshot Before = Fx.Capture();
			TestFalse(TEXT("without Character the throw is refused"), Fx.Cursor->DropHovered(false));
			Fx.ExpectSame(*this, TEXT("without Character"), Before);
			TestEqual(TEXT("no second drop"), CountDrops(), 1);
		});

		// Spec: "ReturnCursorStack pendant le demontage du monde : rien n'est spawne, pas d'ensure". A listening Character would spawn the throw
		// of a stack that fits nowhere: the guard is what prevents it.
		// Mutation (critical): the guard on UWorld::bIsTearingDown is removed -> the stack that fits nowhere is thrown and a drop is spawned in
		//           a dying world -> the "no throw" / "no drop" lines red.
		It("spawns and throws nothing while the world is being torn down", [this]()
		{
			if (!bReady) { return; }
			Fx.Inventory->Configure(2, 10, TMap<EResourceType, int32>()); // 2 slots: easy to fill (EMPTIES the inventory)
			if (!TestNotNull(TEXT("harness: character spawned"), SpawnCharacter(ATestThrowCharacter::StaticClass()))) { return; }
			Fx.Listen();
			for (int32 Index = 0; Index < 7; ++Index)
			{
				if (!Fx.PutBar(*this, EResourceType::Bone, 10, Index)) { return; }
			}
			if (!Fx.PutInv(*this, EResourceType::Wheat, 5, 0) || !Fx.PutInv(*this, EResourceType::Stone, 10, 1)) { return; }
			TestTrue(TEXT("harness: the half (3) is taken"), Fx.Cursor->RightClickSlot(EItemContainer::Inventory, 0));
			if (!Fx.PutInv(*this, EResourceType::Wheat, 8, 0)) { return; } // the stack now fits nowhere: outside a teardown it is thrown

			{
				FCursorTearingDownGuard Guard(Fx.World);
				Fx.Cursor->ReturnCursorStack();
			}
			TestEqual(TEXT("no throw announced during the teardown"), Fx.Thrown->Num(), 0);
			TestEqual(TEXT("no drop spawned during the teardown"), CountDrops(), 0);
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
