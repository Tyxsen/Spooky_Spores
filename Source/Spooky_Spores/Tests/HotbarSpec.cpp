// Automation Spec for the player's hotbar, part 8a (docs/specs/item-8-hotbar-drag-drop.md, removed at merge): UHotbarSubsystem, the player
// stock (pickup, spend), the servant isolation, the save participant and the active slot logic.
// Written from the spec only (criteria, edge cases, "API exposee"), plus the public headers of the pre-item-8 classes for the world set-up.
// Never from the implementation. The Character test (DoSelectHotbarSlot) belongs to 8c, the widgets to 8b.
//
// World: FTestWorldWrapper Game world with BeginPlay done; time only advances through TickTestWorld. The hotbar and the inventory are the
// world's UWorldSubsystems. UseWorld configures a small inventory (4 slots, readable stacks) and EMPTIES it; the bar always starts with the
// default state of a new game (Staff at index 7, Remote at index 8). Bar and inventory signals are recorded by listeners.
// Bar contents are built through the public API: PutInBar parks a stack in a scratch inventory slot (TryAddToSlot) then moves it with
// TryTransfer into an EMPTY bar slot (an assertion of the first transfer test, so a broken transfer shows up there first).
// Every test lists its mutation: the change of behaviour that must turn it red.
//
// Assumptions that the spec does not state (also listed in the report):
//   - the bar stack sizes are the inventory ones (spec: "stacks = ceux de l'inventaire");
//   - TryAddPlayerResource / TrySpendPlayerResource refuse an amount <= 0 (the inventory contract, which the hotbar extends);
//   - the save entries write Kind and Type as enum names (strings), like the inventory section; a Remote or Staff entry has Slot and Kind only.
//     The "valid section" controls of the save tests fail first if the real format differs, before any refusal test can be misread;
//   - a pickup into the inventory broadcasts OnResourceChanged once per type.
//   - the active slot logic of the Character (8c) is tested through a concrete test subclass (Tests/HotbarUITestHelpers.h) created with NewObject
//     (no BeginPlay, no controller): DoSelectHotbarSlot is assumed to need only the world of the actor.
// Signals: every OnHotbarChanged / OnResourceChanged callback snapshots BOTH containers (UHotbarTestListener); the accepted transfers, pickups and
// spends check that each snapshot is the FINAL state (a signal sent before the second container is updated shows up).
// Not covered here: DoPlaceServant (abstract character, needs a concrete subclass and a servant set-up), the count limit of 64 entries on its
// own (the 9 slots make any 65 entries a duplicate too), the Blueprint pins, a section absent from the file (USaveSubsystem never calls ReadSave),
// the log text of a refusal (the spec does not state any: nothing is expected, nothing is masked).

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/HotbarTestListener.h"
#include "Tests/HotbarTestHelpers.h"
#include "Tests/InventoryTestListener.h"
#include "Tests/ServantFieldTestHelpers.h"
#include "Tests/FieldPlotTestHelpers.h"
#include "Inventory/BaseInventorySubsystem.h"
#include "Inventory/HotbarSubsystem.h"
#include "Tests/HotbarUITestHelpers.h"
#include "Resources/Cauldron.h"
#include "Resources/FieldPlot.h"
#include "Resources/ResourceDrop.h"
#include "Resources/ResourceTypes.h"
#include "Save/SaveSection.h"
#include "Interaction/Interactable.h"
#include "Components/StaticMeshComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Engine/World.h"
#include "UObject/Class.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"
#include "UObject/WeakObjectPtrTemplates.h"
#include "Tests/AutomationCommon.h"

namespace HotbarSpecPrivate
{
	// Both containers at once, so that a transfer is checked against the WHOLE expected state (a stray change anywhere turns it red).
	struct FHotbarSpecState
	{
		TArray<FInventorySlot> Inv;
		TArray<FHotbarSlot> Bar;
	};

	struct FHotbarSequenceStep
	{
		EItemContainer From;
		int32 FromIndex;
		EItemContainer To;
		int32 ToIndex;
		bool bAccepted;
	};

	struct FHotbarSaveVariant
	{
		FString Name;
		TFunction<FSaveSection()> Build;
	};

	// One way to spoil a single entry. bLast tells which entry is spoiled (the first one or the last one), for the faults that depend on it.
	struct FHotbarEntryFault
	{
		const TCHAR* Name;
		TFunction<void(FSaveSection& Entry, bool bLast)> Apply;
	};

	// Save format version of the hotbar section since the staff (item 10b). Written here on purpose: reading it from the subsystem would
	// follow a wrong bump instead of catching it (the version test pins the literal).
	constexpr int32 HotbarSpecSaveVersion = 2;

	const EResourceType AllTypes[] = { EResourceType::Seed, EResourceType::Wheat, EResourceType::Wood, EResourceType::Stone,
	                                   EResourceType::Bone, EResourceType::Potion, EResourceType::Necrospore };

	FString TypeName(EResourceType Type)
	{
		return StaticEnum<EResourceType>()->GetNameStringByValue(static_cast<int64>(Type));
	}

	FString KindName(EHotbarItemKind Kind)
	{
		return StaticEnum<EHotbarItemKind>()->GetNameStringByValue(static_cast<int64>(Kind));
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
		if (A.Kind != B.Kind)
		{
			return false;
		}
		return A.Kind != EHotbarItemKind::Resource || (A.Type == B.Type && A.Amount == B.Amount);
	}

	FString Join(const TArray<int32>& Values)
	{
		FString Result;
		for (const int32 Value : Values)
		{
			Result += FString::Printf(TEXT("%d "), Value);
		}
		return Result;
	}

	// Amount <= 0 empties the slot.
	void SetInv(FHotbarSpecState& State, int32 Index, EResourceType Type, int32 Amount)
	{
		FInventorySlot Slot;
		Slot.Type = Type;
		Slot.Amount = FMath::Max(Amount, 0);
		State.Inv[Index] = Slot;
	}

	void SetBar(FHotbarSpecState& State, int32 Index, EResourceType Type, int32 Amount)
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

	void SetBarRemote(FHotbarSpecState& State, int32 Index)
	{
		FHotbarSlot Slot;
		Slot.Kind = EHotbarItemKind::Remote;
		State.Bar[Index] = Slot;
	}

	void SetBarStaff(FHotbarSpecState& State, int32 Index)
	{
		FHotbarSlot Slot;
		Slot.Kind = EHotbarItemKind::Staff;
		State.Bar[Index] = Slot;
	}

	void SetBarEmpty(FHotbarSpecState& State, int32 Index)
	{
		State.Bar[Index] = FHotbarSlot();
	}

	UStaticMeshComponent* ReadDropMesh(const AResourceDrop* Drop)
	{
		const FObjectProperty* Property = Drop != nullptr ? FindFProperty<FObjectProperty>(AResourceDrop::StaticClass(), TEXT("MeshComponent")) : nullptr;
		return Property != nullptr ? Cast<UStaticMeshComponent>(Property->GetObjectPropertyValue_InContainer(Drop)) : nullptr;
	}

	// Test setup only: the cauldron's private state and recipes are written / read by reflection (names from the header).
	bool ReadCauldronState(const ACauldron* Cauldron, ECauldronState& OutState)
	{
		const FProperty* Property = Cauldron != nullptr ? FindFProperty<FProperty>(ACauldron::StaticClass(), TEXT("CurrentState")) : nullptr;
		if (Property == nullptr)
		{
			return false;
		}
		const void* ValuePtr = Property->ContainerPtrToValuePtr<void>(Cauldron);
		if (const FEnumProperty* EnumProperty = CastField<FEnumProperty>(Property))
		{
			OutState = static_cast<ECauldronState>(EnumProperty->GetUnderlyingProperty()->GetUnsignedIntPropertyValue(ValuePtr));
			return true;
		}
		if (const FByteProperty* ByteProperty = CastField<FByteProperty>(Property))
		{
			OutState = static_cast<ECauldronState>(ByteProperty->GetPropertyValue(ValuePtr));
			return true;
		}
		return false;
	}

	bool WriteCauldronSetup(ACauldron* Cauldron, const FCauldronRecipe& Recipe)
	{
		const FArrayProperty* Recipes = Cauldron != nullptr ? FindFProperty<FArrayProperty>(ACauldron::StaticClass(), TEXT("Recipes")) : nullptr;
		const FBoolProperty* Debug = Cauldron != nullptr ? FindFProperty<FBoolProperty>(ACauldron::StaticClass(), TEXT("bShowDebug")) : nullptr;
		if (Recipes == nullptr || Debug == nullptr)
		{
			return false;
		}
		*Recipes->ContainerPtrToValuePtr<TArray<FCauldronRecipe>>(Cauldron) = TArray<FCauldronRecipe>{ Recipe };
		Debug->SetPropertyValue_InContainer(Cauldron, false);
		return true;
	}

	// ----- Save section builders (key names from the spec: Slots, Slot, Kind, Type, Amount) -----
	void AddResourceEntry(FSaveSection& Section, int32 Slot, EResourceType Type, int32 Amount)
	{
		FSaveSection Entry = Section.AddArrayEntry(TEXT("Slots"));
		Entry.SetInt(TEXT("Slot"), Slot);
		Entry.SetString(TEXT("Kind"), KindName(EHotbarItemKind::Resource));
		Entry.SetString(TEXT("Type"), TypeName(Type));
		Entry.SetInt(TEXT("Amount"), Amount);
	}

	void AddRemoteEntry(FSaveSection& Section, int32 Slot)
	{
		FSaveSection Entry = Section.AddArrayEntry(TEXT("Slots"));
		Entry.SetInt(TEXT("Slot"), Slot);
		Entry.SetString(TEXT("Kind"), KindName(EHotbarItemKind::Remote));
	}

	void AddStaffEntry(FSaveSection& Section, int32 Slot)
	{
		FSaveSection Entry = Section.AddArrayEntry(TEXT("Slots"));
		Entry.SetInt(TEXT("Slot"), Slot);
		Entry.SetString(TEXT("Kind"), KindName(EHotbarItemKind::Staff));
	}

	// A valid version 2 section: Wheat 7 at 0 (entry 0), the Remote at 3 (entry 1, optional), the Staff at 7 (entry 2, optional), Necrospore 5
	// at 6 (the stack max of Necrospore, the last entry). The last entry stays a resource: the faults that rewrite Type and Amount apply to it,
	// and a Staff has neither.
	FSaveSection BuildBaseSection(bool bWithRemote = true, bool bWithStaff = true)
	{
		FSaveSection Section;
		AddResourceEntry(Section, 0, EResourceType::Wheat, 7);
		if (bWithRemote)
		{
			AddRemoteEntry(Section, 3);
		}
		if (bWithStaff)
		{
			AddStaffEntry(Section, 7);
		}
		AddResourceEntry(Section, 6, EResourceType::Necrospore, 5);
		return Section;
	}

	// The entries share their data with the section (copies are handles): the edit changes the section returned.
	FSaveSection Tampered(TFunctionRef<void(TArray<FSaveSection>&)> Edit)
	{
		FSaveSection Section = BuildBaseSection();
		TArray<FSaveSection> Entries;
		Section.TryGetArray(TEXT("Slots"), Entries, 64);
		Edit(Entries);
		return Section;
	}
}

