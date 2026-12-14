// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"

class UWorld;

// TEMPORARY debug helper (to remove before any Release, see docs/DETTE_TECHNIQUE.md): a timed sphere that shows where a spell hit.
namespace SpellDebug
{
	// Draws a sphere that lasts Duration seconds (never persistent: no accumulation per tick).
	// Gated by the console variable Spooky.SpellDebug (1 by default, 0 = nothing). Returns true if something was drawn.
	SPOOKY_SPORES_API bool DrawMarker(const UWorld* World, const FVector& Center, float Radius, const FLinearColor& Color, float Duration);
}
