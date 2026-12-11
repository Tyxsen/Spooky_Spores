// Fill out your copyright notice in the Description page of Project Settings.


#include "Spells/SpellCastingComponent.h"
#include "Spells/ManaComponent.h"
#include "Spells/SpellDefinition.h"
#include "Interaction/InteractionComponent.h"
#include "Kismet/GameplayStatics.h"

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
	const USpellDefinition* Spell = bSelectionActive ? GetSelectedSpell() : nullptr;
	if (Spell && Mana && Mana->TrySpendMana(Spell->ManaCost))
	{
		Damage = Spell->Damage;
	}
	else if (SpellManaCost > 0.0f)
	{
		// A free attack needs no mana component
		if (!Mana) return false;
		if (!Mana->TrySpendMana(SpellManaCost)) return false;
	}

	LastCastDamage = Damage;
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

void USpellCastingComponent::ResolveHit()
{
	UInteractionComponent* Interaction = GetOwner()->FindComponentByClass<UInteractionComponent>();
	if (!Interaction) return;
	
	AActor* Target = nullptr;
	if (Interaction->IsAttackableTarget(Target))
	{
		UGameplayStatics::ApplyDamage(Target, LastCastDamage, GetOwner()->GetInstigatorController(),
			GetOwner(), UDamageType::StaticClass());
		AController* InstigatorController = GetOwner()->GetInstigatorController();
		if (InstigatorController)
		{
			UE_LOG(LogTemp, Log, TEXT("Instigator controller: %s"), *InstigatorController->GetFName().ToString());
		}
		else
			UE_LOG(LogTemp, Log, TEXT("Instigator controller is null"));
	}
}

void USpellCastingComponent::EndSwing()
{
	bIsSwinging = false;
}
