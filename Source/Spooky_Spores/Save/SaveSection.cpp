// Fill out your copyright notice in the Description page of Project Settings.


#include "Save/SaveSection.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"

namespace
{
	// Reads Key as a finite JSON number. Strings that look like numbers are refused on purpose.
	bool ReadFiniteNumber(const FJsonObject& Object, FName Key, double& OutNumber)
	{
		const TSharedPtr<FJsonValue> Value = Object.TryGetField(Key.ToString());
		if (!Value.IsValid() || Value->Type != EJson::Number)
		{
			return false;
		}

		const double Number = Value->AsNumber();
		if (!FMath::IsFinite(Number))
		{
			return false;
		}

		OutNumber = Number;
		return true;
	}
}

FSaveSection::FSaveSection()
	: Json(MakeShared<FJsonObject>())
	, bHasNonFiniteValue(MakeShared<bool>(false))
{
}

FSaveSection::FSaveSection(const TSharedPtr<FJsonObject>& InJson, const TSharedRef<bool>& InNonFiniteFlag)
	: Json(InJson)
	, bHasNonFiniteValue(InNonFiniteFlag)
{
}

FSaveSection::FSaveSection(const TSharedPtr<FJsonObject>& InJson)
	: Json(InJson)
	, bHasNonFiniteValue(MakeShared<bool>(false))
{
	if (!Json.IsValid())
	{
		Json = MakeShared<FJsonObject>();
	}
}

void FSaveSection::SetInt(FName Key, int32 Value)
{
	Json->SetNumberField(Key.ToString(), static_cast<double>(Value));
}

void FSaveSection::SetFloat(FName Key, float Value)
{
	if (!FMath::IsFinite(Value))
	{
		*bHasNonFiniteValue = true;
	}
	Json->SetNumberField(Key.ToString(), static_cast<double>(Value));
}

void FSaveSection::SetBool(FName Key, bool bValue)
{
	Json->SetBoolField(Key.ToString(), bValue);
}

void FSaveSection::SetString(FName Key, const FString& Value)
{
	Json->SetStringField(Key.ToString(), Value);
}

void FSaveSection::SetVector(FName Key, const FVector& Value)
{
	if (!FMath::IsFinite(Value.X) || !FMath::IsFinite(Value.Y) || !FMath::IsFinite(Value.Z))
	{
		*bHasNonFiniteValue = true;
	}
	TArray<TSharedPtr<FJsonValue>> Components;
	Components.Add(MakeShared<FJsonValueNumber>(Value.X));
	Components.Add(MakeShared<FJsonValueNumber>(Value.Y));
	Components.Add(MakeShared<FJsonValueNumber>(Value.Z));
	Json->SetArrayField(Key.ToString(), Components);
}

FSaveSection FSaveSection::AddArrayEntry(FName Key)
{
	// FJsonValueArray only hands out a const array: rebuild it with the new entry (entries are shared, not deep-copied)
	TArray<TSharedPtr<FJsonValue>> Entries;
	const TArray<TSharedPtr<FJsonValue>>* ExistingEntries = nullptr;
	if (Json->TryGetArrayField(Key.ToString(), ExistingEntries) && ExistingEntries)
	{
		Entries = *ExistingEntries;
	}

	const TSharedRef<FJsonObject> NewEntry = MakeShared<FJsonObject>();
	Entries.Add(MakeShared<FJsonValueObject>(NewEntry));
	Json->SetArrayField(Key.ToString(), Entries);
	return FSaveSection(NewEntry, bHasNonFiniteValue);
}

bool FSaveSection::HasField(FName Key) const
{
	return Json->TryGetField(Key.ToString()).IsValid();
}

bool FSaveSection::TryGetInt(FName Key, int32& Out, int32 Min, int32 Max) const
{
	double Number = 0.0;
	if (!ReadFiniteNumber(*Json, Key, Number))
	{
		return false;
	}

	// Whole numbers only; the range is checked on the double so nothing overflows before the test
	if (FMath::FloorToDouble(Number) != Number || Number < static_cast<double>(Min) || Number > static_cast<double>(Max))
	{
		return false;
	}

	Out = static_cast<int32>(Number);
	return true;
}

bool FSaveSection::TryGetFloat(FName Key, float& Out, float Min, float Max) const
{
	double Number = 0.0;
	if (!ReadFiniteNumber(*Json, Key, Number))
	{
		return false;
	}

	if (Number < static_cast<double>(Min) || Number > static_cast<double>(Max))
	{
		return false;
	}

	// A finite double beyond FLT_MAX becomes infinity as a float: refused, Out untouched
	const float Narrowed = static_cast<float>(Number);
	if (!FMath::IsFinite(Narrowed))
	{
		return false;
	}

	Out = Narrowed;
	return true;
}

bool FSaveSection::TryGetBool(FName Key, bool& Out) const
{
	const TSharedPtr<FJsonValue> Value = Json->TryGetField(Key.ToString());
	if (!Value.IsValid() || Value->Type != EJson::Boolean)
	{
		return false;
	}

	Out = Value->AsBool();
	return true;
}

bool FSaveSection::TryGetString(FName Key, FString& Out) const
{
	const TSharedPtr<FJsonValue> Value = Json->TryGetField(Key.ToString());
	if (!Value.IsValid() || Value->Type != EJson::String)
	{
		return false;
	}

	Out = Value->AsString();
	return true;
}

bool FSaveSection::TryGetVector(FName Key, FVector& Out) const
{
	const TSharedPtr<FJsonValue> Value = Json->TryGetField(Key.ToString());
	if (!Value.IsValid() || Value->Type != EJson::Array)
	{
		return false;
	}

	const TArray<TSharedPtr<FJsonValue>>& Components = Value->AsArray();
	if (Components.Num() != 3)
	{
		return false;
	}

	double Numbers[3] = { 0.0, 0.0, 0.0 };
	for (int32 Index = 0; Index < 3; ++Index)
	{
		const TSharedPtr<FJsonValue>& Component = Components[Index];
		if (!Component.IsValid() || Component->Type != EJson::Number || !FMath::IsFinite(Component->AsNumber()))
		{
			return false;
		}
		Numbers[Index] = Component->AsNumber();
	}

	Out = FVector(Numbers[0], Numbers[1], Numbers[2]);
	return true;
}

bool FSaveSection::TryGetArray(FName Key, TArray<FSaveSection>& Out, int32 MaxCount) const
{
	const TSharedPtr<FJsonValue> Value = Json->TryGetField(Key.ToString());
	if (!Value.IsValid() || Value->Type != EJson::Array)
	{
		return false;
	}

	const TArray<TSharedPtr<FJsonValue>>& Items = Value->AsArray();
	if (Items.Num() > MaxCount)
	{
		return false;
	}

	// Built aside: a bad entry in the middle must leave Out untouched
	TArray<FSaveSection> Result;
	Result.Reserve(Items.Num());
	for (const TSharedPtr<FJsonValue>& Item : Items)
	{
		if (!Item.IsValid() || Item->Type != EJson::Object || !Item->AsObject().IsValid())
		{
			return false;
		}
		Result.Emplace(Item->AsObject());
	}

	Out = MoveTemp(Result);
	return true;
}
