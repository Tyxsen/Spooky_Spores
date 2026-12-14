// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "Resources/ResourceTypes.h"
#include "EnemySoldier.generated.h"

class UHealthComponent;
class AEnemyPathSpline;
class UStatusEffectComponent;

UCLASS()
class SPOOKY_SPORES_API AEnemySoldier : public ACharacter
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	AEnemySoldier();

	void Attack(AActor* Target);

	UFUNCTION(BlueprintPure, Category = "Combat")
	float GetAttackRange() const;

	UFUNCTION(BlueprintPure, Category = "Combat")
	float GetAttackInterval() const;

	// True once the health component is dead (the actor may still exist until HandleDeath destroys it).
	UFUNCTION(BlueprintPure, Category = "Combat")
	bool IsDead() const;

	UFUNCTION(BlueprintPure, Category = "Movement")
	AEnemyPathSpline* GetPathSplineActor() const;

	// C++ only. Must be called before FinishSpawning on a deferred spawn: OnPossess reads it.
	void SetPathSplineActor(AEnemyPathSpline* NewPathSplineActor);

	// TEMPORARY debug helper: kills the soldier through the regular damage path (health -> OnDeath -> drops).
	// To remove once the player has a real way to kill soldiers.
	UFUNCTION(BlueprintCallable, CallInEditor, Category = "Debug")
	void DebugKill();

protected:
	// Register in / unregister from the UEnemyRegistrySubsystem
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	UFUNCTION()
	void HandleDeath();

// -----------PROPERTIES-----------
private:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Combat", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UHealthComponent> HealthComponent;

	// Freeze, burn... Read by the AI controller (blocked movement / attacks) and fed by the spells.
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Combat", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UStatusEffectComponent> StatusEffectComponent;

	UPROPERTY(EditAnywhere, Category = "Combat")
	float AttackDamage = 10.0f;

	UPROPERTY(EditAnywhere, Category = "Combat")
	float AttackRange = 100.0f;

	UPROPERTY(EditAnywhere, Category = "Combat")
	float AttackInterval = 1.5f;

	UPROPERTY(EditAnywhere, Category = "Loot")
	TArray<FResourceDropEntry> Drops;

	UPROPERTY(EditAnywhere, Category = "Loot")
	float DropSpawnRadius = 30.0f;

	UPROPERTY(EditInstanceOnly, Category = "Movement")
	TObjectPtr<AEnemyPathSpline> PathSplineActor;
};
