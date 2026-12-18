// Fill out your copyright notice in the Description page of Project Settings.


#include "Building/BuildingSubsystem.h"

#include "Base/BaseZone.h"
#include "Base/BaseZoneSubsystem.h"
#include "Building/BuildGrid.h"
#include "Building/Building.h"
#include "Building/BuildingCatalog.h"
#include "Components/BoxComponent.h"
#include "Components/SceneComponent.h"
#include "Components/SplineComponent.h"
#include "Enemies/Destructible.h"
#include "Enemies/EnemyPathSpline.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "Health/HealthComponent.h"
#include "Inventory/HotbarSubsystem.h"
#include "Kismet/GameplayStatics.h"
#include "Resources/ResourceDrop.h"
#include "Spooky_Spores.h"

namespace
{
	// Absorbs the float noise of Cost x (1 - ratio) before the rounding up (0.1 x 10 must not cost 2).
	constexpr double BuildingRepairRoundingTolerance = 1e-4;

	// Most buildings or pawns that a ground trace skips before giving up.
	constexpr int32 BuildingGroundTraceMaxAttempts = 8;
}

void UBuildingSubsystem::Configure(const UBuildingCatalog* InCatalog, TSubclassOf<AResourceDrop> InRefundDropClass)
{
	Catalog = InCatalog;
	RefundDropClass = InRefundDropClass;
}

bool UBuildingSubsystem::MakeGrid(FBuildGrid& OutGrid) const
{
	const UWorld* World = GetWorld();
	if (!Catalog || !World) return false;

	const UBaseZoneSubsystem* ZoneSubsystem = World->GetSubsystem<UBaseZoneSubsystem>();
	const ABaseZone* Zone = ZoneSubsystem ? ZoneSubsystem->GetBaseZone() : nullptr;
	if (!Zone || !Zone->IsZoneValid()) return false;

	OutGrid = FBuildGrid(Zone->GetZoneBox()->GetComponentTransform(), Zone->GetZoneExtent(), Catalog->GetCellSize());
	return true;
}

bool UBuildingSubsystem::TraceGround(const FVector& From, const FVector& To, FHitResult& OutHit) const
{
	const UWorld* World = GetWorld();
	if (!World) return false;

	FCollisionQueryParams QueryParams;
	for (int32 Attempt = 0; Attempt < BuildingGroundTraceMaxAttempts; ++Attempt)
	{
		if (!World->LineTraceSingleByChannel(OutHit, From, To, ECC_Visibility, QueryParams)) return false;

		const AActor* HitActor = OutHit.GetActor();
		if (!Cast<ABuilding>(HitActor) && !Cast<APawn>(HitActor)) return true;

		// A building or a pawn is not the ground: trace again without it
		QueryParams.AddIgnoredActor(HitActor);
	}
	return false;
}

bool UBuildingSubsystem::GetGroundUnderFootprint(FName Id, const FTransform& Pose, double& OutMaxHeight, double& OutHeightSpread) const
{
	const FBuildingEntry* Entry = Catalog ? Catalog->FindEntry(Id) : nullptr;
	const UWorld* World = GetWorld();
	FBuildGrid Grid;
	if (!Entry || !World || !MakeGrid(Grid)) return false;

	// MakeGrid succeeded: the zone exists. The footprint is axis aligned with the zone, so its corners follow the zone rotation.
	const ABaseZone* Zone = World->GetSubsystem<UBaseZoneSubsystem>()->GetBaseZone();
	const FQuat ZoneRotation = Zone->GetZoneBox()->GetComponentQuat();
	const FIntPoint Size = FBuildGrid::RotateFootprint(Entry->FootprintCells, Grid.GetQuarterTurns(Pose.GetRotation()));
	const double HalfX = Size.X * Catalog->GetCellSize() * 0.5;
	const double HalfY = Size.Y * Catalog->GetCellSize() * 0.5;

	const FVector Center = Pose.GetLocation();
	const double HalfRange = Catalog->GetGroundTraceHalfRange();

	bool bFoundGround = false;
	double Highest = 0.0;
	double Lowest = 0.0;
	for (const double SignX : { -1.0, 1.0 })
	{
		for (const double SignY : { -1.0, 1.0 })
		{
			const FVector Corner = Center + ZoneRotation.RotateVector(FVector(SignX * HalfX, SignY * HalfY, 0.0));
			FHitResult Hit;
			if (!TraceGround(FVector(Corner.X, Corner.Y, Center.Z + HalfRange), FVector(Corner.X, Corner.Y, Center.Z - HalfRange), Hit)) continue;

			const double Height = Hit.ImpactPoint.Z;
			Highest = bFoundGround ? FMath::Max(Highest, Height) : Height;
			Lowest = bFoundGround ? FMath::Min(Lowest, Height) : Height;
			bFoundGround = true;
		}
	}

	if (!bFoundGround) return false;

	OutMaxHeight = Highest;
	OutHeightSpread = Highest - Lowest;
	return true;
}

