// Fill out your copyright notice in the Description page of Project Settings.


#include "UI/InventoryScreenWidget.h"

#include "Blueprint/WidgetLayoutLibrary.h"
#include "Core/Controller/Spooky_SporesPlayerController.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "Input/Events.h"
#include "Input/InputContextDefinition.h"
#include "Input/InputContextStack.h"
#include "InputCoreTypes.h"
#include "Inventory/InventoryCursorSubsystem.h"
#include "Servants/ServantTaskMenuWidget.h"
#include "UI/HotbarWidget.h"
#include "UI/InventoryGridWidget.h"
#include "UI/ItemDragVisualWidget.h"

void UInventoryScreenWidget::InitializeForPlayer_Implementation(APlayerController* Controller, APawn* Pawn)
{
	// Idempotent: called again at every possession. Another controller: release what was pushed on the previous one.
	ASpooky_SporesPlayerController* NewController = Cast<ASpooky_SporesPlayerController>(Controller);
	if (OwnerController.Get() != NewController)
	{
		PopTabContext();
		OwnerController = NewController;
	}

	// Tabs are optional (BindWidgetOptional): a missing one is skipped
	if (InventoryTab)
	{
		IPlayerUIWidget::Execute_InitializeForPlayer(InventoryTab, Controller, Pawn);
	}
	if (ServantsTab)
	{
		IPlayerUIWidget::Execute_InitializeForPlayer(ServantsTab, Controller, Pawn);
	}
	if (HotbarRow)
	{
		IPlayerUIWidget::Execute_InitializeForPlayer(HotbarRow, Controller, Pawn);
	}
}

void UInventoryScreenWidget::SetVisibility(ESlateVisibility InVisibility)
{
	Super::SetVisibility(InVisibility);

	// The controller closes the screen through SetVisibility(Collapsed). Nothing to cancel for a visible state,
	// nor in a tearing-down world (level reload: the drag and the stack die with it).
	const bool bIsClosing = InVisibility == ESlateVisibility::Collapsed || InVisibility == ESlateVisibility::Hidden;
	const UWorld* World = GetWorld();
	if (World && World->bIsTearingDown) return;

	if (!bIsClosing)
	{
		PushTabContext();
		return;
	}

	// The held stack goes back first (it may spawn a throw), and the hovered slot is forgotten: no leave event comes for a closed screen
	if (UInventoryCursorSubsystem* InventoryCursor = FindInventoryCursor())
	{
		InventoryCursor->ReturnCursorStack();
		InventoryCursor->ClearHover();
	}
	HideCursorVisual();

	PopTabContext();

	if (FSlateApplication::IsInitialized() && FSlateApplication::Get().IsDragDropping())
	{
		FSlateApplication::Get().CancelDragDrop();
	}
}

void UInventoryScreenWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	UpdateCursorVisual();
}

FReply UInventoryScreenWidget::NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (InMouseEvent.GetEffectingButton() == EKeys::RightMouseButton)
	{
		if (UInventoryCursorSubsystem* InventoryCursor = FindInventoryCursor())
		{
			InventoryCursor->ThrowOneFromCursor();
		}
		return FReply::Handled();
	}

	return Super::NativeOnMouseButtonDown(InGeometry, InMouseEvent);
}

void UInventoryScreenWidget::NativeDestruct()
{
	if (CursorVisual)
	{
		CursorVisual->RemoveFromParent();
		CursorVisual = nullptr;
		bCursorVisualHasContent = false;
	}

	Super::NativeDestruct();
}

UItemDragVisualWidget* UInventoryScreenWidget::CreateCursorVisual()
{
	APlayerController* OwningController = GetOwningPlayer();
	if (!CursorVisualClass || !OwningController) return nullptr;

	UItemDragVisualWidget* Visual = CreateWidget<UItemDragVisualWidget>(OwningController, CursorVisualClass);
	if (Visual)
	{
		Visual->SetVisibility(ESlateVisibility::Collapsed);
		Visual->AddToPlayerScreen(CursorVisualZOrder);
	}
	return Visual;
}

