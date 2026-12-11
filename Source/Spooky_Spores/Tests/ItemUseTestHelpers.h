// Test-only classes and helpers for the item use Automation Specs (item 9b: docs/specs/equippable-items-1-use.md and
// equippable-items-2-keys.md, removed at merge).
// UHT does not accept a UCLASS inside #if WITH_DEV_AUTOMATION_TESTS, so these classes are compiled in every configuration;
// they are NotBlueprintable / NotPlaceable and never used by the game (same approach as PlayerUITestHelpers.h).
//
// - UTestUseBehaviorA / B / C: recording behaviors (the catalog hands out class default objects, so the record lives on the CDO).
// - UTestUseBehaviorD and UTestHeldBehaviorE / F (item 10b): a fourth recording behavior, and two that also record OnUseReleased.
// - UTestUseCatalog: UItemUseCatalog with public setters (the real tables are protected UPROPERTYs).
// - UTestShortPotionBehavior (DrinkDuration 0.35 s) and UTestRedirectPotionBehavior (FindHealTarget redirected): short drinks for a ticked world.
// - UTestPlaceServantBehavior: the Necrospore behavior with a servant class (the real one gets it from its Blueprint child).
// - ATestItemUseCharacter: a concrete Character (the real one is abstract) with an interaction component, a spell component and a health
//   component, a settable eye (the real one comes from the camera), no capsule collision and no gravity (a test world has no floor).
//   ATestItemUseManaCharacter adds a mana component.
// - ATestUseTarget (IInteractable + IDestructible), ATestAttackTarget (IDestructible only), ATestTraceableField (a field the trace can see).
// - ATestTimedUsePawn: a pawn carrying a UTimedUseComponent (the controller cancels it through the pawn).
// - ATestOpenInventoryController: opens the two protected input handlers of the controller.
// - ItemUseTest::FWorldFixture: CursorTest::FFixture (world, inventory, hotbar) plus the game instance and settings the real Character reads at BeginPlay.

#pragma once

#include "CoreMinimal.h"
#include "AIController.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Core/Character/Spooky_SporesCharacter.h"
#include "Enemies/Destructible.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Pawn.h"
#include "Health/HealthComponent.h"
#include "InputAction.h"
#include "Interaction/Interactable.h"
#include "Interaction/InteractionComponent.h"
#include "Items/ItemUseBehavior.h"
#include "Items/ItemUseCatalog.h"
#include "Items/TimedUseComponent.h"
#include "Items/UseDrinkPotionBehavior.h"
#include "Items/UsePlaceServantBehavior.h"
#include "Resources/FieldPlot.h"
#include "Resources/HarvestableResource.h"
#include "Servants/Servant.h"
#include "Spells/ManaComponent.h"
#include "Spells/SpellCastingComponent.h"
#include "Tests/InventoryCursorTestHelpers.h"
#include "Tests/PlayerUITestHelpers.h"
#include "Tests/SettingsTestHelpers.h"
#include "ItemUseTestHelpers.generated.h"

// ---------------------------------------------------------------------------------------------------------------------------------
// Behaviors and catalog
// ---------------------------------------------------------------------------------------------------------------------------------

UCLASS(NotBlueprintable, NotBlueprintType, HideDropdown)
class UTestUseBehaviorA : public UItemUseBehavior
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	virtual bool TryUse(const FItemUseContext& Context) const override
	{
		++Calls;
		LastContext = Context;
		return bResult;
	}

	// The record lives on the class default object (what the catalog returns): every test starts with a Reset.
	void Reset() const
	{
		Calls = 0;
		bResult = true;
		LastContext = FItemUseContext();
	}

// -----------PROPERTIES-----------
public:
	mutable int32 Calls = 0;
	mutable bool bResult = true;
	mutable FItemUseContext LastContext;
};

UCLASS(NotBlueprintable, NotBlueprintType, HideDropdown)
class UTestUseBehaviorB : public UTestUseBehaviorA
{
	GENERATED_BODY()
};

