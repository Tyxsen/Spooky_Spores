// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "EngineDefines.h"
#include "Save/SaveSection.h"
#include "UObject/Class.h"

// Trust-boundary helpers shared by the save participants of the game (the save core in Save/ stays agnostic of game types).
// A loaded file is untrusted: every reader returns false and leaves Out untouched for a value this game cannot have written.
namespace SaveValidation
{
	// Longest string accepted for a name read from a file
	constexpr int32 MaxSavedStringLength = 256;

	// Largest rotation angle, in degrees, accepted from a file
	constexpr double MaxSavedAngle = 3600.0;

	// A position: three finite components, each within the world bounds (|c| <= HALF_WORLD_MAX).
	inline bool TryGetLocation(const FSaveSection& Section, FName Key, FVector& Out)
	{
		FVector Read = FVector::ZeroVector;
		if (!Section.TryGetVector(Key, Read)
			|| FMath::Abs(Read.X) > HALF_WORLD_MAX || FMath::Abs(Read.Y) > HALF_WORLD_MAX || FMath::Abs(Read.Z) > HALF_WORLD_MAX)
		{
			return false;
		}

		Out = Read;
		return true;
	}

	// A rotation stored as a vector (Pitch, Yaw, Roll): finite, each |angle| <= 3600 degrees.
	inline bool TryGetRotation(const FSaveSection& Section, FName Key, FRotator& Out)
	{
		FVector Read = FVector::ZeroVector;
		if (!Section.TryGetVector(Key, Read)
			|| FMath::Abs(Read.X) > MaxSavedAngle || FMath::Abs(Read.Y) > MaxSavedAngle || FMath::Abs(Read.Z) > MaxSavedAngle)
		{
			return false;
		}

		Out = FRotator(Read.X, Read.Y, Read.Z);
		return true;
	}

	// A rotation is written as a vector (Pitch, Yaw, Roll), like the one of the dynamic actor envelope.
	inline void SetRotation(FSaveSection& Section, FName Key, const FRotator& Value)
	{
		Section.SetVector(Key, FVector(Value.Pitch, Value.Yaw, Value.Roll));
	}

	// Turns an enum entry name read from untrusted data into a value. False for an unknown name, a name that is too long,
	// or the generated "_MAX" entry.
	template<typename EnumType>
	bool TryParseEnum(const FString& Name, EnumType& Out)
	{
		const UEnum* Enum = StaticEnum<EnumType>();
		if (!Enum || Name.Len() > MaxSavedStringLength)
		{
			return false;
		}

		const int64 Value = Enum->GetValueByNameString(Name);

		// IsValidEnumValue also accepts the generated _MAX entry: it is cut off by the upper bound
		if (Value == INDEX_NONE || Value < 0 || Value >= Enum->GetMaxEnumValue() || !Enum->IsValidEnumValue(Value))
		{
			return false;
		}

		Out = static_cast<EnumType>(Value);
		return true;
	}

	template<typename EnumType>
	FString EnumToString(EnumType Value)
	{
		return StaticEnum<EnumType>()->GetNameStringByValue(static_cast<int64>(Value));
	}
}
