// Fill out your copyright notice in the Description page of Project Settings.


#include "Building/BuildPlacementComponent.h"

#include "Building/BuildGrid.h"
#include "Building/Building.h"
#include "Building/BuildingCatalog.h"
#include "Engine/EngineTypes.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "Spooky_Spores.h"

namespace
{
	// Length of the Visibility trace that looks for a building under the cursor, in uu.
	constexpr double BuildPlacementTraceLength = 100000.0;
}

UBuildPlacementComponent::UBuildPlacementComponent()
{
	// Only while the management view is open (Activate / Deactivate), and the view pauses the game
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
	PrimaryComponentTick.bTickEvenWhenPaused = true;
	bAutoActivate = false;
}

TArray<FBuildingSlotView> UBuildPlacementComponent::GetBarViews() const
{
	const UBuildingSubsystem* Subsystem = GetBuildingSubsystem();
	return Subsystem ? Subsystem->GetBarViews() : TArray<FBuildingSlotView>();
}

void UBuildPlacementComponent::BeginPlay()
{
	Super::BeginPlay();

	// The bar reads the views before the view first opens
	ConfigureSubsystem();
}

void UBuildPlacementComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	DestroyGhost();

	Super::EndPlay(EndPlayReason);
}

void UBuildPlacementComponent::Activate(bool bReset)
{
	Super::Activate(bReset);

	ConfigureSubsystem();
	SetComponentTickEnabled(true);
}

void UBuildPlacementComponent::Deactivate()
{
	Super::Deactivate();

	SetComponentTickEnabled(false);
	EndPlacement();
}

void UBuildPlacementComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (Mode == EBuildMode::Placing)
	{
		UpdateGhost();
	}
	else if (Mode == EBuildMode::Repairing)
	{
		UpdateRepairHover();
	}
}

bool UBuildPlacementComponent::GetCursorRay(FVector& OutOrigin, FVector& OutDirection) const
{
	const APlayerController* Controller = Cast<APlayerController>(GetOwner());
	return Controller && Controller->DeprojectMousePositionToWorld(OutOrigin, OutDirection);
}

void UBuildPlacementComponent::ConfigureSubsystem() const
{
	if (UBuildingSubsystem* Subsystem = GetBuildingSubsystem())
	{
		Subsystem->Configure(BuildingCatalog, RefundDropClass);
	}
}

UBuildingSubsystem* UBuildPlacementComponent::GetBuildingSubsystem() const
{
	const UWorld* World = GetWorld();
	return World ? World->GetSubsystem<UBuildingSubsystem>() : nullptr;
}

void UBuildPlacementComponent::SetMode(EBuildMode NewMode)
{
	if (Mode == NewMode) return;

	const EBuildMode PreviousMode = Mode;
	Mode = NewMode;

	if (NewMode == EBuildMode::Repairing)
	{
		ApplyHealthTints(true);
	}
	else if (PreviousMode == EBuildMode::Repairing)
	{
		ApplyHealthTints(false);
		// The tooltip goes away with the mode
		HoveredBuilding = nullptr;
		OnRepairHoverChanged.Broadcast(FRepairView(), false);
	}

	OnModeChanged.Broadcast(Mode);
}

void UBuildPlacementComponent::SetRepairMode(bool bRepair)
{
	if (!IsActive()) return;

	if (bRepair)
	{
		if (Mode == EBuildMode::Placing)
		{
			EndPlacement();
		}
		SetMode(EBuildMode::Repairing);
	}
	else if (Mode == EBuildMode::Repairing)
	{
		SetMode(EBuildMode::Browsing);
	}
}

void UBuildPlacementComponent::ApplyHealthTints(bool bShown) const
{
	UWorld* World = GetWorld();
	if (!World) return;

	for (TActorIterator<ABuilding> It(World); It; ++It)
	{
		// Order does not matter: every building gets the same treatment
		It->SetHealthTint(bShown ? HealthOverlayMaterial.Get() : nullptr);
	}
}

void UBuildPlacementComponent::UpdateRepairHover()
{
	ABuilding* Target = FindBuildingUnderCursor();
	if (Target == HoveredBuilding.Get()) return;

	HoveredBuilding = Target;
	BroadcastRepairHover();
}

void UBuildPlacementComponent::BroadcastRepairHover()
{
	const UBuildingSubsystem* Subsystem = GetBuildingSubsystem();
	const ABuilding* Target = HoveredBuilding.Get();
	if (Target && Subsystem)
	{
		OnRepairHoverChanged.Broadcast(Subsystem->GetRepairView(Target), true);
	}
	else
	{
		OnRepairHoverChanged.Broadcast(FRepairView(), false);
	}
}

