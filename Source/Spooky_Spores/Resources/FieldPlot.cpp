// Fill out your copyright notice in the Description page of Project Settings.


#include "Resources/FieldPlot.h"
#include "Engine/World.h"
#include "Inventory/BaseInventorySubsystem.h"
#include "Inventory/HotbarSubsystem.h"
#include "Resources/FieldPlotSubsystem.h"
#include "GameSave/SaveValidation.h"
#include "Resources/ResourceDrop.h"
#include "Save/SaveSubsystem.h"
#include "TimerManager.h"
#include "DrawDebugHelpers.h"

namespace
{
	// Bound of a saved growth remaining (the file is untrusted); a written remaining is never below the minimum
	constexpr float MinSavedGrowthRemaining = 0.01f;
	constexpr float MaxSavedGrowthRemaining = 86400.0f;
}

// Sets default values
AFieldPlot::AFieldPlot()
{
 	// Set this actor to call Tick() every frame.  You can turn this off to improve performance if you don't need it.
	PrimaryActorTick.bCanEverTick = true;

	MeshComponent = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("MeshComponent"));
	SetRootComponent(MeshComponent);
	MeshComponent->SetCollisionProfileName(TEXT("PhysicsInteractable"));
}

void AFieldPlot::OnInteract_Implementation(AActor* InteractingActor)
{
	switch (CurrentState)
	{
		case EFieldState::Empty:
			// The player plants with the seeds of his stock, hotbar first. TryPlant(inventory) stays for the servants:
			// they never see the hotbar.
			if (UHotbarSubsystem* Hotbar = GetWorld()->GetSubsystem<UHotbarSubsystem>())
			{
				if (IsReadyToPlant() && Hotbar->TrySpendPlayerResource(EResourceType::Seed, SeedCost))
				{
					StartGrowth();
				}
			}
			break;
		case EFieldState::Growing:
			// Rien pour le moment
			break;
		case EFieldState::Grown:
			Harvest(InteractingActor);
			break;
	}
}

EPrimaryInteractResult AFieldPlot::OnPrimaryInteract_Implementation(AActor* InteractingActor)
{
	if (CurrentState != EFieldState::Grown) return EPrimaryInteractResult::Claimed;

	return Harvest(InteractingActor) ? EPrimaryInteractResult::Performed : EPrimaryInteractResult::Claimed;
}

bool AFieldPlot::IsReadyToHarvest() const
{
	return CurrentState == EFieldState::Grown;
}

bool AFieldPlot::TryHarvestYield(TMap<EResourceType, int32>& OutYield)
{
	OutYield.Reset();
	if (!IsReadyToHarvest())
	{
		return false;
	}

	OutYield = GetHarvestYield();
	SetState(EFieldState::Empty);
	return true;
}

bool AFieldPlot::IsReadyToPlant() const
{
	return CurrentState == EFieldState::Empty;
}

int32 AFieldPlot::GetSeedCost() const
{
	return SeedCost;
}

bool AFieldPlot::TryPlant(UBaseInventorySubsystem* SeedSource)
{
	if (!IsReadyToPlant() || !SeedSource || !SeedSource->TrySpendResource(EResourceType::Seed, SeedCost))
	{
		return false;
	}

	StartGrowth();
	return true;
}

bool AFieldPlot::TryPlantFromActiveSlot(UHotbarSubsystem* Hotbar)
{
	if (!IsReadyToPlant() || !Hotbar || !Hotbar->TrySpendActiveItem(EResourceType::Seed, SeedCost))
	{
		return false;
	}

	StartGrowth();
	return true;
}

void AFieldPlot::StartGrowth()
{
	GetWorldTimerManager().SetTimer(
		GrowthTimerHandle,
		this,
		&AFieldPlot::OnGrowthComplete,
		GrowthDuration,
		false
	);
	SetState(EFieldState::Growing);
}

void AFieldPlot::BeginPlay()
{
	Super::BeginPlay();

	if (UFieldPlotSubsystem* FieldSubsystem = GetWorld()->GetSubsystem<UFieldPlotSubsystem>())
	{
		FieldSubsystem->RegisterField(this);
	}

	// Registered at BeginPlay: a load is applied after every actor has begun play, so this field is there to receive it
	if (USaveSubsystem* SaveSubsystem = USaveSubsystem::Get(this))
	{
		SaveSubsystem->RegisterParticipant(this);
	}
}

void AFieldPlot::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (USaveSubsystem* SaveSubsystem = USaveSubsystem::Get(this))
	{
		SaveSubsystem->UnregisterParticipant(this);
	}

	// The world can already be gone when the actor ends play with the world
	if (const UWorld* World = GetWorld())
	{
		if (UFieldPlotSubsystem* FieldSubsystem = World->GetSubsystem<UFieldPlotSubsystem>())
		{
			FieldSubsystem->UnregisterField(this);
		}
	}

	Super::EndPlay(EndPlayReason);
}

