// Fill out your copyright notice in the Description page of Project Settings.


#include "Input/InputContextStack.h"

#include "Input/InputContextDefinition.h"
#include "InputMappingContext.h"
#include "Spooky_Spores.h"

bool UInputContextStack::PushContext(UInputContextDefinition* Context)
{
	if (!Context)
	{
		UE_LOG(LogSpooky_Spores, Warning, TEXT("'%s' refuses to push a null input context"), *GetNameSafe(this));
		return false;
	}

	if (IsActive(Context))
	{
		UE_LOG(LogSpooky_Spores, Warning, TEXT("'%s' refuses to push '%s': already on the stack"), *GetNameSafe(this), *GetNameSafe(Context));
		return false;
	}

	TArray<FActiveInputMapping> Before;
	GetActiveMappings(Before);

	Contexts.Add(Context);

	NotifyIfChanged(Before);
	return true;
}

bool UInputContextStack::PopContext(UInputContextDefinition* Context)
{
	int32 Index = INDEX_NONE;
	for (int32 i = 0; i < Contexts.Num(); ++i)
	{
		if (Contexts[i] == Context)
		{
			Index = i;
			break;
		}
	}
	if (Index == INDEX_NONE) return false;

	TArray<FActiveInputMapping> Before;
	GetActiveMappings(Before);

	Contexts.RemoveAt(Index);

	NotifyIfChanged(Before);
	return true;
}

bool UInputContextStack::IsActive(const UInputContextDefinition* Context) const
{
	for (const TObjectPtr<UInputContextDefinition>& Stacked : Contexts)
	{
		if (Stacked == Context) return true;
	}
	return false;
}

const UInputContextDefinition* UInputContextStack::GetTop() const
{
	return Contexts.Num() > 0 ? Contexts.Last().Get() : nullptr;
}

int32 UInputContextStack::GetDepth() const
{
	return Contexts.Num();
}

bool UInputContextStack::HasExclusiveScreen() const
{
	for (const TObjectPtr<UInputContextDefinition>& Stacked : Contexts)
	{
		if (Stacked && Stacked->bExclusiveScreen) return true;
	}
	return false;
}

void UInputContextStack::GetActiveMappings(TArray<FActiveInputMapping>& OutMappings) const
{
	OutMappings.Reset();

	for (int32 i = Contexts.Num() - 1; i >= 0; --i)
	{
		const UInputContextDefinition* Stacked = Contexts[i];
		if (!Stacked) continue;

		for (const TObjectPtr<UInputMappingContext>& IMC : Stacked->Mappings)
		{
			if (!IMC) continue;

			FActiveInputMapping Mapping;
			Mapping.IMC = IMC;
			Mapping.Priority = Stacked->Priority;
			OutMappings.AddUnique(Mapping);
		}

		if (Stacked->bBlocksLowerContexts) break;
	}
}

void UInputContextStack::NotifyIfChanged(const TArray<FActiveInputMapping>& Before)
{
	TArray<FActiveInputMapping> After;
	GetActiveMappings(After);

	TArray<FActiveInputMapping> Removed;
	for (const FActiveInputMapping& Mapping : Before)
	{
		if (!After.Contains(Mapping))
		{
			Removed.Add(Mapping);
		}
	}

	TArray<FActiveInputMapping> Added;
	for (const FActiveInputMapping& Mapping : After)
	{
		if (!Before.Contains(Mapping))
		{
			Added.Add(Mapping);
		}
	}

	if (Removed.Num() > 0 || Added.Num() > 0)
	{
		OnActiveMappingsChanged.Broadcast(Removed, Added);
	}
}
