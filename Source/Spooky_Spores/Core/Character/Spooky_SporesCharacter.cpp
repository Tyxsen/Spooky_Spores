// Copyright Epic Games, Inc. All Rights Reserved.

#include "Spooky_SporesCharacter.h"
#include "Animation/AnimInstance.h"
#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "EnhancedInputComponent.h"
#include "InputActionValue.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Spooky_Spores.h"
#include "Interaction/GrabComponent.h"
#include "Interaction/InteractionComponent.h"
#include "Interaction/Interactable.h"
#include "Items/ItemUseBehavior.h"
#include "Items/ItemUseCatalog.h"
#include "Items/TimedUseComponent.h"
#include "Items/UsePlaceServantBehavior.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameSave/SaveValidation.h"
#include "Health/HealthComponent.h"
#include "Inventory/HotbarSubsystem.h"
#include "Inventory/InventoryCursorSubsystem.h"
#include "Movement/StaminaComponent.h"
#include "Resources/ResourceDrop.h"
#include "Save/SaveSubsystem.h"
#include "Settings/SettingsCatalog.h"
#include "Settings/SettingsSubsystem.h"
#include "Spells/ManaComponent.h"
#include "Spells/SpellCastingComponent.h"
#include "Spells/SpellWheelComponent.h"

namespace
{
	// Bound of a saved play time, in seconds (about 31 years): the file is untrusted
	constexpr float MaxSavedPlayTime = 1.0e9f;

	// What an item behavior may need to act, for the use started or released by this pawn
	FItemUseContext BuildCharacterUseContext(ASpooky_SporesCharacter* User, UHotbarSubsystem* Hotbar, UTimedUseComponent* TimedUse)
	{
		FItemUseContext Context;
		Context.User = User;
		Context.Interaction = User->FindComponentByClass<UInteractionComponent>();
		Context.Hotbar = Hotbar;
		Context.TimedUse = TimedUse;
		return Context;
	}
}

ASpooky_SporesCharacter::ASpooky_SporesCharacter()
{
	// Set size for collision capsule
	GetCapsuleComponent()->InitCapsuleSize(55.f, 96.0f);
	
	TimedUse = CreateDefaultSubobject<UTimedUseComponent>(TEXT("TimedUse"));
	SpellWheel = CreateDefaultSubobject<USpellWheelComponent>(TEXT("SpellWheel"));

	// Create the first person mesh that will be viewed only by this character's owner
	FirstPersonMesh = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("First Person Mesh"));

	FirstPersonMesh->SetupAttachment(GetMesh());
	FirstPersonMesh->SetOnlyOwnerSee(true);
	FirstPersonMesh->FirstPersonPrimitiveType = EFirstPersonPrimitiveType::FirstPerson;
	FirstPersonMesh->SetCollisionProfileName(FName("NoCollision"));

	// Create the Camera Component	
	FirstPersonCameraComponent = CreateDefaultSubobject<UCameraComponent>(TEXT("First Person Camera"));
	FirstPersonCameraComponent->SetupAttachment(FirstPersonMesh, FName("head"));
	FirstPersonCameraComponent->SetRelativeLocationAndRotation(FVector(-2.8f, 5.89f, 0.0f), FRotator(0.0f, 90.0f, -90.0f));
	FirstPersonCameraComponent->bUsePawnControlRotation = true;
	FirstPersonCameraComponent->bEnableFirstPersonFieldOfView = true;
	FirstPersonCameraComponent->bEnableFirstPersonScale = true;
	FirstPersonCameraComponent->FirstPersonFieldOfView = 70.0f;
	FirstPersonCameraComponent->FirstPersonScale = 0.6f;

	// configure the character comps
	GetMesh()->SetOwnerNoSee(true);
	GetMesh()->FirstPersonPrimitiveType = EFirstPersonPrimitiveType::WorldSpaceRepresentation;

	GetCapsuleComponent()->SetCapsuleSize(34.0f, 96.0f);

	// Configure character movement
	GetCharacterMovement()->BrakingDecelerationFalling = 1500.0f;
	GetCharacterMovement()->AirControl = 0.5f;
}

