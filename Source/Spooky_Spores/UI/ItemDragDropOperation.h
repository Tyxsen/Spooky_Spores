// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/DragDropOperation.h"
#include "Inventory/HotbarSubsystem.h"
#include "ItemDragDropOperation.generated.h"

/**
 * Drag operation started on an item cell: remembers where the item comes from, never how many (the amount is read at drop time).
 */
UCLASS()
class SPOOKY_SPORES_API UItemDragDropOperation : public UDragDropOperation
{
	GENERATED_BODY()

// -----------PROPERTIES-----------
public:
	// Container of the dragged cell.
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Inventory|UI")
	EItemContainer Container = EItemContainer::Inventory;

	// Slot index of the dragged cell inside its container.
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Inventory|UI")
	int32 Index = 0;
};
