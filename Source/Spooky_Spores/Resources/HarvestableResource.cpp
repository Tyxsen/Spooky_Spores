// Fill out your copyright notice in the Description page of Project Settings.


#include "Resources/HarvestableResource.h"
#include "Engine/World.h"
#include "Health/HealthComponent.h"
#include "Resources/HarvestedNodesSubsystem.h"
#include "Resources/ResourceDrop.h"

// Sets default values
AHarvestableResource::AHarvestableResource()
{
 	// Set this actor to call Tick() every frame.  You can turn this off to improve performance if you don't need it.
	PrimaryActorTick.bCanEverTick = false;

	MeshComponent = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("MeshComponent"));
	SetRootComponent(MeshComponent);
	MeshComponent->SetCollisionProfileName(TEXT("PhysicsInteractable"));
}

void AHarvestableResource::BeginPlay()
{
	Super::BeginPlay();

	if (UHealthComponent* Health = FindComponentByClass<UHealthComponent>())
		Health->OnDeath.AddDynamic(this, &AHarvestableResource::HandleHealthDepleted);

	if (UHarvestedNodesSubsystem* Nodes = GetWorld()->GetSubsystem<UHarvestedNodesSubsystem>())
	{
		Nodes->RegisterNode(this);
	}
}

void AHarvestableResource::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	// The world can already be gone when the actor ends play with the world
	if (const UWorld* World = GetWorld())
	{
		if (UHarvestedNodesSubsystem* Nodes = World->GetSubsystem<UHarvestedNodesSubsystem>())
		{
			Nodes->UnregisterNode(this);
		}
	}

	Super::EndPlay(EndPlayReason);
}

void AHarvestableResource::OnInteract_Implementation(AActor* InteractingActor)
{
	OnPrimaryInteract_Implementation(InteractingActor);
}

EPrimaryInteractResult AHarvestableResource::OnPrimaryInteract_Implementation(AActor* InteractingActor)
{
	if (FindComponentByClass<UHealthComponent>()) return EPrimaryInteractResult::Ignored;

	HarvestAndDestroy();
	return EPrimaryInteractResult::Performed;
}

void AHarvestableResource::HandleHealthDepleted()
{
	HarvestAndDestroy();
}

void AHarvestableResource::HarvestAndDestroy()
{
	MeshComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	AResourceDrop::SpawnDrops(GetWorld(), Drops, GetActorLocation(), DropSpawnRadius);

	// Announced before Destroy: the EndPlay that follows is then never taken for a harvest (a world teardown ends play too)
	if (UHarvestedNodesSubsystem* Nodes = GetWorld()->GetSubsystem<UHarvestedNodesSubsystem>())
	{
		Nodes->NotifyHarvested(this);
	}
	Destroy();
}