void ASpooky_SporesCharacter::BeginPlay()
{
	Super::BeginPlay();

	GetCharacterMovement()->MaxWalkSpeed = WalkSpeed;
	
	if (UStaminaComponent* StaminaComponent = FindComponentByClass<UStaminaComponent>())
		StaminaComponent->OnSprintStateChanged.AddDynamic(this, &ASpooky_SporesCharacter::HandleSprintStateChanged);

	// Read at every BeginPlay: a respawned pawn picks up the stored value
	if (UGameInstance* GameInstance = GetGameInstance())
	{
		if (USettingsSubsystem* Settings = GameInstance->GetSubsystem<USettingsSubsystem>())
		{
			FirstPersonCameraComponent->SetFieldOfView(Settings->GetFloat(SettingsCatalog::FOV));
			Settings->OnSettingChanged.AddUniqueDynamic(this, &ASpooky_SporesCharacter::HandleSettingChanged);
		}
	}

	// The pawn is the one who spawns what the inventory throws (the cursor subsystem only announces it). Subscribed at every BeginPlay.
	// Only with a DropClass: a pawn that listens without being able to spawn would make the inventory lose the thrown item.
	// Without listener the cursor subsystem refuses the throw and removes nothing.
	if (!DropClass)
	{
		UE_LOG(LogSpooky_Spores, Warning, TEXT("'%s' has no DropClass set: it does not listen to thrown items, throwing from the inventory is refused"), *GetNameSafe(this));
	}
	else if (UWorld* World = GetWorld())
	{
		if (UInventoryCursorSubsystem* InventoryCursor = World->GetSubsystem<UInventoryCursorSubsystem>())
		{
			InventoryCursor->OnItemThrown.AddUniqueDynamic(this, &ASpooky_SporesCharacter::HandleItemThrown);
		}
	}

	// Registered at BeginPlay: a load is applied after every actor has begun play, so this pawn is there to receive it
	if (USaveSubsystem* SaveSubsystem = USaveSubsystem::Get(this))
	{
		SaveSubsystem->RegisterParticipant(this);
	}
}

void ASpooky_SporesCharacter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (USaveSubsystem* SaveSubsystem = USaveSubsystem::Get(this))
	{
		SaveSubsystem->UnregisterParticipant(this);
	}

	if (UGameInstance* GameInstance = GetGameInstance())
	{
		if (USettingsSubsystem* Settings = GameInstance->GetSubsystem<USettingsSubsystem>())
		{
			Settings->OnSettingChanged.RemoveDynamic(this, &ASpooky_SporesCharacter::HandleSettingChanged);
		}
	}

	// Without a listener the inventory refuses to throw: a pawn that is gone must not stay subscribed
	if (const UWorld* World = GetWorld())
	{
		if (UInventoryCursorSubsystem* InventoryCursor = World->GetSubsystem<UInventoryCursorSubsystem>())
		{
			InventoryCursor->OnItemThrown.RemoveDynamic(this, &ASpooky_SporesCharacter::HandleItemThrown);
		}
	}

	Super::EndPlay(EndPlayReason);
}

void ASpooky_SporesCharacter::HandleItemThrown(EResourceType Type, int32 Amount)
{
	// Only subscribed with a DropClass (BeginPlay); SpawnDropAt returns nullptr without one anyway.
	// Same view point as every trace of the game (the real camera)
	FVector EyeLocation;
	FRotator EyeRotation;
	GetActorEyesViewPoint(EyeLocation, EyeRotation);

	FVector SpawnLocation;
	FVector Impulse;
	ComputeThrow(EyeLocation, EyeRotation, DropForwardDistance, DropThrowStrength, SpawnLocation, Impulse);

	AResourceDrop::SpawnDropAt(GetWorld(), DropClass, Type, Amount, SpawnLocation, Impulse);
}

void ASpooky_SporesCharacter::ComputeThrow(const FVector& EyeLocation, const FRotator& EyeRotation, float ForwardDistance, float Strength,
	FVector& OutLocation, FVector& OutImpulse)
{
	const FVector LookDirection = EyeRotation.Vector();
	OutLocation = EyeLocation + LookDirection * ForwardDistance;
	OutImpulse = LookDirection * Strength;
}

void ASpooky_SporesCharacter::HandleSettingChanged(FName Id, float Value)
{
	if (Id == SettingsCatalog::FOV)
	{
		FirstPersonCameraComponent->SetFieldOfView(Value);
	}
}

