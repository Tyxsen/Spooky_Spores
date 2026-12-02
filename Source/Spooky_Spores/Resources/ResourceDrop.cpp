// Fill out your copyright notice in the Description page of Project Settings.


#include "Resources/ResourceDrop.h"
#include "GameFramework/Pawn.h"
#include "TimerManager.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "Inventory/BaseInventorySubsystem.h"
#include "Templates/UnrealTemplate.h"

// Sets default values
AResourceDrop::AResourceDrop()
{
 	// Set this actor to call Tick() every frame.  You can turn this off to improve performance if you don't need it.
	PrimaryActorTick.bCanEverTick = false;

	MeshComponent = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("MeshComponent"));
	SetRootComponent(MeshComponent);
	MeshComponent->SetCollisionProfileName(TEXT("ResourceDrop"));
	MeshComponent->SetSimulatePhysics(true);
	MeshComponent->SetGenerateOverlapEvents(true);
	MeshComponent->SetNotifyRigidBodyCollision(true);
}

// Called when the game starts or when spawned
void AResourceDrop::BeginPlay()
{
	Super::BeginPlay();
	
	MeshComponent->OnComponentBeginOverlap.AddDynamic(this, &AResourceDrop::OnMeshOverlap);
	MeshComponent->OnComponentEndOverlap.AddDynamic(this, &AResourceDrop::OnMeshEndOverlap);
	MeshComponent->OnComponentHit.AddDynamic(this, &AResourceDrop::OnMeshHit);

	FVector DropVector = FMath::VRandCone(FVector::UpVector, FMath::DegreesToRadians(PopConeHalfAngle));
	DropVector *= PopStrength;
	MeshComponent->AddImpulse(DropVector, NAME_None, true);
	
	
	if (PickupDelay <= 0.0f)
	{
		EnablePickup();
	}
	else
	{
		GetWorldTimerManager().SetTimer(PickupTimerHandle, this, &AResourceDrop::EnablePickup, PickupDelay, false);
	}

	// Engine lifespan timer: cancelled by Destroy/EndPlay, so a collected drop never expires twice
	if (DropLifetime > 0.0f)
	{
		SetLifeSpan(DropLifetime);
	}
}

void AResourceDrop::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	// Expiry, collection or world teardown: never stay subscribed to the inventory
	StopWaitingForRoom();

	Super::EndPlay(EndPlayReason);
}

void AResourceDrop::OnMeshEndOverlap(UPrimitiveComponent* OverlappedComp, AActor* OtherActor,
	UPrimitiveComponent* OtherComp, int32 OtherBodyIndex)
{
	if (OtherActor && OtherActor == WaitingPawn.Get())
	{
		StopWaitingForRoom();
	}
}

void AResourceDrop::OnInventoryChanged(EResourceType Type, int32 NewCount)
{
	// Our own credit broadcasts too (bIsCollecting); a drop being destroyed must not collect again
	if (bIsCollecting || IsActorBeingDestroyed())
	{
		return;
	}

	APawn* Pawn = WaitingPawn.Get();
	// Overlap is tracked by events only: WaitingPawn is cleared by OnMeshEndOverlap, or becomes invalid if the pawn is destroyed
	if (!Pawn)
	{
		StopWaitingForRoom();
		return;
	}

	TryCollect(Pawn);
}

void AResourceDrop::OnMeshOverlap(UPrimitiveComponent* OverlappedComp, AActor* OtherActor,
	UPrimitiveComponent* OtherComp, int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult)
{
	if (!bCanBePickedUp) return;

	TryCollect(OtherActor);
}

void AResourceDrop::OnMeshHit(UPrimitiveComponent* HitComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp,
	FVector NormalImpulse, const FHitResult& Hit)
{
	if (Hit.ImpactNormal.Z < MinGroundNormalZ) return;
	if (bHasLanded) return;
	bHasLanded = true;
	
	MeshComponent->SetSimulatePhysics(false);
	SetActorRotation(FRotator(0.0f, GetActorRotation().Yaw, 0.0f));

	const FBoxSphereBounds& MeshBounds = MeshComponent->Bounds;
	const float BottomZ = MeshBounds.Origin.Z - MeshBounds.BoxExtent.Z;
	const float Difference = Hit.ImpactPoint.Z - BottomZ;
	AddActorWorldOffset(FVector(0.0f, 0.0f, Difference));
}

void AResourceDrop::InitializeDrop(EResourceType Type, int32 InAmount)
{
	DropType = Type;
	Amount = InAmount;
}

void AResourceDrop::SpawnDrops(UWorld* World, const TArray<FResourceDropEntry>& Entries, const FVector& Origin,
	float SpawnRadius)
{	
	for (const FResourceDropEntry& Drop : Entries)
	{
		if (!Drop.DropClass) continue;
		
		for (int32 i = 0; i < Drop.SpawnCount; ++i)
		{
			FVector RandomOffset(
				FMath::FRandRange(-SpawnRadius, SpawnRadius),
				FMath::FRandRange(-SpawnRadius, SpawnRadius),
				0.0f
			);
			FVector SpawnLocation = Origin + RandomOffset + FVector(0, 0, 50.0f);
			FTransform SpawnTransform(FRotator::ZeroRotator, SpawnLocation);
			
			AResourceDrop* NewDrop = World->SpawnActorDeferred<AResourceDrop>(Drop.DropClass, SpawnTransform);
			if (!NewDrop) continue;

			NewDrop->InitializeDrop(Drop.Type, Drop.Amount);
			NewDrop->FinishSpawning(SpawnTransform);
		}
	}
}

void AResourceDrop::EnablePickup()
{
	bCanBePickedUp = true;
	TArray<AActor*> OverlappedActors;
	MeshComponent->GetOverlappingActors(OverlappedActors, APawn::StaticClass());
	
	for (AActor* Actor : OverlappedActors)
	{
		if (TryCollect(Actor)) return;
	}
}

bool AResourceDrop::TryCollect(AActor* Actor)
{
	// Only the player picks drops up (enemies and servants have no player state)
	APawn* PlayerPawn = Cast<APawn>(Actor);
	if (!PlayerPawn || !PlayerPawn->IsPlayerControlled()) return false;

	UBaseInventorySubsystem* Inventory = GetWorld()->GetSubsystem<UBaseInventorySubsystem>();
	if (!Inventory) return false;

	// Collected at most once: the broadcast of our own credit below must not come back here
	if (bIsCollecting) return false;
	TGuardValue<bool> CollectingGuard(bIsCollecting, true);

	// Atomic: if the whole drop does not fit, it stays on the ground (until it expires), nothing is credited.
	// The player is remembered: the next inventory change retries while he still overlaps the drop (no polling).
	if (!Inventory->TryAddResource(DropType, Amount))
	{
		WaitingPawn = PlayerPawn;
		Inventory->OnResourceChanged.AddUniqueDynamic(this, &AResourceDrop::OnInventoryChanged);
		return false;
	}

	StopWaitingForRoom();
	Destroy();
	return true;
}

void AResourceDrop::StopWaitingForRoom()
{
	WaitingPawn.Reset();

	// The world can already be gone when the drop ends play with the world
	if (const UWorld* World = GetWorld())
	{
		if (UBaseInventorySubsystem* Inventory = World->GetSubsystem<UBaseInventorySubsystem>())
		{
			Inventory->OnResourceChanged.RemoveDynamic(this, &AResourceDrop::OnInventoryChanged);
		}
	}
}

