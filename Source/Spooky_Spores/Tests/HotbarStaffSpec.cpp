// Automation Specs for the Staff as a unique hotbar item, item 10b (docs/specs/item-10b-staff-wheel.md, removed at merge).
// Written from the spec ("Comportement", "Criteres d'acceptation", "Cas limites", "API exposee") plus the public headers for signatures.
// Never from the implementation.
//
// What is NOT repeated here: the layout of a new game (Staff 7, Remote 8, seven empty slots) and the version 2 save (round trip, version 1
// refused, zero or two Staffs, a Staff with a Type, index out of range, duplicate slot) are pinned in HotbarSpec.cpp, which was adapted to
// the Staff. This file covers what is specific to a unique item that is NOT the Remote: the Staff never leaves the bar, never merges, never
// reaches the inventory or the cursor, and swaps with a stack or with the Remote inside the bar.
//
// World: CursorTest::FFixture (world, inventory of 4 slots with a stack max of 10, hotbar, inventory cursor).
// Every test lists its mutation: the change of behaviour that must turn it red.

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/InventoryCursorTestHelpers.h"
#include "Tests/HotbarTestHelpers.h"
#include "Tests/HotbarTestListener.h"
#include "Inventory/BaseInventorySubsystem.h"
#include "Inventory/HotbarSubsystem.h"
#include "Inventory/InventoryCursorSubsystem.h"
#include "Resources/ResourceTypes.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "Tests/AutomationCommon.h"

namespace HotbarStaffSpecPrivate
{
	constexpr EItemContainer Inv = EItemContainer::Inventory;
	constexpr EItemContainer Bar = EItemContainer::Hotbar;
	// The slots of a new game.
	constexpr int32 StaffIndex = 7;
	constexpr int32 RemoteIndex = 8;

	inline int32 CountKind(const UHotbarSubsystem* Hotbar, EHotbarItemKind Kind)
	{
		int32 Count = 0;
		for (int32 Index = 0; Index < Hotbar->GetSlotCount(); ++Index)
		{
			FHotbarSlot Slot;
			Count += (Hotbar->GetSlotAt(Index, Slot) && Slot.Kind == Kind) ? 1 : 0;
		}
		return Count;
	}

	inline bool HoldsKind(const UHotbarSubsystem* Hotbar, int32 Index, EHotbarItemKind Kind)
	{
		FHotbarSlot Slot;
		return Hotbar->GetSlotAt(Index, Slot) && Slot.Kind == Kind;
	}
}

