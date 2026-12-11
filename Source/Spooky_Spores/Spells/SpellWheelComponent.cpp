// Fill out your copyright notice in the Description page of Project Settings.


#include "Spells/SpellWheelComponent.h"

#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/WorldSettings.h"
#include "Inventory/HotbarSubsystem.h"
#include "Kismet/GameplayStatics.h"
#include "Spells/SpellCastingComponent.h"

int32 USpellWheelComponent::SectorFromCursor(FVector2D AimedCursor, float InnerRadius)
{
	if (AimedCursor.SizeSquared() <= FMath::Square(InnerRadius))
	{
		return -1;
	}

	// Clockwise angle from the top (Y up): 0 = top, 90 = right, 180 = bottom, -90 = left. Each sector spans 90 degrees centred on its axis.
	const double AngleDegrees = FMath::RadiansToDegrees(FMath::Atan2(AimedCursor.X, AimedCursor.Y));
	const int32 Raw = FMath::FloorToInt32((AngleDegrees + 45.0) / 90.0);
	return ((Raw % USpellCastingComponent::SpellSlotCount) + USpellCastingComponent::SpellSlotCount) % USpellCastingComponent::SpellSlotCount;
}

bool USpellWheelComponent::Open()
{
	const UWorld* World = GetWorld();
	if (bIsOpen || !World || !World->GetWorldSettings(false, false))
	{
		return false;
	}

	bIsOpen = true;
	Cursor = FVector2D::ZeroVector;

	// Remembered first: the value given back is the one found here, not 1. Only the global dilation is touched, never CustomTimeDilation.
	StoredTimeDilation = UGameplayStatics::GetGlobalTimeDilation(this);
	UGameplayStatics::SetGlobalTimeDilation(this, WheelTimeDilation);
	bIsTimeDilationApplied = true;

	OnWheelOpenChanged.Broadcast(true);
	return true;
}

void USpellWheelComponent::Close(bool bValidate)
{
	if (!bIsOpen)
	{
		return;
	}

	// The sector is read before anything changes: it is what the player aimed at when he released
	const int32 ReleasedSector = GetHoveredSector();

	bIsOpen = false;
	RestoreTimeDilation();

	// The selection is applied before the closing signal: a listener of OnWheelOpenChanged(false) sees the final selection
	if (bValidate)
	{
		ApplySectorSelection(ReleasedSector);
	}
	OnWheelOpenChanged.Broadcast(false);
}

void USpellWheelComponent::AddCursorInput(float Yaw, float Pitch)
{
	if (!bIsOpen)
	{
		return;
	}

	// Raw deltas, deliberately without DeltaTime nor time dilation: the cursor keeps its speed while the world is slowed.
	// Screen Y is up, the pitch input is positive when looking down: hence the minus.
	const FVector2D Delta(Yaw * CursorSensitivity, -Pitch * CursorSensitivity);
	const FVector2D NewCursor = (Cursor + Delta).GetClampedToMaxSize(1.0);
	if (NewCursor == Cursor)
	{
		return;
	}

	Cursor = NewCursor;
	OnWheelCursorChanged.Broadcast(Cursor, GetHoveredSector());
}

int32 USpellWheelComponent::GetHoveredSector() const
{
	return SectorFromCursor(Cursor, DeadZone);
}

void USpellWheelComponent::BeginPlay()
{
	Super::BeginPlay();

	if (const UWorld* World = GetWorld())
	{
		if (UHotbarSubsystem* Hotbar = World->GetSubsystem<UHotbarSubsystem>())
		{
			Hotbar->OnActiveSlotChanged.AddUniqueDynamic(this, &USpellWheelComponent::HandleActiveSlotChanged);
			Hotbar->OnHotbarChanged.AddUniqueDynamic(this, &USpellWheelComponent::HandleHotbarChanged);
		}
	}

	SyncSelectionActive();
}

void USpellWheelComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	// Pawn destroyed or level reloaded with the wheel open: the world must not stay slowed. No validation.
	Close(false);

	if (const UWorld* World = GetWorld())
	{
		if (UHotbarSubsystem* Hotbar = World->GetSubsystem<UHotbarSubsystem>())
		{
			Hotbar->OnActiveSlotChanged.RemoveDynamic(this, &USpellWheelComponent::HandleActiveSlotChanged);
			Hotbar->OnHotbarChanged.RemoveDynamic(this, &USpellWheelComponent::HandleHotbarChanged);
		}
	}

	Super::EndPlay(EndPlayReason);
}

void USpellWheelComponent::HandleActiveSlotChanged(int32 NewIndex)
{
	Close(false);
	SyncSelectionActive();
}

void USpellWheelComponent::HandleHotbarChanged(int32 SlotIndex)
{
	SyncSelectionActive();
	if (!IsStaffActive())
	{
		Close(false);
	}
}

bool USpellWheelComponent::IsStaffActive() const
{
	const UWorld* World = GetWorld();
	const UHotbarSubsystem* Hotbar = World ? World->GetSubsystem<UHotbarSubsystem>() : nullptr;
	FHotbarSlot ActiveItem;
	return Hotbar && Hotbar->GetSlotAt(Hotbar->GetActiveSlot(), ActiveItem) && ActiveItem.Kind == EHotbarItemKind::Staff;
}

void USpellWheelComponent::SyncSelectionActive() const
{
	if (AActor* Owner = GetOwner())
	{
		if (USpellCastingComponent* SpellCasting = Owner->FindComponentByClass<USpellCastingComponent>())
		{
			SpellCasting->SetSelectionActive(IsStaffActive());
		}
	}
}

void USpellWheelComponent::RestoreTimeDilation()
{
	if (!bIsTimeDilationApplied)
	{
		return;
	}
	bIsTimeDilationApplied = false;

	// A world being torn down may have lost its WorldSettings: nothing to give back then (bChecked = false: no assert on a missing one)
	const UWorld* World = GetWorld();
	if (World && World->GetWorldSettings(false, false))
	{
		UGameplayStatics::SetGlobalTimeDilation(this, StoredTimeDilation);
	}
}

void USpellWheelComponent::ApplySectorSelection(int32 Sector) const
{
	// Dead zone: as if the wheel had not been opened
	if (Sector < 0 || !GetOwner())
	{
		return;
	}

	USpellCastingComponent* SpellCasting = GetOwner()->FindComponentByClass<USpellCastingComponent>();
	if (!SpellCasting || !SpellCasting->GetSpellAtSlot(Sector))
	{
		return;
	}

	// The aimed spell is already the selected one: aiming it again deselects it (back to the basic attack)
	if (SpellCasting->GetSelectedSlot() == Sector)
	{
		SpellCasting->ClearSelection();
	}
	else
	{
		SpellCasting->SelectSlot(Sector);
	}
}
