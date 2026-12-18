// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "ManaComponent.generated.h"

// Broadcast only when the mana value really changes (spend, regeneration, SetManaRatio, initial fill).
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnManaChanged, float, NewMana, float, NewMaxMana);

UCLASS( ClassGroup=(Custom), meta=(BlueprintSpawnableComponent) )
class SPOOKY_SPORES_API UManaComponent : public UActorComponent
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:	
	// Sets default values for this component's properties
	UManaComponent();

	// Called every frame
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	UFUNCTION(BlueprintCallable, Category = "Mana")
	bool TrySpendMana(float Cost);

	UFUNCTION(BlueprintPure, Category = "Mana")
	float GetManaRatio() const;

	UFUNCTION(BlueprintPure, Category = "Mana")
	float GetMana() const;

	UFUNCTION(BlueprintPure, Category = "Mana")
	float GetMaxMana() const;

	UFUNCTION(BlueprintPure, Category = "Mana")
	bool CanAfford(float Cost) const;

	// Restores a saved mana ratio (clamped to [0,1]). C++ only (save system).
	void SetManaRatio(float Ratio);

protected:
	// Called when the game starts
	virtual void BeginPlay() override;

private:
	// Sets CurrentMana (already clamped by the caller) and broadcasts OnManaChanged only if the value changed.
	void SetCurrentMana(float NewMana);

// -----------PROPERTIES-----------
public:
	UPROPERTY(BlueprintAssignable, Category = "Mana")
	FOnManaChanged OnManaChanged;

private:
	UPROPERTY(EditAnywhere, Category = "Mana")
	float MaxMana = 100.0f;

	UPROPERTY(EditAnywhere, Category = "Mana")
	float RegenRate = 5.0f; // mana per second - 20 seconds for a complete refill

	UPROPERTY(VisibleInstanceOnly, Category = "Mana")
	float CurrentMana = 0.0f;
};