FTransform UBuildingSubsystem::SeatOnGround(FName Id, const FTransform& Pose) const
{
	double MaxHeight = 0.0;
	double Spread = 0.0;
	FTransform Seated = Pose;
	if (GetGroundUnderFootprint(Id, Pose, MaxHeight, Spread))
	{
		FVector Location = Pose.GetLocation();
		Location.Z = MaxHeight;
		Seated.SetLocation(Location);
	}
	return Seated;
}

void UBuildingSubsystem::GetBuildingCells(const ABuilding* Building, const FBuildGrid& Grid, TArray<FIntPoint>& OutCells) const
{
	const FBuildingEntry* Entry = Catalog ? Catalog->FindEntry(Building->GetBuildingId()) : nullptr;
	Grid.GetFootprintCells(Entry ? Entry->FootprintCells : FIntPoint(1, 1), Building->GetActorTransform(), OutCells);
}

EBuildRefusal UBuildingSubsystem::CanPlace(FName Id, FTransform Pose, ABuilding* Ignored) const
{
	const FBuildingEntry* Entry = Catalog ? Catalog->FindEntry(Id) : nullptr;
	if (!Entry)
	{
		UE_LOG(LogSpooky_Spores, Warning, TEXT("BuildingSubsystem: no catalog entry for building '%s'."), *Id.ToString());
		return EBuildRefusal::OutOfZone;
	}

	FBuildGrid Grid;
	UWorld* World = GetWorld();
	if (!World || !MakeGrid(Grid)) return EBuildRefusal::OutOfZone;

	const ABaseZone* Zone = World->GetSubsystem<UBaseZoneSubsystem>()->GetBaseZone();

	TArray<FIntPoint> Cells;
	Grid.GetFootprintCells(Entry->FootprintCells, Pose, Cells);
	// An empty footprint comes from a bad catalog entry (side < 1): nothing can stand there
	if (Cells.IsEmpty())
	{
		if (!WarnedEmptyFootprintIds.Contains(Id))
		{
			WarnedEmptyFootprintIds.Add(Id);
			UE_LOG(LogSpooky_Spores, Warning, TEXT("BuildingSubsystem: building '%s' has an empty footprint (FootprintCells must be at least 1 x 1)."), *Id.ToString());
		}
		return EBuildRefusal::OutOfZone;
	}

	// Cell centres at the height of the pose (the zone test may take the height into account)
	TArray<FVector> Centers;
	Centers.Reserve(Cells.Num());
	for (const FIntPoint& Cell : Cells)
	{
		FVector Center = Grid.CellToWorld(Cell);
		Center.Z = Pose.GetLocation().Z;
		Centers.Add(Center);
	}

	for (const FVector& Center : Centers)
	{
		if (!Zone->IsPointInZone(Center)) return EBuildRefusal::OutOfZone;
	}

	// Locked cells = union of every enemy path, so the order of the iteration does not matter
	const double HalfWidth = Catalog->GetPathLockHalfWidth();
	for (TActorIterator<AEnemyPathSpline> It(World); It; ++It)
	{
		const USplineComponent* Spline = It->GetSplineComponent();
		if (!Spline || Spline->GetNumberOfSplinePoints() == 0) continue;

		for (const FVector& Center : Centers)
		{
			const FVector Closest = Spline->FindLocationClosestToWorldLocation(Center, ESplineCoordinateSpace::World);
			if (FVector::Dist2D(Center, Closest) < HalfWidth) return EBuildRefusal::OnLockedPath;
		}
	}

	TSet<FIntPoint> OccupiedCells;
	TArray<FIntPoint> OtherCells;
	for (const TWeakObjectPtr<ABuilding>& Registered : RegisteredBuildings)
	{
		const ABuilding* Other = Registered.Get();
		if (!Other || Other == Ignored) continue;

		GetBuildingCells(Other, Grid, OtherCells);
		OccupiedCells.Append(OtherCells);
	}
	for (const FIntPoint& Cell : Cells)
	{
		if (OccupiedCells.Contains(Cell)) return EBuildRefusal::Occupied;
	}

	// Pawns (player, servants) on the footprint: a box over the whole footprint, aligned with the zone grid
	const FIntPoint Size = FBuildGrid::RotateFootprint(Entry->FootprintCells, Grid.GetQuarterTurns(Pose.GetRotation()));
	const double CellSize = Catalog->GetCellSize();
	const FVector BoxCenter = (Centers[0] + Centers.Last()) * 0.5;
	const FVector BoxHalfExtent(Size.X * CellSize * 0.5, Size.Y * CellSize * 0.5, Catalog->GetOverlapHalfHeight());

	FCollisionQueryParams QueryParams;
	if (Ignored)
	{
		QueryParams.AddIgnoredActor(Ignored);
	}
	if (World->OverlapAnyTestByObjectType(BoxCenter, Zone->GetZoneBox()->GetComponentQuat(),
		FCollisionObjectQueryParams(ECC_Pawn), FCollisionShape::MakeBox(BoxHalfExtent), QueryParams))
	{
		return EBuildRefusal::BlockedByActor;
	}

	// Last: every other refusal is more useful to the player. The spread is measured again from the pose's XY, whatever its Z.
	double MaxGroundHeight = 0.0;
	double GroundHeightSpread = 0.0;
	if (GetGroundUnderFootprint(Id, Pose, MaxGroundHeight, GroundHeightSpread) && GroundHeightSpread > Catalog->GetMaxGroundHeightDelta())
	{
		return EBuildRefusal::TooSteep;
	}

	return EBuildRefusal::None;
}

