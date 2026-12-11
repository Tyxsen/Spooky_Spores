// Test-only classes for the spells and mana Automation Specs (item 10a: docs/specs/item-10a-spells-mana.md, removed at merge).
// UHT does not accept a UCLASS inside #if WITH_DEV_AUTOMATION_TESTS, so these classes are compiled in every configuration; they are
// NotBlueprintable / NotPlaceable and never used by the game (same approach as ItemUseTestHelpers.h).
//
// - USpellManaTestBarWidget: UManaBarWidget whose substitution point ApplyRatio records every ratio it is asked to show (a test world has no
//   CreateWidget, hence no ProgressBar), plus public access to the protected NativeConstruct / NativeDestruct.
// - ASpellManaTestPawn: a bare pawn carrying a UManaComponent.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
#include "Spells/ManaComponent.h"
#include "UI/ManaBarWidget.h"
#include "SpellManaTestHelpers.generated.h"

UCLASS(NotBlueprintable, NotBlueprintType, HideDropdown)
class USpellManaTestBarWidget : public UManaBarWidget
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	// What the viewport does when the widget is added to the screen / removed from it (protected in UUserWidget).
	void CallNativeConstruct() { NativeConstruct(); }
	void CallNativeDestruct() { NativeDestruct(); }

	// Last ratio shown, -1 if the bar was never asked to show anything.
	float GetLastRatio() const { return Ratios.Num() > 0 ? Ratios.Last() : -1.0f; }

protected:
	virtual void ApplyRatio(float Ratio) override { Ratios.Add(Ratio); }

// -----------PROPERTIES-----------
public:
	// One entry per ApplyRatio call, in order. Not UPROPERTY on purpose: owned by the test.
	TArray<float> Ratios;
};

UCLASS(NotBlueprintable, NotPlaceable, Transient, HideDropdown)
class ASpellManaTestPawn : public APawn
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	ASpellManaTestPawn()
	{
		Mana = CreateDefaultSubobject<UManaComponent>(TEXT("SpellManaTestMana"));
	}

// -----------PROPERTIES-----------
public:
	UPROPERTY()
	TObjectPtr<UManaComponent> Mana;
};
