// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SpellCastingComponent.generated.h"

class USpellDefinition;
class UStatusEffectDefinition;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnSelectedSlotChanged, int32, NewSlot);


UCLASS( ClassGroup=(Custom), meta=(BlueprintSpawnableComponent) )
class SPOOKY_SPORES_API USpellCastingComponent : public UActorComponent
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:	
	// Sets default values for this component's properties
	USpellCastingComponent();

	// Left click without interactive target. Selected spell (selection active, mana enough) = its cost and damage,
	// otherwise the free basic attack (SpellManaCost, SpellDamage). False only during the swing cooldown (nothing spent).
	UFUNCTION(BlueprintCallable, Category = "Spell")
	bool TryCastSpell();

	// Spell of the slot. Nullptr if the slot is empty, null or out of 0..SpellSlotCount-1.
	UFUNCTION(BlueprintPure, Category = "Spell")
	USpellDefinition* GetSpellAtSlot(int32 SlotIndex) const;

	UFUNCTION(BlueprintPure, Category = "Spell")
	int32 GetSelectedSlot() const { return SelectedSlot; }

	UFUNCTION(BlueprintPure, Category = "Spell")
	USpellDefinition* GetSelectedSpell() const;

	// False (selection and broadcasts unchanged) on an empty, null or out of range slot.
	UFUNCTION(BlueprintCallable, Category = "Spell")
	bool SelectSlot(int32 SlotIndex);

	// Back to -1. Broadcasts only if the selection changed.
	UFUNCTION(BlueprintCallable, Category = "Spell")
	void ClearSelection();

	// The selection only replaces the basic attack while active (enabled by the staff, item 10b).
	UFUNCTION(BlueprintCallable, Category = "Spell")
	void SetSelectionActive(bool bActive);

	UFUNCTION(BlueprintPure, Category = "Spell")
	bool IsSelectionActive() const { return bSelectionActive; }

	// Damage of the last swing started (frozen at launch).
	UFUNCTION(BlueprintPure, Category = "Spell")
	float GetLastCastDamage() const { return LastCastDamage; }

	// Status effect of the last swing started (frozen at launch). Nullptr for the basic attack.
	UFUNCTION(BlueprintPure, Category = "Spell")
	const UStatusEffectDefinition* GetLastCastEffect() const;

	// Applies the frozen effect to Target's status effect component. Ignored without effect, valid target or component.
	// Public: tests call it directly (no trace in a test world).
	void ApplyLastCastEffect(AActor* Target);

private:
	UFUNCTION()
	void ResolveHit();

	// Area spell: applies damage and effect to every living enemy within LastCastAreaRadius of the owner.
	void ResolveAreaHit();

	UFUNCTION()
	void EndSwing();

	
// -----------PROPERTIES-----------
public:
	static constexpr int32 SpellSlotCount = 4;

	UPROPERTY(BlueprintAssignable, Category = "Spell")
	FOnSelectedSlotChanged OnSelectedSlotChanged;

	// Missing or null entries are empty slots; entries beyond SpellSlotCount are ignored.
	UPROPERTY(EditAnywhere, Category = "Spell|Slots")
	TArray<TObjectPtr<USpellDefinition>> SpellSlots;

private:
	UPROPERTY(EditAnywhere, Category = "Spell")
	float SpellDamage = 10.0f;

	UPROPERTY(EditAnywhere, Category = "Spell")
	float SpellManaCost = 0.0f;

	UPROPERTY(EditAnywhere, Category = "Spell")
	float HitDelay = 0.2f; // Needs to be set when there'll be an anim

	UPROPERTY(EditAnywhere, Category = "Spell")
	float SwingCooldown = 0.5f; // Time between two hit

	// Runtime state, not saved (back to -1 on load)
	int32 SelectedSlot = -1;
	bool bSelectionActive = false;
	float LastCastDamage = 0.0f;

	// Area radius of the last swing started (frozen at launch). 0 = single target.
	float LastCastAreaRadius = 0.0f;

	UPROPERTY(VisibleInstanceOnly, Category = "Spell|Runtime")
	TObjectPtr<UStatusEffectDefinition> LastCastEffect = nullptr;

	// TEMPORARY (debug marker): colour of the spell frozen at launch.
	FLinearColor LastCastDebugColor = FLinearColor::White;

	bool bIsSwinging = false;
	FTimerHandle HitDelayTimerHandle;
	FTimerHandle SwingCooldownTimerHandle;
};
