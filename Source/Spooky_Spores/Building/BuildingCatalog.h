// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Resources/ResourceTypes.h"
#include "BuildingCatalog.generated.h"

class ABuilding;
class UTexture2D;

// One building the player can construct. A new building = a new entry, no code.
USTRUCT(BlueprintType)
struct SPOOKY_SPORES_API FBuildingEntry
{
	GENERATED_BODY()

	// Stable id, also written in the save file: never rename an existing one.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Building")
	FName Id = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Building")
	FText DisplayName;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Building")
	TObjectPtr<UTexture2D> Icon = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Building")
	TSubclassOf<ABuilding> BuildingClass = nullptr;

	// Resources spent to build it (and refunded by a demolition when it was never damaged). Repair costs a share of it.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Building")
	TMap<EResourceType, int32> Cost;

	// Size in grid cells (X by Y) before any rotation. Each side is at least 1.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Building", meta = (ClampMin = "1"))
	FIntPoint FootprintCells = FIntPoint(1, 1);
};

/**
 * What the player can build, and the grid settings. Read-only data: the subsystem and the UI only read it, they know no building.
 */
UCLASS(BlueprintType)
class SPOOKY_SPORES_API UBuildingCatalog : public UDataAsset
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	// The entry of this id, nullptr if there is none.
	const FBuildingEntry* FindEntry(FName Id) const;

	const TArray<FBuildingEntry>& GetEntries() const { return Entries; }

	float GetCellSize() const { return CellSize; }
	float GetPathLockHalfWidth() const { return PathLockHalfWidth; }
	float GetOverlapHalfHeight() const { return OverlapHalfHeight; }
	float GetMaxGroundHeightDelta() const { return MaxGroundHeightDelta; }
	float GetGroundTraceHalfRange() const { return GroundTraceHalfRange; }

// -----------PROPERTIES-----------
protected:
	UPROPERTY(EditAnywhere, Category = "Building")
	TArray<FBuildingEntry> Entries;

	// Side of a grid cell, in uu.
	UPROPERTY(EditAnywhere, Category = "Building|Grid", meta = (ClampMin = "1.0", Units = "cm"))
	float CellSize = 100.0f;

	// A cell whose centre is closer than this (2D) to an enemy path is locked. Provisional value.
	UPROPERTY(EditAnywhere, Category = "Building|Grid", meta = (ClampMin = "0.0", Units = "cm"))
	float PathLockHalfWidth = 300.0f;

	// Half-height of the box that looks for pawns on a footprint, in uu.
	UPROPERTY(EditAnywhere, Category = "Building|Grid", meta = (ClampMin = "1.0", Units = "cm"))
	float OverlapHalfHeight = 100.0f;

	// Largest gap allowed between the highest and the lowest ground under the 4 corners of a footprint, in uu. Above it the place is
	// refused (TooSteep). Provisional value.
	UPROPERTY(EditAnywhere, Category = "Building|Grid", meta = (ClampMin = "0.0", Units = "cm"))
	float MaxGroundHeightDelta = 40.0f;

	// The ground under a corner is searched this far above and below the height of the pose, in uu.
	UPROPERTY(EditAnywhere, Category = "Building|Grid", meta = (ClampMin = "1.0", Units = "cm"))
	float GroundTraceHalfRange = 500.0f;
};