void AFieldPlot::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	FColor DebugColor;
	switch (CurrentState)
	{
		case EFieldState::Empty:
			DebugColor = FColor(128, 128, 128);
			break;
		case EFieldState::Growing:
			DebugColor = FColor::Red;
			break;
		case EFieldState::Grown:
			DebugColor = FColor::Green;
			break;
	}

	DrawDebugSphere(GetWorld(), GetActorLocation() + FVector(0.f, 0.f, 50.f),
		20.f, 12, DebugColor, false, -1.f, 0, 2.f);
}

void AFieldPlot::OnGrowthComplete()
{
	SetState(EFieldState::Grown);
}

bool AFieldPlot::Harvest(AActor* HarvestingActor)
{
	// Entries with a DropClass become drops on the ground (the player picks them up); entries without one are credited at once
	TMap<EResourceType, int32> DirectCredit;
	for (const FResourceDropEntry& Entry : HarvestDrops)
	{
		if (!Entry.DropClass)
		{
			DirectCredit.FindOrAdd(Entry.Type) += Entry.Amount * Entry.SpawnCount;
		}
	}

	// Atomic: checked before any drop or state change. If the entries without a DropClass do not fit, the harvest is refused
	// (the field stays Grown, nothing is lost).
	UBaseInventorySubsystem* Inventory = GetWorld()->GetSubsystem<UBaseInventorySubsystem>();
	if (DirectCredit.Num() > 0 && (!Inventory || !Inventory->CanFit(DirectCredit)))
	{
		return false;
	}

	AResourceDrop::SpawnDrops(GetWorld(), HarvestDrops, GetActorLocation(), DropSpawnRadius);

	if (DirectCredit.Num() > 0)
	{
		// Cannot fail: CanFit just passed and spawning drops credits nothing
		Inventory->TryAddResources(DirectCredit);
	}

	SetState(EFieldState::Empty);
	return true;
}

void AFieldPlot::SetState(EFieldState NewState)
{
	CurrentState = NewState;

	if (UFieldPlotSubsystem* FieldSubsystem = GetWorld()->GetSubsystem<UFieldPlotSubsystem>())
	{
		FieldSubsystem->NotifyFieldChanged(this);
	}
}

TMap<EResourceType, int32> AFieldPlot::GetHarvestYield() const
{
	TMap<EResourceType, int32> Yield;
	for (const FResourceDropEntry& Entry : HarvestDrops)
	{
		// Same total as the drops of the player path (one drop of Amount per SpawnCount), whether or not DropClass is set
		Yield.FindOrAdd(Entry.Type) += Entry.Amount * Entry.SpawnCount;
	}
	return Yield;
}

FName AFieldPlot::GetSaveKey() const
{
	return SaveKeys::ForPlacedActor(TEXT("Field"), this);
}

int32 AFieldPlot::GetSaveVersion() const
{
	return 1;
}

void AFieldPlot::WriteSave(FSaveSection& Section) const
{
	Section.SetString(TEXT("Class"), GetClass()->GetPathName());
	Section.SetString(TEXT("State"), SaveValidation::EnumToString(CurrentState));

	if (CurrentState == EFieldState::Growing)
	{
		// The remaining time of the growth timer (never below the minimum a reader accepts)
		Section.SetFloat(TEXT("GrowthRemaining"), FMath::Max(GetWorldTimerManager().GetTimerRemaining(GrowthTimerHandle), MinSavedGrowthRemaining));
	}
}

bool AFieldPlot::ReadSave(const FSaveSection& Section, int32 SavedVersion)
{
	// Everything is validated before anything is changed. The class is checked: a replaced actor never receives another one's state.
	FString SavedClass;
	FString StateName;
	EFieldState ReadState = EFieldState::Empty;
	if (!Section.TryGetString(TEXT("Class"), SavedClass) || SavedClass != GetClass()->GetPathName()
		|| !Section.TryGetString(TEXT("State"), StateName) || !SaveValidation::TryParseEnum(StateName, ReadState))
	{
		return false;
	}

	float ReadRemaining = 0.0f;
	if (ReadState == EFieldState::Growing
		&& !Section.TryGetFloat(TEXT("GrowthRemaining"), ReadRemaining, MinSavedGrowthRemaining, MaxSavedGrowthRemaining))
	{
		return false;
	}

	// The timer is cleared first: a growth in progress must not complete the restored state behind our back
	GetWorldTimerManager().ClearTimer(GrowthTimerHandle);
	SetState(ReadState);
	if (ReadState == EFieldState::Growing)
	{
		GetWorldTimerManager().SetTimer(GrowthTimerHandle, this, &AFieldPlot::OnGrowthComplete, ReadRemaining, false);
	}
	return true;
}
