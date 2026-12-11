// Fill out your copyright notice in the Description page of Project Settings.


#include "Inventory/HotbarSubsystem.h"

#include "Engine/World.h"
#include "GameSave/SaveValidation.h"
#include "Inventory/BaseInventorySubsystem.h"
#include "Resources/ResourceTypeParsing.h"
#include "Save/SaveSubsystem.h"
#include "Spooky_Spores.h"
#include "UObject/Class.h"

namespace
{
	// Saved layout: Slots = [ { Slot, Kind, Type, Amount } ] for the non-empty slots only. Bounded list: a hostile file cannot make us loop forever.
	constexpr int32 MaxSavedHotbarEntries = 64;
	const FName HotbarSaveKey(TEXT("Hotbar"));

	// Indices of the unique items in a new game: the Staff, then the Remote in the last slot
	constexpr int32 DefaultStaffIndex = UHotbarSubsystem::HotbarSlotCount - 2;
	constexpr int32 DefaultRemoteIndex = UHotbarSubsystem::HotbarSlotCount - 1;

	// Version 2 added the Staff; no other version is read (no migration)
	constexpr int32 HotbarSaveVersion = 2;

	bool IsSameSlot(const FHotbarSlot& A, const FHotbarSlot& B)
	{
		return A.Kind == B.Kind && A.Type == B.Type && A.Amount == B.Amount;
	}
}

void UHotbarSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	// The hotbar reads the stack sizes of the inventory: it must be initialized first
	Collection.InitializeDependency<UBaseInventorySubsystem>();

	Slots.Init(FHotbarSlot(), HotbarSlotCount);
	Slots[DefaultStaffIndex].Kind = EHotbarItemKind::Staff;
	Slots[DefaultRemoteIndex].Kind = EHotbarItemKind::Remote;
	ActiveSlot = 0;

	// This subsystem restarts with the level: it registers again every time (no effect if there is no save subsystem)
	if (USaveSubsystem* SaveSubsystem = USaveSubsystem::Get(this))
	{
		SaveSubsystem->RegisterParticipant(this);
	}
}

void UHotbarSubsystem::Deinitialize()
{
	if (USaveSubsystem* SaveSubsystem = USaveSubsystem::Get(this))
	{
		SaveSubsystem->UnregisterParticipant(this);
	}

	Super::Deinitialize();
}

FName UHotbarSubsystem::GetSaveKey() const
{
	return HotbarSaveKey;
}

int32 UHotbarSubsystem::GetSaveVersion() const
{
	return HotbarSaveVersion;
}

void UHotbarSubsystem::WriteSave(FSaveSection& Section) const
{
	for (int32 Index = 0; Index < Slots.Num(); ++Index)
	{
		const FHotbarSlot& Slot = Slots[Index];
		if (Slot.Kind == EHotbarItemKind::Empty)
		{
			continue;
		}

		FSaveSection Entry = Section.AddArrayEntry(TEXT("Slots"));
		Entry.SetInt(TEXT("Slot"), Index);
		Entry.SetString(TEXT("Kind"), SaveValidation::EnumToString(Slot.Kind));
		if (Slot.Kind == EHotbarItemKind::Resource)
		{
			Entry.SetString(TEXT("Type"), SaveValidation::EnumToString(Slot.Type));
			Entry.SetInt(TEXT("Amount"), Slot.Amount);
		}
	}
}

