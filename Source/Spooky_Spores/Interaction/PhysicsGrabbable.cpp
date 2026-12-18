// Fill out your copyright notice in the Description page of Project Settings.


#include "Interaction/PhysicsGrabbable.h"

#include "Components/StaticMeshComponent.h"
#include "GameSave/SaveValidation.h"
#include "Save/SaveSubsystem.h"

// Sets default values
APhysicsGrabbable::APhysicsGrabbable()
{
	PrimaryActorTick.bCanEverTick = false;
	
	MeshComponent = CreateDefaultSubobject<UStaticMeshComponent>("MeshComponent");
	SetRootComponent(MeshComponent);
	MeshComponent->SetCollisionProfileName(TEXT("PhysicsInteractable"));
	MeshComponent->SetSimulatePhysics(true);
}

UPrimitiveComponent* APhysicsGrabbable::GetGrabbableComponent_Implementation() const
{
	return MeshComponent;
}

void APhysicsGrabbable::BeginPlay()
{
	Super::BeginPlay();

	if (USaveSubsystem* SaveSubsystem = USaveSubsystem::Get(this))
	{
		SaveSubsystem->RegisterParticipant(this);
	}
}

void APhysicsGrabbable::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (USaveSubsystem* SaveSubsystem = USaveSubsystem::Get(this))
	{
		SaveSubsystem->UnregisterParticipant(this);
	}

	Super::EndPlay(EndPlayReason);
}

FName APhysicsGrabbable::GetSaveKey() const
{
	return SaveKeys::ForPlacedActor(TEXT("Grabbable"), this);
}

int32 APhysicsGrabbable::GetSaveVersion() const
{
	return 1;
}

void APhysicsGrabbable::WriteSave(FSaveSection& Section) const
{
	Section.SetString(TEXT("Class"), GetClass()->GetPathName());
	Section.SetVector(TEXT("Location"), GetActorLocation());
	SaveValidation::SetRotation(Section, TEXT("Rotation"), GetActorRotation());
}

bool APhysicsGrabbable::ReadSave(const FSaveSection& Section, int32 SavedVersion)
{
	// Everything is validated before anything is changed. The class is checked: a replaced actor never receives another one's state.
	FString SavedClass;
	FVector ReadLocation = FVector::ZeroVector;
	FRotator ReadRotation = FRotator::ZeroRotator;
	if (!Section.TryGetString(TEXT("Class"), SavedClass) || SavedClass != GetClass()->GetPathName()
		|| !SaveValidation::TryGetLocation(Section, TEXT("Location"), ReadLocation)
		|| !SaveValidation::TryGetRotation(Section, TEXT("Rotation"), ReadRotation))
	{
		return false;
	}

	SetActorLocationAndRotation(ReadLocation, ReadRotation, false, nullptr, ETeleportType::TeleportPhysics);
	MeshComponent->SetPhysicsLinearVelocity(FVector::ZeroVector);
	MeshComponent->SetPhysicsAngularVelocityInDegrees(FVector::ZeroVector);
	MeshComponent->WakeRigidBody();
	return true;
}
