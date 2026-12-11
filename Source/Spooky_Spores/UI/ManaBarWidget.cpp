// Fill out your copyright notice in the Description page of Project Settings.


#include "UI/ManaBarWidget.h"

#include "Components/ProgressBar.h"
#include "GameFramework/Pawn.h"
#include "Spells/ManaComponent.h"

void UManaBarWidget::InitializeForPlayer_Implementation(APlayerController*, APawn* Pawn)
{
	UnbindFromMana();

	Mana = Pawn ? Pawn->FindComponentByClass<UManaComponent>() : nullptr;
	BindToMana();

	// No mana component (null pawn included): the bar reads 0
	const UManaComponent* CurrentMana = Mana.Get();
	ApplyRatio(CurrentMana ? CurrentMana->GetManaRatio() : 0.0f);
}

void UManaBarWidget::NativeConstruct()
{
	Super::NativeConstruct();

	// First construction usually happens before InitializeForPlayer: nothing to rebind yet
	if (const UManaComponent* CurrentMana = Mana.Get())
	{
		BindToMana();
		ApplyRatio(CurrentMana->GetManaRatio());
	}
}

void UManaBarWidget::NativeDestruct()
{
	UnbindFromMana();

	Super::NativeDestruct();
}

void UManaBarWidget::ApplyRatio(float Ratio)
{
	if (ManaBar)
	{
		ManaBar->SetPercent(Ratio);
	}
}

void UManaBarWidget::HandleManaChanged(float NewMana, float NewMaxMana)
{
	ApplyRatio(NewMana / NewMaxMana);
}

void UManaBarWidget::BindToMana()
{
	if (UManaComponent* CurrentMana = Mana.Get())
	{
		CurrentMana->OnManaChanged.AddUniqueDynamic(this, &UManaBarWidget::HandleManaChanged);
	}
}

void UManaBarWidget::UnbindFromMana()
{
	if (UManaComponent* CurrentMana = Mana.Get())
	{
		CurrentMana->OnManaChanged.RemoveDynamic(this, &UManaBarWidget::HandleManaChanged);
	}
}
