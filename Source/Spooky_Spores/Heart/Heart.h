// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Enemies/Destructible.h"
#include "Save/SaveParticipant.h"
#include "Heart.generated.h"

class UHealthComponent;
class UStaticMeshComponent;

/**
 * The core of the base: the only way to lose. A destructible placed in the level (not a building): enemies target it like any
 * other destructible inside the base zone. When its health reaches 0 it hides, loses its collision and tells UHeartSubsystem.
 * The player is never hit by enemies, only the Heart is at stake. Its mesh is set in the Blueprint subclass.
 * Placed save participant (key "Heart.<actor name>"): { Class, Health (ratio) }.
 */
UCLASS()
class SPOOKY_SPORES_API AHeart : public AActor, public IDestructible, public ISaveParticipant
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	AHeart();

	virtual UHealthComponent* GetHealthComponent_Implementation() const override;

	// ISaveParticipant. A placed actor receives ReadSave after its BeginPlay: the health is set directly (never broadcasts OnDeath).
	// Health must be in [UE_SMALL_NUMBER, 1]: a dead Heart is never a state to restore.
	virtual FName GetSaveKey() const override;
	virtual int32 GetSaveVersion() const override;
	virtual void WriteSave(FSaveSection& Section) const override;
	virtual bool ReadSave(const FSaveSection& Section, int32 SavedVersion) override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	UFUNCTION()
	void HandleDeath();

// -----------PROPERTIES-----------
private:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Heart", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UStaticMeshComponent> MeshComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Heart", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UHealthComponent> HealthComponent;
};
