// Test-only classes and helpers for the status effect Automation Specs (item 11: docs/specs/item-11-freeze-fire.md, removed at merge).
// UHT does not accept a UCLASS inside #if WITH_DEV_AUTOMATION_TESTS, so these classes are compiled in every configuration; they are
// NotBlueprintable / NotPlaceable and never used by the game (same approach as ItemUseTestHelpers.h).
//
// - UStatusEffectTestListener: records OnEffectStarted / OnEffectEnded in order (a dynamic delegate can only call a UFUNCTION).
// - UStatusDamageRecorder: records every damage received (amount, instigator controller, causer), OnDeath and OnDestroyed. It is a UObject owned by
//   the test, NOT a member of the victim: it survives the destruction of the victim, so "no more damage after the death" stays observable.
// - ATestStatusVictim: an actor with a health component and a status effect component, optionally destroying itself on death (like a soldier).
// - ATestStatusAttackTarget: attackable and visible to the interaction trace (like ATestAttackTarget) but carrying a status effect component.
// - ATestStatusAIController / ATestStatusSoldier: the Engage move seam of the enemy specs, plus a StopMovement that can report the abort
//   SYNCHRONOUSLY like a real move in progress (AAIController::StopMovement -> OnMoveCompleted(Aborted)).

#pragma once

#include "CoreMinimal.h"
#include "AIController.h"
#include "Components/BoxComponent.h"
#include "Components/SceneComponent.h"
#include "Enemies/Destructible.h"
#include "GameFramework/Actor.h"
#include "GameFramework/DamageType.h"
#include "Health/HealthComponent.h"
#include "StatusEffects/StatusEffectComponent.h"
#include "StatusEffects/StatusEffectDefinition.h"
#include "Tests/EnemyTestActors.h"
#include "UObject/StrongObjectPtr.h"
#include "StatusEffectTestHelpers.generated.h"

namespace StatusEffectTest
{
	struct FDamageRecord
	{
		float Damage = 0.0f;
		TWeakObjectPtr<AController> InstigatedBy;
		TWeakObjectPtr<AActor> Causer;
	};

	struct FEffectEvent
	{
		bool bStarted = false;
		const UStatusEffectDefinition* Effect = nullptr;
	};
}

UCLASS(NotBlueprintable, NotBlueprintType, HideDropdown)
class UStatusEffectTestListener : public UObject
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	UFUNCTION()
	void HandleStarted(const UStatusEffectDefinition* Effect)
	{
		StatusEffectTest::FEffectEvent Event;
		Event.bStarted = true;
		Event.Effect = Effect;
		Events.Add(Event);
	}

	UFUNCTION()
	void HandleEnded(const UStatusEffectDefinition* Effect)
	{
		StatusEffectTest::FEffectEvent Event;
		Event.bStarted = false;
		Event.Effect = Effect;
		Events.Add(Event);
	}

	int32 CountStarted(const UStatusEffectDefinition* Effect) const { return Count(true, Effect); }
	int32 CountEnded(const UStatusEffectDefinition* Effect) const { return Count(false, Effect); }

// -----------PROPERTIES-----------
public:
	// Not UPROPERTY on purpose: owned by the test; the definitions are kept alive by the test.
	TArray<StatusEffectTest::FEffectEvent> Events;

private:
	int32 Count(bool bStarted, const UStatusEffectDefinition* Effect) const
	{
		int32 Result = 0;
		for (const StatusEffectTest::FEffectEvent& Event : Events)
		{
			Result += (Event.bStarted == bStarted && Event.Effect == Effect) ? 1 : 0;
		}
		return Result;
	}
};

UCLASS(NotBlueprintable, NotBlueprintType, HideDropdown)
class UStatusDamageRecorder : public UObject
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	// Signature of AActor::OnTakeAnyDamage.
	UFUNCTION()
	void HandleDamage(AActor* DamagedActor, float Damage, const UDamageType* DamageType, AController* InstigatedBy, AActor* DamageCauser)
	{
		StatusEffectTest::FDamageRecord Record;
		Record.Damage = Damage;
		Record.InstigatedBy = InstigatedBy;
		Record.Causer = DamageCauser;
		Hits.Add(Record);
	}

	UFUNCTION()
	void HandleDeath() { ++DeathCount; }

	UFUNCTION()
	void HandleDestroyed(AActor* DestroyedActor) { ++DestroyedCount; }

	// Number of recorded hits whose amount is Amount.
	int32 CountHitsOf(float Amount) const
	{
		int32 Result = 0;
		for (const StatusEffectTest::FDamageRecord& Record : Hits)
		{
			Result += FMath::IsNearlyEqual(Record.Damage, Amount, 0.001f) ? 1 : 0;
		}
		return Result;
	}

// -----------PROPERTIES-----------
public:
	TArray<StatusEffectTest::FDamageRecord> Hits;
	int32 DeathCount = 0;
	int32 DestroyedCount = 0;
};

UCLASS(NotBlueprintable, NotPlaceable, Transient, HideDropdown)
class ATestStatusVictim : public AActor
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	ATestStatusVictim()
	{
		SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("StatusVictimRoot")));
		Health = CreateDefaultSubobject<UHealthComponent>(TEXT("StatusVictimHealth"));
		Status = CreateDefaultSubobject<UStatusEffectComponent>(TEXT("StatusVictimStatus"));
	}

