// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "StatusEffectDefinition.generated.h"

// Data of one status effect (freeze, burn...): duration, damage over time, what it blocks, what it cancels.
// New effects are new assets of this class; the behaviour is entirely carried by the data.
UCLASS(BlueprintType)
class SPOOKY_SPORES_API UStatusEffectDefinition : public UDataAsset
{
	GENERATED_BODY()

// -----------PROPERTIES-----------
public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "StatusEffect")
	FText DisplayName;

	// Seconds the effect lasts after each application.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "StatusEffect", meta = (ClampMin = "0.1"))
	float Duration = 3.0f;

	// Seconds between two damage ticks. 0 = no tick.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "StatusEffect", meta = (ClampMin = "0.0"))
	float TickInterval = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "StatusEffect", meta = (ClampMin = "0.0"))
	float TickDamage = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "StatusEffect|Blocks")
	bool bBlocksMovement = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "StatusEffect|Blocks")
	bool bBlocksAttacks = false;

	// Chance (0..1) that an attack of the owner misses while the effect is active. The strongest active effect applies.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "StatusEffect|Accuracy", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float MissChance = 0.0f;

	// The owner's mesh is tinted with TintColor while the effect is active.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "StatusEffect|Tint")
	bool bTintsOwner = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "StatusEffect|Tint")
	FLinearColor TintColor = FLinearColor::White;

	// Effects removed (with their end broadcast) when this one is applied.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "StatusEffect")
	TArray<TObjectPtr<UStatusEffectDefinition>> CancelsEffects;
};
