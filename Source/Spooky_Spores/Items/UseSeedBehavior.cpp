// Copyright Epic Games, Inc. All Rights Reserved.

#include "Items/UseSeedBehavior.h"
#include "Interaction/InteractionComponent.h"
#include "Resources/FieldPlot.h"

bool UUseSeedBehavior::TryUse(const FItemUseContext& Context) const
{
	AActor* Target = nullptr;
	if (!Context.Interaction || !Context.Hotbar || !Context.Interaction->GetInteractableTarget(Target)) return false;

	AFieldPlot* Field = Cast<AFieldPlot>(Target);
	return Field && Field->TryPlantFromActiveSlot(Context.Hotbar);
}
