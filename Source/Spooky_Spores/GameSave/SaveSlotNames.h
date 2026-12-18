// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"

// Names of the save slots of the game. The save core (Save/) is agnostic: it accepts any valid slot name, the game decides which exist.
// Auto is written by the wave autosave and only loaded by the player; Manual1..3 are the slots the player creates, overwrites and deletes.
namespace SaveSlotNames
{
	inline const FName Auto(TEXT("Auto"));
	inline const FName Manual1(TEXT("Manual1"));
	inline const FName Manual2(TEXT("Manual2"));
	inline const FName Manual3(TEXT("Manual3"));

	// Every slot of the game in display order: Auto first, then the manual ones.
	inline TArray<FName> GetAllInOrder()
	{
		return { Auto, Manual1, Manual2, Manual3 };
	}
}
