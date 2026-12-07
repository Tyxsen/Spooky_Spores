// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Interaction/Grabbable.h"
#include "GameFramework/Actor.h"
#include "Save/SaveParticipant.h"
#include "PhysicsGrabbable.generated.h"

// Also a save participant (key "Grabbable.<actor name>"): { Class, Location, Rotation }, no velocity.
UCLASS()
class SPOOKY_SPORES_API APhysicsGrabbable : public AActor, public IGrabbable, public ISaveParticipant
{
	GENERATED_BODY()
	
public:	
	// Sets default values for this actor's properties
	APhysicsGrabbable();

protected:
	// Registered at BeginPlay (a load is applied after every actor has begun play), removed at EndPlay
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Physics")
	TObjectPtr<UStaticMeshComponent> MeshComponent;
	
public:
	virtual UPrimitiveComponent* GetGrabbableComponent_Implementation() const override;

	// ISaveParticipant. Reading teleports the object (physics included), zeroes its velocities and wakes it: an object that was
	// thrown or in the air comes back at its pose without speed and falls again.
	virtual FName GetSaveKey() const override;
	virtual int32 GetSaveVersion() const override;
	virtual void WriteSave(FSaveSection& Section) const override;
	virtual bool ReadSave(const FSaveSection& Section, int32 SavedVersion) override;
};
