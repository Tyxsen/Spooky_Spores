// Fill out your copyright notice in the Description page of Project Settings.


#include "Inventory/BaseInventorySubsystem.h"

#include "Resources/ResourceTypeParsing.h"
#include "Save/SaveSubsystem.h"
#include "Spooky_Spores.h"
#include "UObject/Class.h"

namespace
{
	// Saved layout: Slots = [ { Slot, Type, Amount } ] for the non-empty slots only. Bounded list: a hostile file cannot make us loop forever.
	constexpr int32 MaxSavedSlotEntries = 1024;
	const FName InventorySaveKey(TEXT("Inventory"));
}

UBaseInventorySubsystem::UBaseInventorySubsystem()
{
	// Defaults live in C++ (no ini edit needed); a config entry can still override them
	StackMaxOverrides.Add(EResourceType::Potion, 16);
	StackMaxOverrides.Add(EResourceType::Necrospore, 5);
}

void UBaseInventorySubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	// Config values are loaded by now: size the slots once
	Slots.Init(FInventorySlot(), SlotCount);

	// This subsystem restarts empty with the level: it registers again every time (no effect if there is no save subsystem)
	if (USaveSubsystem* SaveSubsystem = USaveSubsystem::Get(this))
	{
		SaveSubsystem->RegisterParticipant(this);
	}
}

void UBaseInventorySubsystem::Deinitialize()
{
	if (USaveSubsystem* SaveSubsystem = USaveSubsystem::Get(this))
	{
		SaveSubsystem->UnregisterParticipant(this);
	}

	Super::Deinitialize();
}

FName UBaseInventorySubsystem::GetSaveKey() const
{
	return InventorySaveKey;
}

int32 UBaseInventorySubsystem::GetSaveVersion() const
{
	return 1;
}

void UBaseInventorySubsystem::WriteSave(FSaveSection& Section) const
{
	const UEnum* TypeEnum = StaticEnum<EResourceType>();
	for (int32 Index = 0; Index < Slots.Num(); ++Index)
	{
		const FInventorySlot& Slot = Slots[Index];
		if (Slot.Amount <= 0)
		{
			continue;
		}

		FSaveSection Entry = Section.AddArrayEntry(TEXT("Slots"));
		Entry.SetInt(TEXT("Slot"), Index);
		Entry.SetString(TEXT("Type"), TypeEnum->GetNameStringByValue(static_cast<int64>(Slot.Type)));
		Entry.SetInt(TEXT("Amount"), Slot.Amount);
	}
}

bool UBaseInventorySubsystem::ReadSave(const FSaveSection& Section, int32 SavedVersion)
{
	// No "Slots" at all is an empty inventory (nothing is written for one); a "Slots" that is not a valid list is refused
	TArray<FSaveSection> Entries;
	if (Section.HasField(TEXT("Slots")) && !Section.TryGetArray(TEXT("Slots"), Entries, MaxSavedSlotEntries))
	{
		UE_LOG(LogSpooky_Spores, Warning, TEXT("Inventory save refused: 'Slots' is not a valid list"));
		return false;
	}

	// Entries are trimmed one by one (never clamped): a bad entry is logged and skipped, the others are kept
	TArray<FInventorySlot> Restored;
	Restored.Init(FInventorySlot(), Slots.Num());
	for (int32 EntryIndex = 0; EntryIndex < Entries.Num(); ++EntryIndex)
	{
		const FSaveSection& Entry = Entries[EntryIndex];

		int32 SlotIndex = 0;
		FString TypeName;
		if (!Entry.TryGetInt(TEXT("Slot"), SlotIndex, 0, MAX_int32) || !Entry.TryGetString(TEXT("Type"), TypeName))
		{
			UE_LOG(LogSpooky_Spores, Warning, TEXT("Inventory save: entry %d ignored (no valid slot index or type)"), EntryIndex);
			continue;
		}

		EResourceType ReadType = EResourceType::Seed;
		if (!ResourceTypeParsing::TryParse(TypeName, ReadType))
		{
			UE_LOG(LogSpooky_Spores, Warning, TEXT("Inventory save: entry %d ignored (unknown type '%s')"), EntryIndex, *TypeName);
			continue;
		}

		int32 ReadAmount = 0;
		if (!Entry.TryGetInt(TEXT("Amount"), ReadAmount, 1, GetStackMax(ReadType)))
		{
			UE_LOG(LogSpooky_Spores, Warning, TEXT("Inventory save: entry %d ignored (amount outside 1..%d for '%s')"),
				EntryIndex, GetStackMax(ReadType), *TypeName);
			continue;
		}

		if (!Restored.IsValidIndex(SlotIndex))
		{
			UE_LOG(LogSpooky_Spores, Warning, TEXT("Inventory save: entry %d ignored (slot %d out of range)"), EntryIndex, SlotIndex);
			continue;
		}
		if (Restored[SlotIndex].Amount > 0)
		{
			UE_LOG(LogSpooky_Spores, Warning, TEXT("Inventory save: entry %d ignored (slot %d already filled)"), EntryIndex, SlotIndex);
			continue;
		}

		Restored[SlotIndex].Type = ReadType;
		Restored[SlotIndex].Amount = ReadAmount;
	}

	RestoreSlots(Restored);
	return true;
}

