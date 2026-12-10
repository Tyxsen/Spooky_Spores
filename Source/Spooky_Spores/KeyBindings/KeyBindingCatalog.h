// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "InputCoreTypes.h"
#include "KeyBindingCatalog.generated.h"

class UInputAction;
class UInputMappingContext;

// Ids of the rows that the code itself knows (the QWERTY layout). The catalog must use them for the four move rows.
namespace KeyBindingRowIds
{
	inline const FName MoveForward(TEXT("MoveForward"));
	inline const FName MoveBackward(TEXT("MoveBackward"));
	inline const FName MoveLeft(TEXT("MoveLeft"));
	inline const FName MoveRight(TEXT("MoveRight"));
}

// One mapping of an input mapping context that a row drives: found in the IMC by (Action, DefaultKey).
USTRUCT(BlueprintType)
struct SPOOKY_SPORES_API FKeyBindingTarget
{
	GENERATED_BODY()

// -----------PROPERTIES-----------
public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "KeyBindings")
	TObjectPtr<UInputMappingContext> IMC = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "KeyBindings")
	TObjectPtr<UInputAction> Action = nullptr;

	// The key of this mapping in the IMC asset (never changed by the system, it is how the mapping is found)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "KeyBindings")
	FKey DefaultKey = EKeys::Invalid;

	// Two targets of different rows only conflict inside the same group (e.g. Exploration, Inventory)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "KeyBindings")
	FName ConflictGroup = NAME_None;
};

// One line of the Controls tab. The key of the row is the key of its Targets.
USTRUCT(BlueprintType)
struct SPOOKY_SPORES_API FKeyBindingRow
{
	GENERATED_BODY()

// -----------PROPERTIES-----------
public:
	// Unique key of the row (also the key in the save file)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "KeyBindings")
	FName Id = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "KeyBindings")
	FText DisplayName;

	// Group title shown in the menu (e.g. Exploration, Inventory)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "KeyBindings")
	FText Section;

	// Mouse buttons (see the whitelist of the subsystem) may be captured for this row
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "KeyBindings")
	bool bAllowMouse = false;

	// Mappings that all take the key of the row. The default key of the row is the one of the first target.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "KeyBindings")
	TArray<FKeyBindingTarget> Targets;

	// Mappings that keep their own default key while the row is at its default, and become inert (Invalid) otherwise
	// (e.g. the AZERTY key that duplicates a number key of the hotbar)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "KeyBindings")
	TArray<FKeyBindingTarget> LinkedTargets;
};

// The remappable rows, in display order. Filled in the DA_KeyBindingCatalog asset.
UCLASS(BlueprintType)
class SPOOKY_SPORES_API UKeyBindingCatalog : public UDataAsset
{
	GENERATED_BODY()

// -----------PROPERTIES-----------
public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "KeyBindings")
	TArray<FKeyBindingRow> Rows;
};

// SameIMC: both actions fire together, saving is refused. Masked: different IMCs of the same group, only one action works.
UENUM(BlueprintType)
enum class EKeyConflictKind : uint8
{
	SameIMC = 0,
	Masked
};

USTRUCT(BlueprintType)
struct SPOOKY_SPORES_API FKeyBindingConflict
{
	GENERATED_BODY()

// -----------PROPERTIES-----------
public:
	UPROPERTY(BlueprintReadOnly, Category = "KeyBindings")
	FName OtherRowId = NAME_None;

	UPROPERTY(BlueprintReadOnly, Category = "KeyBindings")
	EKeyConflictKind Kind = EKeyConflictKind::SameIMC;
};
