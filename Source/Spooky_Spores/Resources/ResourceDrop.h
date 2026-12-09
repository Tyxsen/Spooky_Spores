// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Resources/ResourceTypes.h"
#include "Save/SaveParticipant.h"
#include "ResourceDrop.generated.h"

class APawn;

// Also a dynamic save participant (spawned at runtime, no key): registers itself at BeginPlay, leaves at EndPlay.
UCLASS()
class SPOOKY_SPORES_API AResourceDrop : public AActor, public ISaveParticipant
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

	// Spawns one drop (one whole stack) of DropClass at Location, then gives it Impulse as a velocity change (cm/s). No random pop: the directed impulse replaces it.
	// Deferred spawn (type and amount are set before BeginPlay). Nullptr without world or class, or if the drop did not survive its BeginPlay.
	static AResourceDrop* SpawnDropAt(UWorld* World, TSubclassOf<AResourceDrop> DropClass, EResourceType Type, int32 InAmount,
							const FVector& Location, const FVector& Impulse);

	EResourceType GetDropType() const { return DropType; }
	int32 GetAmount() const { return Amount; }
	bool HasLanded() const { return bHasLanded; }

	// ISaveParticipant: { Type (enum name), Amount, Landed, LifeRemaining }. No key (dynamic actor).
	// ReadSave runs before BeginPlay (deferred spawn); it validates everything, then sets the restore flags that BeginPlay reads.
	virtual FName GetSaveKey() const override;
	virtual int32 GetSaveVersion() const override;
	virtual void WriteSave(FSaveSection& Section) const override;
	virtual bool ReadSave(const FSaveSection& Section, int32 SavedVersion) override;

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

	// Same for the hotbar (spending from it frees room too).
	UFUNCTION()
	void OnHotbarSlotChanged(int32 SlotIndex);

	void EnablePickup();

	// Credits the whole drop to the player's stock (hotbar and inventory) and destroys it, if Actor is a player pawn and everything fits.
	// Otherwise the drop stays, and a player pawn is remembered to be retried when the inventory or the hotbar changes.
	bool TryCollect(AActor* Actor);

	// Forgets the waiting pawn and unsubscribes from the inventory and the hotbar (no effect if not waiting).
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

	// Player pawn whose pickup was refused for lack of room: retried on every inventory or hotbar change while it overlaps the drop.
	TWeakObjectPtr<APawn> WaitingPawn;

	// True while TryCollect runs: the inventory and hotbar broadcasts of our own credit must not re-enter it.
	bool bIsCollecting = false;

	bool bCanBePickedUp = false;
	bool bHasLanded = false;

	// Set by SpawnDropAt before FinishSpawning: BeginPlay then skips the random pop (the thrown drop only gets the directed impulse).
	bool bSkipRandomPop = false;

	// Set by ReadSave: BeginPlay then skips the pop impulse and the pickup delay, and keeps a landed drop at rest.
	bool bRestoredFromSave = false;

	// Saved remaining lifetime (> 0), applied instead of DropLifetime. 0 = none saved: a restored drop does not expire.
	float RestoredLifeRemaining = 0.0f;

	FTimerHandle PickupTimerHandle;
};
