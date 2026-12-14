// Fill out your copyright notice in the Description page of Project Settings.

#include "Spells/SpellDebug.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"

namespace
{
	TAutoConsoleVariable<int32> SpellDebugCVarEnabled(
		TEXT("Spooky.SpellDebug"),
		1,
		TEXT("Draws a sphere where a spell hits (temporary test marker). 1 = on, 0 = off."),
		ECVF_Default);
}

bool SpellDebug::DrawMarker(const UWorld* World, const FVector& Center, float Radius, const FLinearColor& Color, float Duration)
{
	if (!World || SpellDebugCVarEnabled.GetValueOnGameThread() == 0) return false;

	DrawDebugSphere(World, Center, Radius, 12, Color.ToFColor(true), false, Duration);
	return true;
}
