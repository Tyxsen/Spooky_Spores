// Fill out your copyright notice in the Description page of Project Settings.


#include "Heart/HeartSubsystem.h"

#include "Heart/Heart.h"
#include "Spooky_Spores.h"

AHeart* UHeartSubsystem::GetHeart() const
{
	return RegisteredHeart.Get();
}

void UHeartSubsystem::RegisterHeart(AHeart* Heart)
{
	if (!Heart) return;

	AHeart* Current = RegisteredHeart.Get();
	if (Current == Heart) return;

	if (Current)
	{
		// Deterministic: the first Heart stays, the second is ignored. Warning, not Error (an Error fails the Automation Specs).
		UE_LOG(LogSpooky_Spores, Warning, TEXT("Several Hearts in one world: keeping %s, ignoring %s."), *Current->GetName(), *Heart->GetName());
		return;
	}

	RegisteredHeart = Heart;
}

void UHeartSubsystem::UnregisterHeart(AHeart* Heart)
{
	// Only the registered instance can unregister itself (an ignored second Heart must not clear the first)
	if (Heart && RegisteredHeart.Get() == Heart)
	{
		RegisteredHeart.Reset();
	}
}

void UHeartSubsystem::NotifyHeartDestroyed(AHeart* Heart)
{
	if (bDefeated || !Heart || RegisteredHeart.Get() != Heart) return;

	bDefeated = true;
	OnHeartDestroyed.Broadcast();
}
