// Test-only classes for the blindness Automation Specs (item 12: docs/specs/item-12-spell-light.md, removed at merge).
// UHT does not accept a UCLASS inside #if WITH_DEV_AUTOMATION_TESTS, so these classes are compiled in every configuration; they are
// NotBlueprintable / NotPlaceable and never used by the game (same approach as StatusEffectTestHelpers.h).
//
// - ATestBlindAIController: the Engage move seam of the enemy specs (no NavMesh in a test world) plus the test seam of the spec,
//   RollAttackMiss (protected virtual): it records every roll (the MissChance received and the world time) and can force the outcome.
// - ATestBlindSoldier: a test soldier wired to that controller.

#pragma once

#include "CoreMinimal.h"
#include "Engine/World.h"
#include "Tests/EnemyTestActors.h"
#include "BlindnessTestHelpers.generated.h"

namespace BlindnessTest
{
	enum class ERollMode : uint8
	{
		Real,      // the production roll (FRand < MissChance)
		ForceMiss, // every roll answers "miss"
		ForceHit   // every roll answers "hit"
	};
}

UCLASS(NotBlueprintable, NotPlaceable)
class ATestBlindAIController : public ATestEnemyAIController
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
protected:
	virtual bool RollAttackMiss(float MissChance) const override
	{
		RollArguments.Add(MissChance);
		RollTimes.Add(GetWorld() != nullptr ? GetWorld()->GetTimeSeconds() : 0.0);
		switch (Mode)
		{
		case BlindnessTest::ERollMode::ForceMiss: return true;
		case BlindnessTest::ERollMode::ForceHit: return false;
		default: return Super::RollAttackMiss(MissChance);
		}
	}

// -----------PROPERTIES-----------
public:
	// Not UPROPERTY on purpose: owned by the test.
	BlindnessTest::ERollMode Mode = BlindnessTest::ERollMode::Real;
	mutable TArray<float> RollArguments;
	mutable TArray<double> RollTimes;
};

UCLASS(NotBlueprintable, NotPlaceable)
class ATestBlindSoldier : public ATestEnemySoldier
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	ATestBlindSoldier()
	{
		AIControllerClass = ATestBlindAIController::StaticClass();
	}
};
