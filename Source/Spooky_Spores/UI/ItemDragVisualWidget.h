// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Inventory/HotbarSubsystem.h"
#include "Resources/ResourceTypes.h"
#include "ItemDragVisualWidget.generated.h"

/**
 * What follows the mouse while an item cell is dragged (parent of WBP_ItemDragVisual).
 * The Blueprint child only does the look (icon if any, and the amount).
 */
UCLASS(Abstract)
class SPOOKY_SPORES_API UItemDragVisualWidget : public UUserWidget
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	// Called once, right after the creation, with the content of the dragged cell.
	// Type and Amount are only meaningful when Kind is Resource (a unique item has neither).
	UFUNCTION(BlueprintImplementableEvent, Category = "Inventory|UI")
	void SetDraggedContent(EResourceType Type, int32 Amount, EHotbarItemKind Kind);
};