protected:
	virtual void BeginPlay() override
	{
		Super::BeginPlay();
		Health->OnDeath.AddDynamic(this, &ATestStatusVictim::HandleDeath);
	}

private:
	// Like AEnemySoldier::HandleDeath: the actor destroys itself when its health reaches 0.
	UFUNCTION()
	void HandleDeath()
	{
		if (bDestroyOnDeath)
		{
			Destroy();
		}
	}

// -----------PROPERTIES-----------
public:
	bool bDestroyOnDeath = false;

	UPROPERTY()
	TObjectPtr<UHealthComponent> Health;

	UPROPERTY()
	TObjectPtr<UStatusEffectComponent> Status;
};

// Seen by the interaction trace (PhysicsGrabbable, Interactable object type) and attackable, with a status effect component.
UCLASS(NotBlueprintable, NotPlaceable, Transient, HideDropdown)
class ATestStatusAttackTarget : public AActor, public IDestructible
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	ATestStatusAttackTarget()
	{
		Box = CreateDefaultSubobject<UBoxComponent>(TEXT("StatusTargetBox"));
		Box->SetBoxExtent(FVector(30.0, 30.0, 30.0));
		Box->SetCollisionProfileName(TEXT("PhysicsGrabbable"));
		SetRootComponent(Box);
		Health = CreateDefaultSubobject<UHealthComponent>(TEXT("StatusTargetHealth"));
		Status = CreateDefaultSubobject<UStatusEffectComponent>(TEXT("StatusTargetStatus"));
	}

	virtual UHealthComponent* GetHealthComponent_Implementation() const override { return Health; }

// -----------PROPERTIES-----------
public:
	UPROPERTY()
	TObjectPtr<UBoxComponent> Box;

	UPROPERTY()
	TObjectPtr<UHealthComponent> Health;

	UPROPERTY()
	TObjectPtr<UStatusEffectComponent> Status;
};

// The Engage move seam (records requests, never moves) whose StopMovement reports the abort synchronously when asked: a real
// StopMovement of a move in progress calls OnMoveCompleted(Aborted) BEFORE it returns (CLAUDE.md section 8). The test worlds have no
// NavMesh, so without this override nothing would ever call that callback and the order "flag down, then StopMovement" would be untested.
UCLASS(NotBlueprintable, NotPlaceable)
class ATestStatusAIController : public ATestEnemyAIController
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	virtual void StopMovement() override
	{
		++StopCalls;
		Super::StopMovement();
		if (bReportAbortSynchronously)
		{
			OnMoveCompleted(FAIRequestID::InvalidRequest, FPathFollowingResult(EPathFollowingResult::Aborted, FPathFollowingResultFlags::None));
		}
	}

// -----------PROPERTIES-----------
public:
	int32 StopCalls = 0;
	bool bReportAbortSynchronously = false;
};

UCLASS(NotBlueprintable, NotPlaceable)
class ATestStatusSoldier : public ATestEnemySoldier
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	ATestStatusSoldier()
	{
		AIControllerClass = ATestStatusAIController::StaticClass();
	}
};

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/AutomationCommon.h"

namespace StatusEffectTest
{
	constexpr float TickStep = 0.05f;

	// Advances the test world by Seconds in steps of 0.05 s (a world tick is clamped to 0.4 s, CLAUDE.md section 8).
	inline void TickFor(FTestWorldWrapper& Wrapper, float Seconds)
	{
		const int32 Steps = FMath::Max(1, FMath::CeilToInt32(Seconds / TickStep - 0.001f));
		for (int32 Index = 0; Index < Steps; ++Index)
		{
			Wrapper.TickTestWorld(TickStep);
		}
	}

	// Ticks until Condition() is true, at most MaxSeconds. Returns Condition().
	inline bool TickUntil(FTestWorldWrapper& Wrapper, TFunctionRef<bool()> Condition, float MaxSeconds)
	{
		const int32 MaxSteps = FMath::Max(1, FMath::CeilToInt32(MaxSeconds / TickStep));
		for (int32 Index = 0; Index < MaxSteps; ++Index)
		{
			if (Condition())
			{
				return true;
			}
			Wrapper.TickTestWorld(TickStep);
		}
		return Condition();
	}

	// A transient definition kept alive by Keep. Interval 0 = no tick.
	inline UStatusEffectDefinition* MakeDefinition(TArray<TStrongObjectPtr<UObject>>& Keep, float Duration, float Interval, float TickDamage,
		bool bBlocksMovement, bool bBlocksAttacks)
	{
		UStatusEffectDefinition* Definition = NewObject<UStatusEffectDefinition>(GetTransientPackage());
		Definition->Duration = Duration;
		Definition->TickInterval = Interval;
		Definition->TickDamage = TickDamage;
		Definition->bBlocksMovement = bBlocksMovement;
		Definition->bBlocksAttacks = bBlocksAttacks;
		Keep.Add(TStrongObjectPtr<UObject>(Definition));
		return Definition;
	}
}

#endif // WITH_DEV_AUTOMATION_TESTS
