// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Building/BuildingSubsystem.h"
#include "BuildPlacementComponent.generated.h"

class ABuilding;
class AResourceDrop;
class UBuildingCatalog;
class UMaterialInterface;
struct FBuildingEntry;

// What the player is doing in the management view. Repairing is declared for the repair mode (pass 14c), nothing enters it yet.
UENUM(BlueprintType)
enum class EBuildMode : uint8
{
	Browsing,
	Placing,
	Repairing
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnBuildModeChanged, EBuildMode, NewMode);

/**
 * State machine of the construction in the management view: Browsing (the bar is shown) -> Placing (a ghost follows the cursor
 * on the build grid) -> back to Browsing. Created by the player controller, which activates it while the view is open and
 * forwards the inputs (HandleConfirm / HandleCancel / HandleRotate / HandleDemolish): it reads no input itself.
 * The rules (validity, cost, spawn) belong to UBuildingSubsystem; this component only drives them from the cursor.
 * Ticks even while the game is paused (the view pauses it). Deactivating it cancels any placement.
 */
UCLASS(ClassGroup = (Building), meta = (BlueprintSpawnableComponent))
class SPOOKY_SPORES_API UBuildPlacementComponent : public UActorComponent
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	UBuildPlacementComponent();

	EBuildMode GetMode() const { return Mode; }

	// Id of the entry being placed (or of the building being moved), NAME_None in Browsing.
	FName GetSelectedId() const { return SelectedId; }

	// One view per catalog entry (the subsystem's GetBarViews). Empty without catalog.
	TArray<FBuildingSlotView> GetBarViews() const;

	// Browsing or Placing -> Placing this entry (bar hidden, ghost shown). False, nothing changed, if the component is not active,
	// the id is not in the catalog or its entry has no building class. Missing resources do not refuse the selection (only the pose).
	bool SelectEntry(FName Id);

	// Placing: places the building under the ghost if the place is valid and the cost is paid (stays in Placing while the cost is
	// still payable and bStayInPlacementAfterPlace is set), or drops the moved building there. Browsing: picks up the building under
	// the cursor to move it (Placing). Refused placements change nothing.
	void HandleConfirm();

	// Placing -> Browsing. A moved building stays where it was. Nothing in Browsing.
	void HandleCancel();

	// Placing: a quarter turn (relative to the zone) for the next pose. Never the mouse wheel (the camera zoom).
	void HandleRotate();

	// Browsing: demolishes the building under the cursor (refund rules of UBuildingSubsystem::TryDemolish).
	void HandleDemolish();

	// Active = the management view is open. Deactivating cancels the placement.
	virtual void Activate(bool bReset = false) override;
	virtual void Deactivate() override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	// Ray under the mouse cursor, in the world. False without a cursor. Test seam: a test world has no viewport.
	virtual bool GetCursorRay(FVector& OutOrigin, FVector& OutDirection) const;

private:
	// Gives the catalog and the refund class to the subsystem (what the bar and the rules read).
	void ConfigureSubsystem() const;

	UBuildingSubsystem* GetBuildingSubsystem() const;

	void SetMode(EBuildMode NewMode);

	// Starts a placement of Id. BuildingToMove: the real building that the ghost stands for (nullptr = a new one). False if Id is unusable.
	bool BeginPlacement(FName Id, ABuilding* BuildingToMove, int32 StartQuarterTurns);

	// Back to Browsing: ghost destroyed, selection cleared.
	void EndPlacement();

	void SpawnGhost(const FBuildingEntry& Entry);
	void DestroyGhost();

	// Snapped pose under the cursor: the ray meets the horizontal plane of the base zone, then the cell grid. False without cursor, zone or grid.
	bool ComputeCursorPose(FTransform& OutPose) const;

	// Moves the ghost to the cursor pose and colours it (green = CanPlace None). Hidden when the cursor is off the plane.
	void UpdateGhost();

	// Real building under the cursor (Visibility trace), nullptr if none. A ghost has no collision, so it is never found.
	ABuilding* FindBuildingUnderCursor() const;

// -----------PROPERTIES-----------
public:
	// Fired at every change of mode (the bar hides itself in Placing).
	UPROPERTY(BlueprintAssignable, Category = "Building")
	FOnBuildModeChanged OnModeChanged;

protected:
	UPROPERTY(EditAnywhere, Category = "Building")
	TObjectPtr<UBuildingCatalog> BuildingCatalog = nullptr;

	// Dropped at the player's feet when the refund of a demolition does not fit in the stock (BP_ResourceDrop).
	UPROPERTY(EditAnywhere, Category = "Building")
	TSubclassOf<AResourceDrop> RefundDropClass = nullptr;

	// Overlay of the ghost on a valid place.
	UPROPERTY(EditAnywhere, Category = "Building|Ghost")
	TObjectPtr<UMaterialInterface> GhostValidMaterial = nullptr;

	// Overlay of the ghost on an invalid place.
	UPROPERTY(EditAnywhere, Category = "Building|Ghost")
	TObjectPtr<UMaterialInterface> GhostInvalidMaterial = nullptr;

	// After a successful placement, stay in Placing as long as the player still owns the cost (otherwise back to the bar).
	UPROPERTY(EditAnywhere, Category = "Building")
	bool bStayInPlacementAfterPlace = true;

private:
	UPROPERTY(VisibleInstanceOnly, Category = "Building")
	EBuildMode Mode = EBuildMode::Browsing;

	UPROPERTY(VisibleInstanceOnly, Category = "Building")
	FName SelectedId = NAME_None;

	// Quarter turns of the next pose, relative to the zone (0..3).
	int32 QuarterTurns = 0;

	// The placement ghost (Placing only).
	UPROPERTY()
	TObjectPtr<ABuilding> Ghost = nullptr;

	// The real building being moved (Placing a relocation), nullptr when a new building is placed.
	UPROPERTY()
	TObjectPtr<ABuilding> MovedBuilding = nullptr;
};