bool UBuildPlacementComponent::SelectEntry(FName Id)
{
	if (!IsActive()) return false;

	return BeginPlacement(Id, nullptr, 0);
}

bool UBuildPlacementComponent::BeginPlacement(FName Id, ABuilding* BuildingToMove, int32 StartQuarterTurns)
{
	const FBuildingEntry* Entry = BuildingCatalog ? BuildingCatalog->FindEntry(Id) : nullptr;
	if (!Entry || !Entry->BuildingClass)
	{
		UE_LOG(LogSpooky_Spores, Warning, TEXT("BuildPlacement: cannot place '%s' (not in the catalog, or no building class)."), *Id.ToString());
		return false;
	}

	// A previous ghost (another entry selected while placing) goes first, and a building still being moved is released
	DestroyGhost();
	ClearMovingTint();

	SelectedId = Id;
	QuarterTurns = StartQuarterTurns;
	MovedBuilding = BuildingToMove;
	if (MovedBuilding)
	{
		MovedBuilding->SetMovingTint(MovingMaterial);
	}

	SpawnGhost(*Entry);
	// Mode first: the first refusal is announced by UpdateGhost, and the banner shows it in Placing only
	SetMode(EBuildMode::Placing);
	UpdateGhost();
	return true;
}

void UBuildPlacementComponent::EndPlacement()
{
	DestroyGhost();
	ClearMovingTint();

	SelectedId = NAME_None;
	QuarterTurns = 0;
	MovedBuilding = nullptr;
	SetGhostRefusal(EBuildRefusal::None);
	SetMode(EBuildMode::Browsing);
}

void UBuildPlacementComponent::ClearMovingTint()
{
	// IsValid: the building may have been destroyed while it was being moved
	if (IsValid(MovedBuilding))
	{
		MovedBuilding->SetMovingTint(nullptr);
	}
}

void UBuildPlacementComponent::SetGhostRefusal(EBuildRefusal NewRefusal)
{
	if (GhostRefusal == NewRefusal) return;

	GhostRefusal = NewRefusal;
	OnGhostRefusalChanged.Broadcast(GhostRefusal);
}

void UBuildPlacementComponent::SpawnGhost(const FBuildingEntry& Entry)
{
	UWorld* World = GetWorld();
	if (!World || World->bIsTearingDown) return;

	// Deferred: the ghost must know it is one before its BeginPlay (no health, not registered, not saved)
	Ghost = World->SpawnActorDeferred<ABuilding>(Entry.BuildingClass, FTransform::Identity, nullptr, nullptr,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!Ghost) return;

	Ghost->InitializePreview(Entry.Id, GhostValidMaterial, GhostInvalidMaterial);
	Ghost->FinishSpawning(FTransform::Identity);

	// Hidden until UpdateGhost finds the cursor pose
	Ghost->SetActorHiddenInGame(true);
}

void UBuildPlacementComponent::DestroyGhost()
{
	if (IsValid(Ghost))
	{
		Ghost->Destroy();
	}
	Ghost = nullptr;
}

bool UBuildPlacementComponent::ComputeCursorPose(FTransform& OutPose) const
{
	const UBuildingSubsystem* Subsystem = GetBuildingSubsystem();
	const FBuildingEntry* Entry = BuildingCatalog ? BuildingCatalog->FindEntry(SelectedId) : nullptr;

	FBuildGrid Grid;
	if (!Entry || !Subsystem || !Subsystem->MakeGrid(Grid)) return false;

	FVector Origin;
	FVector Direction;
	if (!GetCursorRay(Origin, Direction)) return false;

	// Nothing under the cursor (sky, off the map): no pose, no fallback plane
	FHitResult Hit;
	if (!Subsystem->TraceGround(Origin, Origin + Direction * BuildPlacementTraceLength, Hit)) return false;

	OutPose = Grid.SnapPose(Entry->FootprintCells, QuarterTurns, Hit.ImpactPoint);

	// Seated on the highest of the 4 corners; no ground under any of them keeps the height of the hit
	double MaxGroundHeight = 0.0;
	double GroundHeightSpread = 0.0;
	if (Subsystem->GetGroundUnderFootprint(SelectedId, OutPose, MaxGroundHeight, GroundHeightSpread))
	{
		FVector Location = OutPose.GetLocation();
		Location.Z = MaxGroundHeight;
		OutPose.SetLocation(Location);
	}
	return true;
}

