// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Resources/ResourceTypes.h"
#include "ResourceDrop.generated.h"

class APawn;

UCLASS()
class SPOOKY_SPORES_API AResourceDrop : public AActor
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:	
	// Sets default values for this actor's properties
	AResourceDrop();

	UFUNCTION(BlueprintCallable, Category = "Resources")
	void InitializeDrop(EResourceType Type, int32 InAmount);

	static void SpawnDrops(UWorld* World, const TArray<FResourceDropEntry>& Entries,
						const FVector& Origin, float SpawnRadius);

protected:
	// Called when the game starts or when spawned
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	UFUNCTION()
	void OnMeshOverlap(UPrimitiveComponent* OverlappedComp, AActor* OtherActor, UPrimitiveComponent* OtherComp, int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult);
	
	UFUNCTION()
	void OnMeshHit(UPrimitiveComponent* HitComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp, FVector NormalImpulse, const FHitResult& Hit);
	
	// The waiting player left the drop: no more retry.
	UFUNCTION()
	void OnMeshEndOverlap(UPrimitiveComponent* OverlappedComp, AActor* OtherActor, UPrimitiveComponent* OtherComp, int32 OtherBodyIndex);

	// The inventory changed while a player is waiting on this drop: tries again if he still overlaps it.
	UFUNCTION()
	void OnInventoryChanged(EResourceType Type, int32 NewCount);

	void EnablePickup();

	// Credits the whole drop to the inventory and destroys it, if Actor is a player pawn and everything fits.
	// Otherwise the drop stays, and a player pawn is remembered to be retried when the inventory changes.
	bool TryCollect(AActor* Actor);

	// Forgets the waiting pawn and unsubscribes from the inventory (no effect if not waiting).
	void StopWaitingForRoom();

// -----------PROPERTIES-----------
protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Resources")
	TObjectPtr<UStaticMeshComponent> MeshComponent;

	UPROPERTY(EditAnywhere, Category = "Resources|Pop")
	float PopStrength = 300.0f;

	UPROPERTY(EditAnywhere, Category = "Resources|Pop")
	float PopConeHalfAngle = 35.0f;

	UPROPERTY(EditAnywhere, Category = "Resources|Landing")
	float MinGroundNormalZ = 0.7f;

	UPROPERTY(EditAnywhere, Category = "Resources|Pickup")
	float PickupDelay = 0.5f;

	// Seconds before the drop despawns silently (no credit). <= 0 means it never despawns.
	UPROPERTY(EditAnywhere, Category = "Resources|Lifetime", meta = (ClampMin = "0.0", Units = "s"))
	float DropLifetime = 300.0f;

private:
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "Resources", meta = (AllowPrivateAccess = "true"))
	EResourceType DropType = EResourceType::Seed;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "Resources", meta = (AllowPrivateAccess = "true"))
	int32 Amount = 1;

	// Player pawn whose pickup was refused for lack of room: retried on every inventory change while it overlaps the drop.
	TWeakObjectPtr<APawn> WaitingPawn;

	// True while TryCollect runs: the inventory broadcast of our own credit must not re-enter it.
	bool bIsCollecting = false;

	bool bCanBePickedUp = false;
	bool bHasLanded = false;

	FTimerHandle PickupTimerHandle;
};
