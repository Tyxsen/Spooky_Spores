// Copyright Epic Games, Inc. All Rights Reserved.

#include "Items/UseStaffBehavior.h"
#include "GameFramework/Pawn.h"
#include "Spells/SpellWheelComponent.h"

bool UUseStaffBehavior::TryUse(const FItemUseContext& Context) const
{
	USpellWheelComponent* Wheel = Context.User ? Context.User->FindComponentByClass<USpellWheelComponent>() : nullptr;
	return Wheel && Wheel->Open();
}

void UUseStaffBehavior::OnUseReleased(const FItemUseContext& Context) const
{
	if (USpellWheelComponent* Wheel = Context.User ? Context.User->FindComponentByClass<USpellWheelComponent>() : nullptr)
	{
		Wheel->Close(true);
	}
}