void UBaseInventorySubsystem::RestoreSlots(const TArray<FInventorySlot>& InSlots)
{
	const int32 CurrentSlotCount = Slots.Num();

	// Every type present before or after: a type that vanished must be told too (its total is now 0)
	TSet<EResourceType> TouchedTypes;
	for (const FInventorySlot& Slot : Slots)
	{
		if (Slot.Amount > 0)
		{
			TouchedTypes.Add(Slot.Type);
		}
	}

	Slots = InSlots;
	Slots.SetNum(CurrentSlotCount);
	for (const FInventorySlot& Slot : Slots)
	{
		if (Slot.Amount > 0)
		{
			TouchedTypes.Add(Slot.Type);
		}
	}

	BroadcastChanged(TouchedTypes);
}

bool UBaseInventorySubsystem::TryAddResource(EResourceType Type, int32 Amount)
{
	if (Amount <= 0)
	{
		UE_LOG(LogSpooky_Spores, Warning, TEXT("TryAddResource called with a non-positive amount (%d), refused"), Amount);
		return false;
	}

	TMap<EResourceType, int32> Entries;
	Entries.Add(Type, Amount);
	return TryAddResources(Entries);
}

bool UBaseInventorySubsystem::TryAddResources(const TMap<EResourceType, int32>& Entries)
{
	// Work on a copy: the real slots are only replaced once every entry fitted (atomic)
	TArray<FInventorySlot> WorkSlots = Slots;
	TSet<EResourceType> TouchedTypes;
	for (const TPair<EResourceType, int32>& Entry : Entries)
	{
		if (Entry.Value <= 0)
		{
			UE_LOG(LogSpooky_Spores, Warning, TEXT("TryAddResources: non-positive amount (%d), entry skipped"), Entry.Value);
			continue;
		}

		if (!FitInto(WorkSlots, Entry.Key, Entry.Value))
		{
			return false;
		}
		TouchedTypes.Add(Entry.Key);
	}

	Slots = MoveTemp(WorkSlots);
	BroadcastChanged(TouchedTypes);
	return true;
}

bool UBaseInventorySubsystem::CanFit(const TMap<EResourceType, int32>& Entries) const
{
	TArray<FInventorySlot> WorkSlots = Slots;
	for (const TPair<EResourceType, int32>& Entry : Entries)
	{
		if (Entry.Value > 0 && !FitInto(WorkSlots, Entry.Key, Entry.Value))
		{
			return false;
		}
	}
	return true;
}

