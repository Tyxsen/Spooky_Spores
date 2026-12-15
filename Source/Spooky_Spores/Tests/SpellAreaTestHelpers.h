// Test-only actor for the area spell Automation Specs (item 12: docs/specs/item-12-spell-light.md, removed at merge).
// UHT does not accept a UCLASS inside #if WITH_DEV_AUTOMATION_TESTS, so the class is compiled in every configuration; it is
// NotBlueprintable / NotPlaceable and never used by the game.
//
// ATestAreaCaster: a caster with a spell component and a mana component but NO interaction component (the edge case of the spec:
// "sans composant d'interaction sur le lanceur, la zone se resout quand meme").

#pragma once

#include "CoreMinimal.h"
#include "Components/SceneComponent.h"
#include "GameFramework/Actor.h"
#include "Spells/ManaComponent.h"
#include "Spells/SpellCastingComponent.h"
#include "SpellAreaTestHelpers.generated.h"

UCLASS(NotBlueprintable, NotPlaceable, Transient, HideDropdown)
class ATestAreaCaster : public AActor
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	ATestAreaCaster()
	{
		SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("AreaCasterRoot")));
		Spell = CreateDefaultSubobject<USpellCastingComponent>(TEXT("AreaCasterSpell"));
		Mana = CreateDefaultSubobject<UManaComponent>(TEXT("AreaCasterMana"));
	}

// -----------PROPERTIES-----------
public:
	UPROPERTY()
	TObjectPtr<USpellCastingComponent> Spell;

	UPROPERTY()
	TObjectPtr<UManaComponent> Mana;
};