void UBuildPlacementComponent::UpdateGhost()
{
	if (!Ghost) return;

	FTransform Pose;
	const UBuildingSubsystem* Subsystem = GetBuildingSubsystem();
	if (!Subsystem || !ComputeCursorPose(Pose))
	{
		Ghost->SetActorHiddenInGame(true);
		SetGhostRefusal(EBuildRefusal::None);
		return;
	}

	Ghost->SetActorHiddenInGame(false);
	Ghost->SetActorTransform(Pose);
	// Green for a valid place; the stock does not colour the ghost (CanPlace does not check it)
	const EBuildRefusal Refusal = Subsystem->CanPlace(SelectedId, Pose, MovedBuilding);
	Ghost->SetPreviewState(Refusal == EBuildRefusal::None);
	SetGhostRefusal(Refusal);
}

ABuilding* UBuildPlacementComponent::FindBuildingUnderCursor() const
{
	UWorld* World = GetWorld();
	FVector Origin;
	FVector Direction;
	if (!World || !GetCursorRay(Origin, Direction)) return nullptr;

	FHitResult Hit;
	if (!World->LineTraceSingleByChannel(Hit, Origin, Origin + Direction * BuildPlacementTraceLength, ECC_Visibility)) return nullptr;

	ABuilding* Building = Cast<ABuilding>(Hit.GetActor());
	return Building && !Building->IsPreview() ? Building : nullptr;
}

void UBuildPlacementComponent::HandleConfirm()
{
	UBuildingSubsystem* Subsystem = GetBuildingSubsystem();
	if (!IsActive() || !Subsystem) return;

	if (Mode == EBuildMode::Repairing)
	{
		// Repair only: a click never moves a building in this mode
		ABuilding* Target = FindBuildingUnderCursor();
		if (!Target) return;

		if (Subsystem->TryRepair(Target))
		{
			// The tooltip now shows an intact building
			BroadcastRepairHover();
		}
		else
		{
			UE_LOG(LogSpooky_Spores, Log, TEXT("BuildPlacement: repair of '%s' refused (intact, or not enough resources)."), *Target->GetBuildingId().ToString());
		}
		return;
	}

	if (Mode == EBuildMode::Browsing)
	{
		// A click on a building picks it up to move it (free: TryRelocate keeps its health and bTouched)
		ABuilding* Target = FindBuildingUnderCursor();
		if (!Target) return;

		FBuildGrid Grid;
		const int32 TargetQuarterTurns = Subsystem->MakeGrid(Grid) ? Grid.GetQuarterTurns(Target->GetActorQuat()) : 0;
		BeginPlacement(Target->GetBuildingId(), Target, TargetQuarterTurns);
		return;
	}

	if (Mode != EBuildMode::Placing) return;

	FTransform Pose;
	if (!ComputeCursorPose(Pose)) return;

	if (MovedBuilding)
	{
		if (Subsystem->TryRelocate(MovedBuilding, Pose))
		{
			EndPlacement();
		}
		return;
	}

	EBuildRefusal Refusal = EBuildRefusal::None;
	if (!Subsystem->TryPlace(SelectedId, Pose, Refusal)) return;

	// The next building only if the player can still pay for it
	const FBuildingEntry* Entry = BuildingCatalog ? BuildingCatalog->FindEntry(SelectedId) : nullptr;
	if (bStayInPlacementAfterPlace && Entry && Subsystem->GetMissing(Entry->Cost).IsEmpty())
	{
		// The new building now occupies its cells: the ghost turns red there
		UpdateGhost();
		return;
	}

	EndPlacement();
}

void UBuildPlacementComponent::HandleCancel()
{
	if (Mode == EBuildMode::Placing)
	{
		EndPlacement();
	}
	else if (Mode == EBuildMode::Repairing)
	{
		SetMode(EBuildMode::Browsing);
	}
}

void UBuildPlacementComponent::HandleRotate()
{
	if (Mode != EBuildMode::Placing) return;

	QuarterTurns = (QuarterTurns + 1) % 4;
	UpdateGhost();
}

void UBuildPlacementComponent::HandleDemolish()
{
	UBuildingSubsystem* Subsystem = GetBuildingSubsystem();
	if (!IsActive() || !Subsystem || Mode != EBuildMode::Browsing) return;

	if (ABuilding* Target = FindBuildingUnderCursor())
	{
		Subsystem->TryDemolish(Target);
	}
}