UInventoryCursorSubsystem* UInventoryScreenWidget::FindInventoryCursor() const
{
	const ASpooky_SporesPlayerController* Controller = OwnerController.Get();
	return Controller ? Controller->GetInventoryCursor() : nullptr;
}

void UInventoryScreenWidget::UpdateCursorVisual()
{
	const UInventoryCursorSubsystem* InventoryCursor = FindInventoryCursor();
	const FHotbarSlot Stack = InventoryCursor ? InventoryCursor->GetCursorStack() : FHotbarSlot();
	if (Stack.Kind == EHotbarItemKind::Empty)
	{
		HideCursorVisual();
		return;
	}

	if (!CursorVisual)
	{
		CursorVisual = CreateCursorVisual();
		if (!CursorVisual) return;
	}

	// Only when it changes: SetDraggedContent is a Blueprint event, no need to run it every frame
	if (!bCursorVisualHasContent || ShownCursorType != Stack.Type || ShownCursorAmount != Stack.Amount)
	{
		CursorVisual->SetDraggedContent(Stack.Type, Stack.Amount, EHotbarItemKind::Resource);
		bCursorVisualHasContent = true;
		ShownCursorType = Stack.Type;
		ShownCursorAmount = Stack.Amount;
	}

	// Not hit-testable: it sits under the mouse, it must not catch the clicks meant for the cells below
	CursorVisual->SetVisibility(ESlateVisibility::HitTestInvisible);

	// Follows the mouse. Not in a test world (no viewport): the visual is then not in the viewport.
	float MouseX = 0.0f;
	float MouseY = 0.0f;
	if (CursorVisual->IsInViewport() && UWidgetLayoutLibrary::GetMousePositionScaledByDPI(GetOwningPlayer(), MouseX, MouseY))
	{
		// Already in viewport units (DPI scale removed)
		CursorVisual->SetPositionInViewport(FVector2D(MouseX, MouseY), false);
	}
}

void UInventoryScreenWidget::HideCursorVisual()
{
	bCursorVisualHasContent = false;
	if (CursorVisual)
	{
		CursorVisual->SetVisibility(ESlateVisibility::Collapsed);
	}
}

void UInventoryScreenWidget::SelectTab(EInventoryTab Tab)
{
	if (SelectedTab == Tab) return;

	// Screen visible: swap the tab context (old one out, new one in). Closed: nothing is on the stack.
	const ESlateVisibility Current = GetVisibility();
	const bool bIsClosed = Current == ESlateVisibility::Collapsed || Current == ESlateVisibility::Hidden;
	if (!bIsClosed)
	{
		// The held stack goes back before the tab changes: a right click outside a slot in the other tab must not throw it.
		// ReturnCursorStack only touches the inventory, the hotbar and OnItemThrown: it never calls back into this screen.
		if (UInventoryCursorSubsystem* InventoryCursor = FindInventoryCursor())
		{
			InventoryCursor->ReturnCursorStack();
			InventoryCursor->ClearHover();
		}
		PopTabContext();
	}

	SelectedTab = Tab;

	if (!bIsClosed)
	{
		PushTabContext();
	}
	OnTabChanged(Tab);
}

void UInventoryScreenWidget::PushTabContext()
{
	if (PushedTabContext) return;

	const ASpooky_SporesPlayerController* Controller = OwnerController.Get();
	UInputContextStack* Stack = Controller ? Controller->GetInputContextStack() : nullptr;
	const TObjectPtr<UInputContextDefinition>* Context = TabContexts.Find(SelectedTab);
	if (!Stack || !Context || !*Context) return;

	if (Stack->PushContext(*Context))
	{
		PushedTabContext = *Context;
	}
}

void UInventoryScreenWidget::PopTabContext()
{
	if (!PushedTabContext) return;

	const ASpooky_SporesPlayerController* Controller = OwnerController.Get();
	if (UInputContextStack* Stack = Controller ? Controller->GetInputContextStack() : nullptr)
	{
		Stack->PopContext(PushedTabContext);
	}
	PushedTabContext = nullptr;
}

EInventoryTab UInventoryScreenWidget::GetSelectedTab() const
{
	return SelectedTab;
}