BEGIN_DEFINE_SPEC(FHotbarStaffSpec, "SpookySpores.Inventory.HotbarStaff",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

	CursorTest::FFixture Fx;
	bool bReady = false;
	TStrongObjectPtr<UHotbarTestListener> Heard;

	// Moves with TryTransfer inside the bar and checks the result, the two signals and the unique items count.
	void ExpectBarMove(const FString& What, int32 From, int32 To, const TArray<int32>& ExpectedSignals);

END_DEFINE_SPEC(FHotbarStaffSpec)

void FHotbarStaffSpec::ExpectBarMove(const FString& What, int32 From, int32 To, const TArray<int32>& ExpectedSignals)
{
	using namespace HotbarStaffSpecPrivate;
	Heard->Reset();
	TestTrue(*FString::Printf(TEXT("%s: accepted"), *What), Fx.Hotbar->TryTransfer(Bar, From, Bar, To));
	TestEqual(*FString::Printf(TEXT("%s: exactly one Staff"), *What), CountKind(Fx.Hotbar, EHotbarItemKind::Staff), 1);
	TestEqual(*FString::Printf(TEXT("%s: exactly one Remote"), *What), CountKind(Fx.Hotbar, EHotbarItemKind::Remote), 1);
	TArray<int32> Signals = Heard->SlotChanges;
	Signals.Sort();
	TArray<int32> Wanted = ExpectedSignals;
	Wanted.Sort();
	TestTrue(*FString::Printf(TEXT("%s: the two slots are announced"), *What), Signals == Wanted);
}

void FHotbarStaffSpec::Define()
{
	using namespace HotbarStaffSpecPrivate;

	BeforeEach([this]()
	{
		bReady = Fx.Begin(*this, 4, 10);
		Heard.Reset(NewObject<UHotbarTestListener>(GetTransientPackage()));
		if (bReady)
		{
			Fx.Hotbar->OnHotbarChanged.AddDynamic(Heard.Get(), &UHotbarTestListener::HandleSlotChanged);
		}
	});

	AfterEach([this]()
	{
		Heard.Reset();
		Fx.End();
		bReady = false;
	});

	// Spec: Remote and Staff are the unique items; resources and empty slots are not.
	// Mutation: the Staff is missing from IsUniqueItem (every refusal below would then depend on a second check) -> the Staff line red.
	It("Criterion unique item: the Staff and the Remote are unique and nothing else is" , [this]()
	{
		TestTrue(TEXT("Staff"), IsUniqueItem(EHotbarItemKind::Staff));
		TestTrue(TEXT("Remote"), IsUniqueItem(EHotbarItemKind::Remote));
		TestFalse(TEXT("Resource"), IsUniqueItem(EHotbarItemKind::Resource));
		TestFalse(TEXT("Empty"), IsUniqueItem(EHotbarItemKind::Empty));
	});

	// Spec: "A unique item ... never to or from the inventory, never merged"; nothing changes and nothing is announced on a refusal.
	// Mutation (critical): the Staff is accepted in the inventory (it vanishes from the bar) or swapped with an inventory stack, in either
	//           direction -> the refusal line / the unchanged snapshot / the Staff count turn red; a refusal announces a slot -> the signal line red.
	It("Criterion Staff: it never goes to the inventory nor receives an inventory stack and a refusal changes nothing" , [this]()
	{
		if (!bReady || !Fx.PutInv(*this, EResourceType::Wheat, 5, 0) || !Fx.PutBar(*this, EResourceType::Seed, 3, 2)) { return; }
		Heard->Reset();
		const CursorTest::FSnapshot Before = Fx.Capture();

		TestFalse(TEXT("Staff -> empty inventory slot"), Fx.Hotbar->TryTransfer(Bar, StaffIndex, Inv, 1));
		TestFalse(TEXT("Staff -> occupied inventory slot (no swap with the inventory)"), Fx.Hotbar->TryTransfer(Bar, StaffIndex, Inv, 0));
		TestFalse(TEXT("inventory stack -> Staff slot (no swap with the inventory)"), Fx.Hotbar->TryTransfer(Inv, 0, Bar, StaffIndex));
		TestFalse(TEXT("Staff onto itself"), Fx.Hotbar->TryTransfer(Bar, StaffIndex, Bar, StaffIndex));

		Fx.ExpectSame(*this, TEXT("after the refusals"), Before);
		TestEqual(TEXT("nothing announced"), Heard->SlotChanges.Num(), 0);
		TestTrue(TEXT("the Staff is still at its slot"), HoldsKind(Fx.Hotbar, StaffIndex, EHotbarItemKind::Staff));
		TestEqual(TEXT("exactly one Staff"), CountKind(Fx.Hotbar, EHotbarItemKind::Staff), 1);
	});

	// Spec: inside the bar the Staff goes to an empty slot or swaps with a stack or with the other unique item. Exactly one of each, always.
	// Mutation (critical): the move leaves a copy (two Staffs) or loses the displaced stack -> the count / the Seed total line red;
	//           the swap with a bar stack is refused -> the accepted line red; the swap with the Remote is refused or duplicates one of them -> red.
	It("Criterion Staff: inside the bar it swaps with a stack or the Remote and moves to an empty slot keeping one of each" , [this]()
	{
		if (!bReady || !Fx.PutBar(*this, EResourceType::Seed, 3, 2)) { return; }

		ExpectBarMove(TEXT("Staff with a bar stack"), StaffIndex, 2, { StaffIndex, 2 });
		TestTrue(TEXT("the Staff is at slot 2"), HoldsKind(Fx.Hotbar, 2, EHotbarItemKind::Staff));
		const FHotbarSlot Displaced = Fx.Read(Bar, StaffIndex);
		TestTrue(TEXT("the Seed stack took the Staff slot"), Displaced.Kind == EHotbarItemKind::Resource && Displaced.Type == EResourceType::Seed && Displaced.Amount == 3);

		ExpectBarMove(TEXT("Staff to an empty slot"), 2, 5, { 2, 5 });
		TestTrue(TEXT("the Staff is at slot 5"), HoldsKind(Fx.Hotbar, 5, EHotbarItemKind::Staff));
		TestTrue(TEXT("slot 2 is empty"), HoldsKind(Fx.Hotbar, 2, EHotbarItemKind::Empty));

		ExpectBarMove(TEXT("Staff with the Remote"), 5, RemoteIndex, { 5, RemoteIndex });
		TestTrue(TEXT("the Staff took the Remote slot"), HoldsKind(Fx.Hotbar, RemoteIndex, EHotbarItemKind::Staff));
		TestTrue(TEXT("the Remote took the Staff slot"), HoldsKind(Fx.Hotbar, 5, EHotbarItemKind::Remote));

		ExpectBarMove(TEXT("a stack onto the Staff"), StaffIndex, RemoteIndex, { StaffIndex, RemoteIndex });
		TestTrue(TEXT("the Staff is back at slot 7"), HoldsKind(Fx.Hotbar, StaffIndex, EHotbarItemKind::Staff));
		TestEqual(TEXT("no Seed created nor lost"), Fx.Hotbar->GetPlayerResourceCount(EResourceType::Seed), 3);
	});

	// Spec: the other entry points of the container refuse the Staff the way they refuse the Remote.
	// Mutation (critical): TryQuickMove carries the Staff to the inventory, TryTakeFromSlot hands it out as a stack, TryPutIntoSlot accepts a
	//           resource on its slot, or ReadContainerSlot moves it -> the matching line / the unchanged snapshot red; OutTaken touched or
	//           OutRemainder not set to the whole amount on a refusal -> red.
	It("Criterion Staff: quick move take and put refuse it and a read leaves it alone" , [this]()
	{
		if (!bReady || !Fx.PutInv(*this, EResourceType::Wheat, 5, 0)) { return; }
		Heard->Reset();
		const CursorTest::FSnapshot Before = Fx.Capture();

		TestFalse(TEXT("TryQuickMove of the Staff"), Fx.Hotbar->TryQuickMove(Bar, StaffIndex));

		FHotbarSlot Out;
		Out.Kind = EHotbarItemKind::Resource;
		Out.Type = EResourceType::Bone;
		Out.Amount = 999;
		TestFalse(TEXT("TryTakeFromSlot of the Staff"), Fx.Hotbar->TryTakeFromSlot(Bar, StaffIndex, 1, Out));
		TestTrue(TEXT("OutTaken untouched"), Out.Kind == EHotbarItemKind::Resource && Out.Type == EResourceType::Bone && Out.Amount == 999);

		int32 Remainder = -1;
		TestFalse(TEXT("TryPutIntoSlot onto the Staff"), Fx.Hotbar->TryPutIntoSlot(Bar, StaffIndex, EResourceType::Wheat, 3, Remainder));
		TestEqual(TEXT("the whole amount is the remainder"), Remainder, 3);

		FHotbarSlot Read;
		TestTrue(TEXT("ReadContainerSlot answers"), Fx.Hotbar->ReadContainerSlot(Bar, StaffIndex, Read));
		TestTrue(TEXT("it reads the Staff"), Read.Kind == EHotbarItemKind::Staff);

		Fx.ExpectSame(*this, TEXT("after the refusals and the read"), Before);
		TestEqual(TEXT("nothing announced"), Heard->SlotChanges.Num(), 0);
	});

	// Spec: the inventory cursor never holds, throws, divides nor receives the Staff (no spawn, no loss).
	// Mutation (critical): RightClickSlot takes the Staff into the cursor, DropHovered throws it (the unique item is lost into the world),
	//           LeftClickSlot swaps the held stack with it, or key 8 brings it into the inventory -> the matching line / the snapshots red.
	It("Criterion Staff: the inventory cursor refuses to take throw swap or bring it into the inventory" , [this]()
	{
		if (!bReady || !Fx.PutInv(*this, EResourceType::Wheat, 5, 0)) { return; }
		Fx.Listen();
		CursorTest::FSnapshot Before = Fx.Capture();

		TestFalse(TEXT("right click on the Staff"), Fx.Cursor->RightClickSlot(Bar, StaffIndex));
		Fx.Cursor->SetHoveredSlot(Bar, StaffIndex);
		TestFalse(TEXT("A on the hovered Staff"), Fx.Cursor->DropHovered(false));
		TestFalse(TEXT("Ctrl + A on the hovered Staff"), Fx.Cursor->DropHovered(true));
		Fx.Cursor->SetHoveredSlot(Inv, 0);
		TestFalse(TEXT("key 8 from an inventory stack"), Fx.Cursor->SwapHoveredWithHotbar(StaffIndex));
		Fx.Cursor->SetHoveredSlot(Inv, 3);
		TestFalse(TEXT("key 8 from an empty inventory slot"), Fx.Cursor->SwapHoveredWithHotbar(StaffIndex));
		Fx.ExpectSame(*this, TEXT("after the refused cursor actions"), Before);
		TestEqual(TEXT("nothing was thrown"), Fx.Thrown->Num(), 0);

		TestTrue(TEXT("harness: the half (3) of the Wheat is taken"), Fx.Cursor->RightClickSlot(Inv, 0));
		Before = Fx.Capture();
		TestFalse(TEXT("left click on the Staff with a held stack (no swap)"), Fx.Cursor->LeftClickSlot(Bar, StaffIndex));
		Fx.ExpectSame(*this, TEXT("after the refused left click"), Before);
		TestTrue(TEXT("the Staff is still at its slot"), HoldsKind(Fx.Hotbar, StaffIndex, EHotbarItemKind::Staff));
		TestEqual(TEXT("the cursor still holds the Wheat"), Fx.Cursor->GetCursorStack().Amount, 3);
		TestEqual(TEXT("exactly one Staff"), CountKind(Fx.Hotbar, EHotbarItemKind::Staff), 1);
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
