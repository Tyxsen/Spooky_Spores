// Fill out your copyright notice in the Description page of Project Settings.


#include "Health/HealthComponent.h"

// Sets default values for this component's properties
UHealthComponent::UHealthComponent()
{
	PrimaryComponentTick.bCanEverTick = false;

	// ...
}

// Called when the game starts
void UHealthComponent::BeginPlay()
{
	Super::BeginPlay();

	CurrentHealth = MaxHealth;
	GetOwner()->OnTakeAnyDamage.AddDynamic(this, &UHealthComponent::HandleTakeAnyDamage);	
}

void UHealthComponent::HandleTakeAnyDamage(AActor* DamagedActor, float Damage, const UDamageType* DamageType,
	AController* InstigatedBy, AActor* DamageCauser)
{
	if (bIsDead) return;

	CurrentHealth = FMath::Clamp(CurrentHealth - Damage, 0.0f, MaxHealth);
	OnHealthChanged.Broadcast(CurrentHealth, MaxHealth);

	if (CurrentHealth <= 0.0f)
	{
		bIsDead = true;
		OnDeath.Broadcast();
	}
}

bool UHealthComponent::IsDead() const
{
	return bIsDead;
}

float UHealthComponent::GetHealthPercent() const
{
	return CurrentHealth / MaxHealth;
}

float UHealthComponent::Heal(float Amount)
{
	if (bIsDead || Amount <= 0.0f) return 0.0f;

	const float Applied = FMath::Min(Amount, MaxHealth - CurrentHealth);
	if (Applied <= 0.0f) return 0.0f;

	CurrentHealth += Applied;
	OnHealthChanged.Broadcast(CurrentHealth, MaxHealth);
	return Applied;
}

void UHealthComponent::SetHealthPercent(float Ratio)
{
	CurrentHealth = FMath::Clamp(Ratio, 0.0f, 1.0f) * MaxHealth;
	OnHealthChanged.Broadcast(CurrentHealth, MaxHealth);
}
