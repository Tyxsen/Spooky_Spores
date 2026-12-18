// Fill out your copyright notice in the Description page of Project Settings.


#include "Resources/ResourceDrop.h"
#include "GameFramework/Pawn.h"
#include "TimerManager.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "Inventory/BaseInventorySubsystem.h"
#include "Inventory/HotbarSubsystem.h"
#include "Resources/ResourceTypeParsing.h"
#include "Save/SaveSubsystem.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/Class.h"

namespace
{
	// Bounds checked when a saved drop is read back (the file is untrusted)
	constexpr int32 MaxSavedDropAmount = 10000;
	constexpr float MaxSavedLifeRemaining = 86400.0f;
}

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

	if (bRestoredFromSave)
	{
		// Restored from a save: no pop (a landed drop stays exactly where it was saved, an airborne one just falls),
		// and no pickup delay (the player has already waited for it in the saved game)
		if (bHasLanded)
		{
			MeshComponent->SetSimulatePhysics(false);
		}
		EnablePickup();
	}
	else
	{
		// A thrown drop (SpawnDropAt) has its own directed impulse: no random pop on top of it
		if (!bSkipRandomPop)
		{
			FVector DropVector = FMath::VRandCone(FVector::UpVector, FMath::DegreesToRadians(PopConeHalfAngle));
			DropVector *= PopStrength;
			MeshComponent->AddImpulse(DropVector, NAME_None, true);
		}

		if (PickupDelay <= 0.0f)
		{
			EnablePickup();
		}
		else
		{
			GetWorldTimerManager().SetTimer(PickupTimerHandle, this, &AResourceDrop::EnablePickup, PickupDelay, false);
		}
	}

	// Engine lifespan timer: cancelled by Destroy/EndPlay, so a collected drop never expires twice.
	// A restored drop gets the time it had left when saved, never the full duration again.
	if (bRestoredFromSave)
	{
		if (RestoredLifeRemaining > 0.0f)
		{
			SetLifeSpan(RestoredLifeRemaining);
		}
	}
	else if (DropLifetime > 0.0f)
	{
		SetLifeSpan(DropLifetime);
	}

	// The drop can be destroyed by the pickup above (EnablePickup): register only if it is still alive
	if (!IsActorBeingDestroyed())
	{
		if (USaveSubsystem* SaveSubsystem = USaveSubsystem::Get(this))
		{
			SaveSubsystem->RegisterDynamicActor(this);
		}
	}
}

void AResourceDrop::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (USaveSubsystem* SaveSubsystem = USaveSubsystem::Get(this))
	{
		SaveSubsystem->UnregisterDynamicActor(this);
	}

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

void AResourceDrop::OnHotbarSlotChanged(int32 SlotIndex)
{
	// Same rules as OnInventoryChanged
	if (bIsCollecting || IsActorBeingDestroyed())
	{
		return;
	}

	APawn* Pawn = WaitingPawn.Get();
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

FName AResourceDrop::GetSaveKey() const
{
	// Dynamic actor: stored in the "Dynamic" list of the file, not in a keyed section
	return NAME_None;
}

int32 AResourceDrop::GetSaveVersion() const
{
	return 1;
}

void AResourceDrop::WriteSave(FSaveSection& Section) const
{
	Section.SetString(TEXT("Type"), StaticEnum<EResourceType>()->GetNameStringByValue(static_cast<int64>(DropType)));
	Section.SetInt(TEXT("Amount"), Amount);
	Section.SetBool(TEXT("Landed"), bHasLanded);

	// GetLifeSpan is the time left on the engine timer, and 0 when there is no timer (never expires): nothing to write then
	const float LifeRemaining = GetLifeSpan();
	if (DropLifetime > 0.0f && LifeRemaining > 0.0f)
	{
		Section.SetFloat(TEXT("LifeRemaining"), LifeRemaining);
	}
}

bool AResourceDrop::ReadSave(const FSaveSection& Section, int32 SavedVersion)
{
	// Everything is validated before anything is changed
	FString TypeName;
	if (!Section.TryGetString(TEXT("Type"), TypeName))
	{
		return false;
	}
	EResourceType ReadType = EResourceType::Seed;
	if (!ResourceTypeParsing::TryParse(TypeName, ReadType))
	{
		return false;
	}

	int32 ReadAmount = 0;
	bool bReadLanded = false;
	if (!Section.TryGetInt(TEXT("Amount"), ReadAmount, 1, MaxSavedDropAmount) || !Section.TryGetBool(TEXT("Landed"), bReadLanded))
	{
		return false;
	}

	// LifeRemaining is optional (absent = never expires), but when present it must be in ]0, 86400]:
	// 0 would cancel the expiry timer, a negative or huge value is not a time this game can have written
	float ReadLifeRemaining = 0.0f;
	if (Section.HasField(TEXT("LifeRemaining"))
		&& !Section.TryGetFloat(TEXT("LifeRemaining"), ReadLifeRemaining, UE_SMALL_NUMBER, MaxSavedLifeRemaining))
	{
		return false;
	}

	DropType = ReadType;
	Amount = ReadAmount;
	bHasLanded = bReadLanded;
	RestoredLifeRemaining = ReadLifeRemaining;
	bRestoredFromSave = true;
	return true;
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

AResourceDrop* AResourceDrop::SpawnDropAt(UWorld* World, TSubclassOf<AResourceDrop> DropClass, EResourceType Type, int32 InAmount,
	const FVector& Location, const FVector& Impulse)
{
	if (!World || !DropClass)
	{
		return nullptr;
	}

	const FTransform SpawnTransform(FRotator::ZeroRotator, Location);
	AResourceDrop* NewDrop = World->SpawnActorDeferred<AResourceDrop>(DropClass, SpawnTransform);
	if (!NewDrop)
	{
		return nullptr;
	}

	NewDrop->InitializeDrop(Type, InAmount);
	// Set before FinishSpawning (BeginPlay reads it): the directed impulse below replaces the random pop
	NewDrop->bSkipRandomPop = true;
	NewDrop->FinishSpawning(SpawnTransform);

	// BeginPlay has run: the drop may already be gone (collected at once), and its body exists to take the impulse.
	// Same velocity-change mode as the pop of BeginPlay.
	if (!IsValid(NewDrop))
	{
		return nullptr;
	}
	NewDrop->MeshComponent->AddImpulse(Impulse, NAME_None, true);
	return NewDrop;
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
	UHotbarSubsystem* Hotbar = GetWorld()->GetSubsystem<UHotbarSubsystem>();
	if (!Inventory || !Hotbar) return false;

	// Collected at most once: the broadcast of our own credit below must not come back here
	if (bIsCollecting) return false;
	TGuardValue<bool> CollectingGuard(bIsCollecting, true);

	// Atomic over both containers: if the whole drop does not fit, it stays on the ground (until it expires), nothing is credited.
	// The player is remembered: the next inventory or hotbar change retries while he still overlaps the drop (no polling).
	if (!Hotbar->TryAddPlayerResource(DropType, Amount))
	{
		WaitingPawn = PlayerPawn;
		Inventory->OnResourceChanged.AddUniqueDynamic(this, &AResourceDrop::OnInventoryChanged);
		Hotbar->OnHotbarChanged.AddUniqueDynamic(this, &AResourceDrop::OnHotbarSlotChanged);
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
		if (UHotbarSubsystem* Hotbar = World->GetSubsystem<UHotbarSubsystem>())
		{
			Hotbar->OnHotbarChanged.RemoveDynamic(this, &AResourceDrop::OnHotbarSlotChanged);
		}
	}
}

