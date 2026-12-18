// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "Enemies/Destructible.h"
#include "Save/SaveParticipant.h"
#include "Servants/ServantTask.h"
#include "Servant.generated.h"

class UHealthComponent;

// Resurrected servant spawned by the player from a Necrospore.
// Possessed by an AServantAIController as soon as it is spawned or placed: it wanders in the base zone.
// Destructible: enemies may target it. It dies (destroyed, no drop) when its health reaches 0.
// Also a dynamic save participant (spawned at runtime, no key): registers itself at BeginPlay, leaves at EndPlay.
UCLASS()
class SPOOKY_SPORES_API AServant : public ACharacter, public IDestructible, public ISaveParticipant
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	AServant();

	virtual UHealthComponent* GetHealthComponent_Implementation() const override;

	// Turns the servant towards Target (yaw only, instant), then applies AttackDamage to it. Ignored if Target is not valid.
	void Attack(AActor* Target);

	UFUNCTION(BlueprintPure, Category = "Combat")
	float GetAttackRange() const;

	UFUNCTION(BlueprintPure, Category = "Combat")
	float GetAttackInterval() const;

	// ISaveParticipant: { Task (enum name), Number, Health (ratio) }. Position and rotation are in the envelope of the save core.
	// ReadSave runs before BeginPlay (deferred spawn): it validates everything, then only sets the restore values that BeginPlay
	// applies (UHealthComponent::BeginPlay would otherwise reset the health to its maximum). The current work is not saved.
	virtual FName GetSaveKey() const override;
	virtual int32 GetSaveVersion() const override;
	virtual void WriteSave(FSaveSection& Section) const override;
	virtual bool ReadSave(const FSaveSection& Section, int32 SavedVersion) override;

protected:
	// Register in / unregister from the UServantSubsystem (task registry)
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	UFUNCTION()
	void HandleDeath();

// -----------PROPERTIES-----------
private:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Combat", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UHealthComponent> HealthComponent;

	UPROPERTY(EditAnywhere, Category = "Combat", meta = (AllowPrivateAccess = "true"))
	float AttackDamage = 15.0f;

	// Reach from the servant's capsule (closest point of the target's collision, 2D), like the enemy soldier.
	UPROPERTY(EditAnywhere, Category = "Combat", meta = (AllowPrivateAccess = "true", ClampMin = "0.0"))
	float AttackRange = 100.0f;

	// Time between two hits
	UPROPERTY(EditAnywhere, Category = "Combat", meta = (AllowPrivateAccess = "true", ClampMin = "0.1"))
	float AttackInterval = 1.2f;

	// Set by ReadSave, read by BeginPlay (after Super::BeginPlay, which resets the health)
	bool bRestoredFromSave = false;
	EServantTask RestoredTask = EServantTask::Unassigned;
	int32 RestoredNumber = 0;
	float RestoredHealth = 1.0f;
};
