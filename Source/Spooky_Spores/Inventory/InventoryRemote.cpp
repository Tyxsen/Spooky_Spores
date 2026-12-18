// Fill out your copyright notice in the Description page of Project Settings.


#include "Inventory/InventoryRemote.h"

#include "Components/StaticMeshComponent.h"
#include "Core/Controller/Spooky_SporesPlayerController.h"
#include "GameFramework/Pawn.h"
#include "UI/InventoryScreenWidget.h"

AInventoryRemote::AInventoryRemote()
{
	PrimaryActorTick.bCanEverTick = false;

	Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	SetRootComponent(Mesh);
	// Required for the interaction trace to see it
	Mesh->SetCollisionProfileName(TEXT("PhysicsInteractable"));
}

void AInventoryRemote::OnInteract_Implementation(AActor* InteractingActor)
{
	const APawn* InteractingPawn = Cast<APawn>(InteractingActor);
	if (!InteractingPawn) return;

	if (ASpooky_SporesPlayerController* Controller = Cast<ASpooky_SporesPlayerController>(InteractingPawn->GetController()))
	{
		Controller->OpenUI(ScreenId);
	}
}

bool AInventoryRemote::OnSecondaryInteract_Implementation(AActor* InteractingActor)
{
	const APawn* InteractingPawn = Cast<APawn>(InteractingActor);
	if (!InteractingPawn) return false;

	ASpooky_SporesPlayerController* Controller = Cast<ASpooky_SporesPlayerController>(InteractingPawn->GetController());
	return Controller && Controller->OpenInventoryOnTab(EInventoryTab::Inventory);
}