bool UHotbarSubsystem::ReadSave(const FSaveSection& Section, int32 SavedVersion)
{
	// Only version 2 is read: a version 1 file (no Staff) is refused as is, never migrated
	if (SavedVersion != HotbarSaveVersion)
	{
		UE_LOG(LogSpooky_Spores, Warning, TEXT("Hotbar save refused: version %d, only version %d is read"), SavedVersion, HotbarSaveVersion);
		return false;
	}

	UBaseInventorySubsystem* Inventory = FindInventory();
	if (!Inventory)
	{
		return false;
	}

	// The remote and the staff are always there, so "Slots" is always written: absent or not a valid list is a refusal
	TArray<FSaveSection> Entries;
	if (!Section.TryGetArray(TEXT("Slots"), Entries, MaxSavedHotbarEntries))
	{
		UE_LOG(LogSpooky_Spores, Warning, TEXT("Hotbar save refused: 'Slots' is absent or not a valid list"));
		return false;
	}

	// Everything is checked on a scratch copy; one bad entry refuses the whole section (never trimmed, never clamped)
	TArray<FHotbarSlot> Restored;
	Restored.Init(FHotbarSlot(), HotbarSlotCount);
	int32 RemoteCount = 0;
	int32 StaffCount = 0;
	for (int32 EntryIndex = 0; EntryIndex < Entries.Num(); ++EntryIndex)
	{
		const FSaveSection& Entry = Entries[EntryIndex];

		int32 SlotIndex = 0;
		FString KindName;
		EHotbarItemKind ReadKind = EHotbarItemKind::Empty;
		if (!Entry.TryGetInt(TEXT("Slot"), SlotIndex, 0, HotbarSlotCount - 1)
			|| !Entry.TryGetString(TEXT("Kind"), KindName)
			|| !SaveValidation::TryParseEnum(KindName, ReadKind)
			|| ReadKind == EHotbarItemKind::Empty)
		{
			UE_LOG(LogSpooky_Spores, Warning, TEXT("Hotbar save refused: entry %d has no valid slot index or kind"), EntryIndex);
			return false;
		}
		if (Restored[SlotIndex].Kind != EHotbarItemKind::Empty)
		{
			UE_LOG(LogSpooky_Spores, Warning, TEXT("Hotbar save refused: entry %d targets slot %d, already filled"), EntryIndex, SlotIndex);
			return false;
		}

		FHotbarSlot& Target = Restored[SlotIndex];
		if (ReadKind == EHotbarItemKind::Resource)
		{
			FString TypeName;
			EResourceType ReadType = EResourceType::Seed;
			if (!Entry.TryGetString(TEXT("Type"), TypeName) || !ResourceTypeParsing::TryParse(TypeName, ReadType))
			{
				UE_LOG(LogSpooky_Spores, Warning, TEXT("Hotbar save refused: entry %d has an unknown type"), EntryIndex);
				return false;
			}

			int32 ReadAmount = 0;
			if (!Entry.TryGetInt(TEXT("Amount"), ReadAmount, 1, Inventory->GetStackMax(ReadType)))
			{
				UE_LOG(LogSpooky_Spores, Warning, TEXT("Hotbar save refused: entry %d has an amount outside 1..%d"),
					EntryIndex, Inventory->GetStackMax(ReadType));
				return false;
			}

			Target.Type = ReadType;
			Target.Amount = ReadAmount;
		}
		else if (ReadKind == EHotbarItemKind::Staff)
		{
			// A unique item carries no Type nor Amount: a file that has one is not what we wrote
			if (Entry.HasField(TEXT("Type")) || Entry.HasField(TEXT("Amount")))
			{
				UE_LOG(LogSpooky_Spores, Warning, TEXT("Hotbar save refused: the staff of entry %d has a type or an amount"), EntryIndex);
				return false;
			}
			++StaffCount;
		}
		else
		{
			++RemoteCount;
		}
		Target.Kind = ReadKind;
	}

	if (RemoteCount != 1 || StaffCount != 1)
	{
		UE_LOG(LogSpooky_Spores, Warning, TEXT("Hotbar save refused: %d remotes and %d staffs instead of exactly one each"), RemoteCount, StaffCount);
		return false;
	}

	// Validated: replace everything, then tell about the slots that changed
	TArray<int32> ChangedIndices;
	for (int32 Index = 0; Index < HotbarSlotCount; ++Index)
	{
		if (!IsSameSlot(Slots[Index], Restored[Index]))
		{
			ChangedIndices.Add(Index);
		}
	}
	Slots = MoveTemp(Restored);
	BroadcastSlotsChanged(ChangedIndices);

	// The active slot is UI state, not saved: a successful load puts it back on the first slot
	if (ActiveSlot != 0)
	{
		ActiveSlot = 0;
		OnActiveSlotChanged.Broadcast(ActiveSlot);
	}
	return true;
}