ABuilding* UBuildingSubsystem::TryPlace(FName Id, FTransform Pose, EBuildRefusal& OutRefusal)
{
	OutRefusal = EBuildRefusal::None;

	const FBuildingEntry* Entry = Catalog ? Catalog->FindEntry(Id) : nullptr;
	if (!Entry)
	{
		UE_LOG(LogSpooky_Spores, Warning, TEXT("BuildingSubsystem: no catalog entry for building '%s'."), *Id.ToString());
		return nullptr;
	}

	// Snapped and seated on the highest ground under the footprint (the caller's Z only centres the search) BEFORE the check,
	// so that the place is judged where the building will stand. Without a grid the pose stays as is: CanPlace refuses it.
	UWorld* World = GetWorld();
	FBuildGrid Grid;
	const bool bHasGrid = World && MakeGrid(Grid);
	const FTransform SnappedPose = bHasGrid
		? SeatOnGround(Id, Grid.SnapPose(Entry->FootprintCells, Grid.GetQuarterTurns(Pose.GetRotation()), Pose.GetLocation()))
		: Pose;

	OutRefusal = CanPlace(Id, SnappedPose);
	if (OutRefusal != EBuildRefusal::None) return nullptr;

	if (!GetMissing(Entry->Cost).IsEmpty())
	{
		OutRefusal = EBuildRefusal::NotEnoughResources;
		return nullptr;
	}

	if (!bHasGrid || !Entry->BuildingClass)
	{
		UE_LOG(LogSpooky_Spores, Warning, TEXT("BuildingSubsystem: cannot spawn building '%s' (no zone, or no class in its catalog entry)."), *Id.ToString());
		return nullptr;
	}

	// Deferred spawn: the id is set before BeginPlay, which registers the building. The cost is spent only once the spawn succeeded.
	ABuilding* Building = World->SpawnActorDeferred<ABuilding>(Entry->BuildingClass, SnappedPose, nullptr, nullptr,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!Building) return nullptr;

	Building->InitializeBuilding(Id);
	TrySpendCost(Entry->Cost);
	Building->FinishSpawning(SnappedPose);
	return Building;
}

