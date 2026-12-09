// Shared helpers of the input context Automation Specs (see documentation-technique.md, section 15, "Contextes d'input").
// Header only, no UCLASS: definitions and mapping contexts are plain transient objects kept alive by a TStrongObjectPtr list.

#pragma once

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "InputMappingContext.h"
#include "Input/InputContextDefinition.h"
#include "Input/InputContextStack.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace InputContextTest
{
	// Owns the objects a test creates (definitions and mapping contexts), so a GC cannot reap them mid-test.
	struct FKeeper
	{
		TArray<TStrongObjectPtr<UObject>> Objects;

		UInputMappingContext* MakeImc()
		{
			UInputMappingContext* Imc = NewObject<UInputMappingContext>(GetTransientPackage(), NAME_None, RF_Transient);
			Objects.Add(TStrongObjectPtr<UObject>(Imc));
			return Imc;
		}

		// Mappings = NumMappings fresh IMCs (0 = a context without IMC).
		UInputContextDefinition* MakeDef(int32 Priority, bool bBlocks, bool bExclusive, int32 NumMappings)
		{
			UInputContextDefinition* Def = NewObject<UInputContextDefinition>(GetTransientPackage(), NAME_None, RF_Transient);
			Def->Priority = Priority;
			Def->bBlocksLowerContexts = bBlocks;
			Def->bExclusiveScreen = bExclusive;
			for (int32 Index = 0; Index < NumMappings; ++Index)
			{
				Def->Mappings.Add(MakeImc());
			}
			Objects.Add(TStrongObjectPtr<UObject>(Def));
			return Def;
		}

		void Reset()
		{
			Objects.Reset();
		}
	};

	// The (IMC, priority) pair the stack must report for the Index-th mapping of a definition.
	inline FActiveInputMapping Map(const UInputContextDefinition* Def, int32 Index = 0)
	{
		FActiveInputMapping Mapping;
		Mapping.IMC = Def->Mappings[Index];
		Mapping.Priority = Def->Priority;
		return Mapping;
	}

	inline FString Describe(const TArray<FActiveInputMapping>& Values)
	{
		FString Result = TEXT("[");
		for (const FActiveInputMapping& Value : Values)
		{
			Result += FString::Printf(TEXT(" (%s p%d)"), Value.IMC != nullptr ? *Value.IMC->GetName() : TEXT("null"), Value.Priority);
		}
		return Result + TEXT(" ]");
	}

	// Order-free comparison: the spec guarantees the content of Removed / Added, not their internal order.
	inline bool SameSet(const TArray<FActiveInputMapping>& Actual, const TArray<FActiveInputMapping>& Expected)
	{
		if (Actual.Num() != Expected.Num())
		{
			return false;
		}
		for (const FActiveInputMapping& Item : Expected)
		{
			if (!Actual.Contains(Item))
			{
				return false;
			}
		}
		return true;
	}

	inline void ExpectSameSet(FAutomationTestBase& Test, const FString& What, const TArray<FActiveInputMapping>& Actual, const TArray<FActiveInputMapping>& Expected)
	{
		Test.TestTrue(FString::Printf(TEXT("%s: expected %s, got %s"), *What, *Describe(Expected), *Describe(Actual)), SameSet(Actual, Expected));
	}

	// Records every OnActiveMappingsChanged broadcast of a stack. Unbinds itself when destroyed.
	struct FChangeRecorder
	{
		TArray<TArray<FActiveInputMapping>> Removed;
		TArray<TArray<FActiveInputMapping>> Added;

		void Bind(UInputContextStack* InStack)
		{
			Stack = InStack;
			Handle = InStack->OnActiveMappingsChanged.AddLambda(
				[this](const TArray<FActiveInputMapping>& InRemoved, const TArray<FActiveInputMapping>& InAdded)
				{
					Removed.Add(InRemoved);
					Added.Add(InAdded);
				});
		}

		int32 Num() const { return Removed.Num(); }

		~FChangeRecorder()
		{
			if (Stack.IsValid())
			{
				Stack->OnActiveMappingsChanged.Remove(Handle);
			}
		}

	private:
		TWeakObjectPtr<UInputContextStack> Stack;
		FDelegateHandle Handle;
	};
}

#endif // WITH_DEV_AUTOMATION_TESTS
