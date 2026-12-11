// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SpellWheelComponent.generated.h"

class USpellCastingComponent;

// The wheel opened (true) or closed (false). Opening also recentres the cursor.
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnWheelOpenChanged, bool, bNewIsOpen);

// The virtual cursor moved, and the sector under it (-1 = dead zone).
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnWheelCursorChanged, FVector2D, NewCursor, int32, NewHoveredSector);

/**
 * The spell wheel of the staff: 4 sectors (top, right, bottom, left = index 0 to 3, clockwise) chosen with a virtual cursor.
 * Open while the right click is held with the staff in hand; releasing validates the aimed sector on USpellCastingComponent.
 * While open the WHOLE world is slowed (global time dilation, player included); only the cursor keeps its speed, because it is
 * fed with raw mouse deltas. Owner of the global time dilation: nothing else in the module touches it.
 * Created by the Character's constructor; the spells themselves live in the USpellCastingComponent of the same owner.
 */
UCLASS(ClassGroup=(Custom), meta=(BlueprintSpawnableComponent))
class SPOOKY_SPORES_API USpellWheelComponent : public UActorComponent
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	// Sector (0 to 3, clockwise from the top) under a cursor in the unit disk (X right, Y up). -1 within InnerRadius of the centre (the dead zone).
	static int32 SectorFromCursor(FVector2D AimedCursor, float InnerRadius);

	// Opens the wheel: recentres the cursor and slows the world. False (nothing changes) if already open or there is no valid world.
	UFUNCTION(BlueprintCallable, Category = "SpellWheel")
	bool Open();

	// Closes the wheel and gives the world its previous speed. Does nothing if closed.
	// bValidate: releasing the right click. A filled sector other than the selected one selects it; the selected one is deselected
	// (back to the basic attack); the dead zone or an empty sector changes nothing. false: nothing is changed (forced close).
	UFUNCTION(BlueprintCallable, Category = "SpellWheel")
	void Close(bool bValidate);

	// Moves the cursor by the raw mouse deltas of DoAim, scaled by CursorSensitivity (no DeltaTime, no time dilation).
	// Pitch has the sign of the camera pitch input (positive = looking down), so it moves the cursor down.
	// Result clamped to the unit disk. Ignored while closed.
	UFUNCTION(BlueprintCallable, Category = "SpellWheel")
	void AddCursorInput(float Yaw, float Pitch);

	UFUNCTION(BlueprintPure, Category = "SpellWheel")
	bool IsOpen() const { return bIsOpen; }

	UFUNCTION(BlueprintPure, Category = "SpellWheel")
	FVector2D GetCursor() const { return Cursor; }

	// Sector under the cursor, even an empty one (shown greyed out). -1 inside the dead zone.
	UFUNCTION(BlueprintPure, Category = "SpellWheel")
	int32 GetHoveredSector() const;

protected:
	// Subscribes to the hotbar and enables the spell selection if the staff is the active item
	virtual void BeginPlay() override;

	// Closes the wheel (the time dilation is given back), unsubscribes
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	// The active slot changed: the wheel closes without validating, then the selection follows the staff
	UFUNCTION()
	void HandleActiveSlotChanged(int32 NewIndex);

	// A hotbar slot changed (staff moved, load): the wheel closes if the staff is no longer in hand, the selection follows the staff
	UFUNCTION()
	void HandleHotbarChanged(int32 SlotIndex);

	// True if the active hotbar slot holds the staff
	bool IsStaffActive() const;

	// Tells USpellCastingComponent whether the staff is in hand (the selection only replaces the basic attack then)
	void SyncSelectionActive() const;

	// The single exit point of the slow motion: gives back the value stored at the opening. Idempotent, and safe when the world or its
	// WorldSettings is gone (world being torn down).
	void RestoreTimeDilation();

	// The release of the right click on a sector (see Close)
	void ApplySectorSelection(int32 Sector) const;

// -----------PROPERTIES-----------
public:
	// Delegates
	UPROPERTY(BlueprintAssignable, Category = "SpellWheel")
	FOnWheelOpenChanged OnWheelOpenChanged;

	UPROPERTY(BlueprintAssignable, Category = "SpellWheel")
	FOnWheelCursorChanged OnWheelCursorChanged;

	// Radius (unit disk) around the centre where no sector is aimed
	UPROPERTY(EditAnywhere, Category = "SpellWheel|Cursor", meta = (ClampMin = "0.0", ClampMax = "0.9"))
	float DeadZone = 0.25f;

	// Cursor movement per unit of DoAim input
	UPROPERTY(EditAnywhere, Category = "SpellWheel|Cursor", meta = (ClampMin = "0.0"))
	float CursorSensitivity = 0.02f;

	// Global time dilation while the wheel is open (1 = no slow motion)
	UPROPERTY(EditAnywhere, Category = "SpellWheel|Time", meta = (ClampMin = "0.1", ClampMax = "1.0"))
	float WheelTimeDilation = 0.5f;

private:
	UPROPERTY(VisibleInstanceOnly, Category = "SpellWheel")
	bool bIsOpen = false;

	UPROPERTY(VisibleInstanceOnly, Category = "SpellWheel")
	FVector2D Cursor = FVector2D::ZeroVector;

	// Global time dilation found at the opening, given back at the closing (not "1": another system may have set it)
	float StoredTimeDilation = 1.0f;

	// True between the opening that slowed the world and the restore
	bool bIsTimeDilationApplied = false;
};
