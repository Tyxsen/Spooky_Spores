// Fill out your copyright notice in the Description page of Project Settings.


#include "Spells/ManaComponent.h"

// Sets default values for this component's properties
UManaComponent::UManaComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
}

// Called when the game starts
void UManaComponent::BeginPlay()
{
	Super::BeginPlay();

	SetCurrentMana(MaxMana);
}

// Called every frame
void UManaComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	SetCurrentMana(FMath::Clamp(CurrentMana + RegenRate * DeltaTime, 0.f, MaxMana));
}

bool UManaComponent::TrySpendMana(float Cost)
{
	if (CurrentMana < Cost) return false;
	
	SetCurrentMana(CurrentMana - Cost);
	return true;
}

float UManaComponent::GetManaRatio() const
{
	return CurrentMana / MaxMana;
}

void UManaComponent::SetManaRatio(float Ratio)
{
	SetCurrentMana(FMath::Clamp(Ratio, 0.0f, 1.0f) * MaxMana);
}

float UManaComponent::GetMana() const
{
	return CurrentMana;
}

float UManaComponent::GetMaxMana() const
{
	return MaxMana;
}

bool UManaComponent::CanAfford(float Cost) const
{
	return CurrentMana >= Cost;
}

void UManaComponent::SetCurrentMana(float NewMana)
{
	if (NewMana == CurrentMana) return;

	CurrentMana = NewMana;
	OnManaChanged.Broadcast(CurrentMana, MaxMana);
}

