// Fill out your copyright notice in the Description page of Project Settings.


#include "Inventory/InventoryCursorSubsystem.h"

#include "Engine/World.h"
#include "Inventory/HotbarSubsystem.h"

void UInventoryCursorSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	// Every operation goes through the hotbar subsystem (which itself depends on the inventory)
	Collection.InitializeDependency<UHotbarSubsystem>();
}

void UInventoryCursorSubsystem::SetHoveredSlot(EItemContainer Container, int32 SlotIndex)
{
	bHasHoveredSlot = true;
	HoveredContainer = Container;
	HoveredIndex = SlotIndex;
}

void UInventoryCursorSubsystem::ClearHoveredSlot(EItemContainer Container, int32 SlotIndex)
{
	// The enter of the next cell can come before the leave of the previous one: only forget the slot that is still hovered
	if (bHasHoveredSlot && HoveredContainer == Container && HoveredIndex == SlotIndex)
	{
		bHasHoveredSlot = false;
	}
}

void UInventoryCursorSubsystem::ClearHover()
{
	bHasHoveredSlot = false;
}

bool UInventoryCursorSubsystem::RightClickSlot(EItemContainer Container, int32 SlotIndex)
{
	UHotbarSubsystem* Hotbar = FindHotbar();
	if (!Hotbar)
	{
		return false;
	}

	if (CursorStack.Kind == EHotbarItemKind::Empty)
	{
		// Takes half of the stack, rounded up (a stack of 1 comes whole)
		FHotbarSlot Content;
		if (!Hotbar->ReadContainerSlot(Container, SlotIndex, Content) || Content.Kind != EHotbarItemKind::Resource)
		{
			return false;
		}

		FHotbarSlot Taken;
		if (!Hotbar->TryTakeFromSlot(Container, SlotIndex, (Content.Amount + 1) / 2, Taken))
		{
			return false;
		}

		CursorStack = Taken;
		CursorOriginContainer = Container;
		CursorOriginIndex = SlotIndex;
		return true;
	}

	// Held stack: one by click, into an empty slot or a stack of the same type with room
	int32 Remainder = 0;
	if (!Hotbar->TryPutIntoSlot(Container, SlotIndex, CursorStack.Type, 1, Remainder))
	{
		return false;
	}

	RemoveFromCursor(1);
	return true;
}

bool UInventoryCursorSubsystem::LeftClickSlot(EItemContainer Container, int32 SlotIndex)
{
	UHotbarSubsystem* Hotbar = FindHotbar();
	FHotbarSlot Content;
	if (CursorStack.Kind == EHotbarItemKind::Empty || !Hotbar || !Hotbar->ReadContainerSlot(Container, SlotIndex, Content))
	{
		return false;
	}

	// Nothing goes into a unique item slot (remote, staff)
	if (IsUniqueItem(Content.Kind))
	{
		return false;
	}

	if (Content.Kind == EHotbarItemKind::Resource && Content.Type != CursorStack.Type)
	{
		// Another type: the slot content comes to the cursor, the held stack takes the slot (the emptied slot always holds a whole stack)
		FHotbarSlot Taken;
		int32 Remainder = 0;
		if (!Hotbar->TryTakeFromSlot(Container, SlotIndex, Content.Amount, Taken)
			|| !Hotbar->TryPutIntoSlot(Container, SlotIndex, CursorStack.Type, CursorStack.Amount, Remainder))
		{
			return false;
		}

		CursorStack = Taken;
		CursorOriginContainer = Container;
		CursorOriginIndex = SlotIndex;
		return true;
	}

	// Empty slot (all of it) or same type (up to the stack size): what does not fit stays at the cursor
	int32 Remainder = 0;
	if (!Hotbar->TryPutIntoSlot(Container, SlotIndex, CursorStack.Type, CursorStack.Amount, Remainder))
	{
		return false;
	}

	RemoveFromCursor(CursorStack.Amount - Remainder);
	return true;
}

bool UInventoryCursorSubsystem::ThrowOneFromCursor()
{
	// No listener: nothing is removed (the item would be lost)
	if (CursorStack.Kind == EHotbarItemKind::Empty || !OnItemThrown.IsBound())
	{
		return false;
	}

	const EResourceType ThrownType = CursorStack.Type;
	RemoveFromCursor(1);
	OnItemThrown.Broadcast(ThrownType, 1);
	return true;
}

