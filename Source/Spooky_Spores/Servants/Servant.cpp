// Fill out your copyright notice in the Description page of Project Settings.


#include "Servants/Servant.h"

#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Health/HealthComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Servants/ServantAIController.h"
#include "GameSave/SaveValidation.h"
#include "Save/SaveSubsystem.h"
#include "Servants/ServantSubsystem.h"

namespace
{
	// Bound of the number read from a file (same as the subsystem's counter)
	constexpr int32 MaxSavedServantNumber = 1000000;
}

AServant::AServant()
{
	// Nothing to update every frame for now
	PrimaryActorTick.bCanEverTick = false;

	HealthComponent = CreateDefaultSubobject<UHealthComponent>(TEXT("HealthComponent"));

	// The default (PlacedInWorld) would not possess a servant spawned by the player
	AIControllerClass = AServantAIController::StaticClass();
	AutoPossessAI = EAutoPossessAI::PlacedInWorldOrSpawned;

	// Path following drives the movement through acceleration, like player input (walk cycle in the Anim Blueprint)
	GetCharacterMovement()->GetNavMovementProperties()->bUseAccelerationForPaths = true;

	// Face movement direction instead of control rotation: with bCanStrafe = false the controller
	// focuses the next path point and the pawn would snap at every corner.
	bUseControllerRotationYaw = false;
	GetCharacterMovement()->bOrientRotationToMovement = true;
}

UHealthComponent* AServant::GetHealthComponent_Implementation() const
{
	return HealthComponent;
}

void AServant::Attack(AActor* Target)
{
	if (!IsValid(Target)) return;

	// Face the target (yaw only, instant) at every hit, also when no walk preceded it. Same origin: keep the current yaw.
	const FVector ToTarget = Target->GetActorLocation() - GetActorLocation();
	if (ToTarget.SizeSquared2D() > UE_KINDA_SMALL_NUMBER)
	{
		FRotator FacingRotation = GetActorRotation();
		FacingRotation.Yaw = ToTarget.Rotation().Yaw;
		SetActorRotation(FacingRotation);
	}

	UGameplayStatics::ApplyDamage(Target, AttackDamage, GetController(), this, UDamageType::StaticClass());
}

float AServant::GetAttackRange() const
{
	return AttackRange;
}

float AServant::GetAttackInterval() const
{
	return AttackInterval;
}

void AServant::HandleDeath()
{
	// No drop, no animation. EndPlay unregisters the servant (its assignment is lost); unpossession frees its field reservation.
	Destroy();
}

void AServant::BeginPlay()
{
	Super::BeginPlay();

	HealthComponent->OnDeath.AddDynamic(this, &AServant::HandleDeath);

	// After Super::BeginPlay: the health component has just reset its health to the maximum
	if (bRestoredFromSave)
	{
		HealthComponent->SetHealthPercent(RestoredHealth);
	}

	// The subsystem may be missing (unsupported world type): the servant simply stays out of the registry
	if (UWorld* World = GetWorld())
	{
		if (UServantSubsystem* Subsystem = World->GetSubsystem<UServantSubsystem>())
		{
			if (bRestoredFromSave)
			{
				Subsystem->RegisterRestoredServant(this, RestoredTask, RestoredNumber);
			}
			else
			{
				Subsystem->RegisterServant(this);
			}
		}
	}

	if (USaveSubsystem* SaveSubsystem = USaveSubsystem::Get(this))
	{
		SaveSubsystem->RegisterDynamicActor(this);
	}
}

void AServant::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (USaveSubsystem* SaveSubsystem = USaveSubsystem::Get(this))
	{
		SaveSubsystem->UnregisterDynamicActor(this);
	}

	if (UWorld* World = GetWorld())
	{
		if (UServantSubsystem* Subsystem = World->GetSubsystem<UServantSubsystem>())
		{
			Subsystem->UnregisterServant(this);
		}
	}

	Super::EndPlay(EndPlayReason);
}

FName AServant::GetSaveKey() const
{
	// Dynamic actor: stored in the "Dynamic" list of the file, not in a keyed section
	return NAME_None;
}

int32 AServant::GetSaveVersion() const
{
	return 1;
}

void AServant::WriteSave(FSaveSection& Section) const
{
	// A dead servant is destroyed at once, so a saved health is always above 0
	EServantTask Task = EServantTask::Unassigned;
	int32 Number = 0;
	if (const UWorld* World = GetWorld())
	{
		if (const UServantSubsystem* Subsystem = World->GetSubsystem<UServantSubsystem>())
		{
			Task = Subsystem->GetServantTask(this);
			Number = Subsystem->GetServantNumber(this);
		}
	}

	Section.SetString(TEXT("Task"), SaveValidation::EnumToString(Task));
	Section.SetInt(TEXT("Number"), Number);
	Section.SetFloat(TEXT("Health"), HealthComponent->GetHealthPercent());
}

bool AServant::ReadSave(const FSaveSection& Section, int32 SavedVersion)
{
	// Everything is validated before anything is changed
	FString TaskName;
	EServantTask ReadTask = EServantTask::Unassigned;
	if (!Section.TryGetString(TEXT("Task"), TaskName) || !SaveValidation::TryParseEnum(TaskName, ReadTask))
	{
		return false;
	}

	// A saved servant is alive: a health of 0 (or less) cannot come from this game
	int32 ReadNumber = 0;
	float ReadHealth = 0.0f;
	if (!Section.TryGetInt(TEXT("Number"), ReadNumber, 1, MaxSavedServantNumber)
		|| !Section.TryGetFloat(TEXT("Health"), ReadHealth, UE_SMALL_NUMBER, 1.0f))
	{
		return false;
	}

	RestoredTask = ReadTask;
	RestoredNumber = ReadNumber;
	RestoredHealth = ReadHealth;
	bRestoredFromSave = true;
	return true;
}
