// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "SpellDefinition.generated.h"

// Data of one spell: shown name, mana cost and damage. New spells are new assets of this class.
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
};