int32 UHotbarSubsystem::GetSlotCount() const
{
	return Slots.Num();
}

bool UHotbarSubsystem::GetSlotAt(int32 SlotIndex, FHotbarSlot& Out) const
{
	if (!Slots.IsValidIndex(SlotIndex))
	{
		return false;
	}

	Out = Slots[SlotIndex];
	return true;
}

bool UHotbarSubsystem::TryTransfer(EItemContainer From, int32 FromIndex, EItemContainer To, int32 ToIndex)
{
	UBaseInventorySubsystem* Inventory = FindInventory();
	if (!Inventory || (From == To && FromIndex == ToIndex))
	{
		return false;
	}

	// Inside the inventory: the inventory does the whole move (one signal)
	if (From == EItemContainer::Inventory && To == EItemContainer::Inventory)
	{
		return Inventory->TryMoveBetweenSlots(FromIndex, ToIndex);
	}

	FHotbarSlot Source;
	FHotbarSlot Target;
	if (!ReadContainerSlot(From, FromIndex, Source) || !ReadContainerSlot(To, ToIndex, Target) || Source.Kind == EHotbarItemKind::Empty)
	{
		return false;
	}

	// A unique item (remote, staff) lives in the hotbar only (it is never in the inventory): it moves to an empty hotbar slot, or swaps
	// with a hotbar stack or the other unique item (the other one takes its old slot). Never to or from the inventory, never merged.
	if (IsUniqueItem(Source.Kind) || IsUniqueItem(Target.Kind))
	{
		if (From != EItemContainer::Hotbar || To != EItemContainer::Hotbar)
		{
			return false;
		}

		return SwapHotbarSlots(FromIndex, ToIndex);
	}

	// A different type swaps the two stacks (each slot carries one stack, so it always fits)
	if (Target.Kind == EHotbarItemKind::Resource && Target.Type != Source.Type)
	{
		if (From == EItemContainer::Hotbar && To == EItemContainer::Hotbar)
		{
			return SwapHotbarSlots(FromIndex, ToIndex);
		}

		// Inventory <-> hotbar: the hotbar slot is replaced silently, then the inventory slot (it signals once), then the hotbar signal
		const bool bHotbarIsSource = From == EItemContainer::Hotbar;
		const int32 HotbarIndex = bHotbarIsSource ? FromIndex : ToIndex;
		const int32 InventoryIndex = bHotbarIsSource ? ToIndex : FromIndex;
		const FHotbarSlot& InventoryStack = bHotbarIsSource ? Target : Source;
		const FHotbarSlot& HotbarStack = bHotbarIsSource ? Source : Target;

		FInventorySlot NewInventoryContent;
		NewInventoryContent.Type = HotbarStack.Type;
		NewInventoryContent.Amount = HotbarStack.Amount;
		FInventorySlot PreviousInventoryContent;

		Slots[HotbarIndex] = InventoryStack;
		Inventory->ReplaceSlot(InventoryIndex, NewInventoryContent, PreviousInventoryContent);

		TArray<int32> ChangedSwap;
		ChangedSwap.Add(HotbarIndex);
		BroadcastSlotsChanged(ChangedSwap);
		return true;
	}

	// Same type or empty target: into an empty slot, or merged into a stack of the same type that has room (else refused)
	const int32 Moved = Target.Kind == EHotbarItemKind::Empty
		? Source.Amount
		: FMath::Min(Source.Amount, Inventory->GetStackMax(Source.Type) - Target.Amount);
	if (Moved <= 0)
	{
		return false;
	}

	// The hotbar slots are updated first and silently, then the inventory (it broadcasts), then the hotbar signals:
	// a listener woken by any signal sees both containers in their final state.
	TArray<int32> ChangedIndices;
	if (To == EItemContainer::Hotbar)
	{
		FHotbarSlot& Destination = Slots[ToIndex];
		Destination.Kind = EHotbarItemKind::Resource;
		Destination.Type = Source.Type;
		Destination.Amount += Moved;
		ChangedIndices.Add(ToIndex);
	}
	if (From == EItemContainer::Hotbar)
	{
		FHotbarSlot& Origin = Slots[FromIndex];
		Origin.Amount -= Moved;
		if (Origin.Amount <= 0)
		{
			Origin = FHotbarSlot();
		}
		ChangedIndices.Add(FromIndex);
	}

	if (From == EItemContainer::Inventory)
	{
		FInventorySlot Removed;
		Inventory->TryRemoveFromSlot(FromIndex, Moved, Removed);
	}
	else if (To == EItemContainer::Inventory)
	{
		Inventory->TryAddToSlot(ToIndex, Source.Type, Moved);
	}

	BroadcastSlotsChanged(ChangedIndices);
	return true;
}