UCLASS(NotBlueprintable, NotBlueprintType, HideDropdown)
class UTestUseBehaviorC : public UTestUseBehaviorA
{
	GENERATED_BODY()
};

UCLASS(NotBlueprintable, NotBlueprintType, HideDropdown)
class UTestUseBehaviorD : public UTestUseBehaviorA
{
	GENERATED_BODY()
};

// A held use (item 10b): TryUse is recorded like the others, and every OnUseReleased is recorded too, with the context it received.
// Two subclasses (E, F) give the catalog two distinct held behaviors: the Character must release the one whose TryUse succeeded.
UCLASS(NotBlueprintable, NotBlueprintType, HideDropdown)
class UTestHeldBehaviorE : public UTestUseBehaviorA
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	virtual void OnUseReleased(const FItemUseContext& Context) const override
	{
		++ReleaseCalls;
		LastReleaseContext = Context;
	}

	// Resets the TryUse record (Reset of the base) and the release record.
	void ResetHeld() const
	{
		Reset();
		ReleaseCalls = 0;
		LastReleaseContext = FItemUseContext();
	}

// -----------PROPERTIES-----------
public:
	mutable int32 ReleaseCalls = 0;
	mutable FItemUseContext LastReleaseContext;
};

UCLASS(NotBlueprintable, NotBlueprintType, HideDropdown)
class UTestHeldBehaviorF : public UTestHeldBehaviorE
{
	GENERATED_BODY()
};

UCLASS(NotBlueprintable, NotBlueprintType, HideDropdown)
class UTestUseCatalog : public UItemUseCatalog
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	void SetBehavior(EResourceType Type, TSubclassOf<UItemUseBehavior> BehaviorClass)
	{
		Behaviors.Add(Type, BehaviorClass);
	}

	void SetRemote(TSubclassOf<UItemUseBehavior> BehaviorClass)
	{
		RemoteUse = BehaviorClass;
	}

	void SetStaff(TSubclassOf<UItemUseBehavior> BehaviorClass)
	{
		StaffUse = BehaviorClass;
	}
};

UCLASS(NotBlueprintable, NotBlueprintType, HideDropdown)
class UTestShortPotionBehavior : public UUseDrinkPotionBehavior
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	UTestShortPotionBehavior()
	{
		DrinkDuration = 0.35f;
		PotionHealAmount = 30.0f;
	}
};

// A longer drink (0.6 s): the second right click comes late enough for a restarted timer to end clearly after the original one.
UCLASS(NotBlueprintable, NotBlueprintType, HideDropdown)
class UTestLongPotionBehavior : public UTestShortPotionBehavior
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	UTestLongPotionBehavior()
	{
		DrinkDuration = 0.6f;
	}
};

UCLASS(NotBlueprintable, NotBlueprintType, HideDropdown)
class UTestRedirectPotionBehavior : public UTestShortPotionBehavior
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
protected:
	virtual UHealthComponent* FindHealTarget(const FItemUseContext& Context) const override
	{
		return Redirect.Get();
	}

// -----------PROPERTIES-----------
public:
	// Set on the class default object by the test.
	mutable TWeakObjectPtr<UHealthComponent> Redirect;
};

UCLASS(NotBlueprintable, NotBlueprintType, HideDropdown)
class UTestPlaceServantBehavior : public UUsePlaceServantBehavior
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	UTestPlaceServantBehavior()
	{
		ServantClass = AServant::StaticClass();
	}
};

// ---------------------------------------------------------------------------------------------------------------------------------
// Actors
// ---------------------------------------------------------------------------------------------------------------------------------

