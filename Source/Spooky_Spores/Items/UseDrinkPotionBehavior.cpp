// Copyright Epic Games, Inc. All Rights Reserved.

#include "Items/UseDrinkPotionBehavior.h"
#include "GameFramework/Pawn.h"
#include "Health/HealthComponent.h"
#include "Interaction/InteractionComponent.h"
#include "Inventory/HotbarSubsystem.h"
#include "Items/TimedUseComponent.h"

bool UUseDrinkPotionBehavior::TryUse(const FItemUseContext& Context) const
{
	if (!Context.User || !Context.Hotbar || !Context.TimedUse) return false;

	// Aiming at something interactive: the click is for it (fallback)
	AActor* AimedInteractable = nullptr;
	if (Context.Interaction && Context.Interaction->GetInteractableTarget(AimedInteractable)) return false;

	UHealthComponent* Target = FindHealTarget(Context);
	if (!Target || Target->GetHealthPercent() >= 1.0f) return false;

	// Nothing is spent or healed now: both happen at the end, so an interrupted drink costs nothing
	TWeakObjectPtr<UHotbarSubsystem> Hotbar = Context.Hotbar;
	TWeakObjectPtr<UHealthComponent> WeakTarget = Target;
	const float HealAmount = PotionHealAmount;
	return Context.TimedUse->Begin(DrinkDuration, FSimpleDelegate::CreateLambda([Hotbar, WeakTarget, HealAmount]()
	{
		if (!Hotbar.IsValid() || !WeakTarget.IsValid()) return;
		if (!Hotbar->TrySpendActiveItem(EResourceType::Potion, 1)) return;
		WeakTarget->Heal(HealAmount);
	}), true);
}

UHealthComponent* UUseDrinkPotionBehavior::FindHealTarget(const FItemUseContext& Context) const
{
	return Context.User->FindComponentByClass<UHealthComponent>();
}