bool UBaseInventorySubsystem::TrySpendResource(EResourceType Type, int32 Amount)
{
	if (Amount <= 0)
	{
		UE_LOG(LogSpooky_Spores, Warning, TEXT("TrySpendResource called with a non-positive amount (%d), refused"), Amount);
		return false;
	}

	if (GetResourceCount(Type) < Amount)
	{
		return false;
	}

	// From the last slot backwards: the first stacks stay as full as possible
	int32 Remaining = Amount;
	for (int32 Index = Slots.Num() - 1; Index >= 0 && Remaining > 0; --Index)
	{
		FInventorySlot& Slot = Slots[Index];
		if (Slot.Amount <= 0 || Slot.Type != Type)
		{
			continue;
		}

		const int32 Taken = FMath::Min(Slot.Amount, Remaining);
		Slot.Amount -= Taken;
		Remaining -= Taken;
	}

	TSet<EResourceType> TouchedTypes;
	TouchedTypes.Add(Type);
	BroadcastChanged(TouchedTypes);
	return true;
}

bool UBaseInventorySubsystem::TryRemoveFromSlot(int32 SlotIndex, int32 Amount, FInventorySlot& OutRemoved)
{
	if (!Slots.IsValidIndex(SlotIndex) || Slots[SlotIndex].Amount <= 0 || Amount <= 0)
	{
		return false;
	}

	FInventorySlot& Slot = Slots[SlotIndex];
	OutRemoved.Type = Slot.Type;
	OutRemoved.Amount = FMath::Min(Slot.Amount, Amount);
	Slot.Amount -= OutRemoved.Amount;

	TSet<EResourceType> TouchedTypes;
	TouchedTypes.Add(OutRemoved.Type);
	BroadcastChanged(TouchedTypes);
	return true;
}

bool UBaseInventorySubsystem::TryAddToSlot(int32 SlotIndex, EResourceType Type, int32 Amount)
{
	if (Amount <= 0)
	{
		UE_LOG(LogSpooky_Spores, Warning, TEXT("TryAddToSlot called with a non-positive amount (%d), refused"), Amount);
		return false;
	}
	if (!Slots.IsValidIndex(SlotIndex))
	{
		return false;
	}

	FInventorySlot& Slot = Slots[SlotIndex];
	const bool bIsEmpty = Slot.Amount <= 0;
	if (!bIsEmpty && Slot.Type != Type)
	{
		return false;
	}

	const int32 Room = GetStackMax(Type) - (bIsEmpty ? 0 : Slot.Amount);
	if (Amount > Room)
	{
		return false;
	}

	Slot.Type = Type;
	Slot.Amount = (bIsEmpty ? 0 : Slot.Amount) + Amount;

	TSet<EResourceType> TouchedTypes;
	TouchedTypes.Add(Type);
	BroadcastChanged(TouchedTypes);
	return true;
}

bool UBaseInventorySubsystem::TryMoveBetweenSlots(int32 FromIndex, int32 ToIndex)
{
	if (FromIndex == ToIndex || !Slots.IsValidIndex(FromIndex) || !Slots.IsValidIndex(ToIndex))
	{
		return false;
	}

	FInventorySlot& Source = Slots[FromIndex];
	FInventorySlot& Target = Slots[ToIndex];
	if (Source.Amount <= 0)
	{
		return false;
	}

	int32 Moved = 0;
	if (Target.Amount <= 0)
	{
		Moved = Source.Amount;
		Target.Type = Source.Type;
		Target.Amount = 0;
	}
	else if (Target.Type == Source.Type)
	{
		Moved = FMath::Min(Source.Amount, GetStackMax(Source.Type) - Target.Amount);
		if (Moved <= 0)
		{
			return false;
		}
	}
	else
	{
		// Another type: the two stacks swap places (one signal per type, after both slots are updated)
		const EResourceType SourceType = Source.Type;
		const EResourceType TargetType = Target.Type;
		Swap(Source, Target);

		TSet<EResourceType> SwappedTypes;
		SwappedTypes.Add(SourceType);
		SwappedTypes.Add(TargetType);
		BroadcastChanged(SwappedTypes);
		return true;
	}

	Target.Amount += Moved;
	Source.Amount -= Moved;

	TSet<EResourceType> TouchedTypes;
	TouchedTypes.Add(Target.Type);
	BroadcastChanged(TouchedTypes);
	return true;
}

