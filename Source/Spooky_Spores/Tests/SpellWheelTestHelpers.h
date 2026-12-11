// Test-only classes for the staff and spell wheel Automation Specs (item 10b: docs/specs/item-10b-staff-wheel.md, removed at merge).
// UHT does not accept a UCLASS inside #if WITH_DEV_AUTOMATION_TESTS, so these classes are compiled in every configuration; they are
// NotBlueprintable / NotPlaceable and never used by the game (same approach as ItemUseTestHelpers.h).
//
// - ASpellWheelTestPawn: a bare pawn carrying a USpellWheelComponent and a USpellCastingComponent (the two components the real Character
//   creates in its constructor), so that the wheel can be tested without the whole Character.
// - USpellWheelTestListener: records OnWheelOpenChanged and OnWheelCursorChanged (a dynamic delegate can only call a UFUNCTION).
// - USpellWheelTestWidget: USpellWheelWidget whose substitution point ApplyView records every FSpellWheelView it is asked to draw (a test
//   world has no CreateWidget, hence no Blueprint), plus public access to the protected NativeConstruct / NativeDestruct. ApplyView is a
//   BlueprintNativeEvent: it is intercepted in ProcessEvent by name and the struct parameter is read by reflection (same approach as
//   UTestItemDragVisualWidget).
// - SpellWheelTest::AddSlotEntry / BuildHotbarSection: version 2 hotbar sections built with the keys of the spec (Slots, Slot, Kind, Type, Amount).

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
#include "Save/SaveSection.h"
#include "Spells/SpellCastingComponent.h"
#include "Spells/SpellWheelComponent.h"
#include "UI/SpellWheelWidget.h"
#include "UObject/Object.h"
#include "UObject/UnrealType.h"
#include "SpellWheelTestHelpers.generated.h"

UCLASS(NotBlueprintable, NotPlaceable, Transient, HideDropdown)
class ASpellWheelTestPawn : public APawn
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	ASpellWheelTestPawn()
	{
		Wheel = CreateDefaultSubobject<USpellWheelComponent>(TEXT("SpellWheelTestWheel"));
		Spell = CreateDefaultSubobject<USpellCastingComponent>(TEXT("SpellWheelTestSpell"));
	}

// -----------PROPERTIES-----------
public:
	UPROPERTY()
	TObjectPtr<USpellWheelComponent> Wheel;

	UPROPERTY()
	TObjectPtr<USpellCastingComponent> Spell;
};

UCLASS(NotBlueprintable, NotBlueprintType, HideDropdown)
class USpellWheelTestListener : public UObject
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	UFUNCTION()
	void HandleOpenChanged(bool bNewIsOpen)
	{
		OpenStates.Add(bNewIsOpen);
	}

	UFUNCTION()
	void HandleCursorChanged(FVector2D NewCursor, int32 NewHoveredSector)
	{
		Cursors.Add(NewCursor);
		Sectors.Add(NewHoveredSector);
	}

// -----------PROPERTIES-----------
public:
	// One entry per OnWheelOpenChanged, in order. Not UPROPERTY on purpose: owned by the test.
	TArray<bool> OpenStates;

	// One entry per OnWheelCursorChanged, in order (parallel arrays).
	TArray<FVector2D> Cursors;
	TArray<int32> Sectors;
};

UCLASS(NotBlueprintable, NotBlueprintType, HideDropdown)
class USpellWheelTestWidget : public USpellWheelWidget
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	virtual void ProcessEvent(UFunction* Function, void* Parms) override
	{
		if (Function != nullptr && Function->GetFName() == FName(TEXT("ApplyView")))
		{
			for (TFieldIterator<FProperty> Param(Function); Param && Parms != nullptr && Param->HasAnyPropertyFlags(CPF_Parm); ++Param)
			{
				const FStructProperty* AsStruct = CastField<FStructProperty>(*Param);
				if (AsStruct != nullptr && AsStruct->Struct == FSpellWheelView::StaticStruct())
				{
					Views.Add(*AsStruct->ContainerPtrToValuePtr<FSpellWheelView>(Parms));
				}
			}
			return;
		}
		Super::ProcessEvent(Function, Parms);
	}

	// What the viewport does when the widget is added to the screen / removed from it (protected in UUserWidget).
	void CallNativeConstruct() { NativeConstruct(); }
	void CallNativeDestruct() { NativeDestruct(); }

	// Last view drawn; a default view if the widget was never asked to draw.
	FSpellWheelView GetLastView() const { return Views.Num() > 0 ? Views.Last() : FSpellWheelView(); }

// -----------PROPERTIES-----------
public:
	// One entry per ApplyView call, in order. Not UPROPERTY on purpose: owned by the test.
	TArray<FSpellWheelView> Views;
};

namespace SpellWheelTest
{
	// One entry of a hotbar save section. Kind is the enum name ("Resource", "Remote", "Staff"); Type and Amount are only written for a resource.
	inline void AddSlotEntry(FSaveSection& Section, int32 Slot, const TCHAR* KindName, const TCHAR* TypeName = nullptr, int32 Amount = 0)
	{
		FSaveSection Entry = Section.AddArrayEntry(TEXT("Slots"));
		Entry.SetInt(TEXT("Slot"), Slot);
		Entry.SetString(TEXT("Kind"), KindName);
		if (TypeName != nullptr)
		{
			Entry.SetString(TEXT("Type"), TypeName);
			Entry.SetInt(TEXT("Amount"), Amount);
		}
	}

	// A valid version 2 hotbar section holding the Staff and the Remote only, at the given slots.
	inline FSaveSection BuildHotbarSection(int32 StaffSlot, int32 RemoteSlot)
	{
		FSaveSection Section;
		AddSlotEntry(Section, StaffSlot, TEXT("Staff"));
		AddSlotEntry(Section, RemoteSlot, TEXT("Remote"));
		return Section;
	}
}
