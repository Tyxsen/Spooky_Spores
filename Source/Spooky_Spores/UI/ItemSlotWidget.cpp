// Fill out your copyright notice in the Description page of Project Settings.


#include "UI/ItemSlotWidget.h"

#include "Blueprint/DragDropOperation.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Core/Controller/Spooky_SporesPlayerController.h"
#include "InputCoreTypes.h"
#include "UI/ItemDragDropOperation.h"

FReply UItemSlotWidget::NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	// Left click only: the right click (swap) belongs to a later item
	return UWidgetBlueprintLibrary::DetectDragIfPressed(InMouseEvent, this, EKeys::LeftMouseButton).NativeReply;
}

void UItemSlotWidget::NativeOnDragDetected(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent, UDragDropOperation*& OutOperation)
{
	UItemDragDropOperation* Operation = NewObject<UItemDragDropOperation>(this);
	Operation->Container = Container;
	Operation->Index = Index;
	OutOperation = Operation;
}

bool UItemSlotWidget::NativeOnDrop(const FGeometry& InGeometry, const FDragDropEvent& InDragDropEvent, UDragDropOperation* InOperation)
{
	const UItemDragDropOperation* ItemOperation = Cast<UItemDragDropOperation>(InOperation);
	if (!ItemOperation) return false;

	// The hotbar comes from the controller (the widget receives it, it does not search the world)
	const ASpooky_SporesPlayerController* SpookyController = Cast<ASpooky_SporesPlayerController>(GetOwningPlayer());
	UHotbarSubsystem* Hotbar = SpookyController ? SpookyController->GetHotbar() : nullptr;
	if (!Hotbar) return false;

	// A refusal is silent: the dragged item simply stays where it is
	Hotbar->TryTransfer(ItemOperation->Container, ItemOperation->Index, Container, Index);
	return true;
}
