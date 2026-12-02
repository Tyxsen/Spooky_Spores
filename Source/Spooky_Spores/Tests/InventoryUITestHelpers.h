// Test-only classes for the inventory UI Automation Spec (docs/specs/7b-inventory-ui.md, removed at merge).
// UHT does not accept a UCLASS inside #if WITH_DEV_AUTOMATION_TESTS, so these classes are compiled in every configuration;
// they are NotBlueprintable / NotBlueprintType and never used by the game (same approach as PlayerUITestHelpers.h).
//
// OnInventoryRefreshRequested and OnTabChanged are BlueprintImplementableEvents: UHT generates no _Implementation for them, so a C++
// subclass cannot override them. Their generated body is ProcessEvent(FindFunctionChecked(Name), Parms), and ProcessEvent is a
// public virtual of UObject: the test subclasses intercept it by function name to count the calls (and read the parameters).
// The subclasses are concrete (CLASS_Abstract is not inherited), so they can be instantiated without CreateWidget.

#pragma once

#include "CoreMinimal.h"
#include "UI/InventoryGridWidget.h"
#include "UI/InventoryScreenWidget.h"
#include "UObject/Object.h"
#include "UObject/UObjectGlobals.h"
#include "InventoryUITestHelpers.generated.h"

UCLASS(NotBlueprintable, NotBlueprintType, HideDropdown)
class UTestInventoryGridWidget : public UInventoryGridWidget
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	virtual void ProcessEvent(UFunction* Function, void* Parms) override
	{
		if (Function != nullptr && Function->GetFName() == FName(TEXT("OnInventoryRefreshRequested")))
		{
			++RefreshCount;
			return;
		}
		Super::ProcessEvent(Function, Parms);
	}

	// What the viewport does when the widget is added to the screen / removed from it (protected in UUserWidget).
	void CallNativeConstruct() { NativeConstruct(); }
	void CallNativeDestruct() { NativeDestruct(); }

// -----------PROPERTIES-----------
public:
	// Number of OnInventoryRefreshRequested events since creation. Not UPROPERTY on purpose: owned by the test.
	int32 RefreshCount = 0;
};

UCLASS(NotBlueprintable, NotBlueprintType, HideDropdown)
class UTestInventoryScreenWidget : public UInventoryScreenWidget
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	virtual void ProcessEvent(UFunction* Function, void* Parms) override
	{
		if (Function != nullptr && Function->GetFName() == FName(TEXT("OnTabChanged")))
		{
			// The parameter block of a UFUNCTION starts with its first parameter (NewTab).
			if (Parms != nullptr)
			{
				TabChanges.Add(*static_cast<const EInventoryTab*>(Parms));
			}
			return;
		}
		Super::ProcessEvent(Function, Parms);
	}

// -----------PROPERTIES-----------
public:
	// Parameter of every OnTabChanged event, in order.
	TArray<EInventoryTab> TabChanges;
};
