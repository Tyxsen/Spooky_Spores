// Copyright Epic Games, Inc. All Rights Reserved.

#include "Items/UsePlaceServantBehavior.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "Interaction/InteractionComponent.h"
#include "Inventory/HotbarSubsystem.h"
#include "Servants/Servant.h"
#include "Spooky_Spores.h"

bool UUsePlaceServantBehavior::TryUse(const FItemUseContext& Context) const
{
	return PlaceServant(Context, ServantClass);
}

bool UUsePlaceServantBehavior::PlaceServant(const FItemUseContext& Context, TSubclassOf<AServant> InServantClass)
{
	if (!Context.User || !Context.Interaction || !Context.Hotbar) return false;

	if (!InServantClass)
	{
		UE_LOG(LogSpooky_Spores, Warning, TEXT("No ServantClass set on the Necrospore use, cannot place a servant"));
		return false;
	}

	// 1. Find a valid ground point first, so aiming at the sky or a wall never costs a Necrospore
	FVector PlacementPoint;
	if (!Context.Interaction->GetPlacementPoint(PlacementPoint)) return false;

	// 2. The Necrospore comes out of the active slot
	if (!Context.Hotbar->TrySpendActiveItem(EResourceType::Necrospore, 1)) return false;

	// 3. A Character's origin is the centre of its capsule: raise it by the half height so its feet touch the ground
	const ACharacter* ServantDefaults = InServantClass->GetDefaultObject<ACharacter>();
	const float HalfHeight = ServantDefaults->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	const FVector SpawnLocation = PlacementPoint + FVector(0.0f, 0.0f, HalfHeight);

	// Yaw only, facing the player
	const FRotator SpawnRotation(0.0f, (Context.User->GetActorLocation() - PlacementPoint).Rotation().Yaw, 0.0f);

	// Always spawn (moved out of overlaps if possible), so a spent Necrospore never needs to be refunded
	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;

	if (!Context.User->GetWorld()->SpawnActor<AServant>(InServantClass, SpawnLocation, SpawnRotation, SpawnParams))
	{
		// Only reachable on a programming error (e.g. world being torn down): the Necrospore is lost, make it visible
		UE_LOG(LogSpooky_Spores, Error, TEXT("Failed to spawn a servant after spending a Necrospore"));
	}
	return true;
}
