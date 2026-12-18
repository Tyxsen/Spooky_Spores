// Fill out your copyright notice in the Description page of Project Settings.


#include "Building/Building.h"

#include "Building/BuildingSubsystem.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "GameSave/SaveValidation.h"
#include "Health/HealthComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Save/SaveSubsystem.h"

namespace
{
	// Scalar parameter of the repair overlay material, 1 = full health.
	const FName HealthRatioParameter(TEXT("HealthRatio"));
}

ABuilding::ABuilding()
{
	PrimaryActorTick.bCanEverTick = false;

	MeshComponent = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("MeshComponent"));
	SetRootComponent(MeshComponent);
	// Built at runtime and moved by the player (relocation), so it cannot be Static
	MeshComponent->SetMobility(EComponentMobility::Movable);
	// Blocks everything: pawns, enemies, and the Visibility trace that finds the building under the cursor
	MeshComponent->SetCollisionProfileName(TEXT("BlockAll"));
	// The NavMesh must carve around it (needs a Dynamic RecastNavMesh, see the spec)
	MeshComponent->SetCanEverAffectNavigation(true);

	HealthComponent = CreateDefaultSubobject<UHealthComponent>(TEXT("HealthComponent"));
}

void ABuilding::InitializeBuilding(FName InBuildingId)
{
	BuildingId = InBuildingId;
}

void ABuilding::InitializePreview(FName InBuildingId, UMaterialInterface* InValidMaterial, UMaterialInterface* InInvalidMaterial)
{
	BuildingId = InBuildingId;
	bIsPreview = true;
	PreviewValidMaterial = InValidMaterial;
	PreviewInvalidMaterial = InInvalidMaterial;

	MeshComponent->SetCollisionProfileName(TEXT("NoCollision"));
	MeshComponent->SetCanEverAffectNavigation(false);
	SetPreviewState(true);
}

void ABuilding::SetPreviewState(bool bValid)
{
	if (!bIsPreview) return;

	MeshComponent->SetOverlayMaterial(bValid ? PreviewValidMaterial : PreviewInvalidMaterial);
}

void ABuilding::SetHealthTint(UMaterialInterface* OverlayOrNull)
{
	if (bIsPreview) return;

	if (!OverlayOrNull)
	{
		HealthTintMaterial = nullptr;
		MeshComponent->SetOverlayMaterial(nullptr);
		return;
	}

	HealthTintMaterial = UMaterialInstanceDynamic::Create(OverlayOrNull, this);
	HealthTintMaterial->SetScalarParameterValue(HealthRatioParameter, HealthComponent->GetHealthPercent());
	MeshComponent->SetOverlayMaterial(HealthTintMaterial);
}

void ABuilding::SetMovingTint(UMaterialInterface* OverlayOrNull)
{
	if (bIsPreview) return;

	MeshComponent->SetOverlayMaterial(OverlayOrNull);
}

UHealthComponent* ABuilding::GetHealthComponent_Implementation() const
{
	return bIsPreview ? nullptr : HealthComponent.Get();
}

void ABuilding::BeginPlay()
{
	Super::BeginPlay();

	// A ghost takes no part in the game: no health, no occupation of cells, no save
	if (bIsPreview) return;

	// After Super::BeginPlay: the health component has just reset its health to the maximum.
	// Restored before the binding below, so that restoring a damaged building does not go through the "first loss" rule.
	if (bRestoredFromSave)
	{
		HealthComponent->SetHealthPercent(RestoredHealth);
		bTouched = bRestoredTouched;
	}

	HealthComponent->OnHealthChanged.AddDynamic(this, &ABuilding::HandleHealthChanged);
	HealthComponent->OnDeath.AddDynamic(this, &ABuilding::HandleDeath);

	if (UWorld* World = GetWorld())
	{
		if (UBuildingSubsystem* Subsystem = World->GetSubsystem<UBuildingSubsystem>())
		{
			Subsystem->RegisterBuilding(this);
		}
	}

	if (USaveSubsystem* SaveSubsystem = USaveSubsystem::Get(this))
	{
		SaveSubsystem->RegisterDynamicActor(this);
	}
}

void ABuilding::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (!bIsPreview)
	{
		if (USaveSubsystem* SaveSubsystem = USaveSubsystem::Get(this))
		{
			SaveSubsystem->UnregisterDynamicActor(this);
		}

		if (UWorld* World = GetWorld())
		{
			if (UBuildingSubsystem* Subsystem = World->GetSubsystem<UBuildingSubsystem>())
			{
				Subsystem->UnregisterBuilding(this);
			}
		}
	}

	Super::EndPlay(EndPlayReason);
}

void ABuilding::HandleHealthChanged(float NewHealth, float MaxHealth)
{
	if (HealthTintMaterial && MaxHealth > 0.0f)
	{
		HealthTintMaterial->SetScalarParameterValue(HealthRatioParameter, NewHealth / MaxHealth);
	}

	// Below the maximum = damaged at least once. Healing back to the maximum never resets the flag.
	if (NewHealth < MaxHealth)
	{
		bTouched = true;
	}
}

void ABuilding::HandleDeath()
{
	// Nothing refunded, no drop. EndPlay unregisters the building and frees its cells.
	Destroy();
}

FName ABuilding::GetSaveKey() const
{
	// Dynamic actor: stored in the "Dynamic" list of the file, not in a keyed section
	return NAME_None;
}

int32 ABuilding::GetSaveVersion() const
{
	return 1;
}

void ABuilding::WriteSave(FSaveSection& Section) const
{
	Section.SetString(TEXT("BuildingId"), BuildingId.ToString());
	Section.SetFloat(TEXT("Health"), HealthComponent->GetHealthPercent());
	Section.SetBool(TEXT("Touched"), bTouched);
}

bool ABuilding::ReadSave(const FSaveSection& Section, int32 SavedVersion)
{
	// Everything is validated before anything is changed
	FString ReadId;
	if (!Section.TryGetString(TEXT("BuildingId"), ReadId) || ReadId.IsEmpty() || ReadId.Len() > SaveValidation::MaxSavedStringLength)
	{
		return false;
	}

	// A building at 0 health is already destroyed and never saved: the ratio is in ]0, 1]
	float ReadHealth = 0.0f;
	bool bReadTouched = false;
	if (!Section.TryGetFloat(TEXT("Health"), ReadHealth, UE_SMALL_NUMBER, 1.0f) || !Section.TryGetBool(TEXT("Touched"), bReadTouched))
	{
		return false;
	}

	BuildingId = FName(*ReadId);
	RestoredHealth = ReadHealth;
	bRestoredTouched = bReadTouched;
	bRestoredFromSave = true;
	return true;
}
