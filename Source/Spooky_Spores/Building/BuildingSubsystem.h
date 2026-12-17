// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Resources/ResourceTypes.h"
#include "BuildingSubsystem.generated.h"

class ABuilding;
class AResourceDrop;
class UBuildingCatalog;
class UTexture2D;
struct FBuildGrid;
struct FHitResult;

// Why a building cannot be placed. NotEnoughResources is only returned by TryPlace (CanPlace checks the place, not the stock).
UENUM(BlueprintType)
enum class EBuildRefusal : uint8
{
	None,
	OutOfZone,
	OnLockedPath,
	Occupied,
	BlockedByActor,
	NotEnoughResources,
	// Added last: the values above are used by Blueprints. The ground under the footprint is too uneven (MaxGroundHeightDelta).
	TooSteep
};

// One resource of a cost: what is needed and what the player owns (hotbar + inventory).
USTRUCT(BlueprintType)
struct FCostLine
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Building")
	EResourceType Type = EResourceType::Seed;

	UPROPERTY(BlueprintReadOnly, Category = "Building")
	int32 Required = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Building")
	int32 Owned = 0;
};

// What the construction bar shows for one catalog entry.
USTRUCT(BlueprintType)
struct FBuildingSlotView
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Building")
	FName Id = NAME_None;

	UPROPERTY(BlueprintReadOnly, Category = "Building")
	FText Name;

	UPROPERTY(BlueprintReadOnly, Category = "Building")
	TObjectPtr<UTexture2D> Icon = nullptr;

	// Only the resources the building costs. A missing one has Owned < Required.
	UPROPERTY(BlueprintReadOnly, Category = "Building")
	TArray<FCostLine> Costs;

	// False if any cost line is short. The slot stays selectable: only the placement is refused.
	UPROPERTY(BlueprintReadOnly, Category = "Building")
	bool bAffordable = false;
};

// What the repair tooltip shows for one building.
USTRUCT(BlueprintType)
struct FRepairView
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Building")
	FText Name;

	// Health ratio in [0, 1] (same unit as UHealthComponent::GetHealthPercent): 0.4 = 40 %.
	UPROPERTY(BlueprintReadOnly, Category = "Building")
	float HealthPercent = 1.0f;

	// Nothing to repair (the repair cost is empty).
	UPROPERTY(BlueprintReadOnly, Category = "Building")
	bool bIntact = true;

	// The repair cost lines (empty when intact).
	UPROPERTY(BlueprintReadOnly, Category = "Building")
	TArray<FCostLine> Costs;

	UPROPERTY(BlueprintReadOnly, Category = "Building")
	bool bAffordable = true;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnBuildingsChanged);

/**
 * Rules of the construction: where a building may stand (grid of the base zone), what it costs (spent from the player's hotbar
 * and inventory in one atomic step), demolition, relocation and repair. It knows the buildings only through ABuilding, which
 * registers itself: the occupied cells are deduced from the registered buildings, nothing is saved here.
 * Configured with the catalog by whoever drives the placement (Configure).
 */
