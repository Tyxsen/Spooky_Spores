// Fill out your copyright notice in the Description page of Project Settings.


#include "Spells/SpellCastingComponent.h"
#include "Spells/ManaComponent.h"
#include "Spells/SpellDefinition.h"
#include "Interaction/InteractionComponent.h"
#include "Spells/SpellDebug.h"
#include "StatusEffects/StatusEffectComponent.h"
#include "StatusEffects/StatusEffectDefinition.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Controller.h"
#include "GameFramework/DamageType.h"
#include "Kismet/GameplayStatics.h"

namespace
{
	// TEMPORARY debug marker, see SpellDebug
	constexpr float SpellDebugMarkerRadius = 15.0f;
	constexpr float SpellDebugMarkerDuration = 2.0f;
}

// Sets default values for this component's properties
USpellCastingComponent::USpellCastingComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

bool USpellCastingComponent::TryCastSpell()
{
	if (bIsSwinging) return false;

	UManaComponent* Mana = GetOwner()->FindComponentByClass<UManaComponent>();

	// The selected spell replaces the basic attack only if active and affordable; otherwise the free attack is the fallback
	float Damage = SpellDamage;
	UStatusEffectDefinition* Effect = nullptr;
	FLinearColor DebugColor = FLinearColor::White;
	const USpellDefinition* Spell = bSelectionActive ? GetSelectedSpell() : nullptr;
	if (Spell && Mana && Mana->TrySpendMana(Spell->ManaCost))
	{
		Damage = Spell->Damage;
		Effect = Spell->Effect;
		DebugColor = Spell->DebugColor;
	}
	else if (SpellManaCost > 0.0f)
	{
		// A free attack needs no mana component
		if (!Mana) return false;
		if (!Mana->TrySpendMana(SpellManaCost)) return false;
	}

	// Frozen at launch: a selection change during HitDelay must not change what the swing does
	LastCastDamage = Damage;
	LastCastEffect = Effect;
	LastCastDebugColor = DebugColor;
	bIsSwinging = true;
	GetWorld()->GetTimerManager().SetTimer(HitDelayTimerHandle, this, &USpellCastingComponent::ResolveHit, HitDelay, false);
	GetWorld()->GetTimerManager().SetTimer(SwingCooldownTimerHandle, this, &USpellCastingComponent::EndSwing, SwingCooldown, false);
	return true;
}

USpellDefinition* USpellCastingComponent::GetSpellAtSlot(int32 SlotIndex) const
{
	if (SlotIndex < 0 || SlotIndex >= SpellSlotCount || !SpellSlots.IsValidIndex(SlotIndex)) return nullptr;
	return SpellSlots[SlotIndex];
}

USpellDefinition* USpellCastingComponent::GetSelectedSpell() const
{
	return GetSpellAtSlot(SelectedSlot);
}

bool USpellCastingComponent::SelectSlot(int32 SlotIndex)
{
	if (!GetSpellAtSlot(SlotIndex)) return false;

	if (SelectedSlot != SlotIndex)
	{
		SelectedSlot = SlotIndex;
		OnSelectedSlotChanged.Broadcast(SelectedSlot);
	}
	return true;
}

void USpellCastingComponent::ClearSelection()
{
	if (SelectedSlot == -1) return;

	SelectedSlot = -1;
	OnSelectedSlotChanged.Broadcast(SelectedSlot);
}

void USpellCastingComponent::SetSelectionActive(bool bActive)
{
	bSelectionActive = bActive;
}

const UStatusEffectDefinition* USpellCastingComponent::GetLastCastEffect() const
{
	return LastCastEffect;
}

void USpellCastingComponent::ApplyLastCastEffect(AActor* Target)
{
	if (!LastCastEffect || !IsValid(Target)) return;

	// A target without the component (a destructible) simply ignores the effect
	UStatusEffectComponent* StatusEffects = Target->FindComponentByClass<UStatusEffectComponent>();
	if (!StatusEffects) return;

	StatusEffects->ApplyEffect(LastCastEffect, GetOwner(), GetOwner()->GetInstigatorController());
}

void USpellCastingComponent::ResolveHit()
{
	UInteractionComponent* Interaction = GetOwner()->FindComponentByClass<UInteractionComponent>();
	if (!Interaction) return;

	AActor* Target = nullptr;
	if (Interaction->IsAttackableTarget(Target))
	{
		UGameplayStatics::ApplyDamage(Target, LastCastDamage, GetOwner()->GetInstigatorController(),
			GetOwner(), UDamageType::StaticClass());
		ApplyLastCastEffect(Target);

		// TEMPORARY debug marker at the impact point of the trace
		FVector ImpactPoint;
		if (Interaction->GetAttackImpactPoint(ImpactPoint))
		{
			SpellDebug::DrawMarker(GetWorld(), ImpactPoint, SpellDebugMarkerRadius, LastCastDebugColor, SpellDebugMarkerDuration);
		}

		AController* InstigatorController = GetOwner()->GetInstigatorController();
		if (InstigatorController)
		{
			UE_LOG(LogTemp, Log, TEXT("Instigator controller: %s"), *InstigatorController->GetFName().ToString());
		}
		else
			UE_LOG(LogTemp, Log, TEXT("Instigator controller is null"));
	}
	else
	{
		// TEMPORARY debug marker: a grey sphere where a miss lands (AttackRange in front of the eyes)
		FVector EyeLocation;
		FRotator EyeRotation;
		GetOwner()->GetActorEyesViewPoint(EyeLocation, EyeRotation);
		SpellDebug::DrawMarker(GetWorld(), EyeLocation + EyeRotation.Vector() * Interaction->AttackRange,
			SpellDebugMarkerRadius, FLinearColor::Gray, SpellDebugMarkerDuration);
	}
}

void USpellCastingComponent::EndSwing()
{
	bIsSwinging = false;
}