bool UBuildingSubsystem::TryRelocate(ABuilding* Building, FTransform Pose)
{
	FBuildGrid Grid;
	if (!IsValid(Building) || Building->IsPreview() || !MakeGrid(Grid)) return false;

	const FBuildingEntry* Entry = Catalog->FindEntry(Building->GetBuildingId());
	const FIntPoint Footprint = Entry ? Entry->FootprintCells : FIntPoint(1, 1);
	const FTransform SnappedPose = SeatOnGround(Building->GetBuildingId(),
		Grid.SnapPose(Footprint, Grid.GetQuarterTurns(Pose.GetRotation()), Pose.GetLocation()));

	if (CanPlace(Building->GetBuildingId(), SnappedPose, Building) != EBuildRefusal::None) return false;

	// Same composition as the engine applies at spawn (TryPlace): the root component's archetype offset (read on the class default
	// object, e.g. a wall mesh raised by 100) is composed with the pose. Setting the raw pose would sink the building by that offset.
	const USceneComponent* DefaultRoot = Building->GetClass()->GetDefaultObject<ABuilding>()->GetRootComponent();
	const FTransform ActorPose = DefaultRoot ? FTransform(DefaultRoot->GetRelativeRotation(), DefaultRoot->GetRelativeLocation()) * SnappedPose : SnappedPose;
	Building->SetActorLocationAndRotation(ActorPose.GetLocation(), ActorPose.GetRotation());
	OnBuildingsChanged.Broadcast();
	return true;
}

void UBuildingSubsystem::RefundCost(const TMap<EResourceType, int32>& Cost)
{
	UWorld* World = GetWorld();
	UHotbarSubsystem* Hotbar = World ? World->GetSubsystem<UHotbarSubsystem>() : nullptr;
	const APawn* Player = UGameplayStatics::GetPlayerPawn(World, 0);

	for (const TPair<EResourceType, int32>& Line : Cost)
	{
		// TryAddPlayerResource is all or nothing: take the biggest amount that fits, the rest falls at the player's feet
		int32 Remaining = Line.Value;
		for (int32 Amount = Line.Value; Amount > 0 && Hotbar; --Amount)
		{
			if (Hotbar->TryAddPlayerResource(Line.Key, Amount))
			{
				Remaining -= Amount;
				break;
			}
		}

		if (Remaining <= 0) continue;

		if (!RefundDropClass || !Player)
		{
			UE_LOG(LogSpooky_Spores, Warning, TEXT("BuildingSubsystem: %d of a demolition refund lost (full stock, and no drop class or no player)."), Remaining);
			continue;
		}
		AResourceDrop::SpawnDropAt(World, RefundDropClass, Line.Key, Remaining, Player->GetActorLocation(), FVector::ZeroVector);
	}
}

bool UBuildingSubsystem::TryDemolish(ABuilding* Building)
{
	if (!IsValid(Building) || Building->IsPreview()) return false;

	if (!Building->IsTouched())
	{
		const FBuildingEntry* Entry = Catalog ? Catalog->FindEntry(Building->GetBuildingId()) : nullptr;
		if (Entry)
		{
			RefundCost(Entry->Cost);
		}
		else
		{
			UE_LOG(LogSpooky_Spores, Warning, TEXT("BuildingSubsystem: building '%s' is not in the catalog, nothing refunded."), *Building->GetBuildingId().ToString());
		}
	}

	Building->Destroy();
	return true;
}

int32 UBuildingSubsystem::GetOwned(EResourceType Type) const
{
	const UWorld* World = GetWorld();
	const UHotbarSubsystem* Hotbar = World ? World->GetSubsystem<UHotbarSubsystem>() : nullptr;
	return Hotbar ? Hotbar->GetPlayerResourceCount(Type) : 0;
}

TMap<EResourceType, int32> UBuildingSubsystem::GetMissing(const TMap<EResourceType, int32>& Cost) const
{
	TMap<EResourceType, int32> Missing;
	for (const TPair<EResourceType, int32>& Line : Cost)
	{
		const int32 Short = Line.Value - GetOwned(Line.Key);
		if (Line.Value > 0 && Short > 0)
		{
			Missing.Add(Line.Key, Short);
		}
	}
	return Missing;
}

