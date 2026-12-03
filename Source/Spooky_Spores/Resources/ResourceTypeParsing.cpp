// Fill out your copyright notice in the Description page of Project Settings.


#include "Resources/ResourceTypeParsing.h"

#include "UObject/Class.h"

bool ResourceTypeParsing::TryParse(const FString& Name, EResourceType& Out)
{
	const UEnum* TypeEnum = StaticEnum<EResourceType>();
	const int64 Value = TypeEnum->GetValueByNameString(Name);

	// IsValidEnumValue also accepts the generated _MAX entry: it is cut off by the upper bound
	if (Value == INDEX_NONE || Value < 0 || Value >= TypeEnum->GetMaxEnumValue() || !TypeEnum->IsValidEnumValue(Value))
	{
		return false;
	}

	Out = static_cast<EResourceType>(Value);
	return true;
}
