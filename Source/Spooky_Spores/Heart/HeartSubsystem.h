// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "HeartSubsystem.generated.h"

class AHeart;

// Broadcast once per world, when the registered Heart is destroyed.
DECLARE_MULTICAST_DELEGATE(FOnHeartDestroyed);

/**
 * One-entry registry of the Heart, and the single announcer of the defeat (the only way to lose).
 * The first registered Heart wins, a second one is ignored with a warning. The subsystem lives and dies with the world:
 * a new level starts not defeated.
 */
UCLASS(BlueprintType)
class SPOOKY_SPORES_API UHeartSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	// True once the registered Heart has been destroyed. Never set back in this world.
	UFUNCTION(BlueprintPure, Category = "Heart")
	bool IsDefeated() const { return bDefeated; }

	// The registered Heart, nullptr when none is registered.
	UFUNCTION(BlueprintPure, Category = "Heart")
	AHeart* GetHeart() const;

	// Called by AHeart::BeginPlay / EndPlay only.
	void RegisterHeart(AHeart* Heart);
	void UnregisterHeart(AHeart* Heart);

	// Called by AHeart only, when its health reaches 0. Broadcasts OnHeartDestroyed once per world, and only for the registered Heart.
	void NotifyHeartDestroyed(AHeart* Heart);

// -----------PROPERTIES-----------
public:
	FOnHeartDestroyed OnHeartDestroyed;

private:
	TWeakObjectPtr<AHeart> RegisteredHeart;

	bool bDefeated = false;
};