UCLASS(NotBlueprintable, NotPlaceable, Transient, HideDropdown)
class ATestItemUseCharacter : public ASpooky_SporesCharacter
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	ATestItemUseCharacter()
	{
		Interaction = CreateDefaultSubobject<UInteractionComponent>(TEXT("UseTestInteraction"));
		Spell = CreateDefaultSubobject<USpellCastingComponent>(TEXT("UseTestSpell"));
		Health = CreateDefaultSubobject<UHealthComponent>(TEXT("UseTestHealth"));
		// A test world has no floor: no capsule collision (the traces must not meet the player) and no gravity (the player stays put).
		GetCapsuleComponent()->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		GetCharacterMovement()->GravityScale = 0.0f;
	}

	void SetCatalog(UItemUseCatalog* InCatalog) { ItemUseCatalog = InCatalog; }

	// The protected Do* handlers (what the Input Actions trigger).
	void CallUseActiveItem() { DoUseActiveItem(); }
	void CallUseActiveItemReleased() { DoUseActiveItemReleased(); }
	void CallCastSpell() { DoCastSpell(); }
	void CallPrimaryAction() { DoPrimaryAction(); }
	void CallMove(float Right, float Forward) { DoMove(Right, Forward); }
	void CallJumpStart() { DoJumpStart(); }
	void CallAim(float Yaw, float Pitch) { DoAim(Yaw, Pitch); }

	// The real eye comes from the camera: a test sets it (every trace of the project uses this override).
	virtual void GetActorEyesViewPoint(FVector& OutLocation, FRotator& OutRotation) const override
	{
		OutLocation = GetActorLocation() + EyeOffset;
		OutRotation = EyeRotation;
	}

	// DoAim forwards to these two when the pawn has a controller: recorded instead of applied (no LocalPlayer in a test world).
	virtual void AddControllerYawInput(float Val) override { AimYaw += Val; }
	virtual void AddControllerPitchInput(float Val) override { AimPitch += Val; }

// -----------PROPERTIES-----------
public:
	FVector EyeOffset = FVector::ZeroVector;
	FRotator EyeRotation = FRotator::ZeroRotator;
	float AimYaw = 0.0f;
	float AimPitch = 0.0f;

	UPROPERTY()
	TObjectPtr<UInteractionComponent> Interaction;

	UPROPERTY()
	TObjectPtr<USpellCastingComponent> Spell;

	UPROPERTY()
	TObjectPtr<UHealthComponent> Health;
};

UCLASS(NotBlueprintable, NotPlaceable, Transient, HideDropdown)
class ATestItemUseManaCharacter : public ATestItemUseCharacter
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	ATestItemUseManaCharacter()
	{
		Mana = CreateDefaultSubobject<UManaComponent>(TEXT("UseTestMana"));
	}

// -----------PROPERTIES-----------
public:
	UPROPERTY()
	TObjectPtr<UManaComponent> Mana;
};

// Seen by the interaction trace (Interactable object type), reacts to the three clicks, and can be attacked (it has health).
UCLASS(NotBlueprintable, NotPlaceable, Transient, HideDropdown)
class ATestUseTarget : public AActor, public IInteractable, public IDestructible
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	ATestUseTarget()
	{
		Box = CreateDefaultSubobject<UBoxComponent>(TEXT("UseTargetBox"));
		Box->SetBoxExtent(FVector(30.0, 30.0, 30.0));
		Box->SetCollisionProfileName(TEXT("PhysicsGrabbable"));
		SetRootComponent(Box);
		Health = CreateDefaultSubobject<UHealthComponent>(TEXT("UseTargetHealth"));
	}

	virtual void OnInteract_Implementation(AActor* InteractingActor) override
	{
		++InteractCalls;
	}

	virtual EPrimaryInteractResult OnPrimaryInteract_Implementation(AActor* InteractingActor) override
	{
		++PrimaryCalls;
		return PrimaryResult;
	}

	virtual bool OnSecondaryInteract_Implementation(AActor* InteractingActor) override
	{
		++SecondaryCalls;
		LastSecondaryActor = InteractingActor;
		return true;
	}

	virtual UHealthComponent* GetHealthComponent_Implementation() const override { return Health; }