bool UHotbarSubsystem::SwapHotbarSlots(int32 FirstIndex, int32 SecondIndex)
{
	Slots.Swap(FirstIndex, SecondIndex);

	TArray<int32> ChangedIndices;
	ChangedIndices.Add(FirstIndex);
	ChangedIndices.Add(SecondIndex);
	BroadcastSlotsChanged(ChangedIndices);
	return true;
}

bool UHotbarSubsystem::TryAddPlayerResource(EResourceType Type, int32 Amount)
{
	if (Amount <= 0)
	{
		UE_LOG(LogSpooky_Spores, Warning, TEXT("TryAddPlayerResource called with a non-positive amount (%d), refused"), Amount);
		return false;
	}

	UBaseInventorySubsystem* Inventory = FindInventory();
	if (!Inventory)
	{
		return false;
	}

	// Work on copies of both containers: the real ones are only replaced once everything fitted (atomic)
	const int32 StackMax = Inventory->GetStackMax(Type);
	TArray<FHotbarSlot> WorkHotbar = Slots;
	TArray<FInventorySlot> WorkInventory = Inventory->GetSlots();
	int32 Remaining = Amount;

	// 1. Complete the stacks of the same type that are not full: the hotbar first, then the inventory
	for (FHotbarSlot& Slot : WorkHotbar)
	{
		if (Remaining <= 0)
		{
			break;
		}
		if (Slot.Kind == EHotbarItemKind::Resource && Slot.Type == Type && Slot.Amount < StackMax)
		{
			const int32 Added = FMath::Min(StackMax - Slot.Amount, Remaining);
			Slot.Amount += Added;
			Remaining -= Added;
		}
	}
	bool bInventoryTouched = false;
	{
		const int32 RemainingBefore = Remaining;
		Remaining = Inventory->CompleteStacks(WorkInventory, Type, Remaining);
		bInventoryTouched = Remaining < RemainingBefore;
	}

	// 2. Each new stack (the remainder included) opens the first empty hotbar slot, in index order (a Remote slot is not empty)
	for (FHotbarSlot& Slot : WorkHotbar)
	{
		if (Remaining <= 0)
		{
			break;
		}
		if (Slot.Kind == EHotbarItemKind::Empty)
		{
			Slot.Kind = EHotbarItemKind::Resource;
			Slot.Type = Type;
			Slot.Amount = FMath::Min(StackMax, Remaining);
			Remaining -= Slot.Amount;
		}
	}

	// 3. The hotbar is full: the empty inventory slots, top left to bottom right
	if (Remaining > 0)
	{
		Remaining = Inventory->FillEmptySlots(WorkInventory, Type, Remaining);
		bInventoryTouched = true;
	}
	if (Remaining > 0)
	{
		return false;
	}

	// Everything fitted: the hotbar is replaced silently, then the inventory (it broadcasts), then the hotbar signals
	TArray<int32> ChangedIndices;
	for (int32 Index = 0; Index < HotbarSlotCount; ++Index)
	{
		if (!IsSameSlot(Slots[Index], WorkHotbar[Index]))
		{
			ChangedIndices.Add(Index);
		}
	}
	Slots = MoveTemp(WorkHotbar);

	// The inventory is untouched if the stacks of the hotbar, or the first empty slot of the hotbar, took everything
	if (bInventoryTouched)
	{
		Inventory->CommitSlotsAfterAddition(WorkInventory, Type);
	}

	BroadcastSlotsChanged(ChangedIndices);
	return true;
}