void ASpooky_SporesCharacter::GetActorEyesViewPoint(FVector& OutLocation, FRotator& OutRotation) const
{
	OutLocation = FirstPersonCameraComponent->GetComponentLocation();
	OutRotation = FirstPersonCameraComponent->GetComponentRotation();
}

void ASpooky_SporesCharacter::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	// Set up action bindings
	if (UEnhancedInputComponent* EnhancedInputComponent = Cast<UEnhancedInputComponent>(PlayerInputComponent))
	{
		// Jumping
		EnhancedInputComponent->BindAction(JumpAction, ETriggerEvent::Started, this, &ASpooky_SporesCharacter::DoJumpStart);
		EnhancedInputComponent->BindAction(JumpAction, ETriggerEvent::Completed, this, &ASpooky_SporesCharacter::DoJumpEnd);

		// Moving
		EnhancedInputComponent->BindAction(MoveAction, ETriggerEvent::Triggered, this, &ASpooky_SporesCharacter::MoveInput);

		// Looking/Aiming
		EnhancedInputComponent->BindAction(LookAction, ETriggerEvent::Triggered, this, &ASpooky_SporesCharacter::LookInput);
		EnhancedInputComponent->BindAction(MouseLookAction, ETriggerEvent::Triggered, this, &ASpooky_SporesCharacter::LookInput);
	
		// Interacting/launching
		EnhancedInputComponent->BindAction(InteractAction, ETriggerEvent::Started, this, &ASpooky_SporesCharacter::DoInteractAction);
		EnhancedInputComponent->BindAction(LaunchObjectsAction, ETriggerEvent::Started, this, &ASpooky_SporesCharacter::DoLaunchObjects);

		// Sprinting
		EnhancedInputComponent->BindAction(SprintAction, ETriggerEvent::Started, this, &ASpooky_SporesCharacter::DoSprintStart);
		EnhancedInputComponent->BindAction(SprintAction, ETriggerEvent::Completed, this, &ASpooky_SporesCharacter::DoSprintStop);

		// Cast Spell
		EnhancedInputComponent->BindAction(CastSpellAction, ETriggerEvent::Started, this, &ASpooky_SporesCharacter::DoCastSpell);

		// Place Servant
		EnhancedInputComponent->BindAction(PlaceServantAction, ETriggerEvent::Started, this, &ASpooky_SporesCharacter::DoPlaceServant);

		// Left click (contextual action) and right click (active item)
		if (PrimaryAction)
		{
			EnhancedInputComponent->BindAction(PrimaryAction, ETriggerEvent::Started, this, &ASpooky_SporesCharacter::DoPrimaryAction);
		}
		if (UseActiveItemAction)
		{
			EnhancedInputComponent->BindAction(UseActiveItemAction, ETriggerEvent::Started, this, &ASpooky_SporesCharacter::DoUseActiveItem);

			// Held uses (the staff wheel) end on the release, or when the input is cancelled (a second call does nothing)
			EnhancedInputComponent->BindAction(UseActiveItemAction, ETriggerEvent::Completed, this, &ASpooky_SporesCharacter::DoUseActiveItemReleased);
			EnhancedInputComponent->BindAction(UseActiveItemAction, ETriggerEvent::Canceled, this, &ASpooky_SporesCharacter::DoUseActiveItemReleased);
		}

		// Hotbar selection (mouse wheel)
		EnhancedInputComponent->BindAction(SelectHotbarAction, ETriggerEvent::Triggered, this, &ASpooky_SporesCharacter::SelectHotbarInput);

		// Hotbar slot by number (keys 1 to 9). The action needs a Pressed trigger: Triggered then fires once per press.
		if (HotbarSlotAction)
		{
			EnhancedInputComponent->BindAction(HotbarSlotAction, ETriggerEvent::Triggered, this, &ASpooky_SporesCharacter::HotbarSlotInput);
		}
	}
	else
	{
		UE_LOG(LogSpooky_Spores, Error, TEXT("'%s' Failed to find an Enhanced Input Component! This template is built to use the Enhanced Input system. If you intend to use the legacy system, then you will need to update this C++ file."), *GetNameSafe(this));
	}
}

void ASpooky_SporesCharacter::MoveInput(const FInputActionValue& Value)
{
	// get the Vector2D move axis
	FVector2D MovementVector = Value.Get<FVector2D>();

	// pass the axis values to the move input
	DoMove(MovementVector.X, MovementVector.Y);

}

