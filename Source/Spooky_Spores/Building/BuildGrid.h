// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"

/**
 * Pure maths of the build grid, no UObject: callable from Automation Specs.
 * Square cells in the LOCAL frame of the base zone (a rotated zone gives a rotated grid), origin at the local minimum corner
 * (-X, -Y of the half-extent): cell (0,0) touches that corner, X and Y grow along the local axes.
 * Only the location and rotation of the zone transform are used (the scale is ignored): the half-extent must already be
 * scaled (ABaseZone::GetZoneExtent), so CellSize is in world uu.
 * A footprint is rotated by quarter turns: an odd count swaps its X and Y.
 */
struct SPOOKY_SPORES_API FBuildGrid
{
// -----------FUNCTIONS-----------
public:
	FBuildGrid() = default;
	FBuildGrid(const FTransform& ZoneTransform, const FVector& ScaledHalfExtent, float InCellSize);

	// Cell that contains WorldPoint (height ignored). May lie outside the zone: the zone test is the caller's job.
	FIntPoint WorldToCell(const FVector& WorldPoint) const;

	// World centre of a cell, at the height of the zone transform.
	FVector CellToWorld(const FIntPoint& Cell) const;

	// Number of quarter turns (0..3) between the zone and Rotation (yaw only), rounded to the nearest quarter.
	int32 GetQuarterTurns(const FQuat& Rotation) const;

	// Footprint after QuarterTurns quarter turns (odd: X and Y swapped).
	static FIntPoint RotateFootprint(const FIntPoint& Footprint, int32 QuarterTurns);

	// Cells covered by a footprint centred on Pose (its yaw gives the quarter turns), row by row from the minimum cell.
	// The footprint's minimum corner is rounded to the nearest grid line, so a slightly unsnapped Pose still gives whole cells.
	void GetFootprintCells(const FIntPoint& Footprint, const FTransform& Pose, TArray<FIntPoint>& OutCells) const;

	// Pose of a footprint of QuarterTurns turns whose centre is the nearest grid-aligned one to WorldPoint
	// (rotation = zone rotation + the quarter turns, height = WorldPoint's).
	FTransform SnapPose(const FIntPoint& Footprint, int32 QuarterTurns, const FVector& WorldPoint) const;

// -----------PROPERTIES-----------
private:
	// Location and rotation of the zone, scale 1.
	FTransform Frame = FTransform::Identity;

	FVector HalfExtent = FVector::ZeroVector;

	float CellSize = 100.0f;
};
