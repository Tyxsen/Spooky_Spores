// Test-only classes for the hotbar Automation Specs, items 8b (widgets) and 8c (Character) (docs/specs/item-8-hotbar-drag-drop.md, removed at merge).
// UHT does not accept a UCLASS inside #if WITH_DEV_AUTOMATION_TESTS, so these classes are compiled in every configuration;
// they are NotBlueprintable / NotBlueprintType and never used by the game (same approach as InventoryUITestHelpers.h).
//
// - UTestHotbarWidget: UHotbarWidget is Abstract; CLASS_Abstract is not inherited, so this subclass is instantiable with NewObject.
//   OnHotbarRefreshRequested is a BlueprintImplementableEvent: UHT generates no _Implementation, a C++ subclass cannot override it. Its generated
//   body is ProcessEvent(FindFunctionChecked(Name), Parms), ProcessEvent being a public virtual of UObject: the subclass intercepts it by function
//   name to count the events and to read what the widget exposes at that very moment (GetActiveSlot, GetSlotAt(0)).
// - UTestItemSlotWidget: UItemSlotWidget finds the hotbar through GetOwningPlayer() (spec note of the developer). A test world has no LocalPlayer,
//   so the real GetOwningPlayer() is always null there: the subclass returns the controller given by the test instead (virtual of UUserWidget).
//   It also opens the protected NativeOnDrop / NativeOnDragDetected, which are what Slate calls.
// - ATestHotbarCharacter: ASpooky_SporesCharacter is UCLASS(abstract); concrete subclass that opens the protected DoSelectHotbarSlot.

#pragma once

#include "CoreMinimal.h"
#include "Core/Character/Spooky_SporesCharacter.h"
#include "InputActionValue.h"
#include "Inventory/HotbarSubsystem.h"
#include "Input/DragAndDrop.h"
#include "Input/Events.h"
#include "Layout/Geometry.h"
#include "UI/HotbarWidget.h"
#include "UI/ItemDragVisualWidget.h"
#include "UI/ItemSlotWidget.h"
#include "Resources/ResourceTypes.h"
#include "UObject/UnrealType.h"
#include "GameFramework/PlayerController.h"
#include "UObject/Object.h"
#include "UObject/UObjectGlobals.h"
#include "HotbarUITestHelpers.generated.h"

UCLASS(NotBlueprintable, NotBlueprintType, HideDropdown)
class UTestHotbarWidget : public UHotbarWidget
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	virtual void ProcessEvent(UFunction* Function, void* Parms) override
	{
		if (Function != nullptr && Function->GetFName() == FName(TEXT("OnHotbarRefreshRequested")))
		{
			++RefreshCount;
			SeenActiveSlots.Add(GetActiveSlot());
			// Not named Slot: UWidget has a public member Slot (C4458).
			FHotbarSlot SeenSlot;
			SeenSlotZero.Add(GetSlotAt(0, SeenSlot) ? SeenSlot : FHotbarSlot());
			return;
		}
		Super::ProcessEvent(Function, Parms);
	}

	// What the viewport does when the widget is added to the screen / removed from it (protected in UUserWidget).
	void CallNativeConstruct() { NativeConstruct(); }
	void CallNativeDestruct() { NativeDestruct(); }

// -----------PROPERTIES-----------
public:
	// Number of OnHotbarRefreshRequested events since creation. Not UPROPERTY on purpose: owned by the test.
	int32 RefreshCount = 0;

	// GetActiveSlot() read at every refresh event, in order.
	TArray<int32> SeenActiveSlots;

	// GetSlotAt(0) read at every refresh event, in order (an empty slot when the widget has no hotbar).
	TArray<FHotbarSlot> SeenSlotZero;
};

UCLASS(NotBlueprintable, NotBlueprintType, HideDropdown)
class UTestItemSlotWidget : public UItemSlotWidget
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	// The player this cell reports as its owner (null = a cell without owning player).
	virtual APlayerController* GetOwningPlayer() const override
	{
		return TestOwner.Get();
	}

	// Test seam of UItemSlotWidget: CreateWidget refuses a controller without ULocalPlayer, so the visual is made with NewObject.
	// Same contract as the real one: nullptr without DragVisualClass or without owning player (the "no class" test stays discriminant).
	virtual UItemDragVisualWidget* CreateDragVisual() override
	{
		APlayerController* VisualOwner = GetOwningPlayer();
		if (*DragVisualClass == nullptr || VisualOwner == nullptr)
		{
			return nullptr;
		}
		return NewObject<UItemDragVisualWidget>(VisualOwner, *DragVisualClass, NAME_None, RF_Transient);
	}

	bool CallNativeOnDrop(UDragDropOperation* Operation)
	{
		return NativeOnDrop(FGeometry(), FDragDropEvent(FPointerEvent(), nullptr), Operation);
	}

	UDragDropOperation* CallNativeOnDragDetected()
	{
		UDragDropOperation* Operation = nullptr;
		NativeOnDragDetected(FGeometry(), FPointerEvent(), Operation);
		return Operation;
	}

	// Item 9a-2: what Slate calls when the mouse enters / leaves the cell and when a button goes down on it.
	void CallNativeOnMouseEnter()
	{
		NativeOnMouseEnter(FGeometry(), FPointerEvent());
	}

	void CallNativeOnMouseLeave()
	{
		NativeOnMouseLeave(FPointerEvent());
	}

	FReply CallNativeOnMouseButtonDown(const FKey& Button, bool bShiftDown)
	{
		const FModifierKeysState Modifiers(bShiftDown, false, false, false, false, false, false, false, false);
		TSet<FKey> Pressed;
		Pressed.Add(Button);
		const FPointerEvent Event(0u, FVector2D::ZeroVector, FVector2D::ZeroVector, Pressed, Button, 0.0f, Modifiers);
		return NativeOnMouseButtonDown(FGeometry(), Event);
	}