void ASpooky_SporesCharacter::LookInput(const FInputActionValue& Value)
{
	// get the Vector2D look axis
	FVector2D LookAxisVector = Value.Get<FVector2D>();

	// pass the axis values to the aim input
	DoAim(LookAxisVector.X, LookAxisVector.Y);

}

void ASpooky_SporesCharacter::SelectHotbarInput(const FInputActionValue& Value)
{
	DoSelectHotbarSlot(Value.Get<float>());
}

void ASpooky_SporesCharacter::DoSelectHotbarSlot(float AxisValue)
{
	if (AxisValue == 0.0f) return;

	UWorld* World = GetWorld();
	UHotbarSubsystem* Hotbar = World ? World->GetSubsystem<UHotbarSubsystem>() : nullptr;
	if (!Hotbar) return;

	// One step per event whatever the magnitude; the direction is tuned by a modifier on the mapping
	Hotbar->StepActiveSlot(AxisValue > 0.0f ? 1 : -1);
}

void ASpooky_SporesCharacter::HotbarSlotInput(const FInputActionValue& Value)
{
	DoSelectHotbarSlotNumber(FMath::RoundToInt(Value.Get<float>()));
}

void ASpooky_SporesCharacter::DoSelectHotbarSlotNumber(int32 SlotNumber)
{
	UWorld* World = GetWorld();
	UHotbarSubsystem* Hotbar = World ? World->GetSubsystem<UHotbarSubsystem>() : nullptr;
	if (!Hotbar) return;

	// The number is 1-based (the key), the slot index 0-based. SetActiveSlot refuses an invalid or already active slot.
	Hotbar->SetActiveSlot(SlotNumber - 1);
}

void ASpooky_SporesCharacter::DoAim(float Yaw, float Pitch)
{
	// Spell wheel open: the mouse moves its cursor, the camera stays still
	if (SpellWheel->IsOpen())
	{
		SpellWheel->AddCursorInput(Yaw, Pitch);
		return;
	}

	if (GetController())
	{
		// pass the rotation inputs
		AddControllerYawInput(Yaw);
		AddControllerPitchInput(Pitch);
	}
}

void ASpooky_SporesCharacter::DoMove(float Right, float Forward)
{
	// Drinking: no movement (the aim stays free)
	if (TimedUse->IsMovementBlocked()) return;

	if (GetController())
	{
		// pass the move inputs
		AddMovementInput(GetActorRightVector(), Right);
		AddMovementInput(GetActorForwardVector(), Forward);
	}
}

void ASpooky_SporesCharacter::DoJumpStart()
{
	if (TimedUse->IsMovementBlocked()) return;

	// pass Jump to the character
	Jump();
}

void ASpooky_SporesCharacter::DoJumpEnd()
{
	// pass StopJumping to the character
	StopJumping();
}

void ASpooky_SporesCharacter::DoInteractAction()
{
	UGrabComponent* Grab = FindComponentByClass<UGrabComponent>();
	UInteractionComponent* Interaction = FindComponentByClass<UInteractionComponent>();
	if (!Grab || !Interaction) return;
	
	if (Grab->IsHolding())
	{
		Grab->Release();
		return;
	}
	
	UPrimitiveComponent* TargetComponent = nullptr;
	if (Interaction->IsGrabbableTarget(TargetComponent))
	{
		Grab->Grab(TargetComponent);
		return;
	}
	
	Interaction->TryInteract();
}

void ASpooky_SporesCharacter::DoLaunchObjects()
{
	if (UGrabComponent* Grab = FindComponentByClass<UGrabComponent>())
	{
		Grab->Launch();
	}
}

void ASpooky_SporesCharacter::DoSprintStart()
{
	UStaminaComponent* StaminaComponent = FindComponentByClass<UStaminaComponent>();
	if (!StaminaComponent) return;

	StaminaComponent->TryStartSprint();
}

void ASpooky_SporesCharacter::DoSprintStop()
{
	UStaminaComponent* StaminaComponent = FindComponentByClass<UStaminaComponent>();
	if (!StaminaComponent) return;

	StaminaComponent->StopSprint();
}

