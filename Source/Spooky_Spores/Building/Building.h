// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Enemies/Destructible.h"
#include "Save/SaveParticipant.h"
#include "Building.generated.h"

class UHealthComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UStaticMeshComponent;

/**
 * A building the player constructs on the base grid (wall, field...). Its mesh is set in the Blueprint subclass.
 * Destructible: enemies may target it; it is destroyed (nothing refunded) when its health reaches 0.
 * Registers itself in UBuildingSubsystem at BeginPlay (that is what occupies its cells) and is a dynamic save participant.
 * A preview (placement ghost) has no collision, no health, is never registered and never saved.
 */
UCLASS()
class SPOOKY_SPORES_API ABuilding : public AActor, public IDestructible, public ISaveParticipant
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	ABuilding();

	// Call between SpawnActorDeferred and FinishSpawning (before BeginPlay): sets which catalog entry this building is.
	void InitializeBuilding(FName InBuildingId);

	// Same, for a placement ghost: no collision, no health, not registered, not saved. The two materials are the overlays
	// of SetPreviewState; the ghost starts valid.
	void InitializePreview(FName InBuildingId, UMaterialInterface* InValidMaterial, UMaterialInterface* InInvalidMaterial);

	// Ghost overlay: valid (green) or invalid (red). No effect on a real building.
	void SetPreviewState(bool bValid);

	// Repair mode: shows OverlayOrNull as an overlay whose scalar parameter "HealthRatio" follows the health (1 = full, 0 = nearly dead),
	// updated at every health change while shown. Nullptr removes it. No effect on a preview. The material is the caller's choice
	// (UBuildPlacementComponent::HealthOverlayMaterial): the building owns only its dynamic instance.
	void SetHealthTint(UMaterialInterface* OverlayOrNull);

	// Relocation: shows OverlayOrNull as an overlay on the building being moved (the caller's material, used as is). Nullptr removes it.
	// No effect on a preview. Shares the overlay slot with SetHealthTint: the repair and the relocation never run together.
	void SetMovingTint(UMaterialInterface* OverlayOrNull);

	FName GetBuildingId() const { return BuildingId; }
	bool IsPreview() const { return bIsPreview; }

	// True from the first loss of health, never set back (repairing does not change it): a demolition refunds only an untouched building.
	bool IsTouched() const { return bTouched; }

	// Nullptr for a preview: enemies ignore it.
	virtual UHealthComponent* GetHealthComponent_Implementation() const override;

	// ISaveParticipant: { BuildingId, Health (ratio), Touched }. Position and rotation are in the envelope of the save core.
	// ReadSave runs before BeginPlay (deferred spawn): it validates everything, then only sets the restore values that
	// BeginPlay applies (UHealthComponent::BeginPlay would otherwise reset the health to its maximum).
	virtual FName GetSaveKey() const override;
	virtual int32 GetSaveVersion() const override;
	virtual void WriteSave(FSaveSection& Section) const override;
	virtual bool ReadSave(const FSaveSection& Section, int32 SavedVersion) override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	UFUNCTION()
	void HandleHealthChanged(float NewHealth, float MaxHealth);

	UFUNCTION()
	void HandleDeath();

// -----------PROPERTIES-----------
private:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Building", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UStaticMeshComponent> MeshComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Building", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UHealthComponent> HealthComponent;

	UPROPERTY(VisibleInstanceOnly, Category = "Building")
	FName BuildingId = NAME_None;

	UPROPERTY(VisibleInstanceOnly, Category = "Building")
	bool bTouched = false;

	bool bIsPreview = false;

	UPROPERTY()
	TObjectPtr<UMaterialInterface> PreviewValidMaterial = nullptr;

	UPROPERTY()
	TObjectPtr<UMaterialInterface> PreviewInvalidMaterial = nullptr;

	// Dynamic instance of the health overlay while the repair mode tints this building, nullptr otherwise.
	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> HealthTintMaterial = nullptr;

	// Set by ReadSave, read by BeginPlay (after Super::BeginPlay, which resets the health)
	bool bRestoredFromSave = false;
	float RestoredHealth = 1.0f;
	bool bRestoredTouched = false;
};
