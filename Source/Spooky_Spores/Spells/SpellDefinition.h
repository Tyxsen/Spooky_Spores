// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "SpellDefinition.generated.h"

class UStatusEffectDefinition;

// Data of one spell: shown name, mana cost, damage and status effect. New spells are new assets of this class.
UCLASS(BlueprintType)
class SPOOKY_SPORES_API USpellDefinition : public UDataAsset
{
	GENERATED_BODY()

// -----------PROPERTIES-----------
public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spell")
	FText DisplayName;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spell", meta = (ClampMin = "0.0"))
	float ManaCost = 25.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spell", meta = (ClampMin = "0.0"))
	float Damage = 10.0f;

	// > 0 = area spell: hits every living enemy within this radius (cm) of the caster, no aim needed. 0 = single target.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spell|Area", meta = (ClampMin = "0.0"))
	float AreaRadius = 0.0f;

	// Status effect applied to the target on hit. Nullptr = none.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spell")
	TObjectPtr<UStatusEffectDefinition> Effect = nullptr;

	// TEMPORARY: colour of the test marker drawn where the spell hits (see SpellDebug).
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spell|Debug")
	FLinearColor DebugColor = FLinearColor::White;
};