void ASpooky_SporesCharacter::DoCastSpell()
{
	// Single entry point (bound to CastSpellAction and called by DoPrimaryAction): no cast while the spell wheel is open
	if (SpellWheel->IsOpen()) return;

	if (USpellCastingComponent* SpellCasting = FindComponentByClass<USpellCastingComponent>())
	{
		// An attack that really starts interrupts a use in progress; one refused (cooldown) does not
		if (SpellCasting->TryCastSpell())
		{
			TimedUse->Cancel();
		}
	}
}

void ASpooky_SporesCharacter::DoPrimaryAction()
{
	// Spell wheel open: the left click does nothing
	if (SpellWheel->IsOpen()) return;

	UInteractionComponent* Interaction = FindComponentByClass<UInteractionComponent>();
	AActor* Target = nullptr;
	if (Interaction && Interaction->GetInteractableTarget(Target))
	{
		const EPrimaryInteractResult Result = IInteractable::Execute_OnPrimaryInteract(Target, this);
		if (Result == EPrimaryInteractResult::Performed)
		{
			TimedUse->Cancel();
		}
		if (Result != EPrimaryInteractResult::Ignored) return;
	}

	DoCastSpell();
}

void ASpooky_SporesCharacter::DoUseActiveItem()
{
	// A drink in progress: a second click starts nothing
	if (TimedUse->IsBusy()) return;

	UWorld* World = GetWorld();
	UHotbarSubsystem* Hotbar = World ? World->GetSubsystem<UHotbarSubsystem>() : nullptr;
	if (!Hotbar) return;

	const FItemUseContext Context = BuildCharacterUseContext(this, Hotbar, TimedUse);

	// The Character knows no item: the catalog maps the active slot to a behavior (none = no use)
	FHotbarSlot ActiveItem;
	const UItemUseBehavior* Behavior = nullptr;
	if (ItemUseCatalog && Hotbar->GetSlotAt(Hotbar->GetActiveSlot(), ActiveItem))
	{
		Behavior = ItemUseCatalog->FindBehaviorFor(ActiveItem);
	}

	if (Behavior && Behavior->TryUse(Context))
	{
		// Remembered for the release: the active slot may have changed by then
		HeldUseBehavior = Behavior;
		return;
	}

	// The item does not apply (or there is none): the aimed interactable gets the click (placed remote)
	AActor* Target = nullptr;
	if (Context.Interaction && Context.Interaction->GetInteractableTarget(Target))
	{
		IInteractable::Execute_OnSecondaryInteract(Target, this);
	}
}

void ASpooky_SporesCharacter::DoUseActiveItemReleased()
{
	// Forgotten first: Canceled then Completed (or a release without a use) end up here with nothing to do the second time
	const UItemUseBehavior* Behavior = HeldUseBehavior.Get();
	HeldUseBehavior.Reset();
	if (!Behavior) return;

	const UWorld* World = GetWorld();
	UHotbarSubsystem* Hotbar = World ? World->GetSubsystem<UHotbarSubsystem>() : nullptr;
	Behavior->OnUseReleased(BuildCharacterUseContext(this, Hotbar, TimedUse));
}

void ASpooky_SporesCharacter::DoPlaceServant()
{
	UWorld* World = GetWorld();
	UHotbarSubsystem* Hotbar = World ? World->GetSubsystem<UHotbarSubsystem>() : nullptr;

	UUsePlaceServantBehavior::PlaceServant(BuildCharacterUseContext(this, Hotbar, TimedUse), ServantClass);
}

void ASpooky_SporesCharacter::HandleSprintStateChanged(bool bNewIsSprinting)
{
	GetCharacterMovement()->MaxWalkSpeed = bNewIsSprinting ? SprintSpeed : WalkSpeed;
}

FName ASpooky_SporesCharacter::GetSaveKey() const
{
	return TEXT("Player");
}

int32 ASpooky_SporesCharacter::GetSaveVersion() const
{
	return 1;
}

double ASpooky_SporesCharacter::GetTotalPlayTime() const
{
	const UWorld* World = GetWorld();
	return PlayTimeAtRestore + (World ? World->GetTimeSeconds() - WorldTimeAtRestore : 0.0);
}

void ASpooky_SporesCharacter::PrepareForSave()
{
	// A held object is let go so that it is written as an ordinary grabbable, at its real position
	UGrabComponent* Grab = FindComponentByClass<UGrabComponent>();
	if (Grab && Grab->IsHolding())
	{
		Grab->Release();
	}
}