bool UInventoryCursorSubsystem::DropHovered(bool bWholeStack)
{
	if (CursorStack.Kind != EHotbarItemKind::Empty || !bHasHoveredSlot || !OnItemThrown.IsBound())
	{
		return false;
	}

	UHotbarSubsystem* Hotbar = FindHotbar();
	FHotbarSlot Content;
	if (!Hotbar || !Hotbar->ReadContainerSlot(HoveredContainer, HoveredIndex, Content) || Content.Kind != EHotbarItemKind::Resource)
	{
		return false;
	}

	FHotbarSlot Taken;
	if (!Hotbar->TryTakeFromSlot(HoveredContainer, HoveredIndex, bWholeStack ? Content.Amount : 1, Taken))
	{
		return false;
	}

	OnItemThrown.Broadcast(Taken.Type, Taken.Amount);
	return true;
}

bool UInventoryCursorSubsystem::SwapHoveredWithHotbar(int32 HotbarIndex)
{
	if (CursorStack.Kind != EHotbarItemKind::Empty || !bHasHoveredSlot)
	{
		return false;
	}
	if (HoveredContainer == EItemContainer::Hotbar && HoveredIndex == HotbarIndex)
	{
		return false;
	}

	UHotbarSubsystem* Hotbar = FindHotbar();
	FHotbarSlot HoveredContent;
	FHotbarSlot HotbarContent;
	if (!Hotbar
		|| !Hotbar->ReadContainerSlot(HoveredContainer, HoveredIndex, HoveredContent)
		|| !Hotbar->ReadContainerSlot(EItemContainer::Hotbar, HotbarIndex, HotbarContent))
	{
		return false;
	}

	// Same rules as the drag. An empty hovered slot receives the hotbar item (the drag never starts from an empty cell).
	if (HoveredContent.Kind == EHotbarItemKind::Empty)
	{
		return Hotbar->TryTransfer(EItemContainer::Hotbar, HotbarIndex, HoveredContainer, HoveredIndex);
	}
	return Hotbar->TryTransfer(HoveredContainer, HoveredIndex, EItemContainer::Hotbar, HotbarIndex);
}

void UInventoryCursorSubsystem::ReturnCursorStack()
{
	if (CursorStack.Kind == EHotbarItemKind::Empty)
	{
		return;
	}

	// Level reload: the world is dying, nothing may be thrown nor spawned (CLAUDE.md, bIsTearingDown). The held stack is forgotten with it.
	const UWorld* World = GetWorld();
	UHotbarSubsystem* Hotbar = FindHotbar();
	if ((World && World->bIsTearingDown) || !Hotbar)
	{
		ClearCursor();
		return;
	}

	int32 Remaining = CursorStack.Amount;

	// 1. Back to the origin slot (merged if it was refilled meanwhile, put back if it is empty)
	int32 Remainder = 0;
	if (Hotbar->TryPutIntoSlot(CursorOriginContainer, CursorOriginIndex, CursorStack.Type, Remaining, Remainder))
	{
		Remaining = Remainder;
	}

	// 2. Then anywhere in the player's stock (all or nothing)
	if (Remaining > 0 && Hotbar->TryAddPlayerResource(CursorStack.Type, Remaining))
	{
		Remaining = 0;
	}

	// 3. Then thrown, if somebody can spawn it. Otherwise it stays at the cursor rather than being lost.
	if (Remaining > 0 && OnItemThrown.IsBound())
	{
		const EResourceType ThrownType = CursorStack.Type;
		OnItemThrown.Broadcast(ThrownType, Remaining);
		Remaining = 0;
	}

	CursorStack.Amount = Remaining;
	if (Remaining <= 0)
	{
		ClearCursor();
	}
}

FHotbarSlot UInventoryCursorSubsystem::GetCursorStack() const
{
	return CursorStack;
}

UHotbarSubsystem* UInventoryCursorSubsystem::FindHotbar() const
{
	const UWorld* World = GetWorld();
	return World ? World->GetSubsystem<UHotbarSubsystem>() : nullptr;
}

void UInventoryCursorSubsystem::RemoveFromCursor(int32 Amount)
{
	CursorStack.Amount -= Amount;
	if (CursorStack.Amount <= 0)
	{
		ClearCursor();
	}
}

void UInventoryCursorSubsystem::ClearCursor()
{
	CursorStack = FHotbarSlot();
}
