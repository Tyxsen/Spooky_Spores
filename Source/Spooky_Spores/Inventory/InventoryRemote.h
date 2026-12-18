// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Interaction/Interactable.h"
#include "InventoryRemote.generated.h"

class UStaticMeshComponent;

/**
 * The remote control of the shared inventory: interacting with it opens the inventory screen from anywhere it stands.
 * Stateless: it knows neither the inventory nor the tabs, only the Id of the screen to open.
 * Deliberately not IDestructible / IGrabbable and without health: enemies never target it.
 */
UCLASS()
class SPOOKY_SPORES_API AInventoryRemote : public AActor, public IInteractable
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	AInventoryRemote();

	// Opens the screen on the controller of the interacting pawn (OpenUI, not ToggleUI: Tab closes it). Does nothing without a player controller.
	virtual void OnInteract_Implementation(AActor* InteractingActor) override;

	// Right click on the placed remote: opens the inventory screen on the Inventory tab (the controller refuses while an exclusive screen is open).
	virtual bool OnSecondaryInteract_Implementation(AActor* InteractingActor) override;

// -----------PROPERTIES-----------
public:
	// Id of the UIEntries entry to open.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Inventory|Remote")
	FName ScreenId = "Inventory";

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Inventory|Remote")
	TObjectPtr<UStaticMeshComponent> Mesh;
};