int32 UHotbarSubsystem::GetPlayerResourceCount(EResourceType Type) const
{
	int32 Total = 0;
	for (const FHotbarSlot& Slot : Slots)
	{
		if (Slot.Kind == EHotbarItemKind::Resource && Slot.Type == Type)
		{
			Total += Slot.Amount;
		}
	}

	if (const UBaseInventorySubsystem* Inventory = FindInventory())
	{
		Total += Inventory->GetResourceCount(Type);
	}
	return Total;
}

bool UHotbarSubsystem::TrySpendPlayerResource(EResourceType Type, int32 Amount)
{
	if (Amount <= 0)
	{
		UE_LOG(LogSpooky_Spores, Warning, TEXT("TrySpendPlayerResource called with a non-positive amount (%d), refused"), Amount);
		return false;
	}

	if (GetPlayerResourceCount(Type) < Amount)
	{
		return false;
	}

	// The hotbar first, from the last slot backwards (like the inventory); the rest comes out of the inventory
	int32 Remaining = Amount;
	TArray<int32> ChangedIndices;
	for (int32 Index = Slots.Num() - 1; Index >= 0 && Remaining > 0; --Index)
	{
		FHotbarSlot& Slot = Slots[Index];
		if (Slot.Kind != EHotbarItemKind::Resource || Slot.Type != Type)
		{
			continue;
		}

		const int32 Taken = FMath::Min(Slot.Amount, Remaining);
		Slot.Amount -= Taken;
		Remaining -= Taken;
		if (Slot.Amount <= 0)
		{
			Slot = FHotbarSlot();
		}
		ChangedIndices.Add(Index);
	}

	// Cannot fail: the total was checked above
	if (Remaining > 0)
	{
		FindInventory()->TrySpendResource(Type, Remaining);
	}

	BroadcastSlotsChanged(ChangedIndices);
	return true;
}

bool UHotbarSubsystem::TrySpendActiveItem(EResourceType Type, int32 Amount)
{
	if (Amount <= 0)
	{
		UE_LOG(LogSpooky_Spores, Warning, TEXT("TrySpendActiveItem called with a non-positive amount (%d), refused"), Amount);
		return false;
	}

	if (!Slots.IsValidIndex(ActiveSlot)) return false;

	FHotbarSlot& Slot = Slots[ActiveSlot];
	if (Slot.Kind != EHotbarItemKind::Resource || Slot.Type != Type || Slot.Amount < Amount)
	{
		return false;
	}

	Slot.Amount -= Amount;
	if (Slot.Amount <= 0)
	{
		Slot = FHotbarSlot();
	}

	BroadcastSlotsChanged({ ActiveSlot });
	return true;
}

int32 UHotbarSubsystem::GetActiveSlot() const
{
	return ActiveSlot;
}

void UHotbarSubsystem::StepActiveSlot(int32 Direction)
{
	if (Direction == 0)
	{
		return;
	}

	// One step per call whatever the magnitude; wraps 9 <-> 1
	ActiveSlot = (ActiveSlot + FMath::Sign(Direction) + HotbarSlotCount) % HotbarSlotCount;
	OnActiveSlotChanged.Broadcast(ActiveSlot);
}

bool UHotbarSubsystem::SetActiveSlot(int32 SlotIndex)
{
	if (!Slots.IsValidIndex(SlotIndex) || SlotIndex == ActiveSlot)
	{
		return false;
	}

	ActiveSlot = SlotIndex;
	OnActiveSlotChanged.Broadcast(ActiveSlot);
	return true;
}