// -----------PROPERTIES-----------
public:
	TWeakObjectPtr<APlayerController> TestOwner;
};

// One recorded SetDraggedContent event.
struct FDragContentCall
{
	EResourceType DraggedType = EResourceType::Seed;
	int32 DraggedAmount = 0;
	EHotbarItemKind DraggedKind = EHotbarItemKind::Empty;
};

// UItemDragVisualWidget is Abstract (this subclass is not) and SetDraggedContent is a BlueprintImplementableEvent: intercepted in ProcessEvent
// by name. The parameters are read by reflection (by name, from the UFunction), not by an assumed layout of the parameter block.
UCLASS(NotBlueprintable, NotBlueprintType, HideDropdown)
class UTestItemDragVisualWidget : public UItemDragVisualWidget
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	virtual void ProcessEvent(UFunction* Function, void* Parms) override
	{
		if (Function != nullptr && Function->GetFName() == FName(TEXT("SetDraggedContent")))
		{
			FDragContentCall Call;
			for (TFieldIterator<FProperty> Param(Function); Param && Parms != nullptr && Param->HasAnyPropertyFlags(CPF_Parm); ++Param)
			{
				const void* ParamValue = Param->ContainerPtrToValuePtr<void>(Parms);
				if (Param->GetFName() == FName(TEXT("Type")))
				{
					if (const FEnumProperty* AsEnum = CastField<FEnumProperty>(*Param))
					{
						Call.DraggedType = static_cast<EResourceType>(AsEnum->GetUnderlyingProperty()->GetSignedIntPropertyValue(ParamValue));
					}
					else if (const FByteProperty* AsByte = CastField<FByteProperty>(*Param))
					{
						Call.DraggedType = static_cast<EResourceType>(AsByte->GetPropertyValue(ParamValue));
					}
				}
				else if (Param->GetFName() == FName(TEXT("Amount")))
				{
					if (const FIntProperty* AsInt = CastField<FIntProperty>(*Param)) { Call.DraggedAmount = AsInt->GetPropertyValue(ParamValue); }
				}
				else if (Param->GetFName() == FName(TEXT("Kind")))
				{
					if (const FEnumProperty* AsEnum = CastField<FEnumProperty>(*Param))
					{
						Call.DraggedKind = static_cast<EHotbarItemKind>(AsEnum->GetUnderlyingProperty()->GetSignedIntPropertyValue(ParamValue));
					}
					else if (const FByteProperty* AsByte = CastField<FByteProperty>(*Param))
					{
						Call.DraggedKind = static_cast<EHotbarItemKind>(AsByte->GetPropertyValue(ParamValue));
					}
				}
			}
			Calls.Add(Call);
			return;
		}
		Super::ProcessEvent(Function, Parms);
	}

// -----------PROPERTIES-----------
public:
	// Every SetDraggedContent received, in order. Not UPROPERTY on purpose: owned by the test.
	TArray<FDragContentCall> Calls;
};

UCLASS(NotBlueprintable, NotPlaceable, Transient, HideDropdown)
class ATestHotbarCharacter : public ASpooky_SporesCharacter
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	void CallSelectHotbarSlot(float AxisValue) { DoSelectHotbarSlot(AxisValue); }

	// The Input Action relay (protected in ASpooky_SporesCharacter): what Enhanced Input calls on Triggered.
	void CallSelectHotbarInput(const FInputActionValue& Value) { SelectHotbarInput(Value); }

	// Item 9a-2: selection by number (1-based, like the keys) and its Input Action relay (the axis value is the number).
	void CallSelectHotbarSlotNumber(int32 SlotNumber) { DoSelectHotbarSlotNumber(SlotNumber); }
	void CallHotbarSlotInput(const FInputActionValue& Value) { HotbarSlotInput(Value); }
};