UCLASS(BlueprintType)
class SPOOKY_SPORES_API UBuildingSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	// Gives the catalog (nullptr is accepted: nothing can be built). RefundDropClass is what a demolition drops at the
	// player's feet when the refund does not fit in the stock; without it, the part that does not fit is lost (Warning).
	void Configure(const UBuildingCatalog* InCatalog, TSubclassOf<AResourceDrop> InRefundDropClass = nullptr);

	// Checks the place only: OutOfZone (a cell centre is outside the base zone, or no zone / unknown id), OnLockedPath (a cell
	// centre is closer than PathLockHalfWidth, 2D, to an enemy path), Occupied (a registered building covers a cell, Ignored
	// excepted), BlockedByActor (a pawn overlaps the footprint), TooSteep (tested last: the ground under the footprint corners
	// spreads over more than MaxGroundHeightDelta; no ground found = not refused). None if the place is valid. The cost is not checked here.
	// Pose: centre of the footprint, its yaw gives the quarter turns (relative to the zone). Its Z only centres the ground search.
	UFUNCTION(BlueprintPure, Category = "Building")
	EBuildRefusal CanPlace(FName Id, FTransform Pose, ABuilding* Ignored = nullptr) const;

	// Builds Id at Pose (snapped to the grid) if the place is valid (CanPlace) and the player owns the whole cost: spends it
	// (barre + inventory, all or nothing) and spawns the building. Nullptr otherwise, with OutRefusal set (None only for an
	// unknown id or a catalog entry without class: Warning). OutRefusal is None on success.
	ABuilding* TryPlace(FName Id, FTransform Pose, EBuildRefusal& OutRefusal);

	// Moves Building to Pose (snapped) for free, keeping health and bTouched. False if the place is invalid (CanPlace ignoring Building itself).
	bool TryRelocate(ABuilding* Building, FTransform Pose);

	// Destroys Building. Refunds the whole cost if it was never touched (TryAddPlayerResource, the part that does not fit drops at the
	// player's feet); nothing if it was touched. False for nullptr or a preview.
	bool TryDemolish(ABuilding* Building);

	// What is missing of Cost in the player's stock, per type (absent type = nothing missing).
	TMap<EResourceType, int32> GetMissing(const TMap<EResourceType, int32>& Cost) const;

	// One view per catalog entry, in catalog order.
	TArray<FBuildingSlotView> GetBarViews() const;

	// Per type ceil(Cost x (1 - health ratio)) (tolerance 1e-4 before the rounding), types at 0 omitted. Empty for an intact building,
	// a preview, a building without health, or an id missing from the catalog.
	TMap<EResourceType, int32> RepairCost(const ABuilding* Building) const;

	// Spends RepairCost (hotbar + inventory, all or nothing) and restores full health (bTouched is unchanged). False, nothing spent,
	// if the building is intact or the stock is too low.
	bool TryRepair(ABuilding* Building);

	FRepairView GetRepairView(const ABuilding* Building) const;

	// Called by ABuilding::BeginPlay / EndPlay only (real buildings, never a preview).
	void RegisterBuilding(ABuilding* Building);
	void UnregisterBuilding(ABuilding* Building);

	// Grid of the base zone (also used by the placement preview to snap to the same cells). False if there is no valid zone or no catalog.
	bool MakeGrid(FBuildGrid& OutGrid) const;

	// Visibility line trace that ignores every ABuilding and every APawn on its way (retried after each one, 8 times at most).
	// False if nothing else is hit. The one trace of the ground: the placement preview and the rules both use it.
	bool TraceGround(const FVector& From, const FVector& To, FHitResult& OutHit) const;

	// Ground under the 4 corners of the footprint of entry Id centred on Pose (vertical traces, +- GroundTraceHalfRange around Pose's Z).
	// OutMaxHeight = highest ground found, OutHeightSpread = highest - lowest. A corner without ground is ignored; false, outputs untouched,
	// if no corner found any (or no grid, unknown id).
	bool GetGroundUnderFootprint(FName Id, const FTransform& Pose, double& OutMaxHeight, double& OutHeightSpread) const;

private:
	// Pose with its Z set to the highest ground under the footprint (unchanged if there is none).
	FTransform SeatOnGround(FName Id, const FTransform& Pose) const;

	int32 GetOwned(EResourceType Type) const;

	// Cost lines of Cost (amounts > 0 only) with what the player owns.
	TArray<FCostLine> MakeCostLines(const TMap<EResourceType, int32>& Cost) const;

	// Checks that the whole cost is owned, then spends it type by type. False, nothing spent, if it is not.
	bool TrySpendCost(const TMap<EResourceType, int32>& Cost);

	// Cells covered by a registered building (1x1 if its id is not in the catalog).
	void GetBuildingCells(const ABuilding* Building, const FBuildGrid& Grid, TArray<FIntPoint>& OutCells) const;

	void RefundCost(const TMap<EResourceType, int32>& Cost);

// -----------PROPERTIES-----------
public:
	UPROPERTY(BlueprintAssignable, Category = "Building")
	FOnBuildingsChanged OnBuildingsChanged;

private:
	UPROPERTY()
	TObjectPtr<const UBuildingCatalog> Catalog = nullptr;

	UPROPERTY()
	TSubclassOf<AResourceDrop> RefundDropClass = nullptr;

	// The real buildings of the world (their cells are the occupied ones).
	TArray<TWeakObjectPtr<ABuilding>> RegisteredBuildings;

	// Ids already warned about for an empty footprint (CanPlace runs every frame of the preview: one Warning per id).
	mutable TSet<FName> WarnedEmptyFootprintIds;
};