// -----------PROPERTIES-----------
public:
	int32 InteractCalls = 0;
	int32 PrimaryCalls = 0;
	int32 SecondaryCalls = 0;
	EPrimaryInteractResult PrimaryResult = EPrimaryInteractResult::Ignored;
	TWeakObjectPtr<AActor> LastSecondaryActor;

	UPROPERTY()
	TObjectPtr<UBoxComponent> Box;

	UPROPERTY()
	TObjectPtr<UHealthComponent> Health;
};

// Attackable but not interactable: the left click on it can only be the basic attack, and the potion may be drunk while it is aimed.
UCLASS(NotBlueprintable, NotPlaceable, Transient, HideDropdown)
class ATestAttackTarget : public AActor, public IDestructible
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	ATestAttackTarget()
	{
		Box = CreateDefaultSubobject<UBoxComponent>(TEXT("AttackTargetBox"));
		Box->SetBoxExtent(FVector(30.0, 30.0, 30.0));
		Box->SetCollisionProfileName(TEXT("PhysicsGrabbable"));
		SetRootComponent(Box);
		Health = CreateDefaultSubobject<UHealthComponent>(TEXT("AttackTargetHealth"));
	}

	virtual UHealthComponent* GetHealthComponent_Implementation() const override { return Health; }

// -----------PROPERTIES-----------
public:
	UPROPERTY()
	TObjectPtr<UBoxComponent> Box;

	UPROPERTY()
	TObjectPtr<UHealthComponent> Health;
};

// The real field has no collision of its own in C++ (its mesh is a Blueprint asset): a box gives the interaction trace something to hit.
// It is also attackable (health): if a left click on it ever fell through to the basic attack, the damage would be visible.
UCLASS(NotBlueprintable, NotPlaceable, Transient, HideDropdown)
class ATestTraceableField : public AFieldPlot, public IDestructible
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	ATestTraceableField()
	{
		TraceBox = CreateDefaultSubobject<UBoxComponent>(TEXT("FieldTraceBox"));
		TraceBox->SetBoxExtent(FVector(30.0, 30.0, 30.0));
		TraceBox->SetCollisionProfileName(TEXT("PhysicsGrabbable"));
		if (GetRootComponent() != nullptr)
		{
			TraceBox->SetupAttachment(GetRootComponent());
		}
		else
		{
			SetRootComponent(TraceBox);
		}
		Health = CreateDefaultSubobject<UHealthComponent>(TEXT("FieldTestHealth"));
	}

	virtual UHealthComponent* GetHealthComponent_Implementation() const override { return Health; }

// -----------PROPERTIES-----------
public:
	UPROPERTY()
	TObjectPtr<UBoxComponent> TraceBox;

	UPROPERTY()
	TObjectPtr<UHealthComponent> Health;
};

// A harvestable node with health: the left click does not harvest it (the attack breaks it), so OnPrimaryInteract answers Ignored.
UCLASS(NotBlueprintable, NotPlaceable, Transient, HideDropdown)
class ATestHealthHarvestable : public AHarvestableResource
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	ATestHealthHarvestable()
	{
		Health = CreateDefaultSubobject<UHealthComponent>(TEXT("HarvestableTestHealth"));
	}

// -----------PROPERTIES-----------
public:
	UPROPERTY()
	TObjectPtr<UHealthComponent> Health;
};

UCLASS(NotBlueprintable, NotPlaceable, Transient, HideDropdown)
class ATestTimedUsePawn : public APawn
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	ATestTimedUsePawn()
	{
		TimedUse = CreateDefaultSubobject<UTimedUseComponent>(TEXT("UseTestTimedUse"));
	}

// -----------PROPERTIES-----------
public:
	UPROPERTY()
	TObjectPtr<UTimedUseComponent> TimedUse;
};

UCLASS(NotBlueprintable, NotPlaceable, Transient, HideDropdown)
class ATestOpenInventoryController : public ATestUIPlayerController
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	// Must be called before RunInputSetup (the actions are bound there).
	void SetOpenActions(UInputAction* InInventoryAction, UInputAction* InServantsAction)
	{
		OpenInventoryAction = InInventoryAction;
		OpenServantsAction = InServantsAction;
	}

	// What the Input Actions of E and Tab trigger (protected in the controller).
	void PressOpenInventory() { HandleOpenInventoryInput(); }
	void PressOpenServants() { HandleOpenServantsInput(); }
};

