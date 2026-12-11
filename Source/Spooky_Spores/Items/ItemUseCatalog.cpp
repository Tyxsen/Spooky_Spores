// Copyright Epic Games, Inc. All Rights Reserved.

#include "Items/ItemUseCatalog.h"
#include "Inventory/HotbarSubsystem.h"
#include "Items/ItemUseBehavior.h"

const UItemUseBehavior* UItemUseCatalog::FindBehavior(EResourceType Type) const
{
	const TSubclassOf<UItemUseBehavior>* BehaviorClass = Behaviors.Find(Type);
	return (BehaviorClass && *BehaviorClass) ? GetDefault<UItemUseBehavior>(*BehaviorClass) : nullptr;
}

const UItemUseBehavior* UItemUseCatalog::FindBehaviorFor(const FHotbarSlot& Slot) const
{
	switch (Slot.Kind)
	{
	case EHotbarItemKind::Resource:
		return FindBehavior(Slot.Type);
	case EHotbarItemKind::Remote:
		return RemoteUse ? GetDefault<UItemUseBehavior>(RemoteUse) : nullptr;
	case EHotbarItemKind::Staff:
		return StaffUse ? GetDefault<UItemUseBehavior>(StaffUse) : nullptr;
	default:
		return nullptr;
	}
}