bool UHotbarSubsystem::TryTakeFromSlot(EItemContainer Container, int32 SlotIndex, int32 Amount, FHotbarSlot& OutTaken)
{
	if (Amount <= 0)
	{
		UE_LOG(LogSpooky_Spores, Warning, TEXT("TryTakeFromSlot called with a non-positive amount (%d), refused"), Amount);
		return false;
	}

	UBaseInventorySubsystem* Inventory = FindInventory();
	FHotbarSlot Content;
	if (!Inventory || !ReadContainerSlot(Container, SlotIndex, Content) || Content.Kind != EHotbarItemKind::Resource)
	{
		return false;
	}

	const int32 Taken = FMath::Min(Content.Amount, Amount);
	if (Container == EItemContainer::Hotbar)
	{
		FHotbarSlot& Origin = Slots[SlotIndex];
		Origin.Amount -= Taken;
		if (Origin.Amount <= 0)
		{
			Origin = FHotbarSlot();
		}

		TArray<int32> ChangedIndices;
		ChangedIndices.Add(SlotIndex);
		BroadcastSlotsChanged(ChangedIndices);
	}
	else
	{
		FInventorySlot Removed;
		if (!Inventory->TryRemoveFromSlot(SlotIndex, Taken, Removed))
		{
			return false;
		}
	}

	OutTaken = Content;
	OutTaken.Amount = Taken;
	return true;
}

bool UHotbarSubsystem::TryPutIntoSlot(EItemContainer Container, int32 SlotIndex, EResourceType Type, int32 Amount, int32& OutRemainder)
{
	OutRemainder = Amount;
	if (Amount <= 0)
	{
		UE_LOG(LogSpooky_Spores, Warning, TEXT("TryPutIntoSlot called with a non-positive amount (%d), refused"), Amount);
		return false;
	}

	UBaseInventorySubsystem* Inventory = FindInventory();
	FHotbarSlot Content;
	if (!Inventory || !ReadContainerSlot(Container, SlotIndex, Content))
	{
		return false;
	}

	// A unique item is not a stack, and another type does not merge (a swap is the caller's business)
	if (IsUniqueItem(Content.Kind) || (Content.Kind == EHotbarItemKind::Resource && Content.Type != Type))
	{
		return false;
	}

	const int32 CurrentAmount = Content.Kind == EHotbarItemKind::Resource ? Content.Amount : 0;
	const int32 Put = FMath::Min(Inventory->GetStackMax(Type) - CurrentAmount, Amount);
	if (Put <= 0)
	{
		return false;
	}

	if (Container == EItemContainer::Hotbar)
	{
		FHotbarSlot& Destination = Slots[SlotIndex];
		Destination.Kind = EHotbarItemKind::Resource;
		Destination.Type = Type;
		Destination.Amount = CurrentAmount + Put;

		TArray<int32> ChangedIndices;
		ChangedIndices.Add(SlotIndex);
		BroadcastSlotsChanged(ChangedIndices);
	}
	else if (!Inventory->TryAddToSlot(SlotIndex, Type, Put))
	{
		return false;
	}

	OutRemainder = Amount - Put;
	return true;
}