// ---------------------------------------------------------------------------------------------------------------------------------
// Listener
// ---------------------------------------------------------------------------------------------------------------------------------

UCLASS(NotBlueprintable, NotBlueprintType, HideDropdown)
class UTimedUseTestListener : public UObject
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	UFUNCTION()
	void HandleStarted()
	{
		++StartedCount;
	}

	UFUNCTION()
	void HandleFinished(bool bCompleted)
	{
		Finished.Add(bCompleted);
	}

	int32 CountFinished(bool bCompleted) const
	{
		int32 Count = 0;
		for (const bool bValue : Finished)
		{
			Count += (bValue == bCompleted) ? 1 : 0;
		}
		return Count;
	}

// -----------PROPERTIES-----------
public:
	int32 StartedCount = 0;
	// One entry per OnTimedUseFinished, in order.
	TArray<bool> Finished;
};

// ---------------------------------------------------------------------------------------------------------------------------------
// Fixture
// ---------------------------------------------------------------------------------------------------------------------------------

#if WITH_DEV_AUTOMATION_TESTS

namespace ItemUseTest
{
	// A test world with BeginPlay done, the inventory, the hotbar and the cursor subsystems, and a game instance whose settings are
	// initialized on a unique slot: the real Character reads the FOV setting at BeginPlay (same set-up as the throw Spec).
	struct FWorldFixture
	{
		CursorTest::FFixture Base;
		FSettingsTestGameInstance GameInstance;
		FString SlotName;
		SettingsTestPrivate::FRealSettingsFileGuard RealFileGuard;
		bool bReady = false;

		bool Begin(FAutomationTestBase& Test, int32 SlotCount, int32 StackMax)
		{
			bReady = false;
			SlotName = SettingsTestPrivate::MakeUniqueSlotName(TEXT("ItemUse"));
			RealFileGuard.Capture();
			FSettingDefinition FovDef;
			if (!Base.Begin(Test, SlotCount, StackMax) || !SettingsTestPrivate::FindFovDefinition(FovDef) || !GameInstance.Setup(Base.World))
			{
				return false;
			}
			USettingsSubsystem* Settings = GameInstance.GetSettings();
			if (Settings == nullptr)
			{
				return false;
			}
			Settings->InitializeFromDefinitions({ FovDef }, SlotName);
			bReady = true;
			return true;
		}

		void End(FAutomationTestBase& Test)
		{
			GameInstance.Teardown();
			Base.End();
			bReady = false;
			SettingsTestPrivate::DeleteSlot(SlotName);
			RealFileGuard.Verify(Test);
		}
	};

	// Advances the test world by Steps ticks of 0.1 s (timers, components and actors tick).
	inline void Advance(FTestWorldWrapper& Wrapper, int32 Steps)
	{
		for (int32 Index = 0; Index < Steps; ++Index)
		{
			Wrapper.TickTestWorld(0.1f);
		}
	}

	// Ticks (0.1 s each) until Done() is true, at most MaxSteps ticks. Returns Done(). OutSteps = ticks really made.
	// A timer armed between two ticks of this harness fires up to two ticks late (see TimerArmLatencyTicks in SaveSpecHelpers.h):
	// a positive outcome waits for its condition, only an ABSENCE of effect uses a fixed number of ticks (>= duration + 2 ticks).
	inline bool AdvanceUntil(FTestWorldWrapper& Wrapper, TFunctionRef<bool()> Done, int32 MaxSteps = 12, int32* OutSteps = nullptr)
	{
		int32 Steps = 0;
		while (!Done() && Steps < MaxSteps)
		{
			Wrapper.TickTestWorld(0.1f);
			++Steps;
		}
		if (OutSteps != nullptr)
		{
			*OutSteps = Steps;
		}
		return Done();
	}
}

#endif // WITH_DEV_AUTOMATION_TESTS
