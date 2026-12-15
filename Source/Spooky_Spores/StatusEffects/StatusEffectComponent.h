// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "StatusEffectComponent.generated.h"

class AController;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UMeshComponent;
class UStatusEffectDefinition;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnStatusEffectChanged, const UStatusEffectDefinition*, Effect);

// One active effect on a component: its remaining time and its damage-tick bookkeeping.
USTRUCT()
struct FActiveStatusEffect
{
	GENERATED_BODY()

	UPROPERTY()
	TObjectPtr<UStatusEffectDefinition> Definition = nullptr;

	float RemainingTime = 0.0f;

	// Time since the last damage tick.
	float TickAccumulator = 0.0f;

	// Damage ticks still to deal (an integer count: no float comparison decides how many ticks an application gives).
	int32 TicksRemaining = 0;

	TWeakObjectPtr<AActor> DamageCauser;
	TWeakObjectPtr<AController> InstigatorController;
};

// Holds the status effects (freeze, burn...) active on its owner. Ticks only while an effect is active.
// Knows nothing about what a blocked movement or attack means: the owner's controller reads the aggregates.
UCLASS( ClassGroup=(Custom), meta=(BlueprintSpawnableComponent) )
class SPOOKY_SPORES_API UStatusEffectComponent : public UActorComponent
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	UStatusEffectComponent();

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	// Removes the effects listed in Effect->CancelsEffects first (OnEffectEnded each), then applies. An effect already active
	// is refreshed (time and tick cadence back to zero, instigator updated): no stacking, no second OnEffectStarted.
	// False if Effect is null or the owner is being destroyed.
	UFUNCTION(BlueprintCallable, Category = "StatusEffect")
	bool ApplyEffect(const UStatusEffectDefinition* Effect, AActor* DamageCauser, AController* InstigatorController);

	// False if the effect is not active.
	UFUNCTION(BlueprintCallable, Category = "StatusEffect")
	bool RemoveEffect(const UStatusEffectDefinition* Effect);

	UFUNCTION(BlueprintPure, Category = "StatusEffect")
	bool HasEffect(const UStatusEffectDefinition* Effect) const;

	// 0 if the effect is not active.
	UFUNCTION(BlueprintPure, Category = "StatusEffect")
	float GetRemainingTime(const UStatusEffectDefinition* Effect) const;

	// Aggregated over the active effects.
	UFUNCTION(BlueprintPure, Category = "StatusEffect")
	bool IsMovementBlocked() const;

	UFUNCTION(BlueprintPure, Category = "StatusEffect")
	bool IsAttackBlocked() const;

	// Highest MissChance among the active effects, 0 if none.
	UFUNCTION(BlueprintPure, Category = "StatusEffect")
	float GetAttackMissChance() const;

	// Colour of the tinting effect applied last (a refresh does not reorder). False if no active effect tints.
	UFUNCTION(BlueprintPure = false, Category = "StatusEffect")
	bool GetActiveTintColor(FLinearColor& OutColor) const;

protected:
	// Empties the effects without broadcasting: nothing ticks (no burn) once the owner is gone.
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	FActiveStatusEffect* FindActive(const UStatusEffectDefinition* Effect);
	const FActiveStatusEffect* FindActive(const UStatusEffectDefinition* Effect) const;

	// Advances one effect by DeltaTime: due damage ticks, then expiry. False if this component died while doing it
	// (a fatal tick destroys the owner): the caller must not touch the component afterwards.
	bool AdvanceEffect(const UStatusEffectDefinition* Effect, float DeltaTime);

	// Removes the effect, updates the tick, then broadcasts OnEffectEnded.
	void EndEffect(const UStatusEffectDefinition* Effect);

	void UpdateTickEnabled();

	// Puts the active tint on the owner's mesh overlay, or restores the original overlay when no effect tints any more.
	void UpdateTint();

	// The owner's mesh: ACharacter::GetMesh(), else the first mesh component. Nullptr if none.
	UMeshComponent* FindOwnerMesh() const;

// -----------PROPERTIES-----------
public:
	UPROPERTY(BlueprintAssignable, Category = "StatusEffect")
	FOnStatusEffectChanged OnEffectStarted;

	UPROPERTY(BlueprintAssignable, Category = "StatusEffect")
	FOnStatusEffectChanged OnEffectEnded;

	// Translucent material drawn over the mesh (parameter "TintColor"). Nullptr = no tint.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "StatusEffect|Tint")
	TObjectPtr<UMaterialInterface> TintMaterial = nullptr;

private:
	// One instance per component, created on the first tint.
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> TintInstance = nullptr;

	// Overlay of the mesh before the first tint, valid while bIsTinted.
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> OriginalOverlay = nullptr;

	bool bIsTinted = false;

	UPROPERTY(VisibleInstanceOnly, Category = "StatusEffect|Runtime")
	TArray<FActiveStatusEffect> ActiveEffects;
};
