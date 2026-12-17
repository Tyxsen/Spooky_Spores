// Fill out your copyright notice in the Description page of Project Settings.


#include "Building/BuildGrid.h"

FBuildGrid::FBuildGrid(const FTransform& ZoneTransform, const FVector& ScaledHalfExtent, float InCellSize)
	: Frame(ZoneTransform.GetRotation(), ZoneTransform.GetLocation())
	, HalfExtent(ScaledHalfExtent)
	, CellSize(InCellSize)
{
}

FIntPoint FBuildGrid::WorldToCell(const FVector& WorldPoint) const
{
	const FVector Local = Frame.InverseTransformPosition(WorldPoint);
	return FIntPoint(
		FMath::FloorToInt((Local.X + HalfExtent.X) / CellSize),
		FMath::FloorToInt((Local.Y + HalfExtent.Y) / CellSize));
}

FVector FBuildGrid::CellToWorld(const FIntPoint& Cell) const
{
	const FVector Local((Cell.X + 0.5) * CellSize - HalfExtent.X, (Cell.Y + 0.5) * CellSize - HalfExtent.Y, 0.0);
	return Frame.TransformPosition(Local);
}

int32 FBuildGrid::GetQuarterTurns(const FQuat& Rotation) const
{
	const double RelativeYaw = FRotator::NormalizeAxis(Rotation.Rotator().Yaw - Frame.Rotator().Yaw);
	// Modulo that stays positive: -90 degrees is 3 quarter turns
	return ((FMath::RoundToInt(RelativeYaw / 90.0) % 4) + 4) % 4;
}

FIntPoint FBuildGrid::RotateFootprint(const FIntPoint& Footprint, int32 QuarterTurns)
{
	return (QuarterTurns % 2 != 0) ? FIntPoint(Footprint.Y, Footprint.X) : Footprint;
}

void FBuildGrid::GetFootprintCells(const FIntPoint& Footprint, const FTransform& Pose, TArray<FIntPoint>& OutCells) const
{
	OutCells.Reset();

	const FIntPoint Size = RotateFootprint(Footprint, GetQuarterTurns(Pose.GetRotation()));
	const FVector Local = Frame.InverseTransformPosition(Pose.GetLocation());

	// Minimum corner of the footprint, in cells from the zone corner
	const int32 MinX = FMath::RoundToInt((Local.X - Size.X * CellSize * 0.5 + HalfExtent.X) / CellSize);
	const int32 MinY = FMath::RoundToInt((Local.Y - Size.Y * CellSize * 0.5 + HalfExtent.Y) / CellSize);

	for (int32 Y = 0; Y < Size.Y; ++Y)
	{
		for (int32 X = 0; X < Size.X; ++X)
		{
			OutCells.Add(FIntPoint(MinX + X, MinY + Y));
		}
	}
}

FTransform FBuildGrid::SnapPose(const FIntPoint& Footprint, int32 QuarterTurns, const FVector& WorldPoint) const
{
	const FIntPoint Size = RotateFootprint(Footprint, QuarterTurns);
	const FVector Local = Frame.InverseTransformPosition(WorldPoint);

	// Snap the minimum corner (not the centre): an even side puts the centre on a grid line, an odd side on a cell centre
	const double MinX = FMath::RoundToDouble((Local.X - Size.X * CellSize * 0.5 + HalfExtent.X) / CellSize) * CellSize - HalfExtent.X;
	const double MinY = FMath::RoundToDouble((Local.Y - Size.Y * CellSize * 0.5 + HalfExtent.Y) / CellSize) * CellSize - HalfExtent.Y;
	const FVector SnappedLocal(MinX + Size.X * CellSize * 0.5, MinY + Size.Y * CellSize * 0.5, 0.0);

	FVector SnappedWorld = Frame.TransformPosition(SnappedLocal);
	SnappedWorld.Z = WorldPoint.Z;

	const FQuat Rotation = Frame.GetRotation() * FQuat(FVector::UpVector, FMath::DegreesToRadians(90.0 * QuarterTurns));
	return FTransform(Rotation, SnappedWorld);
}