BEGIN_DEFINE_SPEC(FHotbarSpec, "SpookySpores.Inventory.Hotbar",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

	TUniquePtr<FTestWorldWrapper> Wrapper;
	UWorld* World = nullptr;
	bool bWorldReady = false;
	UBaseInventorySubsystem* Inventory = nullptr;
	UHotbarSubsystem* Hotbar = nullptr;
	TStrongObjectPtr<UInventoryTestListener> InvListener;
	TStrongObjectPtr<UHotbarTestListener> BarListener;
	TStrongObjectPtr<ATestHotbarCharacter> Character;

	bool RequireWorld();
	// Finds the subsystems and listens to them. The inventory keeps its default configuration (27 slots of 64).
	bool BindWorld();
	// Bind, then Configure (EMPTIES the inventory) with SlotCount slots of DefaultStackMax.
	bool UseWorld(int32 SlotCount, int32 DefaultStackMax);
	void ClearHeard();
	// Every signal heard since ClearHeard carried the FINAL state of both containers (the state now), and there were ExpectedSignals of them.
	void ExpectSignalsSawFinalState(const FString& What, int32 ExpectedSignals);
	// A character that is not spawned (no BeginPlay, no controller): inside the test world, or in the transient package (no world at all).
	ATestHotbarCharacter* MakeCharacter(bool bInWorld);

	HotbarSpecPrivate::FHotbarSpecState CaptureState() const;
	void ExpectState(const FString& What, const HotbarSpecPrivate::FHotbarSpecState& Expected);
	TMap<EResourceType, int32> PlayerTotals() const;
	void ExpectTotals(const FString& What, const TMap<EResourceType, int32>& Expected);
	// Exactly these bar slots were announced (each once or more, no other) and exactly these inventory types, once each.
	void ExpectHeard(const FString& What, const TArray<int32>& BarSlots, const TArray<EResourceType>& InvTypes);
	int32 CountRemotes() const;
	int32 CountStaffs() const;
	int32 BarSum(EResourceType Type) const;

	bool PutInInv(EResourceType Type, int32 Amount, int32 InvIndex);
	bool PutInBar(EResourceType Type, int32 Amount, int32 BarIndex);

	// One accepted transfer: new state, totals conserved, signals, exactly one Remote.
	void ExpectTransfer(const FString& What, EItemContainer From, int32 FromIndex, EItemContainer To, int32 ToIndex,
	                    const HotbarSpecPrivate::FHotbarSpecState& Expected, const TArray<int32>& BarSlots, const TArray<EResourceType>& InvTypes);
	// One refused transfer: false, nothing moved, nothing heard, exactly one Remote.
	void ExpectRefusal(const FString& What, EItemContainer From, int32 FromIndex, EItemContainer To, int32 ToIndex);
	// One accepted player pickup (Amount of Type): new state, totals, signals.
	void ExpectPickup(const FString& What, EResourceType Type, int32 Amount, const HotbarSpecPrivate::FHotbarSpecState& Expected,
	                  const TArray<int32>& BarSlots, const TArray<EResourceType>& InvTypes);
	void ExpectPickupRefused(const FString& What, EResourceType Type, int32 Amount);

	AResourceDrop* SpawnTestDrop(EResourceType Type, int32 Amount);
	void SimulateOverlap(AResourceDrop* Drop, AActor* Other);
	ACauldron* SpawnCauldron(const TCHAR* Name, const FCauldronRecipe& Recipe);
	bool IsCauldronIn(const ACauldron* Cauldron, ECauldronState State) const;

END_DEFINE_SPEC(FHotbarSpec)

bool FHotbarSpec::RequireWorld()
{
	if (!bWorldReady)
	{
		AddError(TEXT("Test world unavailable: harness problem, the assertions of this test did not run."));
	}
	return bWorldReady;
}

bool FHotbarSpec::BindWorld()
{
	Inventory = World != nullptr ? World->GetSubsystem<UBaseInventorySubsystem>() : nullptr;
	Hotbar = World != nullptr ? World->GetSubsystem<UHotbarSubsystem>() : nullptr;
	if (!TestNotNull(TEXT("harness: the world has a UBaseInventorySubsystem"), Inventory) || !TestNotNull(TEXT("harness: the world has a UHotbarSubsystem"), Hotbar))
	{
		return false;
	}
	Inventory->OnResourceChanged.RemoveAll(InvListener.Get());
	Hotbar->OnHotbarChanged.RemoveAll(BarListener.Get());
	Hotbar->OnActiveSlotChanged.RemoveAll(BarListener.Get());
	Inventory->OnResourceChanged.RemoveAll(BarListener.Get());
	InvListener->Watched = Inventory;
	BarListener->WatchedBar = Hotbar;
	BarListener->WatchedInventory = Inventory;
	Inventory->OnResourceChanged.AddDynamic(InvListener.Get(), &UInventoryTestListener::HandleChanged);
	Hotbar->OnHotbarChanged.AddDynamic(BarListener.Get(), &UHotbarTestListener::HandleSlotChanged);
	Hotbar->OnActiveSlotChanged.AddDynamic(BarListener.Get(), &UHotbarTestListener::HandleActiveChanged);
	Inventory->OnResourceChanged.AddDynamic(BarListener.Get(), &UHotbarTestListener::HandleInventoryChanged);
	ClearHeard();
	return true;
}

bool FHotbarSpec::UseWorld(int32 SlotCount, int32 DefaultStackMax)
{
	if (!BindWorld())
	{
		return false;
	}
	Inventory->Configure(SlotCount, DefaultStackMax, TMap<EResourceType, int32>());
	ClearHeard();
	return true;
}

void FHotbarSpec::ClearHeard()
{
	InvListener->Changes.Reset();
	BarListener->Reset();
}

void FHotbarSpec::ExpectSignalsSawFinalState(const FString& What, int32 ExpectedSignals)
{
	using namespace HotbarSpecPrivate;
	const FHotbarSpecState Final = CaptureState();
	// A count first: without it a listener that heard nothing would make the loop below vacuous.
	TestEqual(*FString::Printf(TEXT("%s: one snapshot per signal (bar + inventory)"), *What), BarListener->Snapshots.Num(), ExpectedSignals);
	for (int32 Signal = 0; Signal < BarListener->Snapshots.Num(); ++Signal)
	{
		const HotbarTest::FSignalSnapshot& Seen = BarListener->Snapshots[Signal];
		FString Difference;
		if (Seen.Inv.Num() != Final.Inv.Num() || Seen.Bar.Num() != Final.Bar.Num())
		{
			Difference = TEXT("container size");
		}
		for (int32 Index = 0; Difference.IsEmpty() && Index < Final.Inv.Num(); ++Index)
		{
			if (!SameInv(Seen.Inv[Index], Final.Inv[Index]))
			{
				Difference = FString::Printf(TEXT("inventory slot %d seen %s final %s"), Index, *SlotText(Seen.Inv[Index]), *SlotText(Final.Inv[Index]));
			}
		}
		for (int32 Index = 0; Difference.IsEmpty() && Index < Final.Bar.Num(); ++Index)
		{
			if (!SameBar(Seen.Bar[Index], Final.Bar[Index]))
			{
				Difference = FString::Printf(TEXT("bar slot %d seen %s final %s"), Index, *SlotText(Seen.Bar[Index]), *SlotText(Final.Bar[Index]));
			}
		}
		TestTrue(*FString::Printf(TEXT("%s: signal %d was sent with the final state of both containers (%s)"), *What, Signal, *Difference), Difference.IsEmpty());
	}
}

ATestHotbarCharacter* FHotbarSpec::MakeCharacter(bool bInWorld)
{
	UObject* Outer = bInWorld ? static_cast<UObject*>(World->PersistentLevel.Get()) : static_cast<UObject*>(GetTransientPackage());
	Character.Reset(NewObject<ATestHotbarCharacter>(Outer, ATestHotbarCharacter::StaticClass(), NAME_None, RF_Transient));
	return Character.Get();
}

HotbarSpecPrivate::FHotbarSpecState FHotbarSpec::CaptureState() const
{
	HotbarSpecPrivate::FHotbarSpecState State;
	State.Inv = Inventory->GetSlots();
	for (int32 Index = 0; Index < Hotbar->GetSlotCount(); ++Index)
	{
		FHotbarSlot Slot;
		Hotbar->GetSlotAt(Index, Slot);
		State.Bar.Add(Slot);
	}
	return State;
}

void FHotbarSpec::ExpectState(const FString& What, const HotbarSpecPrivate::FHotbarSpecState& Expected)
{
	using namespace HotbarSpecPrivate;
	const FHotbarSpecState Now = CaptureState();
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

TMap<EResourceType, int32> FHotbarSpec::PlayerTotals() const
{
	TMap<EResourceType, int32> Result;
	for (const EResourceType Type : HotbarSpecPrivate::AllTypes)
	{
		Result.Add(Type, Hotbar->GetPlayerResourceCount(Type));
	}
	return Result;
}

void FHotbarSpec::ExpectTotals(const FString& What, const TMap<EResourceType, int32>& Expected)
{
	for (const EResourceType Type : HotbarSpecPrivate::AllTypes)
	{
		TestEqual(*FString::Printf(TEXT("%s: player total of %s"), *What, *HotbarSpecPrivate::TypeName(Type)), Hotbar->GetPlayerResourceCount(Type), Expected.FindRef(Type));
	}
}

void FHotbarSpec::ExpectHeard(const FString& What, const TArray<int32>& BarSlots, const TArray<EResourceType>& InvTypes)
{
	TArray<int32> Heard = BarListener->SlotChanges;
	Heard.Sort();
	// A slot announced twice is also a failure of "one signal per touched element": compare the sorted lists, not the sets.
	TArray<int32> Wanted = BarSlots;
	Wanted.Sort();
	TestTrue(*FString::Printf(TEXT("%s: OnHotbarChanged heard for slots [ %s], expected [ %s]"), *What, *HotbarSpecPrivate::Join(Heard), *HotbarSpecPrivate::Join(Wanted)),
	         Heard == Wanted);
	TestEqual(*FString::Printf(TEXT("%s: number of OnResourceChanged"), *What), InvListener->Changes.Num(), InvTypes.Num());
	for (const EResourceType Type : InvTypes)
	{
		TestEqual(*FString::Printf(TEXT("%s: OnResourceChanged for %s"), *What, *HotbarSpecPrivate::TypeName(Type)), InvListener->CountOf(Type), 1);
	}
}

int32 FHotbarSpec::CountRemotes() const
{
	int32 Count = 0;
	for (int32 Index = 0; Index < Hotbar->GetSlotCount(); ++Index)
	{
		FHotbarSlot Slot;
		Count += (Hotbar->GetSlotAt(Index, Slot) && Slot.Kind == EHotbarItemKind::Remote) ? 1 : 0;
	}
	return Count;
}

int32 FHotbarSpec::CountStaffs() const
{
	int32 Count = 0;
	for (int32 Index = 0; Index < Hotbar->GetSlotCount(); ++Index)
	{
		FHotbarSlot Slot;
		Count += (Hotbar->GetSlotAt(Index, Slot) && Slot.Kind == EHotbarItemKind::Staff) ? 1 : 0;
	}
	return Count;
}

int32 FHotbarSpec::BarSum(EResourceType Type) const
{
	int32 Sum = 0;
	for (int32 Index = 0; Index < Hotbar->GetSlotCount(); ++Index)
	{
		FHotbarSlot Slot;
		if (Hotbar->GetSlotAt(Index, Slot) && Slot.Kind == EHotbarItemKind::Resource && Slot.Type == Type)
		{
			Sum += Slot.Amount;
		}
	}
	return Sum;
}

bool FHotbarSpec::PutInInv(EResourceType Type, int32 Amount, int32 InvIndex)
{
	return HotbarTest::PutInInventory(*this, World, Type, Amount, InvIndex);
}

bool FHotbarSpec::PutInBar(EResourceType Type, int32 Amount, int32 BarIndex)
{
	return HotbarTest::PutInHotbar(*this, World, Type, Amount, BarIndex);
}

void FHotbarSpec::ExpectTransfer(const FString& What, EItemContainer From, int32 FromIndex, EItemContainer To, int32 ToIndex,
                                 const HotbarSpecPrivate::FHotbarSpecState& Expected, const TArray<int32>& BarSlots, const TArray<EResourceType>& InvTypes)
{
	const TMap<EResourceType, int32> TotalsBefore = PlayerTotals();
	ClearHeard();
	TestTrue(*FString::Printf(TEXT("%s: the transfer is accepted"), *What), Hotbar->TryTransfer(From, FromIndex, To, ToIndex));
	ExpectState(What, Expected);
	ExpectTotals(What, TotalsBefore);
	ExpectHeard(What, BarSlots, InvTypes);
	ExpectSignalsSawFinalState(What, BarSlots.Num() + InvTypes.Num());
	TestEqual(*FString::Printf(TEXT("%s: exactly one Remote"), *What), CountRemotes(), 1);
	TestEqual(*FString::Printf(TEXT("%s: exactly one Staff"), *What), CountStaffs(), 1);
}

void FHotbarSpec::ExpectRefusal(const FString& What, EItemContainer From, int32 FromIndex, EItemContainer To, int32 ToIndex)
{
	const HotbarSpecPrivate::FHotbarSpecState Before = CaptureState();
	ClearHeard();
	TestFalse(*FString::Printf(TEXT("%s: the transfer is refused"), *What), Hotbar->TryTransfer(From, FromIndex, To, ToIndex));
	ExpectState(What, Before);
	ExpectHeard(What, TArray<int32>(), TArray<EResourceType>());
	TestEqual(*FString::Printf(TEXT("%s: exactly one Remote"), *What), CountRemotes(), 1);
	TestEqual(*FString::Printf(TEXT("%s: exactly one Staff"), *What), CountStaffs(), 1);
}

void FHotbarSpec::ExpectPickup(const FString& What, EResourceType Type, int32 Amount, const HotbarSpecPrivate::FHotbarSpecState& Expected,
                               const TArray<int32>& BarSlots, const TArray<EResourceType>& InvTypes)
{
	TMap<EResourceType, int32> TotalsWanted = PlayerTotals();
	TotalsWanted.FindOrAdd(Type) += Amount;
	ClearHeard();
	TestTrue(*FString::Printf(TEXT("%s: the pickup is accepted"), *What), Hotbar->TryAddPlayerResource(Type, Amount));
	ExpectState(What, Expected);
	ExpectTotals(What, TotalsWanted);
	ExpectHeard(What, BarSlots, InvTypes);
	ExpectSignalsSawFinalState(What, BarSlots.Num() + InvTypes.Num());
}

void FHotbarSpec::ExpectPickupRefused(const FString& What, EResourceType Type, int32 Amount)
{
	const HotbarSpecPrivate::FHotbarSpecState Before = CaptureState();
	ClearHeard();
	TestFalse(*FString::Printf(TEXT("%s: the pickup is refused"), *What), Hotbar->TryAddPlayerResource(Type, Amount));
	ExpectState(What, Before);
	ExpectHeard(What, TArray<int32>(), TArray<EResourceType>());
}

AResourceDrop* FHotbarSpec::SpawnTestDrop(EResourceType Type, int32 Amount)
{
	AResourceDrop* Drop = World->SpawnActorDeferred<AResourceDrop>(AResourceDrop::StaticClass(), FTransform::Identity, nullptr, nullptr,
	                                                               ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (Drop != nullptr)
	{
		Drop->InitializeDrop(Type, Amount);
		Drop->FinishSpawning(FTransform::Identity);
	}
	return Drop;
}

void FHotbarSpec::SimulateOverlap(AResourceDrop* Drop, AActor* Other)
{
	// What a real contact broadcasts (same approach as the other drop specs).
	UStaticMeshComponent* Mesh = HotbarSpecPrivate::ReadDropMesh(Drop);
	if (!TestNotNull(TEXT("harness: the drop's MeshComponent is readable"), Mesh) || Other == nullptr)
	{
		return;
	}
	Mesh->OnComponentBeginOverlap.Broadcast(Mesh, Other, Cast<UPrimitiveComponent>(Other->GetRootComponent()), 0, false, FHitResult());
}

ACauldron* FHotbarSpec::SpawnCauldron(const TCHAR* Name, const FCauldronRecipe& Recipe)
{
	FActorSpawnParameters Params;
	Params.Name = FName(Name);
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ACauldron* Cauldron = World->SpawnActor<ACauldron>(ACauldron::StaticClass(), FTransform::Identity, Params);
	if (!TestNotNull(TEXT("harness: cauldron spawned"), Cauldron)) { return nullptr; }
	if (!TestTrue(TEXT("harness: cauldron setup written by reflection"), HotbarSpecPrivate::WriteCauldronSetup(Cauldron, Recipe))) { return nullptr; }
	return Cauldron;
}

bool FHotbarSpec::IsCauldronIn(const ACauldron* Cauldron, ECauldronState State) const
{
	ECauldronState Actual = ECauldronState::Idle;
	return HotbarSpecPrivate::ReadCauldronState(Cauldron, Actual) && Actual == State;
}

void FHotbarSpec::Define()
{
	using namespace HotbarSpecPrivate;

	BeforeEach([this]()
	{
		Wrapper = MakeUnique<FTestWorldWrapper>();
		bWorldReady = Wrapper->CreateTestWorld(EWorldType::Game) && Wrapper->BeginPlayInTestWorld();
		World = Wrapper->GetTestWorld();
		InvListener.Reset(NewObject<UInventoryTestListener>(GetTransientPackage()));
		BarListener.Reset(NewObject<UHotbarTestListener>(GetTransientPackage()));
		Inventory = nullptr;
		Hotbar = nullptr;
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
		Character.Reset(); // before the world: its outer may be the world's level
		InvListener.Reset();
		BarListener.Reset();
		Inventory = nullptr;
		Hotbar = nullptr;
		Wrapper.Reset();
		World = nullptr;
		bWorldReady = false;
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	Describe("Initial state (criterion 1)", [this]()
	{
		// Mutation: the Remote or the Staff is created at another index (the Staff at 8 and the Remote at 7 swapped, or at 0) or not at all, or
		//           twice -> the Kind lines / the count lines red;
		//           the empty slots are not Empty (default Kind wrong) -> red; GetSlotAt overwrites Out or accepts index 9 / -1 -> the sentinel
		//           lines red; the active slot starts at 1 -> the last line red.
		It("Criterion 1: a new game has 9 slots with the Staff at index 7 and the Remote at index 8 and seven empty ones and the active slot is 0", [this]()
		{
			if (!RequireWorld() || !BindWorld()) { return; }
			TestEqual(TEXT("GetSlotCount"), Hotbar->GetSlotCount(), 9);
			for (int32 Index = 0; Index < 9; ++Index)
			{
				FHotbarSlot Slot;
				if (!TestTrue(*FString::Printf(TEXT("GetSlotAt(%d) succeeds"), Index), Hotbar->GetSlotAt(Index, Slot))) { continue; }
				if (Index == 7)
				{
					TestTrue(TEXT("index 7 holds the Staff"), Slot.Kind == EHotbarItemKind::Staff);
				}
				else if (Index == 8)
				{
					TestTrue(TEXT("index 8 holds the Remote"), Slot.Kind == EHotbarItemKind::Remote);
				}
				else
				{
					TestTrue(*FString::Printf(TEXT("index %d is empty"), Index), Slot.Kind == EHotbarItemKind::Empty);
					TestEqual(*FString::Printf(TEXT("index %d has no amount"), Index), Slot.Amount, 0);
				}
			}
			TestEqual(TEXT("exactly one Remote"), CountRemotes(), 1);
			TestEqual(TEXT("exactly one Staff"), CountStaffs(), 1);

			FHotbarSlot Out;
			Out.Kind = EHotbarItemKind::Resource;
			Out.Type = EResourceType::Bone; // sentinel: neither the default Kind nor the default Type
			Out.Amount = 999;
			TestFalse(TEXT("index -1 is invalid"), Hotbar->GetSlotAt(-1, Out));
			TestFalse(TEXT("index 9 is invalid (one past the end)"), Hotbar->GetSlotAt(9, Out));
			TestFalse(TEXT("index 100 is invalid"), Hotbar->GetSlotAt(100, Out));
			TestTrue(TEXT("Out is left untouched by the failures (Kind)"), Out.Kind == EHotbarItemKind::Resource);
			TestTrue(TEXT("Out is left untouched by the failures (Type)"), Out.Type == EResourceType::Bone);
			TestEqual(TEXT("Out is left untouched by the failures (Amount)"), Out.Amount, 999);

			TestEqual(TEXT("the active slot is 0"), Hotbar->GetActiveSlot(), 0);
			TestEqual(TEXT("a new game announces nothing"), BarListener->SlotChanges.Num(), 0);
		});
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	Describe("TryTransfer (criteria 2 and 3)", [this]()
	{
		// Mutation (critical): one of the four container paths copies instead of moving (the source keeps its stack: the total doubles) or
		//           loses the stack -> the totals / state lines red; a path moves only part of the stack -> red;
		//           a path broadcasts twice for one slot or forgets the source slot -> the signal lines red;
		//           bar -> bar goes through the inventory (an OnResourceChanged is heard) -> red.
		It("Criterion 2: an empty target receives the whole stack for each of the 4 container combinations", [this]()
		{
			if (!RequireWorld() || !UseWorld(4, 10)) { return; }
			// The bar sources first: PutInBar needs a free scratch inventory slot.
			if (!PutInBar(EResourceType::Seed, 5, 1) || !PutInBar(EResourceType::Wood, 6, 2)) { return; }
			if (!PutInInv(EResourceType::Wheat, 7, 0) || !PutInInv(EResourceType::Stone, 4, 2)) { return; }
			FHotbarSpecState Expected = CaptureState();

			SetInv(Expected, 0, EResourceType::Wheat, 0);
			SetBar(Expected, 0, EResourceType::Wheat, 7);
			ExpectTransfer(TEXT("inventory -> bar"), EItemContainer::Inventory, 0, EItemContainer::Hotbar, 0, Expected,
			               TArray<int32>{ 0 }, TArray<EResourceType>{ EResourceType::Wheat });

			SetBarEmpty(Expected, 1);
			SetInv(Expected, 1, EResourceType::Seed, 5);
			ExpectTransfer(TEXT("bar -> inventory"), EItemContainer::Hotbar, 1, EItemContainer::Inventory, 1, Expected,
			               TArray<int32>{ 1 }, TArray<EResourceType>{ EResourceType::Seed });

			SetInv(Expected, 2, EResourceType::Stone, 0);
			SetInv(Expected, 3, EResourceType::Stone, 4);
			ExpectTransfer(TEXT("inventory -> inventory"), EItemContainer::Inventory, 2, EItemContainer::Inventory, 3, Expected,
			               TArray<int32>(), TArray<EResourceType>{ EResourceType::Stone });

			SetBarEmpty(Expected, 2);
			SetBar(Expected, 3, EResourceType::Wood, 6);
			ExpectTransfer(TEXT("bar -> bar"), EItemContainer::Hotbar, 2, EItemContainer::Hotbar, 3, Expected,
			               TArray<int32>{ 2, 3 }, TArray<EResourceType>());
		});

		// Mutation (critical): the merge adds the whole source (target 13: above the stack max) or refuses a partial merge -> the state lines red;
		//           the rest is lost (source emptied) or the source keeps the whole stack -> the totals line red;
		//           one of the four paths has no clamp (the hotbar paths are separate from the inventory one) -> its line red.
		It("Criterion 3: same type merges up to the stack max and the rest stays in the source for each of the 4 combinations", [this]()
		{
			if (!RequireWorld() || !UseWorld(4, 10)) { return; }
			if (!PutInBar(EResourceType::Wheat, 6, 0) || !PutInBar(EResourceType::Seed, 7, 1)
				|| !PutInBar(EResourceType::Wood, 7, 2) || !PutInBar(EResourceType::Wood, 6, 3)) { return; }
			if (!PutInInv(EResourceType::Wheat, 7, 0) || !PutInInv(EResourceType::Seed, 6, 1)
				|| !PutInInv(EResourceType::Stone, 7, 2) || !PutInInv(EResourceType::Stone, 6, 3)) { return; }
			FHotbarSpecState Expected = CaptureState();

			SetInv(Expected, 0, EResourceType::Wheat, 3);
			SetBar(Expected, 0, EResourceType::Wheat, 10);
			ExpectTransfer(TEXT("merge inventory -> bar"), EItemContainer::Inventory, 0, EItemContainer::Hotbar, 0, Expected,
			               TArray<int32>{ 0 }, TArray<EResourceType>{ EResourceType::Wheat });

			SetBar(Expected, 1, EResourceType::Seed, 3);
			SetInv(Expected, 1, EResourceType::Seed, 10);
			ExpectTransfer(TEXT("merge bar -> inventory"), EItemContainer::Hotbar, 1, EItemContainer::Inventory, 1, Expected,
			               TArray<int32>{ 1 }, TArray<EResourceType>{ EResourceType::Seed });

			SetInv(Expected, 2, EResourceType::Stone, 3);
			SetInv(Expected, 3, EResourceType::Stone, 10);
			ExpectTransfer(TEXT("merge inventory -> inventory"), EItemContainer::Inventory, 2, EItemContainer::Inventory, 3, Expected,
			               TArray<int32>(), TArray<EResourceType>{ EResourceType::Stone });

			SetBar(Expected, 2, EResourceType::Wood, 3);
			SetBar(Expected, 3, EResourceType::Wood, 10);
			ExpectTransfer(TEXT("merge bar -> bar"), EItemContainer::Hotbar, 2, EItemContainer::Hotbar, 3, Expected,
			               TArray<int32>{ 2, 3 }, TArray<EResourceType>());
		});

		// Mutation: a merge that fits exactly leaves a ghost stack of 0 in the source (slot not released: the final TryAddToSlot is refused)
		//           or is refused as "target would be full" (off-by-one on the room) -> the state / accepted lines red.
		It("Criterion 3: a merge that fits exactly empties the source slot and frees it", [this]()
		{
			if (!RequireWorld() || !UseWorld(4, 10)) { return; }
			if (!PutInBar(EResourceType::Wheat, 6, 0) || !PutInBar(EResourceType::Seed, 4, 1) || !PutInBar(EResourceType::Seed, 6, 2)) { return; }
			if (!PutInInv(EResourceType::Wheat, 4, 0)) { return; }
			FHotbarSpecState Expected = CaptureState();

			SetInv(Expected, 0, EResourceType::Wheat, 0);
			SetBar(Expected, 0, EResourceType::Wheat, 10);
			ExpectTransfer(TEXT("exact merge inventory -> bar"), EItemContainer::Inventory, 0, EItemContainer::Hotbar, 0, Expected,
			               TArray<int32>{ 0 }, TArray<EResourceType>{ EResourceType::Wheat });
			TestTrue(TEXT("the emptied inventory slot is free again: another type can be placed in it"), Inventory->TryAddToSlot(0, EResourceType::Stone, 1));

			SetBarEmpty(Expected, 1);
			SetBar(Expected, 2, EResourceType::Seed, 10);
			SetInv(Expected, 0, EResourceType::Stone, 1);
			ExpectTransfer(TEXT("exact merge bar -> bar"), EItemContainer::Hotbar, 1, EItemContainer::Hotbar, 2, Expected,
			               TArray<int32>{ 1, 2 }, TArray<EResourceType>());
		});

		// Mutation (critical): a full target is merged anyway (stack above the max) or swapped -> the state lines red;
		//           the refusal still broadcasts a slot change -> the signal lines red; a partial effect before the refusal -> state red.
		It("Criterion 3: a full target refuses the transfer for each of the 4 combinations and nothing moves", [this]()
		{
			if (!RequireWorld() || !UseWorld(4, 10)) { return; }
			if (!PutInBar(EResourceType::Wheat, 10, 0) || !PutInBar(EResourceType::Seed, 5, 1)
				|| !PutInBar(EResourceType::Wood, 2, 2) || !PutInBar(EResourceType::Wood, 10, 3)) { return; }
			if (!PutInInv(EResourceType::Wheat, 5, 0) || !PutInInv(EResourceType::Seed, 10, 1)
				|| !PutInInv(EResourceType::Stone, 3, 2) || !PutInInv(EResourceType::Stone, 10, 3)) { return; }

			ExpectRefusal(TEXT("full target inventory -> bar"), EItemContainer::Inventory, 0, EItemContainer::Hotbar, 0);
			ExpectRefusal(TEXT("full target bar -> inventory"), EItemContainer::Hotbar, 1, EItemContainer::Inventory, 1);
			ExpectRefusal(TEXT("full target inventory -> inventory"), EItemContainer::Inventory, 2, EItemContainer::Inventory, 3);
			ExpectRefusal(TEXT("full target bar -> bar"), EItemContainer::Hotbar, 2, EItemContainer::Hotbar, 3);
		});

		// Spec since 2026-12-08 ("Oui j'aimerais que quand je drop un slot sur un autre, ca l'echange"): a different type SWAPS the two stacks.
		// Different amounts on each side, so a swap that copies one stack or loses a quantity cannot hide. Expected states are written by hand.
		// Signals (spec: one per touched element): the bar slots touched, and OnResourceChanged for each inventory type whose slot changed.
		// Assumption flagged in the report: for inventory <-> inventory both types are announced although their totals do not change (the
		// existing move test already announces the moved type in that case).
		// Mutation (critical): the swap writes only one side (the source keeps its stack: the total of one type doubles, the other is lost) or
		//           writes the same quantity on both sides -> the state / totals lines red; the swap is refused as before -> the accepted line red;
		//           the signal is sent before the second container is written -> the "final state" lines red; a slot is announced twice -> red.
		It("Criterion 3: a different type swaps the two stacks for each of the 4 combinations and keeps the totals", [this]()
		{
			if (!RequireWorld() || !UseWorld(4, 10)) { return; }
			// The bar first: PutInBar needs a free scratch inventory slot.
			if (!PutInBar(EResourceType::Seed, 3, 0) || !PutInBar(EResourceType::Wood, 7, 2)
				|| !PutInBar(EResourceType::Bone, 6, 4) || !PutInBar(EResourceType::Potion, 8, 5)) { return; }
			if (!PutInInv(EResourceType::Wheat, 5, 0) || !PutInInv(EResourceType::Stone, 9, 1)
				|| !PutInInv(EResourceType::Necrospore, 2, 2) || !PutInInv(EResourceType::Potion, 4, 3)) { return; }
			FHotbarSpecState Expected = CaptureState();

			SetInv(Expected, 0, EResourceType::Seed, 3);
			SetBar(Expected, 0, EResourceType::Wheat, 5);
			ExpectTransfer(TEXT("swap inventory -> bar"), EItemContainer::Inventory, 0, EItemContainer::Hotbar, 0, Expected,
			               TArray<int32>{ 0 }, TArray<EResourceType>{ EResourceType::Wheat, EResourceType::Seed });

			SetBar(Expected, 2, EResourceType::Stone, 9);
			SetInv(Expected, 1, EResourceType::Wood, 7);
			ExpectTransfer(TEXT("swap bar -> inventory"), EItemContainer::Hotbar, 2, EItemContainer::Inventory, 1, Expected,
			               TArray<int32>{ 2 }, TArray<EResourceType>{ EResourceType::Wood, EResourceType::Stone });

			SetInv(Expected, 2, EResourceType::Potion, 4);
			SetInv(Expected, 3, EResourceType::Necrospore, 2);
			ExpectTransfer(TEXT("swap inventory -> inventory"), EItemContainer::Inventory, 2, EItemContainer::Inventory, 3, Expected,
			               TArray<int32>(), TArray<EResourceType>{ EResourceType::Necrospore, EResourceType::Potion });

			SetBar(Expected, 4, EResourceType::Potion, 8);
			SetBar(Expected, 5, EResourceType::Bone, 6);
			ExpectTransfer(TEXT("swap bar -> bar"), EItemContainer::Hotbar, 4, EItemContainer::Hotbar, 5, Expected,
			               TArray<int32>{ 4, 5 }, TArray<EResourceType>());
		});

		// Mutation: the second drop swaps again in the same direction instead of restoring (a stale copy of one stack: a quantity changes), or
		//           the swap leaves a ghost (a slot emptied then rewritten with the wrong type) -> the second ExpectTransfer lines red.
		It("Criterion 3: swapping twice gives back the initial state for the inventory-bar and bar-bar combinations", [this]()
		{
			if (!RequireWorld() || !UseWorld(4, 10)) { return; }
			if (!PutInBar(EResourceType::Seed, 3, 0) || !PutInBar(EResourceType::Potion, 8, 5)) { return; }
			if (!PutInInv(EResourceType::Wheat, 5, 0)) { return; }
			const FHotbarSpecState Initial = CaptureState();
			FHotbarSpecState Expected = Initial;

			SetInv(Expected, 0, EResourceType::Seed, 3);
			SetBar(Expected, 0, EResourceType::Wheat, 5);
			ExpectTransfer(TEXT("first swap inventory -> bar"), EItemContainer::Inventory, 0, EItemContainer::Hotbar, 0, Expected,
			               TArray<int32>{ 0 }, TArray<EResourceType>{ EResourceType::Wheat, EResourceType::Seed });
			ExpectTransfer(TEXT("second swap bar -> inventory (back)"), EItemContainer::Hotbar, 0, EItemContainer::Inventory, 0, Initial,
			               TArray<int32>{ 0 }, TArray<EResourceType>{ EResourceType::Wheat, EResourceType::Seed });

			Expected = Initial;
			SetBar(Expected, 0, EResourceType::Potion, 8);
			SetBar(Expected, 5, EResourceType::Seed, 3);
			ExpectTransfer(TEXT("first swap bar -> bar"), EItemContainer::Hotbar, 0, EItemContainer::Hotbar, 5, Expected,
			               TArray<int32>{ 0, 5 }, TArray<EResourceType>());
			ExpectTransfer(TEXT("second swap bar -> bar (back)"), EItemContainer::Hotbar, 5, EItemContainer::Hotbar, 0, Initial,
			               TArray<int32>{ 0, 5 }, TArray<EResourceType>());
		});

		// The capacity that counts is the one of the TYPE: a stack keeps its quantity when swapped onto a slot that held a type with a smaller max.
		// Mutation: the swap checks the quantity against the target's OLD type (Potion max 16: the Seed 64 is refused or clamped to 16) -> the
		//           accepted line / the amount lines red; the quantities are exchanged instead of the stacks -> the type lines red.
		It("Criterion 3: a swap keeps the quantity of a stack above the stack max of the type it replaces", [this]()
		{
			if (!RequireWorld() || !UseWorld(4, 64)) { return; }
			TMap<EResourceType, int32> Overrides;
			Overrides.Add(EResourceType::Potion, 16);
			Inventory->Configure(4, 64, Overrides);
			ClearHeard();
			if (!PutInBar(EResourceType::Potion, 16, 0) || !PutInInv(EResourceType::Seed, 64, 0)) { return; }
			FHotbarSpecState Expected = CaptureState();

			SetInv(Expected, 0, EResourceType::Potion, 16);
			SetBar(Expected, 0, EResourceType::Seed, 64);
			ExpectTransfer(TEXT("Seed 64 swapped onto a Potion slot (max 16)"), EItemContainer::Inventory, 0, EItemContainer::Hotbar, 0, Expected,
			               TArray<int32>{ 0 }, TArray<EResourceType>{ EResourceType::Seed, EResourceType::Potion });
			SetInv(Expected, 0, EResourceType::Seed, 64);
			SetBar(Expected, 0, EResourceType::Potion, 16);
			ExpectTransfer(TEXT("and swapped back"), EItemContainer::Hotbar, 0, EItemContainer::Inventory, 0, Expected,
			               TArray<int32>{ 0 }, TArray<EResourceType>{ EResourceType::Seed, EResourceType::Potion });
		});
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	Describe("The Remote (criterion 4)", [this]()
	{
		// Mutation (critical): the Remote is accepted in the inventory (it vanishes from the bar: no Remote left) or swapped with an inventory
		//           stack (either direction) -> the refusal lines / the Remote count red; the Remote merges with a stack or replaces it on the
		//           bar (the stack is lost) -> the swap state lines red; the swap with a bar stack is refused -> the accepted lines red;
		//           the stack does not go to the old slot of the Remote -> the state lines red; the move leaves a copy (two Remotes) -> count red.
		It("Criterion 4: the Remote goes to an empty bar slot or swaps with a bar stack and is refused with the inventory in both directions", [this]()
		{
			if (!RequireWorld() || !UseWorld(4, 10)) { return; }
			if (!PutInBar(EResourceType::Wheat, 3, 0) || !PutInInv(EResourceType::Wheat, 2, 0)) { return; }

			ExpectRefusal(TEXT("Remote -> empty inventory slot"), EItemContainer::Hotbar, 8, EItemContainer::Inventory, 1);
			ExpectRefusal(TEXT("Remote -> occupied inventory slot (no swap with the inventory)"), EItemContainer::Hotbar, 8, EItemContainer::Inventory, 0);
			ExpectRefusal(TEXT("inventory stack -> Remote slot (no swap with the inventory)"), EItemContainer::Inventory, 0, EItemContainer::Hotbar, 8);

			FHotbarSpecState Expected = CaptureState();
			SetBarRemote(Expected, 0);
			SetBar(Expected, 8, EResourceType::Wheat, 3);
			ExpectTransfer(TEXT("Remote -> occupied bar slot swaps"), EItemContainer::Hotbar, 8, EItemContainer::Hotbar, 0, Expected,
			               TArray<int32>{ 8, 0 }, TArray<EResourceType>());

			SetBarRemote(Expected, 8);
			SetBar(Expected, 0, EResourceType::Wheat, 3);
			ExpectTransfer(TEXT("bar stack -> Remote slot swaps back"), EItemContainer::Hotbar, 0, EItemContainer::Hotbar, 8, Expected,
			               TArray<int32>{ 0, 8 }, TArray<EResourceType>());

			SetBarEmpty(Expected, 8);
			SetBarRemote(Expected, 4);
			ExpectTransfer(TEXT("Remote -> empty bar slot"), EItemContainer::Hotbar, 8, EItemContainer::Hotbar, 4, Expected,
			               TArray<int32>{ 8, 4 }, TArray<EResourceType>());

			SetBarEmpty(Expected, 4);
			SetBarRemote(Expected, 8);
			ExpectTransfer(TEXT("Remote back to its slot"), EItemContainer::Hotbar, 4, EItemContainer::Hotbar, 8, Expected,
			               TArray<int32>{ 4, 8 }, TArray<EResourceType>());
		});

		// Mutation: an index is range-checked with <= (index 9 / inventory SlotCount read out of range) or not at all for the target -> the
		//           matching refusal line red (or a crash); source == target is handled as a merge into itself (the stack is lost or doubled)
		//           -> the state lines red; an empty source "succeeds" -> the false line red.
		It("Criterion 4: an invalid index an empty source or a source equal to the target is refused and changes nothing", [this]()
		{
			if (!RequireWorld() || !UseWorld(4, 10)) { return; }
			if (!PutInBar(EResourceType::Wheat, 3, 0) || !PutInInv(EResourceType::Wheat, 2, 0)) { return; }

			ExpectRefusal(TEXT("source bar index -1"), EItemContainer::Hotbar, -1, EItemContainer::Hotbar, 1);
			ExpectRefusal(TEXT("source bar index 9"), EItemContainer::Hotbar, 9, EItemContainer::Hotbar, 1);
			ExpectRefusal(TEXT("target bar index -1"), EItemContainer::Hotbar, 0, EItemContainer::Hotbar, -1);
			ExpectRefusal(TEXT("target bar index 9"), EItemContainer::Hotbar, 0, EItemContainer::Hotbar, 9);
			ExpectRefusal(TEXT("source inventory index -1"), EItemContainer::Inventory, -1, EItemContainer::Hotbar, 1);
			ExpectRefusal(TEXT("source inventory index == SlotCount"), EItemContainer::Inventory, 4, EItemContainer::Hotbar, 1);
			ExpectRefusal(TEXT("target inventory index -1"), EItemContainer::Inventory, 0, EItemContainer::Inventory, -1);
			ExpectRefusal(TEXT("target inventory index == SlotCount"), EItemContainer::Inventory, 0, EItemContainer::Inventory, 4);
			ExpectRefusal(TEXT("empty bar source"), EItemContainer::Hotbar, 6, EItemContainer::Hotbar, 7);
			ExpectRefusal(TEXT("empty inventory source"), EItemContainer::Inventory, 3, EItemContainer::Hotbar, 5);
			ExpectRefusal(TEXT("bar source equal to target"), EItemContainer::Hotbar, 0, EItemContainer::Hotbar, 0);
			ExpectRefusal(TEXT("inventory source equal to target"), EItemContainer::Inventory, 0, EItemContainer::Inventory, 0);
			ExpectRefusal(TEXT("Remote onto itself"), EItemContainer::Hotbar, 8, EItemContainer::Hotbar, 8);
		});

		// Mutation (critical): any transfer duplicates or deletes the Remote in some corner (the Remote is swapped onto itself, merged away,
		//           or left in the source after a move or a swap) -> the Remote count turns red at the step; a resource gets lost in a swap or a
		//           merge -> the totals / final state lines red; a refused step is accepted (or the reverse) -> the accepted line red.
		It("Criterion 4: exactly one Remote and conserved totals after a mixed sequence of moves swaps merges and refusals", [this]()
		{
			if (!RequireWorld() || !UseWorld(4, 10)) { return; }
			if (!PutInBar(EResourceType::Wheat, 3, 0) || !PutInInv(EResourceType::Wheat, 2, 0)) { return; }
			const TMap<EResourceType, int32> TotalsBefore = PlayerTotals();
			FHotbarSpecState Expected = CaptureState();

			const FHotbarSequenceStep Steps[] = {
				{ EItemContainer::Hotbar, 8, EItemContainer::Hotbar, 0, true },          // swap: Remote to 0, Wheat 3 to 8
				{ EItemContainer::Inventory, 0, EItemContainer::Hotbar, 0, false },      // refused: inventory stack onto the Remote
				{ EItemContainer::Hotbar, 0, EItemContainer::Inventory, 1, false },      // refused: Remote to the inventory
				{ EItemContainer::Hotbar, 0, EItemContainer::Hotbar, 5, true },          // move: Remote to the empty slot 5
				{ EItemContainer::Hotbar, 8, EItemContainer::Hotbar, 5, true },          // swap: Wheat 3 to 5, Remote back to 8
				{ EItemContainer::Inventory, 0, EItemContainer::Hotbar, 5, true },       // merge: Wheat 2 joins the Wheat 3 of slot 5
				{ EItemContainer::Hotbar, 5, EItemContainer::Inventory, 2, true },       // move: Wheat 5 to the inventory
				{ EItemContainer::Hotbar, 8, EItemContainer::Inventory, 2, false },      // refused: Remote onto an inventory stack
				{ EItemContainer::Inventory, 2, EItemContainer::Hotbar, 8, false },      // refused: inventory stack onto the Remote
				{ EItemContainer::Hotbar, 8, EItemContainer::Hotbar, 8, false },         // refused: the Remote onto itself
				{ EItemContainer::Inventory, 2, EItemContainer::Hotbar, 0, true },       // move: Wheat 5 to the empty slot 0
				{ EItemContainer::Hotbar, 8, EItemContainer::Hotbar, 0, true },          // swap: Remote to 0, Wheat 5 to 8
				{ EItemContainer::Hotbar, 0, EItemContainer::Hotbar, 8, true },          // swap back: Remote home, Wheat 5 at 0
			};
			int32 StepNumber = 0;
			for (const FHotbarSequenceStep& Step : Steps)
			{
				const FString What = FString::Printf(TEXT("after step %d"), StepNumber++);
				TestEqual(*FString::Printf(TEXT("%s: the step is %s"), *What, Step.bAccepted ? TEXT("accepted") : TEXT("refused")),
				          Hotbar->TryTransfer(Step.From, Step.FromIndex, Step.To, Step.ToIndex), Step.bAccepted);
				TestEqual(*FString::Printf(TEXT("%s: exactly one Remote"), *What), CountRemotes(), 1);
				ExpectTotals(What, TotalsBefore);
			}
			SetInv(Expected, 0, EResourceType::Wheat, 0);
			SetBar(Expected, 0, EResourceType::Wheat, 5);
			ExpectState(TEXT("end of the sequence: the 5 Wheat in bar slot 0, the Remote home"), Expected);
		});
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	Describe("Player pickup (criteria 5 and 6)", [this]()
	{
		// Mutation (critical): the inventory is completed before the bar (the bar stack stays at 8 and the inventory one becomes 10) -> the state
		//           lines red; the pickup opens an empty slot before completing the partial stacks -> red;
		//           the new stack goes to the first empty INVENTORY slot (or the last bar slot) instead of the first empty bar slot -> red;
		//           a pickup that touches the bar only also broadcasts OnResourceChanged -> the signal lines red.
		It("Criterion 5: a pickup completes the non full stacks bar first then inventory and then opens the first empty bar slot", [this]()
		{
			if (!RequireWorld() || !UseWorld(4, 10)) { return; }
			if (!PutInBar(EResourceType::Wheat, 8, 0) || !PutInBar(EResourceType::Seed, 3, 1)) { return; }
			if (!PutInInv(EResourceType::Wheat, 9, 0) || !PutInInv(EResourceType::Stone, 2, 1)) { return; }
			FHotbarSpecState Expected = CaptureState();

			// Room: 2 in the bar stack, 1 in the inventory stack. Adding 2 must take the bar room only (the inventory stack stays at 9).
			SetBar(Expected, 0, EResourceType::Wheat, 10);
			ExpectPickup(TEXT("2 Wheat: the bar stack first"), EResourceType::Wheat, 2, Expected, TArray<int32>{ 0 }, TArray<EResourceType>());

			// Bar stack full, 1 left in the inventory stack, then the rest (2) opens the first empty BAR slot (2), not the inventory slot 2.
			SetInv(Expected, 0, EResourceType::Wheat, 10);
			SetBar(Expected, 2, EResourceType::Wheat, 2);
			ExpectPickup(TEXT("3 Wheat: the inventory stack then the first empty bar slot"), EResourceType::Wheat, 3, Expected,
			             TArray<int32>{ 2 }, TArray<EResourceType>{ EResourceType::Wheat });
		});

		// Mutation: the Remote slot (or the bar in general) is used even when it has no empty slot (the pickup would fail or overwrite) -> red;
		//           the new stack goes to the LAST empty inventory slot, or the first empty inventory slot is skipped -> the slot 2 line red.
		It("Criterion 5: with no empty bar slot a new stack opens the first empty inventory slot in index order and the Remote stays put", [this]()
		{
			if (!RequireWorld() || !UseWorld(4, 10) || !HotbarTest::FillBar(*this, World, EResourceType::Bone)) { return; }
			if (!PutInInv(EResourceType::Wheat, 10, 0) || !PutInInv(EResourceType::Stone, 2, 1)) { return; }
			FHotbarSpecState Expected = CaptureState();

			SetInv(Expected, 2, EResourceType::Wheat, 4);
			ExpectPickup(TEXT("4 Wheat with a full bar"), EResourceType::Wheat, 4, Expected, TArray<int32>(), TArray<EResourceType>{ EResourceType::Wheat });
			TestEqual(TEXT("still exactly one Remote"), CountRemotes(), 1);
		});

		// Mutation: a yield above the stack max is refused, or all its stacks go to the inventory, or each new stack skips the bar -> state red;
		//           the stacks are opened from the last empty bar slot -> the slot order red.
		It("Criterion 5: a yield larger than a stack is spread over the first empty bar slots in order", [this]()
		{
			if (!RequireWorld() || !UseWorld(4, 10)) { return; }
			FHotbarSpecState Expected = CaptureState();
			SetBar(Expected, 0, EResourceType::Wheat, 10);
			SetBar(Expected, 1, EResourceType::Wheat, 10);
			SetBar(Expected, 2, EResourceType::Wheat, 5);
			ExpectPickup(TEXT("25 Wheat over three bar slots"), EResourceType::Wheat, 25, Expected, TArray<int32>{ 0, 1, 2 }, TArray<EResourceType>());
		});

		// Mutation: the spread starts with the new stacks before completing the partial inventory stack (Wheat 8 stays) -> red;
		//           after the bar is full the remaining stacks are refused (no spill to the inventory) -> the accepted line red;
		//           the inventory is announced once per step instead of once per type -> the signal-count line red.
		It("Criterion 5: a yield spread over both containers completes the partial stack then fills the bar then the inventory", [this]()
		{
			if (!RequireWorld() || !UseWorld(4, 10)) { return; }
			// Slots 2 to 6: the Staff (7) and the Remote (8) hold the others, so the bar keeps exactly the empty slots 0 and 1.
			for (int32 Index = 2; Index <= 6; ++Index)
			{
				if (!PutInBar(EResourceType::Bone, 10, Index)) { return; }
			}
			if (!PutInInv(EResourceType::Wheat, 8, 0)) { return; }
			FHotbarSpecState Expected = CaptureState();

			SetInv(Expected, 0, EResourceType::Wheat, 10);
			SetBar(Expected, 0, EResourceType::Wheat, 10);
			SetBar(Expected, 1, EResourceType::Wheat, 10);
			SetInv(Expected, 1, EResourceType::Wheat, 10);
			SetInv(Expected, 2, EResourceType::Wheat, 3);
			ExpectPickup(TEXT("35 Wheat: 2 completed then 2 bar stacks then 2 inventory stacks"), EResourceType::Wheat, 35, Expected,
			             TArray<int32>{ 0, 1 }, TArray<EResourceType>{ EResourceType::Wheat });
		});

		// Mutation (critical): the pickup keeps what fits before returning false (the bar slot gets a Wheat 10) -> the state / totals lines red;
		//           the capacity check looks at one container only (the bar has a free slot so 25 is accepted) -> the false line red;
		//           a refusal still broadcasts -> the signal lines red; the exact capacity (20) is refused (off by one) -> the control line red.
		It("Criterion 6: a pickup that does not fit in both containers together changes nothing and says nothing", [this]()
		{
			if (!RequireWorld() || !UseWorld(4, 10)) { return; }
			for (int32 Index = 0; Index <= 5; ++Index)
			{
				if (!PutInBar(EResourceType::Bone, 10, Index)) { return; }
			}
			for (int32 Index = 0; Index <= 2; ++Index)
			{
				if (!PutInInv(EResourceType::Stone, 10, Index)) { return; }
			}
			// One empty bar slot (6: the Staff and the Remote hold 7 and 8) and one empty inventory slot (3): room for two new stacks, not three.
			ExpectPickupRefused(TEXT("25 Wheat need three stacks"), EResourceType::Wheat, 25);
			ExpectPickupRefused(TEXT("21 Wheat need three stacks (just above the capacity)"), EResourceType::Wheat, 21);

			FHotbarSpecState Expected = CaptureState();
			SetBar(Expected, 6, EResourceType::Wheat, 10);
			SetInv(Expected, 3, EResourceType::Wheat, 10);
			ExpectPickup(TEXT("control: 20 Wheat fit exactly"), EResourceType::Wheat, 20, Expected,
			             TArray<int32>{ 6 }, TArray<EResourceType>{ EResourceType::Wheat });
		});

		// Mutation: a full stack of the same type is topped up from nowhere (amount lost) or a new type steals the Remote slot -> red;
		//           a refusal broadcasts -> the signal lines red.
		It("Criterion 6: with everything full nothing can be picked up and nothing is announced", [this]()
		{
			if (!RequireWorld() || !UseWorld(4, 10) || !HotbarTest::FillBar(*this, World, EResourceType::Bone)) { return; }
			for (int32 Index = 0; Index <= 3; ++Index)
			{
				if (!PutInInv(EResourceType::Stone, 10, Index)) { return; }
			}
			ExpectPickupRefused(TEXT("a new type"), EResourceType::Wheat, 1);
			ExpectPickupRefused(TEXT("a type whose stacks are all full (bar)"), EResourceType::Bone, 1);
			ExpectPickupRefused(TEXT("a type whose stacks are all full (inventory)"), EResourceType::Stone, 1);
		});

		// Mutation: a zero or negative amount is accepted (a negative pickup acts as a spend, a zero one broadcasts) -> the state / signal lines red.
		// Assumption (not literally in the spec): the contract of the inventory (amount > 0) extends to the player's pickup and spend.
		It("Criterion 6: a pickup or a spend of zero or a negative amount is refused and changes nothing", [this]()
		{
			if (!RequireWorld() || !UseWorld(4, 10)) { return; }
			if (!PutInBar(EResourceType::Wheat, 5, 0)) { return; }
			const FHotbarSpecState Before = CaptureState();
			ClearHeard();
			TestFalse(TEXT("pickup of 0"), Hotbar->TryAddPlayerResource(EResourceType::Wheat, 0));
			TestFalse(TEXT("pickup of -3"), Hotbar->TryAddPlayerResource(EResourceType::Wheat, -3));
			TestFalse(TEXT("spend of 0"), Hotbar->TrySpendPlayerResource(EResourceType::Wheat, 0));
			TestFalse(TEXT("spend of -2"), Hotbar->TrySpendPlayerResource(EResourceType::Wheat, -2));
			ExpectState(TEXT("after the non-positive operations"), Before);
			ExpectHeard(TEXT("non-positive operations"), TArray<int32>(), TArray<EResourceType>());
		});
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	Describe("Player stock (criterion 7)", [this]()
	{
		// Mutation: the count reads one container only (bar 7 or inventory 8) -> the sum line red; the Remote is counted as a resource -> the
		//           other-type lines red.
		It("Criterion 7: GetPlayerResourceCount adds the bar and the inventory", [this]()
		{
			if (!RequireWorld() || !UseWorld(4, 10)) { return; }
			if (!PutInBar(EResourceType::Wheat, 4, 0) || !PutInBar(EResourceType::Wheat, 3, 3) || !PutInBar(EResourceType::Seed, 1, 5)) { return; }
			if (!PutInInv(EResourceType::Wheat, 6, 0) || !PutInInv(EResourceType::Wheat, 2, 1)) { return; }
			TestEqual(TEXT("Wheat 4 + 3 in the bar and 6 + 2 in the inventory"), Hotbar->GetPlayerResourceCount(EResourceType::Wheat), 15);
			TestEqual(TEXT("the inventory alone does not see the bar"), Inventory->GetResourceCount(EResourceType::Wheat), 8);
			TestEqual(TEXT("Seed only in the bar"), Hotbar->GetPlayerResourceCount(EResourceType::Seed), 1);
			TestEqual(TEXT("a type nobody holds is 0 (the Remote is not a resource)"), Hotbar->GetPlayerResourceCount(EResourceType::Potion), 0);
			TestEqual(TEXT("Stone too"), Hotbar->GetPlayerResourceCount(EResourceType::Stone), 0);
		});

		// Mutation (critical): the spend takes the inventory first (the bar total stays at 7) -> the bar / inventory lines red;
		//           the spend does not continue into the inventory when the bar is short (false, or only the bar part) -> the later lines red;
		//           an inventory change is announced when only the bar was touched -> the signal line red.
		It("Criterion 7: TrySpendPlayerResource spends the bar first then the inventory", [this]()
		{
			if (!RequireWorld() || !UseWorld(4, 10)) { return; }
			if (!PutInBar(EResourceType::Wheat, 4, 0) || !PutInBar(EResourceType::Wheat, 3, 3)) { return; }
			if (!PutInInv(EResourceType::Wheat, 6, 0) || !PutInInv(EResourceType::Wheat, 2, 1)) { return; }
			const TArray<FInventorySlot> InvBefore = Inventory->GetSlots();
			ClearHeard();

			TestTrue(TEXT("spend 5 of 15"), Hotbar->TrySpendPlayerResource(EResourceType::Wheat, 5));
			TestEqual(TEXT("5 came out of the bar: 7 - 5"), BarSum(EResourceType::Wheat), 2);
			const TArray<FInventorySlot>& InvAfter = Inventory->GetSlots();
			bool bInventoryUntouched = InvAfter.Num() == InvBefore.Num();
			for (int32 Index = 0; bInventoryUntouched && Index < InvBefore.Num(); ++Index)
			{
				bInventoryUntouched = SameInv(InvAfter[Index], InvBefore[Index]);
			}
			TestTrue(TEXT("the inventory was not touched"), bInventoryUntouched);
			TestEqual(TEXT("no OnResourceChanged: only the bar changed"), InvListener->Changes.Num(), 0);
			TestTrue(TEXT("only the slots 0 and 3 were announced"), BarListener->SlotChanges.Num() > 0 && !BarListener->SlotChanges.ContainsByPredicate([](int32 Slot) { return Slot != 0 && Slot != 3; }));

			ClearHeard();
			TestTrue(TEXT("spend 9 of 10: the 2 left in the bar then 7 of the inventory"), Hotbar->TrySpendPlayerResource(EResourceType::Wheat, 9));
			TestEqual(TEXT("the bar is empty of Wheat"), BarSum(EResourceType::Wheat), 0);
			TestEqual(TEXT("the inventory gave the rest: 8 - 7"), Inventory->GetResourceCount(EResourceType::Wheat), 1);
			TestEqual(TEXT("the inventory announced once"), InvListener->Changes.Num(), 1);
			TestEqual(TEXT("with its new total"), InvListener->LastCountOf(EResourceType::Wheat), 1);
			TestEqual(TEXT("the Remote is still there"), CountRemotes(), 1);
		});

		// Mutation (critical): OnHotbarChanged is broadcast before the inventory part of the spend is done (the snapshot taken in the bar callback
		//           still shows the old inventory Wheat) -> the matching "signal N was sent with the final state" line red; the same with
		//           OnResourceChanged sent before the bar slots are emptied; a spend that broadcasts nothing -> the snapshot count line red.
		It("Criterion 7: the signals of a spend over both containers are sent once the two containers are updated", [this]()
		{
			if (!RequireWorld() || !UseWorld(4, 10)) { return; }
			if (!PutInBar(EResourceType::Wheat, 4, 0) || !PutInBar(EResourceType::Wheat, 3, 3)) { return; }
			if (!PutInInv(EResourceType::Wheat, 6, 0) || !PutInInv(EResourceType::Wheat, 2, 1)) { return; }
			ClearHeard();

			TestTrue(TEXT("spend 9 of 15: the 7 of the bar then 2 of the inventory"), Hotbar->TrySpendPlayerResource(EResourceType::Wheat, 9));
			TestEqual(TEXT("the bar is empty of Wheat"), BarSum(EResourceType::Wheat), 0);
			TestEqual(TEXT("the inventory gave 2"), Inventory->GetResourceCount(EResourceType::Wheat), 6);
			// Written by hand (one signal per touched element): the bar slots 0 and 3 are emptied, the inventory announces Wheat once.
			TArray<int32> HeardSlots = BarListener->SlotChanges;
			HeardSlots.Sort();
			TestTrue(TEXT("OnHotbarChanged for the slots 0 and 3, once each"), HeardSlots == TArray<int32>({ 0, 3 }));
			TestEqual(TEXT("one OnResourceChanged for Wheat"), InvListener->CountOf(EResourceType::Wheat), 1);
			TestEqual(TEXT("and no other inventory signal"), InvListener->Changes.Num(), 1);
			ExpectSignalsSawFinalState(TEXT("spend over both containers"), 3);
		});

		// Mutation (critical): the spend takes what exists then returns false (partial) -> the state / count lines red;
		//           the exact stock is refused (off by one) -> the control line red; a refusal broadcasts -> the signal lines red.
		It("Criterion 7: a spend above the stock of both containers together is refused whole and the exact stock is accepted", [this]()
		{
			if (!RequireWorld() || !UseWorld(4, 10)) { return; }
			if (!PutInBar(EResourceType::Wheat, 4, 0) || !PutInBar(EResourceType::Seed, 1, 1)) { return; }
			if (!PutInInv(EResourceType::Wheat, 6, 0)) { return; }
			const FHotbarSpecState Before = CaptureState();
			ClearHeard();

			TestFalse(TEXT("11 > 10 Wheat"), Hotbar->TrySpendPlayerResource(EResourceType::Wheat, 11));
			TestFalse(TEXT("a type held by nobody"), Hotbar->TrySpendPlayerResource(EResourceType::Stone, 1));
			TestFalse(TEXT("2 Seed with 1 in the bar and none in the inventory"), Hotbar->TrySpendPlayerResource(EResourceType::Seed, 2));
			ExpectState(TEXT("after the refused spends"), Before);
			ExpectHeard(TEXT("refused spends"), TArray<int32>(), TArray<EResourceType>());

			TestTrue(TEXT("the exact stock (10) is accepted"), Hotbar->TrySpendPlayerResource(EResourceType::Wheat, 10));
			TestEqual(TEXT("no Wheat left anywhere"), Hotbar->GetPlayerResourceCount(EResourceType::Wheat), 0);
			TestEqual(TEXT("the Seed is untouched"), Hotbar->GetPlayerResourceCount(EResourceType::Seed), 1);
			TestEqual(TEXT("the Remote is untouched"), CountRemotes(), 1);
		});
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	Describe("Drops picked up by the player (criterion 6)", [this]()
	{
		// Mutation: the drop still credits the inventory directly (the Wheat lands in the inventory, the bar stays empty) -> both lines red;
		//           the drop is not destroyed after the pickup -> the valid line red.
		It("Criterion 5: a drop picked up by the player lands in the first empty bar slot and not in the inventory", [this]()
		{
			if (!RequireWorld() || !UseWorld(4, 10)) { return; }
			ServantFieldTest::SpawnPlayer(World, false, 0, 0);
			AActor* Pawn = UGameplayStatics::GetPlayerPawn(World, 0);
			if (!TestNotNull(TEXT("harness: player pawn"), Pawn)) { return; }
			AResourceDrop* Drop = SpawnTestDrop(EResourceType::Wheat, 4);
			if (!TestNotNull(TEXT("drop spawned"), Drop)) { return; }
			const TWeakObjectPtr<AResourceDrop> Weak(Drop);
			ClearHeard();

			ServantFieldTest::TickFor(*Wrapper, 0.8); // PickupDelay (0.5 s) elapsed
			SimulateOverlap(Drop, Pawn);
			TestFalse(TEXT("the drop was picked up"), Weak.IsValid());
			FHotbarSlot Slot;
			TestTrue(TEXT("bar slot 0 holds the Wheat"), Hotbar->GetSlotAt(0, Slot) && Slot.Kind == EHotbarItemKind::Resource
				&& Slot.Type == EResourceType::Wheat && Slot.Amount == 4);
			TestEqual(TEXT("the inventory did not receive it"), Inventory->GetResourceCount(EResourceType::Wheat), 0);
			TestEqual(TEXT("no inventory signal"), InvListener->Changes.Num(), 0);
		});

		// Mutation (critical): the waiting drop only listens to the inventory (the retry on OnHotbarChanged is missing) -> still on the ground
		//           after a spend that only touched the bar: the valid line red; the retry credits a part -> the totals lines red.
		It("Criterion 6: a refused drop waiting under the player is picked up after a spend that touches only the bar", [this]()
		{
			if (!RequireWorld() || !UseWorld(1, 10)) { return; }
			if (!PutInInv(EResourceType::Wheat, 10, 0) || !HotbarTest::FillBar(*this, World, EResourceType::Wheat)) { return; }
			ServantFieldTest::SpawnPlayer(World, false, 0, 0);
			AActor* Pawn = UGameplayStatics::GetPlayerPawn(World, 0);
			if (!TestNotNull(TEXT("harness: player pawn"), Pawn)) { return; }
			AResourceDrop* Drop = SpawnTestDrop(EResourceType::Wheat, 4);
			if (!TestNotNull(TEXT("drop spawned"), Drop)) { return; }
			const TWeakObjectPtr<AResourceDrop> Weak(Drop);
			ServantFieldTest::TickFor(*Wrapper, 0.8);
			SimulateOverlap(Drop, Pawn);
			ServantFieldTest::TickFor(*Wrapper, 0.3);
			TestTrue(TEXT("both containers are full of Wheat: the drop stays"), Weak.IsValid());
			TestEqual(TEXT("nothing credited: 7 bar stacks and one inventory stack"), Hotbar->GetPlayerResourceCount(EResourceType::Wheat), 80);
			ClearHeard();

			TestTrue(TEXT("spend 4: it comes out of the bar"), Hotbar->TrySpendPlayerResource(EResourceType::Wheat, 4));
			TestEqual(TEXT("the inventory was not touched by the spend"), Inventory->GetResourceCount(EResourceType::Wheat), 10);
			TestEqual(TEXT("no OnResourceChanged: only OnHotbarChanged can wake the drop"), InvListener->Changes.Num(), 0);
			ServantFieldTest::TickFor(*Wrapper, 0.3); // no new overlap is simulated
			TestFalse(TEXT("room made in the bar: the drop was picked up without a new overlap"), Weak.IsValid());
			TestEqual(TEXT("credited whole: 76 + 4"), Hotbar->GetPlayerResourceCount(EResourceType::Wheat), 80);
			TestEqual(TEXT("it went to the bar, not to the (full) inventory"), Inventory->GetResourceCount(EResourceType::Wheat), 10);
		});
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	Describe("Servant isolation and player consumers (criterion 7)", [this]()
	{
		// Mutation (critical): TryPlant(Inventory) or the servant credit goes through the player stock (the bar seeds are used by the servant,
		//           or the credit lands in an empty bar slot) -> the matching lines red; the inventory counts the bar seeds -> the first line red.
		It("Criterion 7: the servant paths never see nor touch the bar", [this]()
		{
			if (!RequireWorld() || !UseWorld(4, 10)) { return; }
			if (!PutInBar(EResourceType::Seed, 5, 0)) { return; }
			ClearHeard();
			TestEqual(TEXT("the shared inventory does not count the Seed of the bar"), Inventory->GetResourceCount(EResourceType::Seed), 0);
			TestFalse(TEXT("a servant spend finds no Seed"), Inventory->TrySpendResource(EResourceType::Seed, 1));

			AFieldPlot* Field = FieldPlotTest::SpawnField(World, TEXT("IsolationField"), FVector::ZeroVector, EFieldState::Empty);
			if (!TestNotNull(TEXT("harness: field"), Field)) { return; }
			const int32 SeedCost = Field->GetSeedCost();
			const FHotbarSpecState Before = CaptureState();
			TestFalse(TEXT("TryPlant(Inventory) is false: the only seeds are in the bar"), Field->TryPlant(Inventory));
			FieldPlotTest::ExpectState(*this, TEXT("the field is not planted"), Field, EFieldState::Empty);
			ExpectState(TEXT("after the refused TryPlant"), Before);
			ExpectHeard(TEXT("refused TryPlant"), TArray<int32>(), TArray<EResourceType>());

			// Control: with the seeds in the inventory the same call plants, and still leaves the bar alone.
			if (!PutInInv(EResourceType::Seed, SeedCost, 0)) { return; }
			ClearHeard();
			TestTrue(TEXT("control: TryPlant(Inventory) plants with inventory seeds"), Field->TryPlant(Inventory));
			FieldPlotTest::ExpectState(*this, TEXT("control: planted"), Field, EFieldState::Growing);
			TestEqual(TEXT("the inventory seeds were spent"), Inventory->GetResourceCount(EResourceType::Seed), 0);
			TestEqual(TEXT("the bar still holds its 5 Seed"), BarSum(EResourceType::Seed), 5);
			TestEqual(TEXT("no bar signal"), BarListener->SlotChanges.Num(), 0);

			// A direct credit goes to the inventory although the bar has seven empty slots.
			TMap<EResourceType, int32> Credit;
			Credit.Add(EResourceType::Wheat, 3);
			TestTrue(TEXT("the servant credit succeeds"), Inventory->TryAddResources(Credit));
			TestEqual(TEXT("it landed in the inventory"), Inventory->GetResourceCount(EResourceType::Wheat), 3);
			TestEqual(TEXT("nothing in the bar"), BarSum(EResourceType::Wheat), 0);
			TestEqual(TEXT("no bar signal"), BarListener->SlotChanges.Num(), 0);

			// A full inventory refuses the credit although the bar has room: the bar is not an overflow for the servant.
			if (!PutInInv(EResourceType::Stone, 10, 1) || !PutInInv(EResourceType::Stone, 10, 2) || !PutInInv(EResourceType::Stone, 10, 3)) { return; }
			const FHotbarSpecState BeforeFull = CaptureState();
			ClearHeard();
			TMap<EResourceType, int32> NewTypeCredit;
			NewTypeCredit.Add(EResourceType::Wood, 1);
			TestFalse(TEXT("a credit that needs a new inventory slot is refused when the inventory is full"), Inventory->TryAddResources(NewTypeCredit));
			ExpectState(TEXT("after the refused credit: the bar has not been used"), BeforeFull);
			ExpectHeard(TEXT("refused credit"), TArray<int32>(), TArray<EResourceType>());
		});

		// Mutation (critical): the player's planting keeps reading the inventory only (the bar seeds are ignored: the first plant fails) or
		//           the inventory first (the inventory seeds drop to 2 while the bar keeps 3) -> the bar / inventory lines red;
		//           the spend is not all or nothing (the unaffordable plant spends 3) -> the "Seed unchanged" line red.
		It("Criterion 7: the player plants with the stock of the bar and the inventory spending the bar first all or nothing", [this]()
		{
			if (!RequireWorld() || !UseWorld(4, 10)) { return; }
			if (!PutInBar(EResourceType::Seed, 3, 0) || !PutInInv(EResourceType::Seed, 3, 0)) { return; }
			AActor* Player = FieldPlotTest::SpawnPlainActor(World, TEXT("PlanterActor"));
			AFieldPlot* First = FieldPlotTest::SpawnField(World, TEXT("PlantField1"), FVector(0.0, 0.0, 0.0), EFieldState::Empty);
			AFieldPlot* Second = FieldPlotTest::SpawnField(World, TEXT("PlantField2"), FVector(400.0, 0.0, 0.0), EFieldState::Empty);
			AFieldPlot* Third = FieldPlotTest::SpawnField(World, TEXT("PlantField3"), FVector(800.0, 0.0, 0.0), EFieldState::Empty);
			if (!TestTrue(TEXT("harness: player actor and three fields"), Player != nullptr && First != nullptr && Second != nullptr && Third != nullptr)) { return; }
			if (!TestTrue(TEXT("harness: seed costs"), FieldPlotTest::SetSeedCost(First, 1) && FieldPlotTest::SetSeedCost(Second, 2) && FieldPlotTest::SetSeedCost(Third, 4))) { return; }
			ClearHeard();

			IInteractable::Execute_OnInteract(First, Player);
			FieldPlotTest::ExpectState(*this, TEXT("cost 1 with 3 + 3 seeds"), First, EFieldState::Growing);
			TestEqual(TEXT("the bar paid: 3 - 1"), BarSum(EResourceType::Seed), 2);
			TestEqual(TEXT("the inventory is untouched"), Inventory->GetResourceCount(EResourceType::Seed), 3);
			TestEqual(TEXT("no OnResourceChanged"), InvListener->Changes.Num(), 0);

			IInteractable::Execute_OnInteract(Second, Player);
			FieldPlotTest::ExpectState(*this, TEXT("cost 2 with 2 + 3 seeds"), Second, EFieldState::Growing);
			TestEqual(TEXT("the bar paid its last 2"), BarSum(EResourceType::Seed), 0);
			TestEqual(TEXT("the inventory is still untouched"), Inventory->GetResourceCount(EResourceType::Seed), 3);

			IInteractable::Execute_OnInteract(Third, Player);
			FieldPlotTest::ExpectState(*this, TEXT("cost 4 with 3 seeds: not planted"), Third, EFieldState::Empty);
			TestEqual(TEXT("the refused plant spent nothing (inventory)"), Inventory->GetResourceCount(EResourceType::Seed), 3);
			TestEqual(TEXT("the refused plant spent nothing (bar)"), BarSum(EResourceType::Seed), 0);

			if (!PutInBar(EResourceType::Seed, 1, 0)) { return; }
			IInteractable::Execute_OnInteract(Third, Player);
			FieldPlotTest::ExpectState(*this, TEXT("cost 4 with 1 + 3 seeds: planted from both containers"), Third, EFieldState::Growing);
			TestEqual(TEXT("the bar is empty of Seed"), BarSum(EResourceType::Seed), 0);
			TestEqual(TEXT("the inventory is empty of Seed"), Inventory->GetResourceCount(EResourceType::Seed), 0);
		});

		// Mutation (critical): the cauldron spends or checks the inventory only (case 2 stays Idle because the bar Wheat is ignored, or the bar
		//           keeps its Wheat while the inventory pays) -> the Brewing / bar / inventory lines red; a partial spend while unaffordable -> the
		//           case 1 lines red; the affordability check reads the inventory only -> case 3 (2 in the bar and 1 in the inventory) stays Idle: red.
		It("Criterion 7: the cauldron uses the stock of the bar and the inventory spending the bar first and nothing when it cannot afford", [this]()
		{
			if (!RequireWorld() || !UseWorld(4, 10)) { return; }
			FCauldronRecipe Recipe;
			Recipe.Ingredients.Add(EResourceType::Wheat, 3);
			Recipe.OutputType = EResourceType::Potion;
			Recipe.OutputAmount = 1;
			Recipe.BrewDuration = 0.5f;
			ACauldron* Cauldron = SpawnCauldron(TEXT("HotbarCauldron1"), Recipe);
			ACauldron* OtherCauldron = SpawnCauldron(TEXT("HotbarCauldron2"), Recipe);
			if (Cauldron == nullptr || OtherCauldron == nullptr) { return; }

			// Case 1: 1 in the bar + 1 in the inventory = 2 < 3.
			if (!PutInBar(EResourceType::Wheat, 1, 0) || !PutInInv(EResourceType::Wheat, 1, 0)) { return; }
			const FHotbarSpecState Before = CaptureState();
			ClearHeard();
			// The brew is started by the recipe the player chose (TryStartRecipe), no longer by OnInteract.
			TestFalse(TEXT("case 1: cannot afford: refused"), Cauldron->TryStartRecipe(0));
			TestTrue(TEXT("case 1: cannot afford: Idle"), IsCauldronIn(Cauldron, ECauldronState::Idle));
			ExpectState(TEXT("case 1: nothing was spent"), Before);
			ExpectHeard(TEXT("case 1"), TArray<int32>(), TArray<EResourceType>());

			// Case 2: bar 3 (1 + 2), inventory 1: the recipe is paid by the bar alone.
			if (!PutInBar(EResourceType::Wheat, 2, 1)) { return; }
			ClearHeard();
			TestTrue(TEXT("case 2: affordable: accepted"), Cauldron->TryStartRecipe(0));
			TestTrue(TEXT("case 2: affordable: Brewing"), IsCauldronIn(Cauldron, ECauldronState::Brewing));
			TestEqual(TEXT("case 2: the bar paid the three"), BarSum(EResourceType::Wheat), 0);
			TestEqual(TEXT("case 2: the inventory kept its Wheat"), Inventory->GetResourceCount(EResourceType::Wheat), 1);
			TestEqual(TEXT("case 2: no OnResourceChanged"), InvListener->Changes.Num(), 0);

			// Case 3: bar 2, inventory 1: the bar is spent first then the inventory completes.
			if (!PutInBar(EResourceType::Wheat, 2, 0)) { return; }
			TestTrue(TEXT("case 3: affordable with both containers: accepted"), OtherCauldron->TryStartRecipe(0));
			TestTrue(TEXT("case 3: affordable with both containers: Brewing"), IsCauldronIn(OtherCauldron, ECauldronState::Brewing));
			TestEqual(TEXT("case 3: the bar is empty of Wheat"), BarSum(EResourceType::Wheat), 0);
			TestEqual(TEXT("case 3: the inventory is empty of Wheat"), Inventory->GetResourceCount(EResourceType::Wheat), 0);
		});
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	Describe("Save participant Hotbar (criterion 8)", [this]()
	{
		// Mutation: another key or a version other than 2 (the 1 of before the staff, or a forgotten bump) -> the lines red.
		It("Criterion 8: the participant key is Hotbar and its version is 2", [this]()
		{
			if (!RequireWorld() || !BindWorld()) { return; }
			TestTrue(TEXT("key Hotbar"), Hotbar->GetSaveKey() == FName(TEXT("Hotbar")));
			TestEqual(TEXT("version 2"), Hotbar->GetSaveVersion(), HotbarSpecSaveVersion);
		});

		// Mutation (critical): the Remote or the Staff is not written or not read back (no Remote / Staff after the load) or comes back at its
		//           default index (8 / 7) -> the state lines red; empty slots are written too (Slots has 9 entries) -> the entry-count line red;
		//           the amount of a stack is lost -> red; the active slot is written and restored (3 or 5 instead of 0) -> the last line red;
		//           ReadSave forgets to replace the slots that the file does not mention (the live Seed stays) -> the state lines red.
		It("Criterion 8: WriteSave then ReadSave restores the bar with the Staff and the Remote and resets the active slot and not the inventory", [this]()
		{
			if (!RequireWorld() || !BindWorld()) { return; }
			if (!PutInBar(EResourceType::Wheat, 7, 0) || !PutInBar(EResourceType::Necrospore, 5, 6)) { return; }
			TestTrue(TEXT("harness: the Remote moves to slot 3"), Hotbar->TryTransfer(EItemContainer::Hotbar, 8, EItemContainer::Hotbar, 3));
			TestTrue(TEXT("harness: the Staff moves to slot 5"), Hotbar->TryTransfer(EItemContainer::Hotbar, 7, EItemContainer::Hotbar, 5));
			for (int32 Step = 0; Step < 3; ++Step) { Hotbar->StepActiveSlot(1); }
			TestEqual(TEXT("harness: the active slot is 3 when saving"), Hotbar->GetActiveSlot(), 3);
			const FHotbarSpecState Saved = CaptureState();

			FSaveSection Section;
			Hotbar->WriteSave(Section);
			TArray<FSaveSection> Entries;
			if (!TestTrue(TEXT("Slots is a list"), Section.TryGetArray(TEXT("Slots"), Entries, 64))) { return; }
			TestEqual(TEXT("only the 4 non-empty slots are written"), Entries.Num(), 4);
			TArray<int32> WrittenSlots;
			for (const FSaveSection& Entry : Entries)
			{
				int32 Slot = INDEX_NONE;
				if (Entry.TryGetInt(TEXT("Slot"), Slot, 0, 8)) { WrittenSlots.Add(Slot); }
			}
			WrittenSlots.Sort();
			TestTrue(TEXT("the written slots are 0 3 5 and 6"), WrittenSlots == TArray<int32>({ 0, 3, 5, 6 }));

			// Change everything: the unique items go back, the stacks are spent, something else is parked, the active slot moves.
			TestTrue(TEXT("harness: Remote back to 8"), Hotbar->TryTransfer(EItemContainer::Hotbar, 3, EItemContainer::Hotbar, 8));
			TestTrue(TEXT("harness: Staff back to 7"), Hotbar->TryTransfer(EItemContainer::Hotbar, 5, EItemContainer::Hotbar, 7));
			TestTrue(TEXT("harness: spend the Wheat"), Hotbar->TrySpendPlayerResource(EResourceType::Wheat, 7));
			TestTrue(TEXT("harness: spend the Necrospore"), Hotbar->TrySpendPlayerResource(EResourceType::Necrospore, 5));
			if (!PutInBar(EResourceType::Seed, 2, 4)) { return; }
			Hotbar->StepActiveSlot(1);
			Hotbar->StepActiveSlot(1);
			TestEqual(TEXT("harness: the active slot is 5 before the load"), Hotbar->GetActiveSlot(), 5);

			FHotbarSpecState Expected = CaptureState();
			Expected.Bar = Saved.Bar;
			TestTrue(TEXT("ReadSave accepts the section it wrote"), Hotbar->ReadSave(Section, Hotbar->GetSaveVersion()));
			ExpectState(TEXT("after ReadSave"), Expected);
			TestEqual(TEXT("exactly one Remote"), CountRemotes(), 1);
			TestEqual(TEXT("exactly one Staff"), CountStaffs(), 1);
			TestEqual(TEXT("the active slot is back to 0 (not saved, not 3, not 5)"), Hotbar->GetActiveSlot(), 0);
		});

		// Mutation (critical): a clamp instead of a refusal (Slot 9 -> 8, Amount 65 -> 64, Necrospore 6 -> 5) -> ReadSave returns true: the "refuses" line red;
		//           the valid entries applied on the fly before the bad one is met (the file is validated and applied entry by entry) -> ReadSave
		//           returns false but the bar changed: the "bar is intact" lines of the "last entry" variants red (Wheat 7 at 0 and the Remote
		//           at 3 were applied), the "first entry" variants alone would not see it; one variant accepted -> its line red;
		//           the active slot is reset by a refused read -> the active line red; the stack max is one global value (64) instead of the
		//           per-type one -> the Necrospore variant red.
		It("Criterion 8: every invalid section is refused whole and leaves the bar and the active slot intact", [this]()
		{
			if (!RequireWorld() || !BindWorld()) { return; }

			// Control first: the base section is valid (and the same one the variants tamper with), so a refusal below is about the tampering
			// and not about the format of the section. It also sets the live state: Remote at 3, Staff at 7, Wheat 7 at 0, Necrospore 5 at 6.
			{
				const FSaveSection Control = BuildBaseSection();
				if (!TestTrue(TEXT("control: ReadSave accepts a valid version 2 section (format assumption of this spec)"), Hotbar->ReadSave(Control, HotbarSpecSaveVersion))) { return; }
				FHotbarSlot Slot;
				TestTrue(TEXT("control: the Staff is at index 7"), Hotbar->GetSlotAt(7, Slot) && Slot.Kind == EHotbarItemKind::Staff);
				TestTrue(TEXT("control: the Remote is at index 3"), Hotbar->GetSlotAt(3, Slot) && Slot.Kind == EHotbarItemKind::Remote);
				TestTrue(TEXT("control: Wheat 7 at index 0"), Hotbar->GetSlotAt(0, Slot) && Slot.Kind == EHotbarItemKind::Resource
					&& Slot.Type == EResourceType::Wheat && Slot.Amount == 7);
				TestTrue(TEXT("control: Necrospore 5 (the stack max) at index 6"), Hotbar->GetSlotAt(6, Slot) && Slot.Kind == EHotbarItemKind::Resource
					&& Slot.Type == EResourceType::Necrospore && Slot.Amount == 5);
			}
			// The live state differs from the base section on purpose: a partial application would be visible.
			TestTrue(TEXT("harness: Remote to slot 8"), Hotbar->TryTransfer(EItemContainer::Hotbar, 3, EItemContainer::Hotbar, 8));
			TestTrue(TEXT("harness: Staff to slot 2"), Hotbar->TryTransfer(EItemContainer::Hotbar, 7, EItemContainer::Hotbar, 2));
			TestTrue(TEXT("harness: spend the Wheat"), Hotbar->TrySpendPlayerResource(EResourceType::Wheat, 7));
			TestTrue(TEXT("harness: spend the Necrospore"), Hotbar->TrySpendPlayerResource(EResourceType::Necrospore, 5));
			if (!PutInBar(EResourceType::Seed, 4, 1)) { return; }
			Hotbar->StepActiveSlot(1);
			Hotbar->StepActiveSlot(1);
			TestEqual(TEXT("harness: the active slot is 2"), Hotbar->GetActiveSlot(), 2);

			// Every fault of one entry is applied to the FIRST entry (nothing was applied before it) and to the LAST one (two valid entries come
			// before it: Wheat 7 at 0 and the Remote at 3, which would change the live state if they were applied on the fly).
			const FHotbarEntryFault Faults[] = {
				{ TEXT("Slot above the range (9)"), [](FSaveSection& Entry, bool) { Entry.SetInt(TEXT("Slot"), 9); } },
				{ TEXT("Slot below the range (-1)"), [](FSaveSection& Entry, bool) { Entry.SetInt(TEXT("Slot"), -1); } },
				// First entry: takes the slot of the last one (6). Last entry: takes the slot of the first one (0).
				{ TEXT("duplicate Slot"), [](FSaveSection& Entry, bool bLast) { Entry.SetInt(TEXT("Slot"), bLast ? 0 : 6); } },
				{ TEXT("unknown Kind"), [](FSaveSection& Entry, bool) { Entry.SetString(TEXT("Kind"), TEXT("Banana")); } },
				{ TEXT("unknown Type"), [](FSaveSection& Entry, bool) { Entry.SetString(TEXT("Type"), TEXT("Banana")); } },
				{ TEXT("Amount 0"), [](FSaveSection& Entry, bool) { Entry.SetInt(TEXT("Amount"), 0); } },
				{ TEXT("negative Amount"), [](FSaveSection& Entry, bool) { Entry.SetInt(TEXT("Amount"), -4); } },
				{ TEXT("Amount above the stack max of Wheat (65)"), [](FSaveSection& Entry, bool)
					{ Entry.SetString(TEXT("Type"), TypeName(EResourceType::Wheat)); Entry.SetInt(TEXT("Amount"), 65); } },
				{ TEXT("Amount above the stack max of Necrospore (6 > 5)"), [](FSaveSection& Entry, bool)
					{ Entry.SetString(TEXT("Type"), TypeName(EResourceType::Necrospore)); Entry.SetInt(TEXT("Amount"), 6); } },
				{ TEXT("two Remotes"), [](FSaveSection& Entry, bool) { Entry.SetString(TEXT("Kind"), KindName(EHotbarItemKind::Remote)); } },
				{ TEXT("two Staffs"), [](FSaveSection& Entry, bool) { Entry.SetString(TEXT("Kind"), KindName(EHotbarItemKind::Staff)); } },
			};

			TArray<FHotbarSaveVariant> Variants;
			for (const bool bLast : { false, true })
			{
				for (const FHotbarEntryFault& Fault : Faults)
				{
					const TFunction<void(FSaveSection&, bool)> Apply = Fault.Apply;
					Variants.Add({ FString::Printf(TEXT("%s on the %s entry"), Fault.Name, bLast ? TEXT("last") : TEXT("first")), [Apply, bLast]()
					{
						return Tampered([&Apply, bLast](TArray<FSaveSection>& Entries) { Apply(bLast ? Entries.Last() : Entries[0], bLast); });
					} });
				}
			}
			// Faults of the whole section. "no Remote" is only seen once every entry has been read: the two valid ones must not have been applied.
			Variants.Add({ TEXT("no Remote"), []() { return BuildBaseSection(false, true); } });
			Variants.Add({ TEXT("no Staff"), []() { return BuildBaseSection(true, false); } });
			Variants.Add({ TEXT("neither Staff nor Remote"), []() { return BuildBaseSection(false, false); } });
			// A Staff is not a resource: an entry that gives it a Type is refused, whatever its Amount.
			Variants.Add({ TEXT("Staff with a Type"), []()
			{
				FSaveSection Section = BuildBaseSection(true, false);
				FSaveSection Entry = Section.AddArrayEntry(TEXT("Slots"));
				Entry.SetInt(TEXT("Slot"), 7);
				Entry.SetString(TEXT("Kind"), KindName(EHotbarItemKind::Staff));
				Entry.SetString(TEXT("Type"), TypeName(EResourceType::Wheat));
				return Section;
			} });
			Variants.Add({ TEXT("Slots absent"), []() { return FSaveSection(); } });
			Variants.Add({ TEXT("Slots is not a list"), []() { FSaveSection Section; Section.SetInt(TEXT("Slots"), 3); return Section; } });
			Variants.Add({ TEXT("65 entries (also duplicates: the 64 limit cannot be isolated, the bar has 9 slots)"), []()
			{
				FSaveSection Section;
				AddRemoteEntry(Section, 0);
				for (int32 Index = 1; Index < 65; ++Index) { AddResourceEntry(Section, 1 + (Index % 8), EResourceType::Wheat, 1); }
				return Section;
			} });

			const FHotbarSpecState Before = CaptureState();
			for (const FHotbarSaveVariant& Variant : Variants)
			{
				const FSaveSection Section = Variant.Build();
				TestFalse(*FString::Printf(TEXT("%s: ReadSave refuses"), *Variant.Name), Hotbar->ReadSave(Section, HotbarSpecSaveVersion));
				ExpectState(FString::Printf(TEXT("%s: the bar is intact"), *Variant.Name), Before);
				TestEqual(*FString::Printf(TEXT("%s: the active slot is intact"), *Variant.Name), Hotbar->GetActiveSlot(), 2);
			}
		});

		// Spec (item 10b): "Toute autre version (dont la 1) : refusee, barre inchangee, sans migration ni clamp". The section is valid in every
		// other respect (it is the control of the previous test, plus a version 1 of the same content): only the version can make it fail.
		// Mutation (critical): the version is not checked, or the 1 is migrated (the old section is accepted and the Staff added by hand) ->
		//           the version 1 line red; any version >= 2 accepted (a "<" check instead of "!=") -> the version 3 line red; the control (version 2)
		//           refused -> the control line red; a refusal that still touches the bar or the active slot -> the intact lines red.
		It("Criterion 8: a valid section is refused whatever its version but 2 and the bar stays intact", [this]()
		{
			if (!RequireWorld() || !BindWorld()) { return; }
			if (!PutInBar(EResourceType::Seed, 4, 1)) { return; }
			Hotbar->StepActiveSlot(1);
			Hotbar->StepActiveSlot(1);
			const FHotbarSpecState Before = CaptureState();

			const FSaveSection Valid = BuildBaseSection();
			const int32 RefusedVersions[] = { 1, 0, 3, -1 };
			for (const int32 Version : RefusedVersions)
			{
				TestFalse(*FString::Printf(TEXT("a valid section read as version %d is refused"), Version), Hotbar->ReadSave(Valid, Version));
				ExpectState(*FString::Printf(TEXT("version %d refused: the bar is intact"), Version), Before);
				TestEqual(*FString::Printf(TEXT("version %d refused: the active slot is intact"), Version), Hotbar->GetActiveSlot(), 2);
			}

			// Control: the very same section is accepted as version 2, so the refusals above are about the version only.
			TestTrue(TEXT("control: the same section read as version 2 is accepted"), Hotbar->ReadSave(Valid, HotbarSpecSaveVersion));
			FHotbarSlot Slot;
			TestTrue(TEXT("control: it applied (Wheat 7 at index 0)"), Hotbar->GetSlotAt(0, Slot) && Slot.Kind == EHotbarItemKind::Resource
				&& Slot.Type == EResourceType::Wheat && Slot.Amount == 7);
		});

		// Mutation: the boundaries are refused (Slot 8 or Amount == max treated as out of range, Amount 1 refused) -> the accepted / state lines red;
		//           a Remote at index 0 is rejected (the Remote is not bound to slot 8), or the Staff must stay at 7 -> red.
		It("Criterion 8: the boundary values are accepted Slot 0 and 8 Amount 1 and the stack max and the unique items anywhere", [this]()
		{
			if (!RequireWorld() || !BindWorld()) { return; }
			FSaveSection Section;
			AddRemoteEntry(Section, 0);
			AddStaffEntry(Section, 1);
			AddResourceEntry(Section, 8, EResourceType::Wheat, 64);
			AddResourceEntry(Section, 4, EResourceType::Seed, 1);
			AddResourceEntry(Section, 5, EResourceType::Potion, 16);
			TestTrue(TEXT("ReadSave accepts the boundaries"), Hotbar->ReadSave(Section, HotbarSpecSaveVersion));

			FHotbarSpecState Expected = CaptureState();
			for (int32 Index = 0; Index < 9; ++Index) { SetBarEmpty(Expected, Index); }
			SetBarRemote(Expected, 0);
			SetBarStaff(Expected, 1);
			SetBar(Expected, 8, EResourceType::Wheat, 64);
			SetBar(Expected, 4, EResourceType::Seed, 1);
			SetBar(Expected, 5, EResourceType::Potion, 16);
			ExpectState(TEXT("after the boundary section"), Expected);
		});
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	Describe("Active slot (criterion 9 and the logic of 8c)", [this]()
	{
		// Mutation (critical): no wrap (stuck at 8) or a modulo of a negative number (-1 stays -1) -> the matching step line red;
		//           the signal is sent twice or not at all -> the count line red; it announces the old index -> the value line red.
		It("Criterion 9: StepActiveSlot plus one walks 1 to 8 then wraps from the ninth slot to the first with one signal per step", [this]()
		{
			if (!RequireWorld() || !BindWorld()) { return; }
			for (int32 Step = 1; Step <= 9; ++Step)
			{
				const int32 Expected = Step % 9;
				Hotbar->StepActiveSlot(1);
				TestEqual(*FString::Printf(TEXT("step %d: active slot"), Step), Hotbar->GetActiveSlot(), Expected);
				if (TestEqual(*FString::Printf(TEXT("step %d: one signal more"), Step), BarListener->ActiveChanges.Num(), Step))
				{
					TestEqual(*FString::Printf(TEXT("step %d: the signal carries the new index"), Step), BarListener->ActiveChanges.Last(), Expected);
				}
			}
		});

		It("Criterion 9: StepActiveSlot minus one wraps from the first slot to the ninth then walks down with one signal per step", [this]()
		{
			if (!RequireWorld() || !BindWorld()) { return; }
			for (int32 Step = 1; Step <= 9; ++Step)
			{
				const int32 Expected = (9 - Step) % 9;
				Hotbar->StepActiveSlot(-1);
				TestEqual(*FString::Printf(TEXT("step %d: active slot"), Step), Hotbar->GetActiveSlot(), Expected);
				if (TestEqual(*FString::Printf(TEXT("step %d: one signal more"), Step), BarListener->ActiveChanges.Num(), Step))
				{
					TestEqual(*FString::Printf(TEXT("step %d: the signal carries the new index"), Step), BarListener->ActiveChanges.Last(), Expected);
				}
			}
			Hotbar->StepActiveSlot(1);
			Hotbar->StepActiveSlot(1);
			Hotbar->StepActiveSlot(1);
			Hotbar->StepActiveSlot(-1);
			TestEqual(TEXT("mixed steps: 0 + 3 - 1"), Hotbar->GetActiveSlot(), 2);
		});

		// ---- 8c: the Character turns the mouse wheel axis into one step ----
		// Mutation (critical): the step is the axis value (3.0 moves three slots, -2.5 two) or its rounding (0.3 rounds to 0 and does nothing)
		//           -> the "3.0" / "0.3" lines red; the direction is inverted (positive goes back) -> the first lines red;
		//           an axis of 0 still steps (the test is >= 0 instead of > 0) -> the "0 does nothing" lines red;
		//           the Character broadcasts by itself on top of StepActiveSlot -> the signal count lines red.
		It("Criterion 9: DoSelectHotbarSlot moves one slot by the sign of the axis and 0 does nothing", [this]()
		{
			if (!RequireWorld() || !BindWorld()) { return; }
			ATestHotbarCharacter* Player = MakeCharacter(true);
			if (!TestNotNull(TEXT("harness: character created"), Player)) { return; }

			Player->CallSelectHotbarSlot(1.0f);
			TestEqual(TEXT("+1.0 goes to the next slot"), Hotbar->GetActiveSlot(), 1);
			TestTrue(TEXT("one OnActiveSlotChanged carrying 1"), BarListener->ActiveChanges == TArray<int32>({ 1 }));

			Player->CallSelectHotbarSlot(0.0f);
			TestEqual(TEXT("0.0 does nothing"), Hotbar->GetActiveSlot(), 1);
			TestEqual(TEXT("0.0 broadcasts nothing"), BarListener->ActiveChanges.Num(), 1);

			Player->CallSelectHotbarSlot(-1.0f);
			TestEqual(TEXT("-1.0 goes back to the previous slot"), Hotbar->GetActiveSlot(), 0);
			TestTrue(TEXT("a second signal carrying 0"), BarListener->ActiveChanges == TArray<int32>({ 1, 0 }));

			Player->CallSelectHotbarSlot(3.0f);
			TestEqual(TEXT("+3.0 (several notches in one value) is ONE step: slot 1, not 3"), Hotbar->GetActiveSlot(), 1);
			Player->CallSelectHotbarSlot(-2.5f);
			TestEqual(TEXT("-2.5 is ONE step back: slot 0, not wrapped by two"), Hotbar->GetActiveSlot(), 0);
			Player->CallSelectHotbarSlot(0.3f);
			TestEqual(TEXT("+0.3: only the sign counts, the slot moves"), Hotbar->GetActiveSlot(), 1);
			Player->CallSelectHotbarSlot(-0.3f);
			TestEqual(TEXT("-0.3: only the sign counts, the slot moves back"), Hotbar->GetActiveSlot(), 0);
			TestEqual(TEXT("exactly one signal per non-zero call (6 calls)"), BarListener->ActiveChanges.Num(), 6);
		});

		// Mutation (critical): the relay always passes 1.0 (the -1 line red) or reads the value as a bool (-1 and 3 act as +1: the -1 line red;
		//           0 acts as no-op either way) or drops it (nothing moves: the +1 line red) -> the matching lines red.
		It("Criterion 9: the Input Action relay forwards the axis value to the selection", [this]()
		{
			if (!RequireWorld() || !BindWorld()) { return; }
			ATestHotbarCharacter* Player = MakeCharacter(true);
			if (!TestNotNull(TEXT("harness: character created"), Player)) { return; }

			Player->CallSelectHotbarInput(FInputActionValue(1.f));
			TestEqual(TEXT("axis +1 advances one slot"), Hotbar->GetActiveSlot(), 1);
			Player->CallSelectHotbarInput(FInputActionValue(0.f));
			TestEqual(TEXT("axis 0 does nothing"), Hotbar->GetActiveSlot(), 1);
			TestEqual(TEXT("axis 0 broadcasts nothing"), BarListener->ActiveChanges.Num(), 1);
			Player->CallSelectHotbarInput(FInputActionValue(-1.f));
			TestEqual(TEXT("axis -1 goes back one slot"), Hotbar->GetActiveSlot(), 0);
			Player->CallSelectHotbarInput(FInputActionValue(3.f));
			TestEqual(TEXT("axis +3 is one step"), Hotbar->GetActiveSlot(), 1);
			TestEqual(TEXT("three non-zero values: three signals"), BarListener->ActiveChanges.Num(), 3);
		});

		// Mutation: the Character does its own modulo on an index it keeps (it ignores the wrap of StepActiveSlot, or reads a stale copy of the
		//           active slot) -> the wrap lines red; no wrap at the end (stays on 8) or a modulo of a negative number (-1) -> red.
		It("Criterion 9: DoSelectHotbarSlot wraps from the ninth slot to the first and from the first to the ninth", [this]()
		{
			if (!RequireWorld() || !BindWorld()) { return; }
			ATestHotbarCharacter* Player = MakeCharacter(true);
			if (!TestNotNull(TEXT("harness: character created"), Player)) { return; }

			Player->CallSelectHotbarSlot(-1.0f);
			TestEqual(TEXT("-1 from the first slot gives the ninth (index 8)"), Hotbar->GetActiveSlot(), 8);
			Player->CallSelectHotbarSlot(1.0f);
			TestEqual(TEXT("+1 from the ninth slot gives the first (index 0)"), Hotbar->GetActiveSlot(), 0);
			TestTrue(TEXT("the two signals carry 8 then 0"), BarListener->ActiveChanges == TArray<int32>({ 8, 0 }));
		});

		// Mutation: the Character dereferences the world's hotbar without a check, or reaches another world through a global (the test world's
		//           hotbar moves) -> a crash or the "world untouched" lines red.
		// A Game test world always has its UHotbarSubsystem: the case "no subsystem" is reached with a character that has no world at all.
		It("Criterion 9: DoSelectHotbarSlot of a character without world does not crash and touches no hotbar", [this]()
		{
			if (!RequireWorld() || !BindWorld()) { return; }
			ATestHotbarCharacter* Lost = MakeCharacter(false);
			if (!TestNotNull(TEXT("harness: character created"), Lost)) { return; }
			TestNull(TEXT("harness: this character has no world (so no hotbar subsystem to find)"), Lost->GetWorld());

			Lost->CallSelectHotbarSlot(1.0f);
			Lost->CallSelectHotbarSlot(-1.0f);
			TestEqual(TEXT("the test world's active slot is untouched"), Hotbar->GetActiveSlot(), 0);
			TestEqual(TEXT("and nothing was announced"), BarListener->ActiveChanges.Num(), 0);
		});
	});

	// ==============================================================================================================================
	// Inventory manipulation (documentation-technique.md, sections 4 and 15): SetActiveSlot, TryTakeFromSlot, TryPutIntoSlot, TryQuickMove, and
	// the Character selecting a slot by its number. Written from the specified behaviour and the public header only. The held stack and the clicks are in
	// InventoryCursorSpec.cpp. Indices of UHotbarSubsystem are 0-based; DoSelectHotbarSlotNumber is 1-based (like the keys).
	// ==============================================================================================================================
	Describe("9a-2 SetActiveSlot", [this]()
	{
		// Mutation (critical): the signal is sent twice (once by SetActiveSlot, once by a helper) or not at all, or carries the old index ->
		//           the ActiveChanges lists red; the last slot (8) is refused (off-by-one on the count) -> the "8" line red.
		It("selects the slot and broadcasts OnActiveSlotChanged once per change", [this]()
		{
			if (!RequireWorld() || !BindWorld()) { return; }
			TestTrue(TEXT("slot 4 is accepted"), Hotbar->SetActiveSlot(4));
			TestEqual(TEXT("slot 4 is active"), Hotbar->GetActiveSlot(), 4);
			TestTrue(TEXT("one signal carrying 4"), BarListener->ActiveChanges == TArray<int32>({ 4 }));
			TestTrue(TEXT("the last slot (index 8) is accepted"), Hotbar->SetActiveSlot(8));
			TestEqual(TEXT("slot 8 is active"), Hotbar->GetActiveSlot(), 8);
			TestTrue(TEXT("back to the first slot is accepted"), Hotbar->SetActiveSlot(0));
			TestEqual(TEXT("slot 0 is active"), Hotbar->GetActiveSlot(), 0);
			TestTrue(TEXT("exactly one signal per change: 4, 8, 0"), BarListener->ActiveChanges == TArray<int32>({ 4, 8, 0 }));
		});

		// Mutation (critical): an already active slot is broadcast again (and answers true) -> the first lines red; an invalid index is
		//           accepted or clamped (the active slot moves) -> the active slot lines red.
		It("answers false and broadcasts nothing for an invalid index or the active slot", [this]()
		{
			if (!RequireWorld() || !BindWorld()) { return; }
			TestFalse(TEXT("slot 0 is already active at the start"), Hotbar->SetActiveSlot(0));
			TestFalse(TEXT("index -1"), Hotbar->SetActiveSlot(-1));
			TestFalse(TEXT("index 9 (one past the end)"), Hotbar->SetActiveSlot(9));
			TestFalse(TEXT("index 100"), Hotbar->SetActiveSlot(100));
			TestEqual(TEXT("the active slot did not move"), Hotbar->GetActiveSlot(), 0);
			TestEqual(TEXT("nothing was announced"), BarListener->ActiveChanges.Num(), 0);

			TestTrue(TEXT("slot 3 is accepted"), Hotbar->SetActiveSlot(3));
			TestFalse(TEXT("slot 3 again: already active"), Hotbar->SetActiveSlot(3));
			TestEqual(TEXT("still slot 3"), Hotbar->GetActiveSlot(), 3);
			TestEqual(TEXT("only the first selection was announced"), BarListener->ActiveChanges.Num(), 1);
		});
	});

	Describe("9a-2 TryQuickMove", [this]()
	{
		// The spec example, exactly: 40 seeds (stack max 64) towards a bar holding 30 seeds.
		// Mutation (critical): the pile of 30 is not completed first (the 40 go to the first empty slot: bar slots 0 and 1 end 30 and 40) or it
		//           is completed beyond the max (70) -> the state lines red; the rest is lost or the source keeps it -> the totals line red;
		//           the move goes inside the inventory -> red.
		It("completes the pile of 30 seeds to 64 and puts the 6 others in the first empty slot", [this]()
		{
			if (!RequireWorld() || !UseWorld(4, 64)) { return; }
			if (!PutInBar(EResourceType::Seed, 30, 0) || !PutInInv(EResourceType::Seed, 40, 0)) { return; }
			FHotbarSpecState Expected = CaptureState();
			SetInv(Expected, 0, EResourceType::Seed, 0);
			SetBar(Expected, 0, EResourceType::Seed, 64);
			SetBar(Expected, 1, EResourceType::Seed, 6);
			ClearHeard();
			TestTrue(TEXT("the quick move took place"), Hotbar->TryQuickMove(EItemContainer::Inventory, 0));
			ExpectState(TEXT("40 + 30 seeds"), Expected);
			TestEqual(TEXT("70 seeds in all"), Hotbar->GetPlayerResourceCount(EResourceType::Seed), 70);
			TestTrue(TEXT("the touched bar slots (0 and 1) were announced, no other"), TSet<int32>(BarListener->SlotChanges).Num() == 2
				&& BarListener->SlotChanges.Contains(0) && BarListener->SlotChanges.Contains(1));
			TestTrue(TEXT("the inventory was announced for the Seed"), InvListener->CountOf(EResourceType::Seed) >= 1);
		});

		// Spec: "remplit d'abord les piles du meme type non pleines (ordre d'index), puis les slots vides".
		// Mutation (critical): the empty slots are used before the partial piles (the 20 go to bar slot 2) or the order is reversed (slot 1
		//           completed first) -> the state lines red.
		It("fills the not full piles in index order before any empty slot", [this]()
		{
			if (!RequireWorld() || !UseWorld(4, 64)) { return; }
			if (!PutInBar(EResourceType::Seed, 60, 0) || !PutInBar(EResourceType::Seed, 62, 1) || !PutInInv(EResourceType::Seed, 20, 0)) { return; }
			FHotbarSpecState Expected = CaptureState();
			SetInv(Expected, 0, EResourceType::Seed, 0);
			SetBar(Expected, 0, EResourceType::Seed, 64); // +4
			SetBar(Expected, 1, EResourceType::Seed, 64); // +2
			SetBar(Expected, 2, EResourceType::Seed, 14); // the 14 others, first empty slot
			TestTrue(TEXT("the quick move took place"), Hotbar->TryQuickMove(EItemContainer::Inventory, 0));
			ExpectState(TEXT("order of the fill"), Expected);
		});

		// Mutation (critical): the move is always inventory -> bar (the bar pile goes nowhere) or stays in the same container -> red.
		It("goes to the OTHER container whichever the source (bar to inventory, never merged inside the same container)", [this]()
		{
			if (!RequireWorld() || !UseWorld(4, 64)) { return; }
			if (!PutInBar(EResourceType::Wheat, 5, 3) || !PutInInv(EResourceType::Wheat, 62, 0)) { return; }
			FHotbarSpecState Expected = CaptureState();
			SetBar(Expected, 3, EResourceType::Wheat, 0);
			SetInv(Expected, 0, EResourceType::Wheat, 64); // +2
			SetInv(Expected, 1, EResourceType::Wheat, 3);  // the 3 others, first empty inventory slot
			TestTrue(TEXT("bar -> inventory took place"), Hotbar->TryQuickMove(EItemContainer::Hotbar, 3));
			ExpectState(TEXT("bar -> inventory"), Expected);

			// An inventory pile with another not full pile of the same type next to it: it still goes to the bar.
			if (!PutInInv(EResourceType::Stone, 5, 2) || !PutInInv(EResourceType::Stone, 3, 3)) { return; }
			Expected = CaptureState();
			SetInv(Expected, 2, EResourceType::Stone, 0);
			SetBar(Expected, 0, EResourceType::Stone, 5);
			TestTrue(TEXT("inventory -> bar took place"), Hotbar->TryQuickMove(EItemContainer::Inventory, 2));
			ExpectState(TEXT("inventory -> bar, the neighbour pile of the same container is not touched"), Expected);
		});

		// Spec: "barre pleine : false, rien ne change". Also "deplace le maximum, le reste demeure".
		// Mutation (critical): a partial move is refused (all or nothing: the 4 seeds never move) or the rest is lost / duplicated -> the
		//           first state lines red; a full bar still answers true or changes something -> the second lines red.
		It("moves the most it can when the room is short and is refused (nothing changes) when the bar is full", [this]()
		{
			if (!RequireWorld() || !UseWorld(4, 64)) { return; }
			if (!PutInBar(EResourceType::Seed, 60, 0)) { return; }
			// Slots 1 to 6: the Staff (7) and the Remote (8) hold the others, so with slot 0 the bar has no empty slot left.
			for (int32 Index = 1; Index <= 6; ++Index)
			{
				if (!PutInBar(EResourceType::Bone, 64, Index)) { return; }
			}
			if (!PutInInv(EResourceType::Seed, 10, 0)) { return; }
			FHotbarSpecState Expected = CaptureState();
			SetBar(Expected, 0, EResourceType::Seed, 64);
			SetInv(Expected, 0, EResourceType::Seed, 6);
			TestTrue(TEXT("the partial move took place"), Hotbar->TryQuickMove(EItemContainer::Inventory, 0));
			ExpectState(TEXT("only 4 of the 10 fit"), Expected);

			const FHotbarSpecState Before = CaptureState();
			ClearHeard();
			TestFalse(TEXT("the bar is full: refused"), Hotbar->TryQuickMove(EItemContainer::Inventory, 0));
			ExpectState(TEXT("full bar"), Before);
			ExpectHeard(TEXT("full bar"), TArray<int32>(), TArray<EResourceType>());
		});

		// Mutation (critical): the Remote is moved into the inventory (the unique item leaves the bar) -> the Remote / state lines red;
		//           an empty slot or an invalid index answers true or crashes -> the matching lines red.
		It("refuses the Remote an empty slot and an invalid index and changes nothing", [this]()
		{
			if (!RequireWorld() || !UseWorld(4, 64)) { return; }
			if (!PutInInv(EResourceType::Wheat, 5, 0)) { return; }
			auto ExpectQuickRefused = [this](const TCHAR* What, EItemContainer Container, int32 Index)
			{
				const FHotbarSpecState Before = CaptureState();
				ClearHeard();
				TestFalse(What, Hotbar->TryQuickMove(Container, Index));
				ExpectState(What, Before);
				ExpectHeard(What, TArray<int32>(), TArray<EResourceType>());
			};
			ExpectQuickRefused(TEXT("the Remote never goes to the inventory"), EItemContainer::Hotbar, 8);
			TestEqual(TEXT("exactly one Remote"), CountRemotes(), 1);
			TestTrue(TEXT("the Remote is still at index 8"), [this]() { FHotbarSlot Slot; return Hotbar->GetSlotAt(8, Slot) && Slot.Kind == EHotbarItemKind::Remote; }());
			ExpectQuickRefused(TEXT("empty bar slot"), EItemContainer::Hotbar, 0);
			ExpectQuickRefused(TEXT("empty inventory slot"), EItemContainer::Inventory, 3);
			ExpectQuickRefused(TEXT("inventory index -1"), EItemContainer::Inventory, -1);
			ExpectQuickRefused(TEXT("inventory index past the end"), EItemContainer::Inventory, 99);
			ExpectQuickRefused(TEXT("bar index 9"), EItemContainer::Hotbar, 9);
		});
	});

	Describe("9a-2 TryTakeFromSlot", [this]()
	{
		// Mutation (critical): the slot is not reduced (duplicate) or emptied for a partial take -> the slot lines red; Amount larger than the
		//           pile is refused or leaves a negative / ghost slot -> the second block red; OutTaken is not the real amount -> red.
		It("takes at most Amount out of one slot of either container", [this]()
		{
			if (!RequireWorld() || !UseWorld(4, 10)) { return; }
			if (!PutInBar(EResourceType::Seed, 4, 2) || !PutInInv(EResourceType::Wheat, 5, 0)) { return; }
			FHotbarSpecState Expected = CaptureState();

			FHotbarSlot Out;
			ClearHeard();
			TestTrue(TEXT("2 of the Wheat pile are taken"), Hotbar->TryTakeFromSlot(EItemContainer::Inventory, 0, 2, Out));
			TestTrue(TEXT("OutTaken is a resource stack"), Out.Kind == EHotbarItemKind::Resource);
			TestTrue(TEXT("OutTaken is Wheat"), Out.Type == EResourceType::Wheat);
			TestEqual(TEXT("OutTaken holds 2"), Out.Amount, 2);
			SetInv(Expected, 0, EResourceType::Wheat, 3);
			ExpectState(TEXT("after taking 2 of 5"), Expected);
			ExpectHeard(TEXT("inventory take"), TArray<int32>(), TArray<EResourceType>{ EResourceType::Wheat });

			// More than the pile: what is there comes out, the slot is released.
			ClearHeard();
			Out = FHotbarSlot();
			TestTrue(TEXT("9 asked of a pile of 4: accepted"), Hotbar->TryTakeFromSlot(EItemContainer::Hotbar, 2, 9, Out));
			TestTrue(TEXT("OutTaken is Seed"), Out.Kind == EHotbarItemKind::Resource && Out.Type == EResourceType::Seed);
			TestEqual(TEXT("OutTaken holds the 4 that were there"), Out.Amount, 4);
			SetBar(Expected, 2, EResourceType::Seed, 0);
			ExpectState(TEXT("after taking more than the pile"), Expected);
			ExpectHeard(TEXT("bar take"), TArray<int32>{ 2 }, TArray<EResourceType>());
		});

		// Mutation (critical): the Remote can be taken (the unique item leaves the bar) -> the Remote lines red; a refusal still writes OutTaken
		//           or changes the state -> the sentinel / state lines red.
		It("refuses an empty slot the Remote and an invalid index: nothing changes and OutTaken is untouched", [this]()
		{
			if (!RequireWorld() || !UseWorld(4, 10)) { return; }
			if (!PutInInv(EResourceType::Wheat, 5, 0)) { return; }
			auto ExpectTakeRefused = [this](const TCHAR* What, EItemContainer Container, int32 Index)
			{
				FHotbarSlot Sentinel;
				Sentinel.Kind = EHotbarItemKind::Resource;
				Sentinel.Type = EResourceType::Bone;
				Sentinel.Amount = 999;
				FHotbarSlot Out = Sentinel;
				const FHotbarSpecState Before = CaptureState();
				ClearHeard();
				TestFalse(What, Hotbar->TryTakeFromSlot(Container, Index, 1, Out));
				TestTrue(*FString::Printf(TEXT("%s: OutTaken untouched"), What), HotbarSpecPrivate::SameBar(Out, Sentinel));
				ExpectState(What, Before);
				ExpectHeard(What, TArray<int32>(), TArray<EResourceType>());
			};
			ExpectTakeRefused(TEXT("empty inventory slot"), EItemContainer::Inventory, 2);
			ExpectTakeRefused(TEXT("empty bar slot"), EItemContainer::Hotbar, 0);
			ExpectTakeRefused(TEXT("the Remote"), EItemContainer::Hotbar, 8);
			ExpectTakeRefused(TEXT("inventory index -1"), EItemContainer::Inventory, -1);
			ExpectTakeRefused(TEXT("inventory index past the end"), EItemContainer::Inventory, 4);
			ExpectTakeRefused(TEXT("bar index 9"), EItemContainer::Hotbar, 9);
			TestEqual(TEXT("exactly one Remote"), CountRemotes(), 1);
		});
	});

	Describe("9a-2 TryPutIntoSlot", [this]()
	{
		const TArray<EItemContainer> Containers = { EItemContainer::Inventory, EItemContainer::Hotbar };
		for (const EItemContainer Container : Containers)
		{
			const bool bBar = (Container == EItemContainer::Hotbar);
			// Mutation (critical): the stack max is ignored (13 in a slot of 10) or the surplus is lost / not reported in OutRemainder -> the
			//           remainder / slot lines red; a different type is merged or swapped, or a full pile is overfilled -> the refusal lines red;
			//           OutRemainder is left unset on a refusal (the sentinel -7 stays) -> the remainder lines red; the Remote accepts a
			//           resource -> the Remote lines red.
			It(*FString::Printf(TEXT("puts as much as fits in ONE slot of the %s and reports the remainder"), bBar ? TEXT("hotbar") : TEXT("inventory")), [this, Container, bBar]()
			{
				using namespace HotbarSpecPrivate;
				if (!RequireWorld() || !UseWorld(6, 10)) { return; }
				// Layout: 0 empty, 1 Wheat 8, 2 Stone 10 (full), 3 Seed 3, 4 and 5 empty.
				const bool bBuilt = bBar
					? (PutInBar(EResourceType::Wheat, 8, 1) && PutInBar(EResourceType::Stone, 10, 2) && PutInBar(EResourceType::Seed, 3, 3))
					: (PutInInv(EResourceType::Wheat, 8, 1) && PutInInv(EResourceType::Stone, 10, 2) && PutInInv(EResourceType::Seed, 3, 3));
				if (!bBuilt) { return; }
				auto ReadAt = [this, Container](int32 Index) { FHotbarSlot Slot; Hotbar->ReadContainerSlot(Container, Index, Slot); return Slot; };
				auto ExpectAt = [this, &ReadAt](const TCHAR* What, int32 Index, EResourceType Type, int32 Amount)
				{
					const FHotbarSlot Slot = ReadAt(Index);
					const bool bOk = Amount <= 0 ? Slot.Kind == EHotbarItemKind::Empty
						: (Slot.Kind == EHotbarItemKind::Resource && Slot.Type == Type && Slot.Amount == Amount);
					TestTrue(*FString::Printf(TEXT("%s: slot %d expected %s x%d, found %s"), What, Index, *TypeName(Type), Amount, *SlotText(Slot)), bOk);
				};
				int32 Remainder = -7;

				ClearHeard();
				TestTrue(TEXT("an empty slot accepts 4 Wheat"), Hotbar->TryPutIntoSlot(Container, 0, EResourceType::Wheat, 4, Remainder));
				TestEqual(TEXT("empty slot: nothing left over"), Remainder, 0);
				ExpectAt(TEXT("empty slot"), 0, EResourceType::Wheat, 4);
				ExpectHeard(TEXT("put into an empty slot"), bBar ? TArray<int32>{ 0 } : TArray<int32>(), bBar ? TArray<EResourceType>() : TArray<EResourceType>{ EResourceType::Wheat });

				Remainder = -7;
				TestTrue(TEXT("the same type with room accepts what fits"), Hotbar->TryPutIntoSlot(Container, 1, EResourceType::Wheat, 5, Remainder));
				TestEqual(TEXT("8 + 2 = max: 3 are left over"), Remainder, 3);
				ExpectAt(TEXT("same type"), 1, EResourceType::Wheat, 10);

				Remainder = -7;
				TestTrue(TEXT("an empty slot takes at most the stack max"), Hotbar->TryPutIntoSlot(Container, 4, EResourceType::Wheat, 15, Remainder));
				TestEqual(TEXT("15 into an empty slot of max 10: 5 left over"), Remainder, 5);
				ExpectAt(TEXT("empty slot over the max"), 4, EResourceType::Wheat, 10);

				// Refusals: nothing changes, OutRemainder is the whole Amount.
				const FHotbarSpecState Before = CaptureState();
				ClearHeard();
				Remainder = -7;
				TestFalse(TEXT("a full pile of another type"), Hotbar->TryPutIntoSlot(Container, 2, EResourceType::Wheat, 3, Remainder));
				TestEqual(TEXT("full pile: remainder is Amount"), Remainder, 3);
				Remainder = -7;
				TestFalse(TEXT("another type on a not full pile"), Hotbar->TryPutIntoSlot(Container, 3, EResourceType::Wheat, 2, Remainder));
				TestEqual(TEXT("other type: remainder is Amount"), Remainder, 2);
				Remainder = -7;
				TestFalse(TEXT("the same type on a full pile"), Hotbar->TryPutIntoSlot(Container, 1, EResourceType::Wheat, 6, Remainder));
				TestEqual(TEXT("full pile of the same type: remainder is Amount"), Remainder, 6);
				Remainder = -7;
				TestFalse(TEXT("index -1"), Hotbar->TryPutIntoSlot(Container, -1, EResourceType::Wheat, 4, Remainder));
				TestEqual(TEXT("index -1: remainder is Amount"), Remainder, 4);
				Remainder = -7;
				TestFalse(TEXT("index 20"), Hotbar->TryPutIntoSlot(Container, 20, EResourceType::Wheat, 4, Remainder));
				TestEqual(TEXT("index 20: remainder is Amount"), Remainder, 4);
				ExpectState(TEXT("after the refusals"), Before);
				ExpectHeard(TEXT("refusals"), TArray<int32>(), TArray<EResourceType>());
				if (bBar)
				{
					Remainder = -7;
					TestFalse(TEXT("the Remote slot refuses a resource"), Hotbar->TryPutIntoSlot(Container, 8, EResourceType::Wheat, 2, Remainder));
					TestEqual(TEXT("Remote: remainder is Amount"), Remainder, 2);
					TestEqual(TEXT("exactly one Remote"), CountRemotes(), 1);
					ExpectState(TEXT("after the Remote refusal"), Before);
				}
			});
		}
	});

	Describe("9a-2 DoSelectHotbarSlotNumber", [this]()
	{
		// Mutation (critical): the number is used as a 0-based index (key 3 selects slot 3, key 9 is invalid and does nothing) -> the lines red;
		//           an out of range number is clamped or wrapped (0 -> slot 8 or 10 -> slot 0) -> the unchanged lines red; the same number again
		//           broadcasts again -> the signal count red.
		It("is 1-based: number 3 selects index 2 and numbers out of 1 to 9 do nothing", [this]()
		{
			if (!RequireWorld() || !BindWorld()) { return; }
			ATestHotbarCharacter* Player = MakeCharacter(true);
			if (!TestNotNull(TEXT("harness: character created"), Player)) { return; }

			Player->CallSelectHotbarSlotNumber(3);
			TestEqual(TEXT("number 3 is index 2"), Hotbar->GetActiveSlot(), 2);
			Player->CallSelectHotbarSlotNumber(9);
			TestEqual(TEXT("number 9 is index 8"), Hotbar->GetActiveSlot(), 8);
			Player->CallSelectHotbarSlotNumber(1);
			TestEqual(TEXT("number 1 is index 0"), Hotbar->GetActiveSlot(), 0);
			TestTrue(TEXT("one signal per selection: 2, 8, 0"), BarListener->ActiveChanges == TArray<int32>({ 2, 8, 0 }));

			Player->CallSelectHotbarSlotNumber(1);
			TestEqual(TEXT("the already active number broadcasts nothing"), BarListener->ActiveChanges.Num(), 3);

			Player->CallSelectHotbarSlotNumber(5);
			const int32 SignalsBefore = BarListener->ActiveChanges.Num();
			Player->CallSelectHotbarSlotNumber(0);
			Player->CallSelectHotbarSlotNumber(10);
			Player->CallSelectHotbarSlotNumber(-1);
			Player->CallSelectHotbarSlotNumber(100);
			TestEqual(TEXT("numbers 0 10 -1 100 leave the active slot on index 4"), Hotbar->GetActiveSlot(), 4);
			TestEqual(TEXT("and announce nothing"), BarListener->ActiveChanges.Num(), SignalsBefore);
		});

		// Mutation: the relay ignores the value (always slot 1) or reads it as a bool -> the lines red.
		It("the Input Action relay uses the axis value as the number", [this]()
		{
			if (!RequireWorld() || !BindWorld()) { return; }
			ATestHotbarCharacter* Player = MakeCharacter(true);
			if (!TestNotNull(TEXT("harness: character created"), Player)) { return; }
			Player->CallHotbarSlotInput(FInputActionValue(4.0f));
			TestEqual(TEXT("value 4 selects index 3"), Hotbar->GetActiveSlot(), 3);
			Player->CallHotbarSlotInput(FInputActionValue(7.0f));
			TestEqual(TEXT("value 7 selects index 6"), Hotbar->GetActiveSlot(), 6);
			Player->CallHotbarSlotInput(FInputActionValue(0.0f));
			TestEqual(TEXT("value 0 does nothing"), Hotbar->GetActiveSlot(), 6);
			TestEqual(TEXT("two signals only"), BarListener->ActiveChanges.Num(), 2);
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
