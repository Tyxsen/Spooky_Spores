// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"

class FJsonObject;

/**
 * One section of a save file: a bag of named values that one participant writes and reads back.
 * Writers (Set...) never fail. Readers (TryGet...) are the trust boundary of a loaded file: they return false and leave
 * the output untouched if the key is missing, has the wrong JSON type, is not finite, is out of range or too long.
 * Numbers are stored as JSON doubles: int32 and float are exact, int64 is not supported.
 * Copies share the same underlying data (the section is a handle).
 */
struct SPOOKY_SPORES_API FSaveSection
{
// -----------FUNCTIONS-----------
public:
	// Creates an empty section.
	FSaveSection();

	// Wraps an existing JSON object (null creates an empty one). Used by the save subsystem.
	explicit FSaveSection(const TSharedPtr<FJsonObject>& InJson);

	void SetInt(FName Key, int32 Value);
	void SetFloat(FName Key, float Value);
	void SetBool(FName Key, bool bValue);
	void SetString(FName Key, const FString& Value);
	void SetVector(FName Key, const FVector& Value);

	// Appends a new empty entry to the list stored under Key (created on first call) and returns it for writing.
	FSaveSection AddArrayEntry(FName Key);

	// True if Key exists, whatever its type. Lets a reader tell "absent" from "invalid".
	bool HasField(FName Key) const;

	bool TryGetInt(FName Key, int32& Out, int32 Min, int32 Max) const;
	bool TryGetFloat(FName Key, float& Out, float Min, float Max) const;
	bool TryGetBool(FName Key, bool& Out) const;
	bool TryGetString(FName Key, FString& Out) const;
	bool TryGetVector(FName Key, FVector& Out) const;

	// Fails if Key is not a list of objects or has more than MaxCount entries. Out is replaced on success only.
	bool TryGetArray(FName Key, TArray<FSaveSection>& Out, int32 MaxCount) const;

	const TSharedPtr<FJsonObject>& GetJson() const { return Json; }

	// True if SetFloat or SetVector received a NaN or infinite value (on this section or on any entry added from it).
	// JSON cannot hold such a value: the save system refuses to write the file.
	bool HasNonFiniteValue() const { return *bHasNonFiniteValue; }

private:
	// Entries added with AddArrayEntry share the non-finite flag of their parent.
	FSaveSection(const TSharedPtr<FJsonObject>& InJson, const TSharedRef<bool>& InNonFiniteFlag);

// -----------PROPERTIES-----------
private:
	TSharedPtr<FJsonObject> Json;

	// Shared by every copy and every entry of this section.
	TSharedRef<bool> bHasNonFiniteValue;
};
