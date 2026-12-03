// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Resources/ResourceTypes.h"

namespace ResourceTypeParsing
{
	// Turns an enum entry name ("Wheat") read from untrusted data into a resource type.
	// False, and Out untouched, for an unknown name or the generated "EResourceType_MAX" entry (and anything past it).
	SPOOKY_SPORES_API bool TryParse(const FString& Name, EResourceType& Out);
}