bool UBaseInventorySubsystem::ReplaceSlot(int32 SlotIndex, const FInventorySlot& NewContent, FInventorySlot& OutPrevious)
{
	if (!Slots.IsValidIndex(SlotIndex))
	{
		return false;
	}

	OutPrevious = Slots[SlotIndex];
	Slots[SlotIndex] = NewContent;

	TSet<EResourceType> TouchedTypes;
	if (OutPrevious.Amount > 0)
	{
		TouchedTypes.Add(OutPrevious.Type);
	}
	if (NewContent.Amount > 0)
	{
		TouchedTypes.Add(NewContent.Type);
	}
	BroadcastChanged(TouchedTypes);
	return true;
}

int32 UBaseInventorySubsystem::CompleteStacks(TArray<FInventorySlot>& WorkSlots, EResourceType Type, int32 Amount) const
{
	const int32 StackMax = GetStackMax(Type);
	int32 Remaining = Amount;

	for (FInventorySlot& Slot : WorkSlots)
	{
		if (Remaining <= 0)
		{
			break;
		}
		if (Slot.Amount > 0 && Slot.Type == Type && Slot.Amount < StackMax)
		{
			const int32 Added = FMath::Min(StackMax - Slot.Amount, Remaining);
			Slot.Amount += Added;
			Remaining -= Added;
		}
	}
	return Remaining;
}

int32 UBaseInventorySubsystem::FillEmptySlots(TArray<FInventorySlot>& WorkSlots, EResourceType Type, int32 Amount) const
{
	const int32 StackMax = GetStackMax(Type);
	int32 Remaining = Amount;

	for (FInventorySlot& Slot : WorkSlots)
	{
		if (Remaining <= 0)
		{
			break;
		}
		if (Slot.Amount <= 0)
		{
			Slot.Type = Type;
			Slot.Amount = FMath::Min(StackMax, Remaining);
			Remaining -= Slot.Amount;
		}
	}
	return Remaining;
}

void UBaseInventorySubsystem::CommitSlotsAfterAddition(const TArray<FInventorySlot>& NewSlots, EResourceType Type)
{
	Slots = NewSlots;

	TSet<EResourceType> TouchedTypes;
	TouchedTypes.Add(Type);
	BroadcastChanged(TouchedTypes);
}

int32 UBaseInventorySubsystem::GetResourceCount(EResourceType Type) const
{
	int32 Total = 0;
	for (const FInventorySlot& Slot : Slots)
	{
		if (Slot.Amount > 0 && Slot.Type == Type)
		{
			Total += Slot.Amount;
		}
	}
	return Total;
}

int32 UBaseInventorySubsystem::GetStackMax(EResourceType Type) const
{
	const int32* Override = StackMaxOverrides.Find(Type);
	// A stack of less than 1 would make the fill loops spin on a config typo
	return FMath::Max(1, Override ? *Override : DefaultStackMax);
}

int32 UBaseInventorySubsystem::GetSlotCount() const
{
	return Slots.Num();
}

const TArray<FInventorySlot>& UBaseInventorySubsystem::GetSlots() const
{
	return Slots;
}

void UBaseInventorySubsystem::Configure(int32 InSlotCount, int32 InDefaultStackMax, const TMap<EResourceType, int32>& InOverrides)
{
	SlotCount = InSlotCount;
	DefaultStackMax = InDefaultStackMax;
	StackMaxOverrides = InOverrides;
	Slots.Init(FInventorySlot(), SlotCount);
}

bool UBaseInventorySubsystem::FitInto(TArray<FInventorySlot>& WorkSlots, EResourceType Type, int32 Amount) const
{
	// 1. Complete the stacks of the same type that are not full, 2. then open empty slots
	const int32 Remaining = FillEmptySlots(WorkSlots, Type, CompleteStacks(WorkSlots, Type, Amount));
	return Remaining <= 0;
}

void UBaseInventorySubsystem::BroadcastChanged(const TSet<EResourceType>& TouchedTypes)
{
	for (const EResourceType Type : TouchedTypes)
	{
		OnResourceChanged.Broadcast(Type, GetResourceCount(Type));
	}
}
