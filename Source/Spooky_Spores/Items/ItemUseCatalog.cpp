// Copyright Epic Games, Inc. All Rights Reserved.

#include "Items/ItemUseCatalog.h"
#include "Items/ItemUseBehavior.h"

const UItemUseBehavior* UItemUseCatalog::FindBehavior(EResourceType Type) const
{
	const TSubclassOf<UItemUseBehavior>* BehaviorClass = Behaviors.Find(Type);
	return (BehaviorClass && *BehaviorClass) ? GetDefault<UItemUseBehavior>(*BehaviorClass) : nullptr;
}

const UItemUseBehavior* UItemUseCatalog::FindRemoteBehavior() const
{
	return RemoteUse ? GetDefault<UItemUseBehavior>(RemoteUse) : nullptr;
}
