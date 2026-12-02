// Fill out your copyright notice in the Description page of Project Settings.


#include "Inventory/BaseInventorySubsystem.h"

#include "Spooky_Spores.h"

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
	const int32 StackMax = GetStackMax(Type);
	int32 Remaining = Amount;

	// 1. Complete the stacks of the same type that are not full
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

	// 2. Then open empty slots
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

	return Remaining <= 0;
}

void UBaseInventorySubsystem::BroadcastChanged(const TSet<EResourceType>& TouchedTypes)
{
	for (const EResourceType Type : TouchedTypes)
	{
		OnResourceChanged.Broadcast(Type, GetResourceCount(Type));
	}
}
