// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "HealthComponent.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnHealthChanged, float, NewHealth, float, MaxHealth);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnDeath);

UCLASS( ClassGroup=(Custom), meta=(BlueprintSpawnableComponent) )
class SPOOKY_SPORES_API UHealthComponent : public UActorComponent
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:	
	// Sets default values for this component's properties
	UHealthComponent();

	UFUNCTION(BlueprintPure, Category = "Health")
	bool IsDead() const;

	UFUNCTION(BlueprintPure, Category = "Health")
	float GetHealthPercent() const;

	// Restores a saved health ratio (clamped to [0,1]) and broadcasts OnHealthChanged. Never broadcasts OnDeath and does not touch
	// bIsDead: a restored 0 is a plain value, dying stays the job of damage. C++ only (save system).
	void SetHealthPercent(float Ratio);

	// Adds Amount (capped by the maximum) and returns what was really added: 0 if full, dead or Amount <= 0.
	// Broadcasts OnHealthChanged only if the health changes.
	float Heal(float Amount);

protected:
	// Called when the game starts
	virtual void BeginPlay() override;

private:
	UFUNCTION()
	void HandleTakeAnyDamage(AActor* DamagedActor, float Damage, const UDamageType* DamageType,
		AController* InstigatedBy, AActor* DamageCauser);

// -----------PROPERTIES-----------
public:
	UPROPERTY(BlueprintAssignable)
	FOnHealthChanged OnHealthChanged;

	UPROPERTY(BlueprintAssignable)
	FOnDeath OnDeath;

private:
	UPROPERTY(EditAnywhere, Category = "Health")
	float MaxHealth = 100.0f;

	UPROPERTY(VisibleInstanceOnly, Category = "Health")
	float CurrentHealth = 0.0f; // set to MaxHealth in BeginPlay

	bool bIsDead = false;
};
