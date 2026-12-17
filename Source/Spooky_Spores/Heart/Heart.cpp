// Fill out your copyright notice in the Description page of Project Settings.


#include "Heart/Heart.h"

#include "Base/BaseZone.h"
#include "Base/BaseZoneSubsystem.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "GameSave/SaveValidation.h"
#include "Health/HealthComponent.h"
#include "Heart/HeartSubsystem.h"
#include "Save/SaveSubsystem.h"
#include "Spooky_Spores.h"

AHeart::AHeart()
{
	PrimaryActorTick.bCanEverTick = false;

	MeshComponent = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("MeshComponent"));
	SetRootComponent(MeshComponent);
	// Blocks everything but is not on the Interactable channel: the player's trace does not see it, his spells do not hurt it
	MeshComponent->SetCollisionProfileName(TEXT("BlockAll"));
	// The NavMesh carves around it, as around a building
	MeshComponent->SetCanEverAffectNavigation(true);

	HealthComponent = CreateDefaultSubobject<UHealthComponent>(TEXT("HealthComponent"));
}

UHealthComponent* AHeart::GetHealthComponent_Implementation() const
{
	return HealthComponent.Get();
}

void AHeart::BeginPlay()
{
	Super::BeginPlay();

	HealthComponent->OnDeath.AddDynamic(this, &AHeart::HandleDeath);

	if (UWorld* World = GetWorld())
	{
		if (UHeartSubsystem* Subsystem = World->GetSubsystem<UHeartSubsystem>())
		{
			Subsystem->RegisterHeart(this);
		}

		// Outside the base zone no enemy ever targets it: the defeat would be impossible
		const UBaseZoneSubsystem* ZoneSubsystem = World->GetSubsystem<UBaseZoneSubsystem>();
		const ABaseZone* Zone = ZoneSubsystem ? ZoneSubsystem->GetBaseZone() : nullptr;
		if (Zone && !Zone->IsPointInZone(GetActorLocation()))
		{
			UE_LOG(LogSpooky_Spores, Warning, TEXT("Heart '%s' is outside the base zone: enemies will never target it."), *GetName());
		}
	}

	// Registered at BeginPlay: a load is applied after every actor has begun play, so this Heart is there to receive it
	if (USaveSubsystem* SaveSubsystem = USaveSubsystem::Get(this))
	{
		SaveSubsystem->RegisterParticipant(this);
	}
}

void AHeart::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (USaveSubsystem* SaveSubsystem = USaveSubsystem::Get(this))
	{
		SaveSubsystem->UnregisterParticipant(this);
	}

	if (UWorld* World = GetWorld())
	{
		if (UHeartSubsystem* Subsystem = World->GetSubsystem<UHeartSubsystem>())
		{
			Subsystem->UnregisterHeart(this);
		}
	}

	Super::EndPlay(EndPlayReason);
}

void AHeart::HandleDeath()
{
	// Not destroyed: the level reloads after the defeat. Hidden and without collision, it is no longer a target (IsDead is true).
	MeshComponent->SetVisibility(false);
	MeshComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	if (UWorld* World = GetWorld())
	{
		if (UHeartSubsystem* Subsystem = World->GetSubsystem<UHeartSubsystem>())
		{
			Subsystem->NotifyHeartDestroyed(this);
		}
	}
}

FName AHeart::GetSaveKey() const
{
	return SaveKeys::ForPlacedActor(TEXT("Heart"), this);
}

int32 AHeart::GetSaveVersion() const
{
	return 1;
}

void AHeart::WriteSave(FSaveSection& Section) const
{
	Section.SetString(TEXT("Class"), GetClass()->GetPathName());
	Section.SetFloat(TEXT("Health"), HealthComponent->GetHealthPercent());
}

bool AHeart::ReadSave(const FSaveSection& Section, int32 SavedVersion)
{
	// Everything is validated before anything is changed. The class is checked: a replaced actor never receives another one's state.
	FString SavedClass;
	float ReadHealth = 0.0f;
	if (!Section.TryGetString(TEXT("Class"), SavedClass) || SavedClass != GetClass()->GetPathName()
		|| !Section.TryGetFloat(TEXT("Health"), ReadHealth, UE_SMALL_NUMBER, 1.0f))
	{
		return false;
	}

	HealthComponent->SetHealthPercent(ReadHealth);
	return true;
}
