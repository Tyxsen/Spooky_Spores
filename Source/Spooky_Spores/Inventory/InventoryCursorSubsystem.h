// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Inventory/HotbarSubsystem.h"
#include "Resources/ResourceTypes.h"
#include "InventoryCursorSubsystem.generated.h"

// What was thrown out of the inventory: the type and the whole quantity (one drop = one stack).
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnItemThrown, EResourceType, Type, int32, Amount);

/**
 * "Minecraft style" manipulation of the inventory screen: the hovered slot, the stack held at the cursor, and the operations on them
 * (right / left click on a slot, throwing, 1-9 swap with the hotbar, return of the held stack at closing).
 * Works on both containers through UHotbarSubsystem, and spawns nothing: a throw is announced by OnItemThrown (the Character spawns the drop).
 * A throw is refused, and nothing is removed, while OnItemThrown has no listener (no item lost without a pawn).
 * The held stack is never saved: no save is possible while the screen is open.
 */
UCLASS(BlueprintType)
class SPOOKY_SPORES_API UInventoryCursorSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;

	// The slot under the mouse (set by the cells on mouse enter).
	UFUNCTION(BlueprintCallable, Category = "Inventory")
	void SetHoveredSlot(EItemContainer Container, int32 SlotIndex);

	// Mouse leave: only forgets the slot if it is still the hovered one (the enter of the next cell may come first).
	UFUNCTION(BlueprintCallable, Category = "Inventory")
	void ClearHoveredSlot(EItemContainer Container, int32 SlotIndex);

	// Forgets the hovered slot whatever it is (the screen closes).
	UFUNCTION(BlueprintCallable, Category = "Inventory")
	void ClearHover();

	// Right click on a slot. Empty cursor: takes half of the stack, rounded up, into the cursor. Held stack: puts 1 into the slot
	// (empty or same type with room). Otherwise (empty slot, Remote, other type, full stack): refused. True if something moved.
	UFUNCTION(BlueprintCallable, Category = "Inventory")
	bool RightClickSlot(EItemContainer Container, int32 SlotIndex);

	// Left click on a slot WITH a held stack (an empty cursor does nothing here: the drag handles that case). Empty slot: puts everything.
	// Same type: merges up to the stack size, the rest stays at the cursor. Other type: swaps (the slot content comes to the cursor).
	UFUNCTION(BlueprintCallable, Category = "Inventory")
	bool LeftClickSlot(EItemContainer Container, int32 SlotIndex);

	// Right click outside any slot: throws 1 of the held stack. Refused if the cursor is empty or if nobody listens to OnItemThrown.
	UFUNCTION(BlueprintCallable, Category = "Inventory")
	bool ThrowOneFromCursor();

	// A / Ctrl + A: throws 1 (or the whole stack) of the hovered slot. Ignored while a stack is held. Refused without hovered stack
	// (empty slot, Remote), or if nobody listens to OnItemThrown.
	UFUNCTION(BlueprintCallable, Category = "Inventory")
	bool DropHovered(bool bWholeStack);

	// 1-9: swaps the hovered slot with the hotbar slot HotbarIndex (0-based: key 1 is index 0), with the rules of the drag (TryTransfer):
	// merge for the same type, swap otherwise; an empty hovered slot receives the hotbar item. Ignored while a stack is held.
	// Refused without hovered slot, on an invalid index, or if the hovered slot IS that hotbar slot.
	UFUNCTION(BlueprintCallable, Category = "Inventory")
	bool SwapHoveredWithHotbar(int32 HotbarIndex);

	// The screen closes: the held stack goes back to its origin slot (merged or empty), then to the player's stock
	// (UHotbarSubsystem::TryAddPlayerResource), then is thrown. If it fits nowhere and nobody listens, it stays at the cursor (never lost).
	// While the world is being torn down nothing moves and nothing is thrown: the stack is just forgotten.
	UFUNCTION(BlueprintCallable, Category = "Inventory")
	void ReturnCursorStack();

	// The held stack (Kind Empty when nothing is held; never the Remote).
	UFUNCTION(BlueprintPure, Category = "Inventory")
	FHotbarSlot GetCursorStack() const;

private:
	UHotbarSubsystem* FindHotbar() const;

	// Takes Amount out of the held stack (empties the cursor at 0).
	void RemoveFromCursor(int32 Amount);

	void ClearCursor();

// -----------PROPERTIES-----------
public:
	UPROPERTY(BlueprintAssignable, Category = "Inventory")
	FOnItemThrown OnItemThrown;

private:
	UPROPERTY(VisibleInstanceOnly, Category = "Inventory")
	FHotbarSlot CursorStack;

	// Slot the held stack comes from (where it goes back when the screen closes). Meaningful only while a stack is held.
	UPROPERTY(VisibleInstanceOnly, Category = "Inventory")
	EItemContainer CursorOriginContainer = EItemContainer::Inventory;

	UPROPERTY(VisibleInstanceOnly, Category = "Inventory")
	int32 CursorOriginIndex = 0;

	UPROPERTY(VisibleInstanceOnly, Category = "Inventory")
	bool bHasHoveredSlot = false;

	UPROPERTY(VisibleInstanceOnly, Category = "Inventory")
	EItemContainer HoveredContainer = EItemContainer::Inventory;

	UPROPERTY(VisibleInstanceOnly, Category = "Inventory")
	int32 HoveredIndex = 0;
};
