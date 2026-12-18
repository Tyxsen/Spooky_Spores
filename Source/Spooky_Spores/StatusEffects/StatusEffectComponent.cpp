// Fill out your copyright notice in the Description page of Project Settings.

#include "StatusEffects/StatusEffectComponent.h"
#include "StatusEffects/StatusEffectDefinition.h"
#include "Components/MeshComponent.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Character.h"
#include "GameFramework/Controller.h"
#include "GameFramework/DamageType.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Spooky_Spores.h"

namespace
{
	// Float tolerance for "the interval / the duration has elapsed": steps of 0.05 s do not sum exactly to 1.0 or 3.0.
	constexpr float StatusEffectTimeTolerance = 1e-4f;

	// Vector parameter of the tint material that receives the effect colour.
	const FName StatusEffectTintParameterName(TEXT("TintColor"));

	// Number of damage ticks one application gives. The epsilon absorbs 5.0 / 1.0 style divisions landing just under the integer.
	int32 StatusEffectComputeTickCount(const UStatusEffectDefinition& Definition)
	{
		if (Definition.TickInterval <= 0.0f) return 0;
		return FMath::FloorToInt(Definition.Duration / Definition.TickInterval + 1e-4f);
	}
}

UStatusEffectComponent::UStatusEffectComponent()
{
	// Ticks only while an effect is active (see UpdateTickEnabled).
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
}

void UStatusEffectComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	// No broadcast: the owner is going away, nobody must react (and nothing may deal damage afterwards).
	ActiveEffects.Empty();
	SetComponentTickEnabled(false);

	Super::EndPlay(EndPlayReason);
}

bool UStatusEffectComponent::ApplyEffect(const UStatusEffectDefinition* Effect, AActor* DamageCauser, AController* InstigatorController)
{
	const AActor* Owner = GetOwner();
	if (!Effect || !IsValid(Owner) || Owner->IsActorBeingDestroyed()) return false;

	for (const UStatusEffectDefinition* Cancelled : Effect->CancelsEffects)
	{
		// An effect never cancels itself
		if (Cancelled && Cancelled != Effect)
		{
			RemoveEffect(Cancelled);
		}
	}

	if (FActiveStatusEffect* Existing = FindActive(Effect))
	{
		Existing->RemainingTime = Effect->Duration;
		Existing->TickAccumulator = 0.0f;
		Existing->TicksRemaining = StatusEffectComputeTickCount(*Effect);
		Existing->DamageCauser = DamageCauser;
		Existing->InstigatorController = InstigatorController;
		return true;
	}

	FActiveStatusEffect& Added = ActiveEffects.AddDefaulted_GetRef();
	// The array stores a non-const pointer for the garbage collector; the effect is never modified through it.
	Added.Definition = const_cast<UStatusEffectDefinition*>(Effect);
	Added.RemainingTime = Effect->Duration;
	Added.TicksRemaining = StatusEffectComputeTickCount(*Effect);
	Added.DamageCauser = DamageCauser;
	Added.InstigatorController = InstigatorController;

	UpdateTickEnabled();
	UpdateTint();
	OnEffectStarted.Broadcast(Effect);
	return true;
}

bool UStatusEffectComponent::RemoveEffect(const UStatusEffectDefinition* Effect)
{
	if (!FindActive(Effect)) return false;

	EndEffect(Effect);
	return true;
}

bool UStatusEffectComponent::HasEffect(const UStatusEffectDefinition* Effect) const
{
	return FindActive(Effect) != nullptr;
}

float UStatusEffectComponent::GetRemainingTime(const UStatusEffectDefinition* Effect) const
{
	const FActiveStatusEffect* Active = FindActive(Effect);
	return Active ? FMath::Max(0.0f, Active->RemainingTime) : 0.0f;
}

bool UStatusEffectComponent::IsMovementBlocked() const
{
	for (const FActiveStatusEffect& Active : ActiveEffects)
	{
		if (Active.Definition && Active.Definition->bBlocksMovement) return true;
	}
	return false;
}

bool UStatusEffectComponent::IsAttackBlocked() const
{
	for (const FActiveStatusEffect& Active : ActiveEffects)
	{
		if (Active.Definition && Active.Definition->bBlocksAttacks) return true;
	}
	return false;
}

float UStatusEffectComponent::GetAttackMissChance() const
{
	float Highest = 0.0f;
	for (const FActiveStatusEffect& Active : ActiveEffects)
	{
		if (Active.Definition) Highest = FMath::Max(Highest, Active.Definition->MissChance);
	}
	return Highest;
}

bool UStatusEffectComponent::GetActiveTintColor(FLinearColor& OutColor) const
{
	// The effect applied last wins: ActiveEffects keeps the order of first application.
	for (int32 Index = ActiveEffects.Num() - 1; Index >= 0; --Index)
	{
		const UStatusEffectDefinition* Definition = ActiveEffects[Index].Definition;
		if (Definition && Definition->bTintsOwner)
		{
			OutColor = Definition->TintColor;
			return true;
		}
	}
	return false;
}

void UStatusEffectComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	// Snapshot: a tick can end an effect (or destroy the owner), which edits ActiveEffects under our feet.
	TArray<const UStatusEffectDefinition*> Snapshot;
	for (const FActiveStatusEffect& Active : ActiveEffects)
	{
		Snapshot.Add(Active.Definition);
	}

	for (const UStatusEffectDefinition* Effect : Snapshot)
	{
		if (!AdvanceEffect(Effect, DeltaTime)) return;
	}

	UpdateTickEnabled();
}

FActiveStatusEffect* UStatusEffectComponent::FindActive(const UStatusEffectDefinition* Effect)
{
	return ActiveEffects.FindByPredicate([Effect](const FActiveStatusEffect& Active) { return Active.Definition == Effect; });
}

const FActiveStatusEffect* UStatusEffectComponent::FindActive(const UStatusEffectDefinition* Effect) const
{
	return ActiveEffects.FindByPredicate([Effect](const FActiveStatusEffect& Active) { return Active.Definition == Effect; });
}

bool UStatusEffectComponent::AdvanceEffect(const UStatusEffectDefinition* Effect, float DeltaTime)
{
	FActiveStatusEffect* Active = FindActive(Effect);
	if (!Active) return true;

	Active->RemainingTime -= DeltaTime;
	Active->TickAccumulator += DeltaTime;
	const bool bExpired = Active->RemainingTime <= StatusEffectTimeTolerance;

	// An expired effect deals the ticks it still owes (the last one can fall a float error after the end): the count is
	// the integer TicksRemaining, never a float comparison.
	while (true)
	{
		Active = FindActive(Effect);
		if (!Active || Active->TicksRemaining <= 0) break;

		const bool bTickDue = Active->TickAccumulator + StatusEffectTimeTolerance >= Effect->TickInterval;
		if (!bTickDue && !bExpired) break;

		Active->TickAccumulator = FMath::Max(0.0f, Active->TickAccumulator - Effect->TickInterval);
		--Active->TicksRemaining;

		// Copied before the call: the damage may kill the owner, which empties ActiveEffects.
		AActor* Causer = Active->DamageCauser.Get();
		AController* DamageInstigator = Active->InstigatorController.Get();
		UGameplayStatics::ApplyDamage(GetOwner(), Effect->TickDamage, DamageInstigator, Causer, UDamageType::StaticClass());

		// A fatal tick destroys the owner (OnDeath -> Destroy) and this component with it: touch nothing more.
		if (!IsValid(this)) return false;
	}

	if (bExpired && FindActive(Effect))
	{
		EndEffect(Effect);
		if (!IsValid(this)) return false;
	}
	return true;
}

void UStatusEffectComponent::EndEffect(const UStatusEffectDefinition* Effect)
{
	ActiveEffects.RemoveAll([Effect](const FActiveStatusEffect& Active) { return Active.Definition == Effect; });

	// Tick state first: a listener of OnEffectEnded may apply a new effect or destroy the owner.
	UpdateTickEnabled();
	UpdateTint();
	OnEffectEnded.Broadcast(Effect);
}

void UStatusEffectComponent::UpdateTickEnabled()
{
	SetComponentTickEnabled(!ActiveEffects.IsEmpty());
}

UMeshComponent* UStatusEffectComponent::FindOwnerMesh() const
{
	AActor* Owner = GetOwner();
	if (!Owner) return nullptr;

	if (const ACharacter* OwnerCharacter = Cast<ACharacter>(Owner))
	{
		return OwnerCharacter->GetMesh();
	}
	return Owner->FindComponentByClass<UMeshComponent>();
}

void UStatusEffectComponent::UpdateTint()
{
	UMeshComponent* Mesh = FindOwnerMesh();

	FLinearColor Color;
	if (GetActiveTintColor(Color))
	{
		if (!Mesh || !TintMaterial)
		{
			// Warning, never Error: a missing configuration must not fail a spec that spawns the owner.
			UE_LOG(LogSpooky_Spores, Warning, TEXT("%s: a tinting status effect is active but the owner has no mesh or no TintMaterial."),
				*GetNameSafe(GetOwner()));
			return;
		}

		// Remembered once, before the first tint: the mesh may carry its own overlay (the skeletal mesh asset can provide one).
		if (!bIsTinted)
		{
			OriginalOverlay = Mesh->GetOverlayMaterial();
			bIsTinted = true;
		}

		if (!TintInstance)
		{
			TintInstance = UMaterialInstanceDynamic::Create(TintMaterial, this);
		}
		TintInstance->SetVectorParameterValue(StatusEffectTintParameterName, Color);
		Mesh->SetOverlayMaterial(TintInstance);
		return;
	}

	// No tinting effect left: give the mesh its original overlay back.
	if (bIsTinted)
	{
		if (Mesh)
		{
			Mesh->SetOverlayMaterial(OriginalOverlay);
		}
		OriginalOverlay = nullptr;
		bIsTinted = false;
	}
}