void ASpooky_SporesCharacter::WriteSave(FSaveSection& Section) const
{
	// The actor location is the centre of the capsule
	Section.SetVector(TEXT("Location"), GetActorLocation());
	SaveValidation::SetRotation(Section, TEXT("ControlRotation"), GetControlRotation());
	Section.SetFloat(TEXT("PlayTime"), static_cast<float>(GetTotalPlayTime()));

	// Ratios of the components the pawn has: a pawn without one simply omits the value
	if (const UHealthComponent* Health = FindComponentByClass<UHealthComponent>())
	{
		Section.SetFloat(TEXT("Health"), Health->GetHealthPercent());
	}
	if (const UStaminaComponent* Stamina = FindComponentByClass<UStaminaComponent>())
	{
		Section.SetFloat(TEXT("Stamina"), Stamina->GetStaminaRatio());
	}
	if (const UManaComponent* Mana = FindComponentByClass<UManaComponent>())
	{
		Section.SetFloat(TEXT("Mana"), Mana->GetManaRatio());
	}
}

bool ASpooky_SporesCharacter::ReadSave(const FSaveSection& Section, int32 SavedVersion)
{
	// Everything is validated before anything is changed
	FVector ReadLocation = FVector::ZeroVector;
	FRotator ReadControlRotation = FRotator::ZeroRotator;
	float ReadPlayTime = 0.0f;
	if (!SaveValidation::TryGetLocation(Section, TEXT("Location"), ReadLocation)
		|| !SaveValidation::TryGetRotation(Section, TEXT("ControlRotation"), ReadControlRotation)
		|| !Section.TryGetFloat(TEXT("PlayTime"), ReadPlayTime, 0.0f, MaxSavedPlayTime))
	{
		return false;
	}

	// A ratio present in the file must be valid, whether or not this pawn has the component to receive it
	float ReadHealth = 0.0f;
	float ReadStamina = 0.0f;
	float ReadMana = 0.0f;
	const bool bHasHealth = Section.HasField(TEXT("Health"));
	const bool bHasStamina = Section.HasField(TEXT("Stamina"));
	const bool bHasMana = Section.HasField(TEXT("Mana"));
	if ((bHasHealth && !Section.TryGetFloat(TEXT("Health"), ReadHealth, 0.0f, 1.0f))
		|| (bHasStamina && !Section.TryGetFloat(TEXT("Stamina"), ReadStamina, 0.0f, 1.0f))
		|| (bHasMana && !Section.TryGetFloat(TEXT("Mana"), ReadMana, 0.0f, 1.0f)))
	{
		return false;
	}

	SetActorLocation(ReadLocation, false, nullptr, ETeleportType::TeleportPhysics);
	GetCharacterMovement()->StopMovementImmediately();
	if (AController* PawnController = GetController())
	{
		PawnController->SetControlRotation(ReadControlRotation);
	}

	if (bHasHealth)
	{
		if (UHealthComponent* Health = FindComponentByClass<UHealthComponent>())
		{
			Health->SetHealthPercent(ReadHealth);
		}
	}
	if (bHasStamina)
	{
		if (UStaminaComponent* Stamina = FindComponentByClass<UStaminaComponent>())
		{
			Stamina->RestoreStaminaRatio(ReadStamina);
		}
	}
	if (bHasMana)
	{
		if (UManaComponent* Mana = FindComponentByClass<UManaComponent>())
		{
			Mana->SetManaRatio(ReadMana);
		}
	}

	// GetTimeSeconds restarts at 0 with every level reload: the elapsed time is counted from now on
	PlayTimeAtRestore = ReadPlayTime;
	WorldTimeAtRestore = GetWorld()->GetTimeSeconds();
	return true;
}

void ASpooky_SporesCharacter::CollectSaveMetadata(TMap<FName, FString>& OutMetadata) const
{
	const int32 TotalSeconds = static_cast<int32>(FMath::Clamp(GetTotalPlayTime(), 0.0, static_cast<double>(MaxSavedPlayTime)));
	OutMetadata.Add(TEXT("PlayTime"), FString::Printf(TEXT("%d:%02d:%02d"), TotalSeconds / 3600, (TotalSeconds / 60) % 60, TotalSeconds % 60));
}
