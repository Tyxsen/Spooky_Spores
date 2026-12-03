// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Components/BoxComponent.h"
#include "Save/SaveParticipant.h"
#include "StoryTrigger.generated.h"

// A placed trigger; also a save participant (key "StoryTrigger.<actor name>"): saves whether it was triggered.
UCLASS()
class SPOOKY_SPORES_API AStoryTrigger : public AActor, public ISaveParticipant
{
	GENERATED_BODY()

public:
	// Sets default values for this actor's properties
	AStoryTrigger();

	// ISaveParticipant: { Class, Triggered }. Reading it never replays OnStoryTriggered.
	virtual FName GetSaveKey() const override;
	virtual int32 GetSaveVersion() const override;
	virtual void WriteSave(FSaveSection& Section) const override;
	virtual bool ReadSave(const FSaveSection& Section, int32 SavedVersion) override;

protected:
	// Called when the game starts or when spawned
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UFUNCTION()
	void OnBoxOverlap(UPrimitiveComponent* OverlappedComp, AActor* OtherActor, UPrimitiveComponent* OtherComp,
		int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult);

	UFUNCTION(BlueprintImplementableEvent, Category = "Story")
	void OnStoryTriggered();

public:
	UFUNCTION(BlueprintPure, Category = "Story")
	FText GetStoryText() const { return StoryText; }
	
protected:
	UPROPERTY(VisibleAnywhere, Category = "Story")
	UBoxComponent* TriggerVolume;

	UPROPERTY(EditAnywhere, Category = "Story")
	FText StoryText;

	UPROPERTY(EditAnywhere, Category = "Story")
	bool bTriggerOnce = true;

	bool bHasTriggered = false;

};