bool UHotbarSubsystem::TryQuickMove(EItemContainer Container, int32 SlotIndex)
{
	UBaseInventorySubsystem* Inventory = FindInventory();
	FHotbarSlot Source;
	if (!Inventory || !ReadContainerSlot(Container, SlotIndex, Source) || Source.Kind != EHotbarItemKind::Resource)
	{
		return false;
	}

	if (Container == EItemContainer::Hotbar)
	{
		// Hotbar -> inventory: on a scratch copy, committed only if something moved
		TArray<FInventorySlot> WorkInventory = Inventory->GetSlots();
		const int32 Remaining = Inventory->FillEmptySlots(WorkInventory, Source.Type, Inventory->CompleteStacks(WorkInventory, Source.Type, Source.Amount));
		const int32 Moved = Source.Amount - Remaining;
		if (Moved <= 0)
		{
			return false;
		}

		// The hotbar slot is updated silently first, then the inventory (it broadcasts), then the hotbar signals
		FHotbarSlot& Origin = Slots[SlotIndex];
		Origin.Amount -= Moved;
		if (Origin.Amount <= 0)
		{
			Origin = FHotbarSlot();
		}
		Inventory->CommitSlotsAfterAddition(WorkInventory, Source.Type);

		TArray<int32> ChangedOrigin;
		ChangedOrigin.Add(SlotIndex);
		BroadcastSlotsChanged(ChangedOrigin);
		return true;
	}

	// Inventory -> hotbar: same two steps as the pickup (stacks of the same type, then empty slots), on a scratch copy of the hotbar
	const int32 StackMax = Inventory->GetStackMax(Source.Type);
	TArray<FHotbarSlot> WorkHotbar = Slots;
	int32 Remaining = Source.Amount;
	for (FHotbarSlot& Candidate : WorkHotbar)
	{
		if (Remaining <= 0)
		{
			break;
		}
		if (Candidate.Kind == EHotbarItemKind::Resource && Candidate.Type == Source.Type && Candidate.Amount < StackMax)
		{
			const int32 Added = FMath::Min(StackMax - Candidate.Amount, Remaining);
			Candidate.Amount += Added;
			Remaining -= Added;
		}
	}
	for (FHotbarSlot& Candidate : WorkHotbar)
	{
		if (Remaining <= 0)
		{
			break;
		}
		if (Candidate.Kind == EHotbarItemKind::Empty)
		{
			Candidate.Kind = EHotbarItemKind::Resource;
			Candidate.Type = Source.Type;
			Candidate.Amount = FMath::Min(StackMax, Remaining);
			Remaining -= Candidate.Amount;
		}
	}

	const int32 Moved = Source.Amount - Remaining;
	if (Moved <= 0)
	{
		return false;
	}

	TArray<int32> ChangedIndices;
	for (int32 Index = 0; Index < HotbarSlotCount; ++Index)
	{
		if (!IsSameSlot(Slots[Index], WorkHotbar[Index]))
		{
			ChangedIndices.Add(Index);
		}
	}

	// The hotbar is replaced silently first, then the inventory slot (it broadcasts), then the hotbar signals
	Slots = MoveTemp(WorkHotbar);
	FInventorySlot Removed;
	Inventory->TryRemoveFromSlot(SlotIndex, Moved, Removed);
	BroadcastSlotsChanged(ChangedIndices);
	return true;
}

UBaseInventorySubsystem* UHotbarSubsystem::FindInventory() const
{
	const UWorld* World = GetWorld();
	return World ? World->GetSubsystem<UBaseInventorySubsystem>() : nullptr;
}

bool UHotbarSubsystem::ReadContainerSlot(EItemContainer Container, int32 SlotIndex, FHotbarSlot& Out) const
{
	if (Container == EItemContainer::Hotbar)
	{
		if (!Slots.IsValidIndex(SlotIndex))
		{
			return false;
		}
		Out = Slots[SlotIndex];
		return true;
	}

	const UBaseInventorySubsystem* Inventory = FindInventory();
	if (!Inventory || !Inventory->GetSlots().IsValidIndex(SlotIndex))
	{
		return false;
	}

	const FInventorySlot& InventorySlot = Inventory->GetSlots()[SlotIndex];
	Out = FHotbarSlot();
	if (InventorySlot.Amount > 0)
	{
		Out.Kind = EHotbarItemKind::Resource;
		Out.Type = InventorySlot.Type;
		Out.Amount = InventorySlot.Amount;
	}
	return true;
}

void UHotbarSubsystem::BroadcastSlotsChanged(const TArray<int32>& ChangedIndices)
{
	for (const int32 Index : ChangedIndices)
	{
		OnHotbarChanged.Broadcast(Index);
	}
}
