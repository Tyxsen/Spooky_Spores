// Copyright Epic Games, Inc. All Rights Reserved.

#include "Items/UseOpenScreenBehavior.h"
#include "Core/Controller/Spooky_SporesPlayerController.h"
#include "GameFramework/Pawn.h"
#include "UI/InventoryScreenWidget.h"

bool UUseOpenScreenBehavior::TryUse(const FItemUseContext& Context) const
{
	if (!Context.User) return false;

	ASpooky_SporesPlayerController* Controller = Cast<ASpooky_SporesPlayerController>(Context.User->GetController());
	return Controller && Controller->OpenInventoryOnTab(EInventoryTab::Inventory);
}