TArray<FCostLine> UBuildingSubsystem::MakeCostLines(const TMap<EResourceType, int32>& Cost) const
{
	TArray<FCostLine> Lines;
	for (const TPair<EResourceType, int32>& Pair : Cost)
	{
		if (Pair.Value <= 0) continue;

		FCostLine& Line = Lines.AddDefaulted_GetRef();
		Line.Type = Pair.Key;
		Line.Required = Pair.Value;
		Line.Owned = GetOwned(Pair.Key);
	}
	return Lines;
}

bool UBuildingSubsystem::TrySpendCost(const TMap<EResourceType, int32>& Cost)
{
	// Every type is checked before anything is removed: no partial spending
	if (!GetMissing(Cost).IsEmpty()) return false;

	UWorld* World = GetWorld();
	UHotbarSubsystem* Hotbar = World ? World->GetSubsystem<UHotbarSubsystem>() : nullptr;

	bool bSpentAll = true;
	for (const TPair<EResourceType, int32>& Line : Cost)
	{
		if (Line.Value <= 0) continue;
		bSpentAll &= Hotbar && Hotbar->TrySpendPlayerResource(Line.Key, Line.Value);
	}
	return bSpentAll;
}

TArray<FBuildingSlotView> UBuildingSubsystem::GetBarViews() const
{
	TArray<FBuildingSlotView> Views;
	if (!Catalog) return Views;

	for (const FBuildingEntry& Entry : Catalog->GetEntries())
	{
		FBuildingSlotView& View = Views.AddDefaulted_GetRef();
		View.Id = Entry.Id;
		View.Name = Entry.DisplayName;
		View.Icon = Entry.Icon;
		View.Costs = MakeCostLines(Entry.Cost);
		View.bAffordable = GetMissing(Entry.Cost).IsEmpty();
	}
	return Views;
}

TMap<EResourceType, int32> UBuildingSubsystem::RepairCost(const ABuilding* Building) const
{
	TMap<EResourceType, int32> RepairCostByType;
	if (!IsValid(Building) || Building->IsPreview() || !Catalog) return RepairCostByType;

	const FBuildingEntry* Entry = Catalog->FindEntry(Building->GetBuildingId());
	const UHealthComponent* Health = IDestructible::Execute_GetHealthComponent(Building);
	if (!Entry || !Health) return RepairCostByType;

	const double MissingShare = 1.0 - Health->GetHealthPercent();
	for (const TPair<EResourceType, int32>& Line : Entry->Cost)
	{
		const int32 Amount = FMath::CeilToInt(Line.Value * MissingShare - BuildingRepairRoundingTolerance);
		if (Amount > 0)
		{
			RepairCostByType.Add(Line.Key, Amount);
		}
	}
	return RepairCostByType;
}

bool UBuildingSubsystem::TryRepair(ABuilding* Building)
{
	const TMap<EResourceType, int32> Cost = RepairCost(Building);
	if (Cost.IsEmpty() || !TrySpendCost(Cost)) return false;

	// Heal is capped by the maximum: asking for more than any health pool restores it fully
	IDestructible::Execute_GetHealthComponent(Building)->Heal(TNumericLimits<float>::Max());
	return true;
}

FRepairView UBuildingSubsystem::GetRepairView(const ABuilding* Building) const
{
	FRepairView View;
	if (!IsValid(Building) || Building->IsPreview()) return View;

	const FBuildingEntry* Entry = Catalog ? Catalog->FindEntry(Building->GetBuildingId()) : nullptr;
	const UHealthComponent* Health = IDestructible::Execute_GetHealthComponent(Building);
	if (Entry)
	{
		View.Name = Entry->DisplayName;
	}
	if (Health)
	{
		View.HealthPercent = Health->GetHealthPercent();
	}

	const TMap<EResourceType, int32> Cost = RepairCost(Building);
	View.bIntact = Cost.IsEmpty();
	View.Costs = MakeCostLines(Cost);
	View.bAffordable = GetMissing(Cost).IsEmpty();
	return View;
}

void UBuildingSubsystem::RegisterBuilding(ABuilding* Building)
{
	RegisteredBuildings.AddUnique(Building);
	OnBuildingsChanged.Broadcast();
}

void UBuildingSubsystem::UnregisterBuilding(ABuilding* Building)
{
	if (RegisteredBuildings.Remove(Building) > 0)
	{
		OnBuildingsChanged.Broadcast();
	}
}
