// Test-only actors and listeners of the 5b-2 save Automation Specs (docs/specs/save-5b2.md, removed at merge).
// UHT does not accept a UCLASS inside #if WITH_DEV_AUTOMATION_TESTS, so the classes below are compiled in every configuration; they are
// NotBlueprintable / HideDropdown and never used by the game (same approach as SaveTestParticipants.h). Only the BODY that loads an engine
// asset is compiled out of a shipping build.
//
// - ATestSavePlayer: a concrete ASpooky_SporesCharacter (it is UCLASS(abstract), and CLASS_Abstract is not inherited) that carries the four
//   components the save of the player talks to (health, stamina, mana, grab) as default subobjects, so that they exist before BeginPlay.
// - ATestSaveBarePlayer: the same concrete pawn WITHOUT any of them ("a pawn without a health component reads and writes without error").
// - ATestSaveGrabbable: an APhysicsGrabbable whose mesh is an engine sphere that simulates physics (the real class has no mesh asset in C++).
// - USaveHealthListener: counts OnHealthChanged / OnDeath (a dynamic delegate can only call a UFUNCTION of a UObject).

#pragma once

#include "CoreMinimal.h"
#include "Components/StaticMeshComponent.h"
#include "Core/Character/Spooky_SporesCharacter.h"
#include "Engine/StaticMesh.h"
#include "Health/HealthComponent.h"
#include "Interaction/GrabComponent.h"
#include "Interaction/PhysicsGrabbable.h"
#include "Movement/StaminaComponent.h"
#include "Spells/ManaComponent.h"
#include "UObject/ConstructorHelpers.h"
#include "SaveSpecTestActors.generated.h"

UCLASS(NotBlueprintable, NotPlaceable, Transient, HideDropdown)
class ATestSavePlayer : public ASpooky_SporesCharacter
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	ATestSavePlayer()
	{
		TestHealth = CreateDefaultSubobject<UHealthComponent>(TEXT("SaveTestHealth"));
		TestStamina = CreateDefaultSubobject<UStaminaComponent>(TEXT("SaveTestStamina"));
		TestMana = CreateDefaultSubobject<UManaComponent>(TEXT("SaveTestMana"));
		TestGrab = CreateDefaultSubobject<UGrabComponent>(TEXT("SaveTestGrab"));
	}

// -----------PROPERTIES-----------
public:
	UPROPERTY()
	TObjectPtr<UHealthComponent> TestHealth;

	UPROPERTY()
	TObjectPtr<UStaminaComponent> TestStamina;

	UPROPERTY()
	TObjectPtr<UManaComponent> TestMana;

	UPROPERTY()
	TObjectPtr<UGrabComponent> TestGrab;
};

UCLASS(NotBlueprintable, NotPlaceable, Transient, HideDropdown)
class ATestSaveBarePlayer : public ASpooky_SporesCharacter
{
	GENERATED_BODY()
};

UCLASS(NotBlueprintable, NotPlaceable, Transient, HideDropdown)
class ATestSaveGrabbable : public APhysicsGrabbable
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	ATestSaveGrabbable()
	{
#if WITH_DEV_AUTOMATION_TESTS
		static ConstructorHelpers::FObjectFinder<UStaticMesh> Sphere(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
		if (Sphere.Succeeded() && MeshComponent != nullptr)
		{
			MeshComponent->SetStaticMesh(Sphere.Object);
			MeshComponent->SetSimulatePhysics(true);
		}
#endif
	}

	UStaticMeshComponent* GetBodyForTest() const { return MeshComponent; }

	// True if the mesh is the root and simulates physics: the precondition of every physics assertion on this actor.
	bool HasSimulatingRootForTest() const
	{
		UStaticMeshComponent* Mesh = MeshComponent;
		return Mesh != nullptr && GetRootComponent() == Mesh && Mesh->IsSimulatingPhysics();
	}
};

UCLASS(Transient, NotBlueprintable, NotBlueprintType, HideDropdown)
class USaveHealthListener : public UObject
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	UFUNCTION()
	void HandleHealthChanged(float NewHealth, float MaxHealth)
	{
		++ChangedCount;
		LastNewHealth = NewHealth;
		LastMaxHealth = MaxHealth;
	}

	UFUNCTION()
	void HandleDeath() { ++DeathCount; }

// -----------PROPERTIES-----------
public:
	// Plain data owned by the test (not UPROPERTY on purpose).
	int32 ChangedCount = 0;
	int32 DeathCount = 0;
	float LastNewHealth = -1.0f;
	float LastMaxHealth = -1.0f;
};
