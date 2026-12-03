// Fill out your copyright notice in the Description page of Project Settings.


#include "Narrative/StoryTrigger.h"

#include "Save/SaveSubsystem.h"

// Sets default values
AStoryTrigger::AStoryTrigger()
{
	PrimaryActorTick.bCanEverTick = false;

	TriggerVolume = CreateDefaultSubobject<UBoxComponent>(FName("TriggerVolume"));
	SetRootComponent(TriggerVolume);
	TriggerVolume->SetCollisionProfileName(TEXT("Trigger"));
}

// Called when the game starts or when spawned
void AStoryTrigger::BeginPlay()
{
	Super::BeginPlay();
	TriggerVolume->OnComponentBeginOverlap.AddDynamic(this, &AStoryTrigger::OnBoxOverlap);

	// Registered at BeginPlay: a load is applied after every actor has begun play, so this trigger is there to receive it
	if (USaveSubsystem* SaveSubsystem = USaveSubsystem::Get(this))
	{
		SaveSubsystem->RegisterParticipant(this);
	}
}

void AStoryTrigger::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (USaveSubsystem* SaveSubsystem = USaveSubsystem::Get(this))
	{
		SaveSubsystem->UnregisterParticipant(this);
	}

	Super::EndPlay(EndPlayReason);
}

FName AStoryTrigger::GetSaveKey() const
{
	return SaveKeys::ForPlacedActor(TEXT("StoryTrigger"), this);
}

int32 AStoryTrigger::GetSaveVersion() const
{
	return 1;
}

void AStoryTrigger::WriteSave(FSaveSection& Section) const
{
	Section.SetString(TEXT("Class"), GetClass()->GetPathName());
	Section.SetBool(TEXT("Triggered"), bHasTriggered);
}

bool AStoryTrigger::ReadSave(const FSaveSection& Section, int32 SavedVersion)
{
	// The class is checked: a renamed or replaced actor must never receive another one's state
	FString SavedClass;
	bool bSavedTriggered = false;
	if (!Section.TryGetString(TEXT("Class"), SavedClass) || SavedClass != GetClass()->GetPathName()
		|| !Section.TryGetBool(TEXT("Triggered"), bSavedTriggered))
	{
		return false;
	}

	// Only the flag is restored: the story event already played in the saved game
	bHasTriggered = bSavedTriggered;
	return true;
}

void AStoryTrigger::OnBoxOverlap(UPrimitiveComponent* OverlappedComp, AActor* OtherActor, 
								UPrimitiveComponent* OtherComp, int32 OtherBodyIndex, 
								bool bFromSweep, const FHitResult& SweepResult)
{
	if (bHasTriggered) return;
	if (bTriggerOnce) return;
	
	APawn* Pawn = Cast<APawn>(OtherActor);
	if (!Pawn) return;
	
	bHasTriggered = true;
	OnStoryTriggered();
}
