// Automation Spec for the item use of item 9b (docs/specs/equippable-items-1-use.md, removed at merge): the right click runs the behavior of
// the active hotbar item (catalog, behaviors, fallback to the aimed interactable), the left click is the contextual action (harvest, else
// attack), a drink is an interruptible timed use that forbids movement.
// Written from the spec only (acceptance criteria and edge cases), through the public API: the Character is driven by a concrete test
// subclass (ATestItemUseCharacter, Tests/ItemUseTestHelpers.h) whose eye is set by the test, the aimed target is found by the real interaction
// trace (boxes with the PhysicsGrabbable preset) after one world tick, durations are short (0.35 s) and the world is ticked by steps of 0.1 s.
// Every test lists its mutation: the change of behaviour that must turn it red.
//
// Not automated here (human test in the editor):
// - the real DA_ItemUseCatalog and BP_ItemUse_* assets, the IMC_Gameplay mappings (clicks, E, L removed), the animation of the drink;
// - DoAim "turns the camera": checked on the forwarding to AddControllerYaw/PitchInput (a test world has no LocalPlayer, so no real camera);
// - the pause freezing the timers while a pausing screen is open (the cancel on opening is covered in InventoryOpenInputSpec.cpp);
// - the damage received during the drink not interrupting it: the heart of the player does not exist yet (spec: debt note).

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/ItemUseTestHelpers.h"
#include "Tests/FieldPlotTestHelpers.h"
#include "Tests/HotbarTestHelpers.h"
#include "Core/Character/Spooky_SporesCharacter.h"
#include "Interaction/Interactable.h"
#include "Interaction/InteractionComponent.h"
#include "Inventory/HotbarSubsystem.h"
#include "Inventory/InventoryRemote.h"
#include "Items/ItemUseBehavior.h"
#include "Items/ItemUseCatalog.h"
#include "Items/TimedUseComponent.h"
#include "Items/UseDrinkPotionBehavior.h"
#include "Items/UsePlaceServantBehavior.h"
#include "Items/UseSeedBehavior.h"
#include "Resources/FieldPlot.h"
#include "Resources/ResourceDrop.h"
#include "Servants/Servant.h"
#include "Spells/SpellCastingComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"
#include "Tests/AutomationCommon.h"

namespace ItemUseSpecPrivate
{
	// Float value of a private UPROPERTY of a class default object, by reflection (the spec names the property, the header keeps it private).
	inline bool ReadFloat(const UObject* Object, const TCHAR* Name, float& OutValue)
	{
		const FFloatProperty* Property = Object != nullptr ? FindFProperty<FFloatProperty>(Object->GetClass(), Name) : nullptr;
		if (Property == nullptr)
		{
			return false;
		}
		OutValue = Property->GetPropertyValue_InContainer(Object);
		return true;
	}

	// Health ratio left by one basic attack on a full-health target: 1 - SpellDamage / MaxHealth, both read from the class defaults.
	inline bool ExpectedRatioAfterHit(FAutomationTestBase& Test, float& OutRatio)
	{
		float Damage = 0.0f;
		float MaxHealth = 0.0f;
		const bool bRead = ReadFloat(GetDefault<USpellCastingComponent>(), TEXT("SpellDamage"), Damage)
			&& ReadFloat(GetDefault<UHealthComponent>(), TEXT("MaxHealth"), MaxHealth) && MaxHealth > 0.0f;
		Test.TestTrue(TEXT("harness: SpellDamage and MaxHealth are readable and positive"), bRead && Damage > 0.0f);
		OutRatio = bRead ? 1.0f - Damage / MaxHealth : 0.0f;
		return bRead && Damage > 0.0f;
	}

	inline FResourceDropEntry DropWithClass(EResourceType Type, int32 Amount, int32 Count)
	{
		return FieldPlotTest::MakeEntry(AResourceDrop::StaticClass(), Type, Amount, Count);
	}

	inline FResourceDropEntry DropWithoutClass(EResourceType Type, int32 Amount, int32 Count)
	{
		return FieldPlotTest::MakeEntry(nullptr, Type, Amount, Count);
	}
}

// ----------------------------------------------------------------------------------------------------------------------------------
// The catalog and the default values: no world needed
// ----------------------------------------------------------------------------------------------------------------------------------

BEGIN_DEFINE_SPEC(FItemUseCatalogSpec, "SpookySpores.ItemUse.Catalog",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
END_DEFINE_SPEC(FItemUseCatalogSpec)

void FItemUseCatalogSpec::Define()
{
	// Mutation: FindBehavior ignores the type (returns the first entry) or the remote entry is read for a resource type -> the A / B / C
	//           identity lines turn red; the class itself (not its default object) is instantiated -> the identity lines turn red.
	It("Criterion 10: each type gets its own behavior and the remote and the staff have their own entries", [this]()
	{
		UTestUseCatalog* Catalog = NewObject<UTestUseCatalog>(GetTransientPackage());
		TStrongObjectPtr<UTestUseCatalog> Keep(Catalog);
		Catalog->SetBehavior(EResourceType::Seed, UTestUseBehaviorA::StaticClass());
		Catalog->SetBehavior(EResourceType::Potion, UTestUseBehaviorB::StaticClass());
		Catalog->SetRemote(UTestUseBehaviorC::StaticClass());
		Catalog->SetStaff(UTestUseBehaviorD::StaticClass());

		FHotbarSlot Resource;
		Resource.Kind = EHotbarItemKind::Resource;
		Resource.Amount = 1;
		FHotbarSlot Remote;
		Remote.Kind = EHotbarItemKind::Remote;
		FHotbarSlot Staff;
		Staff.Kind = EHotbarItemKind::Staff;

		TestTrue(TEXT("Seed gives the default object of its behavior class"), Catalog->FindBehavior(EResourceType::Seed) == GetDefault<UTestUseBehaviorA>());
		TestTrue(TEXT("Potion gives another behavior"), Catalog->FindBehavior(EResourceType::Potion) == GetDefault<UTestUseBehaviorB>());
		Resource.Type = EResourceType::Seed;
		TestTrue(TEXT("a Seed slot gives the behavior of Seed"), Catalog->FindBehaviorFor(Resource) == GetDefault<UTestUseBehaviorA>());
		Resource.Type = EResourceType::Potion;
		TestTrue(TEXT("a Potion slot gives the behavior of Potion"), Catalog->FindBehaviorFor(Resource) == GetDefault<UTestUseBehaviorB>());
		TestTrue(TEXT("the remote slot has its own behavior"), Catalog->FindBehaviorFor(Remote) == GetDefault<UTestUseBehaviorC>());
		TestTrue(TEXT("the staff slot has its own behavior (not the remote's)"), Catalog->FindBehaviorFor(Staff) == GetDefault<UTestUseBehaviorD>());
	});

	// Mutation: an unknown type falls back to a default behavior (or to the remote one) -> the null lines turn red; an entry whose class is
	//           None is dereferenced -> crash, red.
	It("Criterion 10: a type absent from the catalog or an empty catalog gives no behavior", [this]()
	{
		UTestUseCatalog* Catalog = NewObject<UTestUseCatalog>(GetTransientPackage());
		TStrongObjectPtr<UTestUseCatalog> Keep(Catalog);
		TestTrue(TEXT("empty catalog: Seed"), Catalog->FindBehavior(EResourceType::Seed) == nullptr);
		TestTrue(TEXT("empty catalog: Wood"), Catalog->FindBehavior(EResourceType::Wood) == nullptr);
		FHotbarSlot Remote;
		Remote.Kind = EHotbarItemKind::Remote;
		FHotbarSlot Staff;
		Staff.Kind = EHotbarItemKind::Staff;
		FHotbarSlot EmptySlot;
		TestTrue(TEXT("empty catalog: remote"), Catalog->FindBehaviorFor(Remote) == nullptr);
		TestTrue(TEXT("empty catalog: staff"), Catalog->FindBehaviorFor(Staff) == nullptr);
		TestTrue(TEXT("empty catalog: an empty slot"), Catalog->FindBehaviorFor(EmptySlot) == nullptr);

		Catalog->SetBehavior(EResourceType::Seed, UTestUseBehaviorA::StaticClass());
		Catalog->SetBehavior(EResourceType::Wheat, nullptr); // an entry without class
		TestTrue(TEXT("Wood is not in the catalog"), Catalog->FindBehavior(EResourceType::Wood) == nullptr);
		TestTrue(TEXT("Stone is not in the catalog"), Catalog->FindBehavior(EResourceType::Stone) == nullptr);
		TestTrue(TEXT("Bone is not in the catalog"), Catalog->FindBehavior(EResourceType::Bone) == nullptr);
		TestTrue(TEXT("an entry with no class gives no behavior"), Catalog->FindBehavior(EResourceType::Wheat) == nullptr);
		TestTrue(TEXT("no remote entry: no remote behavior"), Catalog->FindBehaviorFor(Remote) == nullptr);
		TestTrue(TEXT("no staff entry: no staff behavior"), Catalog->FindBehaviorFor(Staff) == nullptr);

		// A catalog with only the remote entry gives nothing for the staff (the two unique items do not share an entry).
		Catalog->SetRemote(UTestUseBehaviorC::StaticClass());
		TestTrue(TEXT("only the remote entry is set: the staff still has none"), Catalog->FindBehaviorFor(Staff) == nullptr);
		TestTrue(TEXT("only the remote entry is set: the remote has one"), Catalog->FindBehaviorFor(Remote) == GetDefault<UTestUseBehaviorC>());
	});

	// Spec: "SpellManaCost passe a 0 par defaut". Mutation: the default is back to a positive cost -> red.
	It("Spec values: the basic attack costs no mana by default", [this]()
	{
		float Cost = -1.0f;
		if (!TestTrue(TEXT("SpellManaCost is readable"), ItemUseSpecPrivate::ReadFloat(GetDefault<USpellCastingComponent>(), TEXT("SpellManaCost"), Cost))) { return; }
		TestEqual(TEXT("SpellManaCost"), Cost, 0.0f, 0.0001f);
	});
}

// ----------------------------------------------------------------------------------------------------------------------------------
// The Character: right click, left click, drink
// ----------------------------------------------------------------------------------------------------------------------------------

BEGIN_DEFINE_SPEC(FItemUseSpec, "SpookySpores.ItemUse.Character",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

	ItemUseTest::FWorldFixture Fx;
	TStrongObjectPtr<UTestUseCatalog> Catalog;
	TStrongObjectPtr<UTimedUseTestListener> TimedListener;
	ATestItemUseCharacter* Player = nullptr;

	bool RequireReady();
	// Spawns the player at the origin (BeginPlay done) with the test catalog. Class null = ATestItemUseCharacter.
	bool SpawnPlayer(UClass* Class = nullptr);
	void Advance(int32 Steps);
	// One almost empty tick: the interaction component traces once (the aimed target is updated by the tick), nothing else moves.
	void Settle();
	int32 AmountAt(int32 Index) const;
	bool IsSlotEmpty(int32 Index) const;
	// A stack parked in an EMPTY hotbar slot.
	bool Stock(EResourceType Type, int32 Amount, int32 Index);
	// Fills the bar (but the active slot 0 and the slots the Staff (7) and the Remote (8) hold) and the whole inventory with full stacks of bones.
	bool FillEverythingButActiveSlot();
	// Potion behavior of the test catalog, a player with Potions potions in slot 0, health at HealthRatio, a listener on the timed use.
	bool SetupDrink(int32 Potions, float HealthRatio, UClass* PotionBehavior = nullptr);
	// Ticks until Done() (bounded): the test world fires timers up to two ticks late, so a positive outcome waits for its condition.
	bool AdvanceUntil(TFunctionRef<bool()> Done, int32 MaxSteps = 12, int32* OutSteps = nullptr);
	UTimedUseComponent* TimedUse() const;
	ATestUseTarget* SpawnUseTarget(double X);
	ATestAttackTarget* SpawnAttackTarget(double X);
	ATestTraceableField* SpawnField(double X, EFieldState State);
	AActor* SpawnFloor(const FVector& Location, const FRotator& Rotation);
	// Ticks once then checks that the interaction trace sees Expected within the interact range.
	bool AimAt(AActor* Expected);
	int32 CountServants() const;
	void ExpectRatio(const FString& What, const UHealthComponent* Health, float Expected);

END_DEFINE_SPEC(FItemUseSpec)

bool FItemUseSpec::RequireReady()
{
	if (!Fx.bReady)
	{
		AddError(TEXT("Test world, game instance or settings unavailable: harness problem, the assertions of this test did not run."));
	}
	return Fx.bReady;
}

bool FItemUseSpec::SpawnPlayer(UClass* Class)
{
	if (!RequireReady())
	{
		return false;
	}
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	const FTransform Where(FVector::ZeroVector);
	Player = Cast<ATestItemUseCharacter>(Fx.Base.World->SpawnActor(Class != nullptr ? Class : ATestItemUseCharacter::StaticClass(), &Where, Params));
	if (!TestNotNull(TEXT("harness: the player is spawned"), Player))
	{
		return false;
	}
	Player->SetCatalog(Catalog.Get());
	return TestEqual(TEXT("harness: the active hotbar slot starts at 0"), Fx.Base.Hotbar->GetActiveSlot(), 0);
}

void FItemUseSpec::Advance(int32 Steps)
{
	ItemUseTest::Advance(*Fx.Base.Wrapper, Steps);
}

bool FItemUseSpec::AdvanceUntil(TFunctionRef<bool()> Done, int32 MaxSteps, int32* OutSteps)
{
	return ItemUseTest::AdvanceUntil(*Fx.Base.Wrapper, Done, MaxSteps, OutSteps);
}

void FItemUseSpec::Settle()
{
	Fx.Base.Wrapper->TickTestWorld(0.001f);
}

int32 FItemUseSpec::AmountAt(int32 Index) const
{
	FHotbarSlot Slot;
	return (Fx.Base.Hotbar->GetSlotAt(Index, Slot) && Slot.Kind == EHotbarItemKind::Resource) ? Slot.Amount : 0;
}

bool FItemUseSpec::IsSlotEmpty(int32 Index) const
{
	FHotbarSlot Slot;
	return Fx.Base.Hotbar->GetSlotAt(Index, Slot) && Slot.Kind == EHotbarItemKind::Empty;
}

bool FItemUseSpec::Stock(EResourceType Type, int32 Amount, int32 Index)
{
	return HotbarTest::PutInHotbar(*this, Fx.Base.World, Type, Amount, Index);
}

bool FItemUseSpec::FillEverythingButActiveSlot()
{
	for (int32 Index = 1; Index < Fx.Base.Hotbar->GetSlotCount(); ++Index)
	{
		if (!IsSlotEmpty(Index))
		{
			continue; // the Staff and the Remote stay where they are
		}
		if (!Stock(EResourceType::Bone, 10, Index))
		{
			return false;
		}
	}
	for (int32 Index = 0; Index < Fx.Base.Inventory->GetSlotCount(); ++Index)
	{
		if (!HotbarTest::PutInInventory(*this, Fx.Base.World, EResourceType::Bone, 10, Index))
		{
			return false;
		}
	}
	return true;
}

UTimedUseComponent* FItemUseSpec::TimedUse() const
{
	return Player != nullptr ? Player->FindComponentByClass<UTimedUseComponent>() : nullptr;
}

bool FItemUseSpec::SetupDrink(int32 Potions, float HealthRatio, UClass* PotionBehavior)
{
	if (!RequireReady())
	{
		return false;
	}
	Catalog->SetBehavior(EResourceType::Potion, PotionBehavior != nullptr ? PotionBehavior : UTestShortPotionBehavior::StaticClass());
	if (!SpawnPlayer() || !Stock(EResourceType::Potion, Potions, 0))
	{
		return false;
	}
	UTimedUseComponent* Timed = TimedUse();
	if (!TestNotNull(TEXT("harness: the Character carries a UTimedUseComponent"), Timed))
	{
		return false;
	}
	Player->Health->SetHealthPercent(HealthRatio);
	Timed->OnTimedUseStarted.AddDynamic(TimedListener.Get(), &UTimedUseTestListener::HandleStarted);
	Timed->OnTimedUseFinished.AddDynamic(TimedListener.Get(), &UTimedUseTestListener::HandleFinished);
	return true;
}

ATestUseTarget* FItemUseSpec::SpawnUseTarget(double X)
{
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	return Fx.Base.World->SpawnActor<ATestUseTarget>(ATestUseTarget::StaticClass(), FTransform(FVector(X, 0.0, 0.0)), Params);
}

ATestAttackTarget* FItemUseSpec::SpawnAttackTarget(double X)
{
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	return Fx.Base.World->SpawnActor<ATestAttackTarget>(ATestAttackTarget::StaticClass(), FTransform(FVector(X, 0.0, 0.0)), Params);
}

ATestTraceableField* FItemUseSpec::SpawnField(double X, EFieldState State)
{
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ATestTraceableField* Field = Fx.Base.World->SpawnActor<ATestTraceableField>(ATestTraceableField::StaticClass(), FTransform(FVector(X, 0.0, 0.0)), Params);
	if (Field != nullptr)
	{
		FieldPlotTest::SetState(Field, State);
	}
	return Field;
}

AActor* FItemUseSpec::SpawnFloor(const FVector& Location, const FRotator& Rotation)
{
	AActor* Floor = Fx.Base.World->SpawnActor<AActor>();
	if (Floor == nullptr)
	{
		return nullptr;
	}
	UBoxComponent* Box = NewObject<UBoxComponent>(Floor, TEXT("FloorBox"));
	Box->SetBoxExtent(FVector(3000.0, 3000.0, 1.0));
	Box->SetCollisionProfileName(TEXT("BlockAll"));
	// Blocks the traces but not the capsule of a spawning servant.
	Box->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
	Floor->SetRootComponent(Box);
	Box->RegisterComponent();
	Box->SetWorldLocationAndRotation(Location, Rotation);
	return Floor;
}

bool FItemUseSpec::AimAt(AActor* Expected)
{
	Settle();
	AActor* Aimed = nullptr;
	const bool bSeen = Player->Interaction->GetInteractableTarget(Aimed);
	return TestTrue(TEXT("harness: the interaction trace sees the expected target within the interact range"), bSeen && Aimed == Expected);
}

int32 FItemUseSpec::CountServants() const
{
	int32 Count = 0;
	for (TActorIterator<AServant> It(Fx.Base.World); It; ++It)
	{
		++Count;
	}
	return Count;
}

void FItemUseSpec::ExpectRatio(const FString& What, const UHealthComponent* Health, float Expected)
{
	if (TestNotNull(*FString::Printf(TEXT("%s: has a health component"), *What), Health))
	{
		TestEqual(*FString::Printf(TEXT("%s: health ratio"), *What), Health->GetHealthPercent(), Expected, 0.001f);
	}
}

void FItemUseSpec::Define()
{
	using namespace ItemUseSpecPrivate;

	BeforeEach([this]()
	{
		Player = nullptr;
		Catalog.Reset(NewObject<UTestUseCatalog>(GetTransientPackage()));
		TimedListener.Reset(NewObject<UTimedUseTestListener>(GetTransientPackage()));
		GetMutableDefault<UTestUseBehaviorA>()->Reset();
		GetMutableDefault<UTestUseBehaviorB>()->Reset();
		GetMutableDefault<UTestUseBehaviorC>()->Reset();
		GetMutableDefault<UTestRedirectPotionBehavior>()->Redirect.Reset();
		Fx.Begin(*this, 4, 10);
	});

	AfterEach([this]()
	{
		GetMutableDefault<UTestRedirectPotionBehavior>()->Redirect.Reset();
		Player = nullptr;
		TimedListener.Reset();
		Catalog.Reset();
		Fx.End(*this);
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	Describe("Right click routing", [this]()
	{
		// Mutation (critical): the Character reads slot 0 (or the first non-empty slot) instead of the active one, hard-codes a type, or builds the
		//           context with null pointers -> the second click runs A instead of B, or a context line turns red.
		It("Criterion 10: the behavior of the ACTIVE slot type runs with the user the hotbar the timed use and the interaction", [this]()
		{
			Catalog->SetBehavior(EResourceType::Seed, UTestUseBehaviorA::StaticClass());
			Catalog->SetBehavior(EResourceType::Wood, UTestUseBehaviorB::StaticClass());
			if (!SpawnPlayer() || !Stock(EResourceType::Seed, 2, 0) || !Stock(EResourceType::Wood, 1, 1)) { return; }
			const UTestUseBehaviorA* BehaviorA = GetDefault<UTestUseBehaviorA>();
			const UTestUseBehaviorB* BehaviorB = GetDefault<UTestUseBehaviorB>();

			Player->CallUseActiveItem();
			TestEqual(TEXT("slot 0 is active: the Seed behavior ran once"), BehaviorA->Calls, 1);
			TestEqual(TEXT("the Wood behavior did not run"), BehaviorB->Calls, 0);
			TestTrue(TEXT("context: the user is the player"), BehaviorA->LastContext.User == Player);
			TestTrue(TEXT("context: the hotbar is the world hotbar"), BehaviorA->LastContext.Hotbar == Fx.Base.Hotbar);
			TestTrue(TEXT("context: the timed use is the one of the player"), BehaviorA->LastContext.TimedUse != nullptr && BehaviorA->LastContext.TimedUse == TimedUse());
			TestTrue(TEXT("context: the interaction component is the one of the player"), BehaviorA->LastContext.Interaction == Player->Interaction);

			TestTrue(TEXT("harness: slot 1 becomes active"), Fx.Base.Hotbar->SetActiveSlot(1));
			Player->CallUseActiveItem();
			TestEqual(TEXT("slot 1 is active: the Wood behavior ran once"), BehaviorB->Calls, 1);
			TestEqual(TEXT("the Seed behavior did not run again"), BehaviorA->Calls, 1);
		});

		// Spec: "un type absent du catalogue ne fait rien (le Character ne connait aucun objet)" and "type sans comportement = repli".
		// Mutation: the Character falls back to a default behavior for an unknown type, or skips the fallback when no behavior is found
		//           -> a behavior call or the missing secondary call turns red; the stack is spent by the Character -> the amount line turns red.
		It("Criterion 10: a type absent from the catalog runs nothing and falls back to the aimed interactable", [this]()
		{
			Catalog->SetBehavior(EResourceType::Seed, UTestUseBehaviorA::StaticClass());
			if (!SpawnPlayer() || !Stock(EResourceType::Stone, 3, 0)) { return; }
			ATestUseTarget* Target = SpawnUseTarget(100.0);
			if (!TestNotNull(TEXT("harness: target spawned"), Target) || !AimAt(Target)) { return; }

			Player->CallUseActiveItem();
			TestEqual(TEXT("no behavior ran"), GetDefault<UTestUseBehaviorA>()->Calls, 0);
			TestEqual(TEXT("the aimed interactable got the secondary interaction"), Target->SecondaryCalls, 1);
			TestTrue(TEXT("with the player as interacting actor"), Target->LastSecondaryActor.Get() == Player);
			TestEqual(TEXT("the stack was not touched"), AmountAt(0), 3);
		});

		// Mutation (critical): the fallback also runs when the behavior returned true (the click is not consumed) -> the second count turns red;
		//           the fallback never runs on false -> the first count turns red.
		It("Criterion 10: a behavior that returns false falls back to the aimed interactable and true ends the click", [this]()
		{
			Catalog->SetBehavior(EResourceType::Seed, UTestUseBehaviorA::StaticClass());
			if (!SpawnPlayer() || !Stock(EResourceType::Seed, 2, 0)) { return; }
			ATestUseTarget* Target = SpawnUseTarget(100.0);
			if (!TestNotNull(TEXT("harness: target spawned"), Target) || !AimAt(Target)) { return; }
			UTestUseBehaviorA* BehaviorA = GetMutableDefault<UTestUseBehaviorA>();

			BehaviorA->bResult = false;
			Player->CallUseActiveItem();
			TestEqual(TEXT("false: the behavior ran"), BehaviorA->Calls, 1);
			TestEqual(TEXT("false: the fallback ran"), Target->SecondaryCalls, 1);

			BehaviorA->bResult = true;
			Player->CallUseActiveItem();
			TestEqual(TEXT("true: the behavior ran again"), BehaviorA->Calls, 2);
			TestEqual(TEXT("true: the fallback did not run again"), Target->SecondaryCalls, 1);
		});

		// Spec edge: "emplacement vide ... repli". Mutation: an empty slot reads garbage (the behavior of type Seed, the default of the enum) ->
		//           the behavior count turns red; an empty slot skips the fallback -> the secondary count turns red.
		It("Criterion 8: an empty active slot runs no behavior and falls back to the aimed interactable", [this]()
		{
			Catalog->SetBehavior(EResourceType::Seed, UTestUseBehaviorA::StaticClass());
			if (!SpawnPlayer() || !Stock(EResourceType::Seed, 2, 0)) { return; }
			if (!TestTrue(TEXT("harness: slot 2 becomes active"), Fx.Base.Hotbar->SetActiveSlot(2)) || !TestTrue(TEXT("harness: it is empty"), IsSlotEmpty(2))) { return; }
			ATestUseTarget* Target = SpawnUseTarget(100.0);
			if (!TestNotNull(TEXT("harness: target spawned"), Target) || !AimAt(Target)) { return; }

			Player->CallUseActiveItem();
			TestEqual(TEXT("no behavior ran"), GetDefault<UTestUseBehaviorA>()->Calls, 0);
			TestEqual(TEXT("the fallback ran"), Target->SecondaryCalls, 1);
			TestEqual(TEXT("the other slot was not touched"), AmountAt(0), 2);
		});

		// Spec: the fallback target must be "dans InteractRange". Mutation: the range is ignored (the trace result of the grab range is used)
		//           -> the far target receives the interaction: red. Nothing aimed: nothing happens (and no crash).
		It("Criterion 8: a target out of the interact range or no target at all gets no fallback", [this]()
		{
			if (!SpawnPlayer() || !Stock(EResourceType::Stone, 3, 0)) { return; }
			ATestUseTarget* Far = SpawnUseTarget(330.0); // seen by the grab range (400) but beyond the interact range (200)
			if (!TestNotNull(TEXT("harness: target spawned"), Far)) { return; }
			Settle();
			AActor* Aimed = nullptr;
			TestFalse(TEXT("precondition: the far target is not an interactable target"), Player->Interaction->GetInteractableTarget(Aimed));

			Player->CallUseActiveItem();
			TestEqual(TEXT("the far target got nothing"), Far->SecondaryCalls, 0);

			Far->Destroy();
			Settle();
			Player->CallUseActiveItem();
			TestEqual(TEXT("nothing aimed: the stack is untouched"), AmountAt(0), 3);
		});

		// Spec: the remote has its own entry (no EResourceType): in hand = slot of kind Remote. Mutation: the Remote slot is read as a resource
		//           (the behavior of the default type Seed runs) -> the A count turns red; RemoteUse is not read -> the C count turns red.
		It("Criterion 8: the remote in the active slot runs the remote behavior and falls back like any item", [this]()
		{
			Catalog->SetBehavior(EResourceType::Seed, UTestUseBehaviorA::StaticClass());
			Catalog->SetRemote(UTestUseBehaviorC::StaticClass());
			if (!SpawnPlayer()) { return; }
			const int32 RemoteSlot = Fx.Base.Hotbar->GetSlotCount() - 1;
			FHotbarSlot Slot;
			if (!TestTrue(TEXT("harness: the last slot holds the remote"), Fx.Base.Hotbar->GetSlotAt(RemoteSlot, Slot) && Slot.Kind == EHotbarItemKind::Remote)
				|| !TestTrue(TEXT("harness: the remote slot becomes active"), Fx.Base.Hotbar->SetActiveSlot(RemoteSlot))) { return; }
			UTestUseBehaviorC* BehaviorC = GetMutableDefault<UTestUseBehaviorC>();

			Player->CallUseActiveItem();
			TestEqual(TEXT("the remote behavior ran"), BehaviorC->Calls, 1);
			TestEqual(TEXT("the Seed behavior did not"), GetDefault<UTestUseBehaviorA>()->Calls, 0);

			BehaviorC->bResult = false;
			ATestUseTarget* Target = SpawnUseTarget(100.0);
			if (!TestNotNull(TEXT("harness: target spawned"), Target) || !AimAt(Target)) { return; }
			Player->CallUseActiveItem();
			TestEqual(TEXT("the remote behavior refusing falls back to the aimed interactable"), Target->SecondaryCalls, 1);
		});
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	Describe("Seeds", [this]()
	{
		// Spec: "Depense SeedCost dans l'emplacement actif (pas barre d'abord)". The seeds of slot 0 (NOT active) must stay intact.
		// Mutation (critical): the seeds are taken "bar first" (TrySpendPlayerResource) -> slot 0 loses 2 and slot 1 keeps 4: both amount lines red;
		//           SeedCost is not spent, or 1 is spent instead of SeedCost -> the amount line turns red; the field does not start growing -> red.
		It("Criterion 1: planting on an empty field spends SeedCost from the active slot only and starts the growth", [this]()
		{
			Catalog->SetBehavior(EResourceType::Seed, UUseSeedBehavior::StaticClass());
			if (!SpawnPlayer() || !Stock(EResourceType::Seed, 5, 0) || !Stock(EResourceType::Seed, 4, 1)) { return; }
			TestTrue(TEXT("harness: slot 1 becomes active"), Fx.Base.Hotbar->SetActiveSlot(1));
			ATestTraceableField* Field = SpawnField(100.0, EFieldState::Empty);
			if (!TestNotNull(TEXT("harness: field spawned"), Field) || !TestTrue(TEXT("harness: SeedCost set to 2"), FieldPlotTest::SetSeedCost(Field, 2)) || !AimAt(Field)) { return; }

			Player->CallUseActiveItem();
			FieldPlotTest::ExpectState(*this, TEXT("after the right click"), Field, EFieldState::Growing);
			TestEqual(TEXT("the active slot paid SeedCost"), AmountAt(1), 2);
			TestEqual(TEXT("the seeds of the other slot are intact"), AmountAt(0), 5);
		});

		// Mutation: a Growing or Grown field is planted again or harvested (the click is not a no-op) -> the state / amount / drop lines red;
		//           SeedCost is ignored when the pile is too small (spends what is there) -> the last amount line turns red.
		It("Criterion 2: a growing or grown field and a pile smaller than SeedCost change nothing", [this]()
		{
			Catalog->SetBehavior(EResourceType::Seed, UUseSeedBehavior::StaticClass());
			if (!SpawnPlayer() || !Stock(EResourceType::Seed, 5, 0)) { return; }
			ATestTraceableField* Field = SpawnField(100.0, EFieldState::Growing);
			if (!TestNotNull(TEXT("harness: field spawned"), Field) || !TestTrue(TEXT("harness: SeedCost set to 2"), FieldPlotTest::SetSeedCost(Field, 2))
				|| !TestTrue(TEXT("harness: a harvest would drop something"), FieldPlotTest::SetDrops(Field, { DropWithClass(EResourceType::Wheat, 1, 1) })) || !AimAt(Field)) { return; }

			Player->CallUseActiveItem();
			FieldPlotTest::ExpectState(*this, TEXT("growing field"), Field, EFieldState::Growing);
			TestEqual(TEXT("growing field: seeds untouched"), AmountAt(0), 5);

			FieldPlotTest::SetState(Field, EFieldState::Grown);
			Player->CallUseActiveItem();
			FieldPlotTest::ExpectState(*this, TEXT("grown field"), Field, EFieldState::Grown);
			TestEqual(TEXT("grown field: seeds untouched"), AmountAt(0), 5);
			TestEqual(TEXT("grown field: the right click did not harvest"), FieldPlotTest::CountDrops(Fx.Base.World), 0);

			FieldPlotTest::SetState(Field, EFieldState::Empty);
			Fx.Base.Hotbar->TrySpendActiveItem(EResourceType::Seed, 4); // one seed left, SeedCost is 2
			Player->CallUseActiveItem();
			FieldPlotTest::ExpectState(*this, TEXT("empty field but a pile smaller than SeedCost"), Field, EFieldState::Empty);
			TestEqual(TEXT("the single seed is not spent"), AmountAt(0), 1);
		});

		// Spec: "cible = telecommande posee: l'ecran s'ouvre (repli)". The remote is replaced here by any interactable that is not a field:
		//           the behavior must answer false (nothing planted, nothing spent) so that the fallback runs.
		// Mutation: the behavior returns true whatever the target -> the fallback count turns red.
		It("Criterion 2: seeds aimed at a non-field interactable spend nothing and fall back to it", [this]()
		{
			Catalog->SetBehavior(EResourceType::Seed, UUseSeedBehavior::StaticClass());
			if (!SpawnPlayer() || !Stock(EResourceType::Seed, 5, 0)) { return; }
			ATestUseTarget* Target = SpawnUseTarget(100.0);
			if (!TestNotNull(TEXT("harness: target spawned"), Target) || !AimAt(Target)) { return; }

			Player->CallUseActiveItem();
			TestEqual(TEXT("the fallback ran"), Target->SecondaryCalls, 1);
			TestEqual(TEXT("nothing was spent"), AmountAt(0), 5);
		});

		// Mutation: the range check is dropped (a field of the grab range is planted) -> the state line turns red.
		It("Criterion 2: an empty field out of the interact range is not planted", [this]()
		{
			Catalog->SetBehavior(EResourceType::Seed, UUseSeedBehavior::StaticClass());
			if (!SpawnPlayer() || !Stock(EResourceType::Seed, 5, 0)) { return; }
			ATestTraceableField* Field = SpawnField(330.0, EFieldState::Empty);
			if (!TestNotNull(TEXT("harness: field spawned"), Field)) { return; }
			Settle();

			Player->CallUseActiveItem();
			FieldPlotTest::ExpectState(*this, TEXT("far field"), Field, EFieldState::Empty);
			TestEqual(TEXT("seeds untouched"), AmountAt(0), 5);
		});

		// Spec edge: "Derniere graine depensee: l'emplacement reste actif, le clic suivant ne fait rien (repli)".
		// Mutation: the emptied slot loses the activation (slot changes) -> the active slot line turns red; the second click plants or spends
		//           from another slot -> the state / amount lines turn red.
		It("Edge case: the last seeds leave the slot active and the next click does nothing", [this]()
		{
			Catalog->SetBehavior(EResourceType::Seed, UUseSeedBehavior::StaticClass());
			if (!SpawnPlayer() || !Stock(EResourceType::Seed, 2, 0) || !Stock(EResourceType::Seed, 3, 1)) { return; }
			ATestTraceableField* Field = SpawnField(100.0, EFieldState::Empty);
			if (!TestNotNull(TEXT("harness: field spawned"), Field) || !TestTrue(TEXT("harness: SeedCost set to 2"), FieldPlotTest::SetSeedCost(Field, 2)) || !AimAt(Field)) { return; }

			Player->CallUseActiveItem();
			TestTrue(TEXT("the slot is empty"), IsSlotEmpty(0));
			TestEqual(TEXT("it is still the active slot"), Fx.Base.Hotbar->GetActiveSlot(), 0);

			FieldPlotTest::SetState(Field, EFieldState::Empty);
			Player->CallUseActiveItem();
			FieldPlotTest::ExpectState(*this, TEXT("second click on an empty slot"), Field, EFieldState::Empty);
			TestEqual(TEXT("the seeds of slot 1 are not used instead"), AmountAt(1), 3);
		});
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	Describe("Necrospore", [this]()
	{
		// Spec: "point de sol valide (GetPlacementPoint) avant toute depense". The eye is 100 cm up and looks 30 degrees down: it meets the floor
		//           at 200 cm along the ray, so the servant stands at about x = 173. Sky (looking up) and a 60 degree slope (normal Z 0.5 < 0.7)
		//           must place nothing and spend nothing.
		// Mutation (critical): the Necrospore is spent before the ground is checked, or the slope / sky is not refused -> the servant count or
		//           the amount line of the refusing phases turns red; the servant is placed at the player instead of the aimed point -> the
		//           location line turns red; nothing is spent on success -> the amount line turns red.
		It("Criterion 3: a servant appears on valid ground and costs one Necrospore while sky and slope place nothing", [this]()
		{
			Catalog->SetBehavior(EResourceType::Necrospore, UTestPlaceServantBehavior::StaticClass());
			if (!SpawnPlayer() || !Stock(EResourceType::Necrospore, 3, 0)) { return; }
			Player->EyeOffset = FVector(0.0, 0.0, 100.0);

			// Sky: nothing to hit.
			Player->EyeRotation = FRotator(45.0, 0.0, 0.0);
			Player->CallUseActiveItem();
			TestEqual(TEXT("sky: no servant"), CountServants(), 0);
			TestEqual(TEXT("sky: the pile is unchanged"), AmountAt(0), 3);

			// Slope.
			AActor* Slope = SpawnFloor(FVector(150.0, 0.0, 0.0), FRotator(60.0, 0.0, 0.0));
			if (!TestNotNull(TEXT("harness: slope spawned"), Slope)) { return; }
			Player->EyeRotation = FRotator(-30.0, 0.0, 0.0);
			Player->CallUseActiveItem();
			TestEqual(TEXT("slope: no servant"), CountServants(), 0);
			TestEqual(TEXT("slope: the pile is unchanged"), AmountAt(0), 3);
			Slope->Destroy();

			// Flat ground: its top is at z = 0.
			if (!TestNotNull(TEXT("harness: floor spawned"), SpawnFloor(FVector(0.0, 0.0, -1.0), FRotator::ZeroRotator))) { return; }
			Player->CallUseActiveItem();
			if (!TestEqual(TEXT("flat ground: one servant appeared"), CountServants(), 1)) { return; }
			TestEqual(TEXT("flat ground: the pile lost one Necrospore"), AmountAt(0), 2);
			for (TActorIterator<AServant> ServantIt(Fx.Base.World); ServantIt; ++ServantIt)
			{
				const FVector Expected(100.0 / FMath::Tan(FMath::DegreesToRadians(30.0)), 0.0, 0.0);
				TestTrue(*FString::Printf(TEXT("the servant stands at the aimed ground point (expected x %.0f, found %s)"), Expected.X, *ServantIt->GetActorLocation().ToString()),
				         FVector::Dist2D(ServantIt->GetActorLocation(), Expected) < 100.0);
			}
		});

		// Mutation: a behavior without servant class spends the Necrospore anyway (or crashes) -> the amount line turns red.
		It("Criterion 3: a Necrospore behavior without servant class places nothing and spends nothing", [this]()
		{
			Catalog->SetBehavior(EResourceType::Necrospore, UUsePlaceServantBehavior::StaticClass());
			if (!SpawnPlayer() || !Stock(EResourceType::Necrospore, 3, 0)) { return; }
			Player->EyeOffset = FVector(0.0, 0.0, 100.0);
			Player->EyeRotation = FRotator(-30.0, 0.0, 0.0);
			if (!TestNotNull(TEXT("harness: floor spawned"), SpawnFloor(FVector(0.0, 0.0, -1.0), FRotator::ZeroRotator))) { return; }

			Player->CallUseActiveItem();
			TestEqual(TEXT("no servant"), CountServants(), 0);
			TestEqual(TEXT("the pile is unchanged"), AmountAt(0), 3);
		});
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	Describe("Potion", [this]()
	{
		// Spec (criterion 4): "au clic rien n'est depense ni soigne; a la fin de DrinkDuration sante + PotionHealAmount et pile -1".
		// Mutation (critical): the potion is spent or the heal applied at the click -> the "during the drink" lines turn red; the heal is applied
		//           without spending (or twice) -> the final amount line turns red; the end never comes (timer not started) -> the final lines
		//           turn red; OnTimedUseFinished(true) is not sent -> the listener lines turn red.
		It("Criterion 4: nothing is spent or healed at the click then the end heals and spends one potion", [this]()
		{
			if (!SetupDrink(3, 0.5f)) { return; }

			Player->CallUseActiveItem();
			TestTrue(TEXT("a drink is in progress"), TimedUse()->IsBusy());
			TestEqual(TEXT("OnTimedUseStarted once"), TimedListener->StartedCount, 1);
			ExpectRatio(TEXT("at the click"), Player->Health, 0.5f);
			TestEqual(TEXT("at the click: no potion spent"), AmountAt(0), 3);

			Advance(2);
			TestTrue(TEXT("still drinking before the end"), TimedUse()->IsBusy());
			ExpectRatio(TEXT("before the end"), Player->Health, 0.5f);
			TestEqual(TEXT("before the end: no potion spent"), AmountAt(0), 3);

			AdvanceUntil([this]() { return !TimedUse()->IsBusy(); });
			TestFalse(TEXT("the drink is over"), TimedUse()->IsBusy());
			ExpectRatio(TEXT("after the end: +30 of 100"), Player->Health, 0.8f);
			TestEqual(TEXT("after the end: one potion spent"), AmountAt(0), 2);
			TestEqual(TEXT("OnTimedUseFinished(true) once"), TimedListener->CountFinished(true), 1);
			TestEqual(TEXT("and never false"), TimedListener->CountFinished(false), 0);
		});

		// Spec: "(plafonnee)". Mutation: the heal is not capped by the maximum -> the ratio goes above 1: red.
		It("Criterion 4: the heal is capped by the maximum health and the potion is still spent", [this]()
		{
			if (!SetupDrink(3, 0.9f)) { return; }
			Player->CallUseActiveItem();
			AdvanceUntil([this]() { return !TimedUse()->IsBusy(); });
			ExpectRatio(TEXT("capped"), Player->Health, 1.0f);
			TestEqual(TEXT("the potion was spent"), AmountAt(0), 2);
		});

		// Spec edge: "Derniere potion depensee: l'emplacement reste actif, le clic suivant ne fait rien (repli)".
		// Mutation: the emptied slot becomes inactive or the next click starts a drink from nothing -> a line turns red.
		It("Edge case: the last potion leaves the slot active and the next click does nothing", [this]()
		{
			if (!SetupDrink(1, 0.5f)) { return; }
			Player->CallUseActiveItem();
			AdvanceUntil([this]() { return !TimedUse()->IsBusy(); });
			TestTrue(TEXT("the slot is empty"), IsSlotEmpty(0));
			TestEqual(TEXT("it is still active"), Fx.Base.Hotbar->GetActiveSlot(), 0);

			Player->CallUseActiveItem();
			TestFalse(TEXT("no new drink"), TimedUse()->IsBusy());
			TestEqual(TEXT("only the first drink was announced"), TimedListener->StartedCount, 1);
		});

		// Spec: "Sante max: boisson non lancee, pile inchangee, repli (telecommande visee: s'ouvre)".
		// Mutation (critical): the full health check is removed -> a drink starts (busy line red) and a potion would be lost; the fallback
		//           does not run on a refused potion -> the secondary count turns red.
		It("Criterion 4: at full health the potion is refused and the click falls back to the aimed interactable", [this]()
		{
			if (!SetupDrink(3, 1.0f)) { return; }
			ATestUseTarget* Target = SpawnUseTarget(100.0);
			if (!TestNotNull(TEXT("harness: target spawned"), Target) || !AimAt(Target)) { return; }

			Player->CallUseActiveItem();
			TestFalse(TEXT("no drink"), TimedUse()->IsBusy());
			TestEqual(TEXT("no OnTimedUseStarted"), TimedListener->StartedCount, 0);
			TestEqual(TEXT("the pile is unchanged"), AmountAt(0), 3);
			TestEqual(TEXT("the aimed interactable got the click"), Target->SecondaryCalls, 1);

			Target->Destroy();
			Settle();
			Player->CallUseActiveItem();
			TestFalse(TEXT("without target: still no drink"), TimedUse()->IsBusy());
		});

		// Spec: "false si une cible interactive est visee (repli)". Mutation: the target check is dropped (the potion is drunk although a
		//           remote is aimed) -> the busy line and the missing secondary call turn red.
		It("Criterion 4: with health missing but an interactable aimed the potion is not drunk and the click falls back", [this]()
		{
			if (!SetupDrink(3, 0.5f)) { return; }
			ATestUseTarget* Target = SpawnUseTarget(100.0);
			if (!TestNotNull(TEXT("harness: target spawned"), Target) || !AimAt(Target)) { return; }

			Player->CallUseActiveItem();
			TestFalse(TEXT("no drink"), TimedUse()->IsBusy());
			TestEqual(TEXT("the pile is unchanged"), AmountAt(0), 3);
			TestEqual(TEXT("the aimed interactable got the click"), Target->SecondaryCalls, 1);
		});

		// Spec: "un second clic droit pendant la boisson ne lance pas une seconde boisson" (and the click is ignored: no restart of the timer).
		// Timing (the test world fires a timer armed between two ticks up to 2 ticks late): a 0.6 s drink armed at tick 0 ends at tick 8 (9 at
		//         worst). The second click comes at tick 5; a timer restarted there would end around tick 13. The first drink must therefore
		//         be over by tick 9 in total.
		// Mutation (critical): the click while drinking starts a new timer / a second drink (or restarts the running one) -> the drink ends
		//         after tick 9 (the "ended on time" line) or a second Started event arrives (the count line): red.
		It("Criterion 5: a second right click during the drink is ignored", [this]()
		{
			if (!SetupDrink(3, 0.5f, UTestLongPotionBehavior::StaticClass())) { return; }
			Player->CallUseActiveItem();
			Advance(5);
			if (!TestTrue(TEXT("precondition: still drinking at tick 5"), TimedUse()->IsBusy())) { return; }
			Player->CallUseActiveItem();
			TestEqual(TEXT("still a single drink announced"), TimedListener->StartedCount, 1);
			int32 Steps = 0;
			AdvanceUntil([this]() { return !TimedUse()->IsBusy(); }, 12, &Steps);
			TestTrue(*FString::Printf(TEXT("the first drink ended on time (tick %d of the original timer, 9 at most)"), 5 + Steps), 5 + Steps <= 9 && !TimedUse()->IsBusy());
			ExpectRatio(TEXT("healed once"), Player->Health, 0.8f);
			TestEqual(TEXT("one potion spent"), AmountAt(0), 2);
		});

		// Spec: "Boisson interrompue ... par un changement d'emplacement actif: rien soigne ni depense, OnTimedUseFinished(false)".
		// Selecting the slot that is already active is NOT a change (no broadcast): the drink goes on.
		// Mutation (critical): the active slot change does not cancel -> the drink ends and heals (health / amount lines red); every selection
		//           call cancels (even the same slot) -> the first "still drinking" line turns red; the timer survives the cancel -> the heal
		//           arrives later (the last lines turn red).
		It("Criterion 5: changing the active slot cancels the drink and nothing is healed or spent", [this]()
		{
			if (!SetupDrink(3, 0.5f)) { return; }
			Player->CallUseActiveItem();
			TestFalse(TEXT("selecting the active slot again is refused by the hotbar"), Fx.Base.Hotbar->SetActiveSlot(0));
			Advance(1);
			TestTrue(TEXT("selecting the same slot did not cancel"), TimedUse()->IsBusy());

			TestTrue(TEXT("harness: slot 1 becomes active"), Fx.Base.Hotbar->SetActiveSlot(1));
			TestFalse(TEXT("the drink is cancelled"), TimedUse()->IsBusy());
			TestEqual(TEXT("OnTimedUseFinished(false) once"), TimedListener->CountFinished(false), 1);
			Advance(6);
			ExpectRatio(TEXT("long after the end of the drink"), Player->Health, 0.5f);
			TestEqual(TEXT("no potion spent"), AmountAt(0), 3);
			TestEqual(TEXT("no completion was announced"), TimedListener->CountFinished(true), 0);
		});

		// Spec: FindHealTarget is the extension point of the future heart of the player. Mutation: the behavior heals the user directly instead
		//           of the heal target -> the player gets +30 and the redirected component nothing: both lines turn red.
		It("Criterion 4: the heal goes to the component returned by FindHealTarget", [this]()
		{
			Catalog->SetBehavior(EResourceType::Potion, UTestRedirectPotionBehavior::StaticClass());
			if (!SpawnPlayer() || !Stock(EResourceType::Potion, 3, 0)) { return; }
			ATestAttackTarget* Heart = SpawnAttackTarget(5000.0);
			if (!TestNotNull(TEXT("harness: stand-in heart spawned"), Heart)) { return; }
			Player->Health->SetHealthPercent(0.5f);
			Heart->Health->SetHealthPercent(0.5f);
			GetMutableDefault<UTestRedirectPotionBehavior>()->Redirect = Heart->Health;

			Player->CallUseActiveItem();
			AdvanceUntil([this]() { return !TimedUse()->IsBusy(); });
			ExpectRatio(TEXT("the redirected component is healed"), Heart->Health, 0.8f);
			ExpectRatio(TEXT("the player health is not"), Player->Health, 0.5f);
			TestEqual(TEXT("the potion was spent"), AmountAt(0), 2);
		});
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	Describe("Drink interrupted by the left click", [this]()
	{
		// Spec: "une attaque qui part (TryCastSpell vrai): rien soigne ni depense, OnTimedUseFinished(false), et l'action a lieu".
		// Mutation (critical): the Character does not cancel the drink when the attack starts -> the busy line and the heal line turn red;
		//           the attack is swallowed by the cancel -> the damage line turns red.
		It("Criterion 5: an attack that starts cancels the drink and still lands", [this]()
		{
			if (!SetupDrink(3, 0.5f)) { return; }
			float AfterHit = 0.0f;
			if (!ExpectedRatioAfterHit(*this, AfterHit)) { return; }
			ATestAttackTarget* Dummy = SpawnAttackTarget(100.0);
			if (!TestNotNull(TEXT("harness: attack target spawned"), Dummy)) { return; }
			Settle();
			Player->CallUseActiveItem();
			if (!TestTrue(TEXT("precondition: the drink started (an attackable target is not an interactable)"), TimedUse()->IsBusy())) { return; }

			Player->CallPrimaryAction();
			TestFalse(TEXT("the drink is cancelled"), TimedUse()->IsBusy());
			TestEqual(TEXT("OnTimedUseFinished(false) once"), TimedListener->CountFinished(false), 1);
			AdvanceUntil([Dummy]() { return Dummy->Health->GetHealthPercent() < 1.0f; });
			ExpectRatio(TEXT("the attack landed"), Dummy->Health, AfterHit);
			Advance(5);
			ExpectRatio(TEXT("nothing was healed"), Player->Health, 0.5f);
			TestEqual(TEXT("no potion spent"), AmountAt(0), 3);
		});

		// Spec: "une action refusee (attaque en recharge ...) n'interrompt pas". The swing cooldown is 0.5 s: the second click comes 0.2 s
		//           after the first attack, so TryCastSpell refuses.
		// Mutation (critical): any left click cancels the drink, refused or not -> the busy line after the refused click turns red.
		It("Criterion 5: an attack refused by the cooldown does not cancel the drink", [this]()
		{
			if (!SetupDrink(3, 0.5f)) { return; }
			ATestAttackTarget* Dummy = SpawnAttackTarget(100.0);
			if (!TestNotNull(TEXT("harness: attack target spawned"), Dummy)) { return; }
			Settle();
			Player->CallPrimaryAction(); // the first swing, no drink yet
			Advance(1);
			Player->CallUseActiveItem();
			if (!TestTrue(TEXT("precondition: the drink started during the swing cooldown"), TimedUse()->IsBusy())) { return; }
			Advance(1);

			Player->CallPrimaryAction();
			TestTrue(TEXT("the refused attack did not cancel the drink"), TimedUse()->IsBusy());
			TestEqual(TEXT("no OnTimedUseFinished yet"), TimedListener->Finished.Num(), 0);
			AdvanceUntil([this]() { return !TimedUse()->IsBusy(); });
			ExpectRatio(TEXT("the drink completed"), Player->Health, 0.8f);
			TestEqual(TEXT("one potion spent"), AmountAt(0), 2);
		});

		// Spec: "la recolte effective d'un champ Grown interrompt; un clic sur un champ Empty / Growing ou une recolte refusee n'interrompt pas".
		// The field is spawned AFTER the drink started (an aimed interactable would have refused the potion).
		// Mutation (critical): Claimed results (growing, empty, refused) also cancel -> the first three busy lines turn red; the effective
		//           harvest does not cancel -> the last busy line turns red; the harvest is swallowed -> the Empty state line turns red.
		It("Criterion 5: only an effective harvest cancels the drink and a growing empty or refused field does not", [this]()
		{
			if (!SetupDrink(3, 0.5f)) { return; }
			Player->CallUseActiveItem();
			if (!TestTrue(TEXT("precondition: the drink started"), TimedUse()->IsBusy())) { return; }
			ATestTraceableField* Field = SpawnField(100.0, EFieldState::Growing);
			if (!TestNotNull(TEXT("harness: field spawned"), Field) || !AimAt(Field)) { return; }

			Player->CallPrimaryAction();
			TestTrue(TEXT("growing field: the drink goes on"), TimedUse()->IsBusy());
			FieldPlotTest::ExpectState(*this, TEXT("growing field"), Field, EFieldState::Growing);

			FieldPlotTest::SetState(Field, EFieldState::Empty);
			Player->CallPrimaryAction();
			TestTrue(TEXT("empty field: the drink goes on"), TimedUse()->IsBusy());

			// A harvest that is refused: entries without DropClass that fit nowhere.
			if (!FillEverythingButActiveSlot()) { return; }
			FieldPlotTest::SetDrops(Field, { DropWithoutClass(EResourceType::Wheat, 5, 1) });
			FieldPlotTest::SetState(Field, EFieldState::Grown);
			Player->CallPrimaryAction();
			FieldPlotTest::ExpectState(*this, TEXT("refused harvest"), Field, EFieldState::Grown);
			TestTrue(TEXT("refused harvest: the drink goes on"), TimedUse()->IsBusy());
			TestEqual(TEXT("no OnTimedUseFinished so far"), TimedListener->Finished.Num(), 0);

			// The effective harvest: drops on the ground even with everything full.
			FieldPlotTest::SetDrops(Field, { DropWithClass(EResourceType::Wheat, 1, 2) });
			Player->CallPrimaryAction();
			FieldPlotTest::ExpectState(*this, TEXT("effective harvest"), Field, EFieldState::Empty);
			TestFalse(TEXT("effective harvest: the drink is cancelled"), TimedUse()->IsBusy());
			TestEqual(TEXT("OnTimedUseFinished(false) once"), TimedListener->CountFinished(false), 1);
			ExpectRatio(TEXT("nothing healed"), Player->Health, 0.5f);
			TestEqual(TEXT("no potion spent"), AmountAt(0), 3);
		});
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	Describe("Movement lock during the drink", [this]()
	{
		// Spec criterion 6. The aim is observed through the forwarding to AddControllerYaw/PitchInput (the pawn needs a controller for DoAim).
		// Mutation (critical): DoMove or DoJumpStart does not check the timed use -> the "during" lines turn red; DoAim is blocked too -> the
		//           aim lines turn red; the lock is never released (a flag that is not derived from the state) after the end or after a cancel
		//           -> the "after" lines turn red.
		It("Criterion 6: no move and no jump during the drink while the aim stays free and both are back after the end and after a cancel", [this]()
		{
			if (!SetupDrink(3, 0.5f)) { return; }
			AAIController* Controller = Fx.Base.World->SpawnActor<AAIController>();
			if (!TestNotNull(TEXT("harness: controller spawned"), Controller)) { return; }
			Controller->Possess(Player);
			if (!TestTrue(TEXT("harness: the player is possessed"), Player->GetController() == Controller)) { return; }

			// Control: without a drink the three inputs work.
			Player->CallMove(0.0f, 1.0f);
			TestFalse(TEXT("control: DoMove applies the input"), Player->GetPendingMovementInputVector().IsNearlyZero());
			Player->ConsumeMovementInputVector();
			Player->CallJumpStart();
			TestTrue(TEXT("control: DoJumpStart jumps"), Player->bPressedJump);
			Player->StopJumping();

			Player->CallUseActiveItem();
			if (!TestTrue(TEXT("precondition: the drink started"), TimedUse()->IsBusy())) { return; }
			Player->CallMove(1.0f, 1.0f);
			TestTrue(TEXT("during the drink: DoMove applies nothing"), Player->GetPendingMovementInputVector().IsNearlyZero());
			Player->CallJumpStart();
			TestFalse(TEXT("during the drink: DoJumpStart does not jump"), Player->bPressedJump);
			Player->CallAim(3.0f, 2.0f);
			TestEqual(TEXT("during the drink: the camera still turns (yaw)"), Player->AimYaw, 3.0f, 0.0001f);
			TestEqual(TEXT("during the drink: the camera still turns (pitch)"), Player->AimPitch, 2.0f, 0.0001f);

			AdvanceUntil([this]() { return !TimedUse()->IsBusy(); });
			if (!TestFalse(TEXT("the drink is over"), TimedUse()->IsBusy())) { return; }
			Player->CallMove(0.0f, 1.0f);
			TestFalse(TEXT("after the end: DoMove works again"), Player->GetPendingMovementInputVector().IsNearlyZero());
			Player->ConsumeMovementInputVector();
			Player->CallJumpStart();
			TestTrue(TEXT("after the end: DoJumpStart works again"), Player->bPressedJump);
			Player->StopJumping();

			// Second drink, cancelled this time.
			Player->CallUseActiveItem();
			if (!TestTrue(TEXT("precondition: a second drink started"), TimedUse()->IsBusy())) { return; }
			Player->CallMove(0.0f, 1.0f);
			TestTrue(TEXT("second drink: DoMove applies nothing"), Player->GetPendingMovementInputVector().IsNearlyZero());
			Fx.Base.Hotbar->SetActiveSlot(1);
			if (!TestFalse(TEXT("the second drink is cancelled"), TimedUse()->IsBusy())) { return; }
			Player->CallMove(0.0f, 1.0f);
			TestFalse(TEXT("after the cancel: DoMove works again"), Player->GetPendingMovementInputVector().IsNearlyZero());
			Player->CallJumpStart();
			TestTrue(TEXT("after the cancel: DoJumpStart works again"), Player->bPressedJump);
		});
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	Describe("Left click", [this]()
	{
		// Spec: "Clic gauche sur un champ Grown: champ Empty et drops au sol". Two drops (SpawnCount 2) of the table.
		// Mutation: the left click does not reach OnPrimaryInteract (it attacks) -> the state line turns red; the field is emptied but the
		//           drops are not spawned -> the count line turns red.
		It("Criterion 9: the left click on a grown field empties it and drops the yield on the ground", [this]()
		{
			if (!SpawnPlayer()) { return; }
			ATestTraceableField* Field = SpawnField(100.0, EFieldState::Grown);
			if (!TestNotNull(TEXT("harness: field spawned"), Field) || !TestTrue(TEXT("harness: drops set"), FieldPlotTest::SetDrops(Field, { DropWithClass(EResourceType::Wheat, 1, 2) }))
				|| !AimAt(Field)) { return; }

			Player->CallPrimaryAction();
			FieldPlotTest::ExpectState(*this, TEXT("after the left click"), Field, EFieldState::Empty);
			TestEqual(TEXT("two drops on the ground"), FieldPlotTest::CountDrops(Fx.Base.World), 2);
		});

		// Spec: "inventaire plein compris (entrees avec DropClass)" and Timéo: "ca la detruit et fait tomber les drops par terre".
		// Mutation (critical): the harvest is refused when the player has no room -> the state line turns red (the field stays Grown).
		It("Criterion 9: with the bar and the inventory full the harvest still empties the field and drops on the ground", [this]()
		{
			if (!SpawnPlayer() || !Stock(EResourceType::Potion, 1, 0) || !FillEverythingButActiveSlot()) { return; }
			ATestTraceableField* Field = SpawnField(100.0, EFieldState::Grown);
			if (!TestNotNull(TEXT("harness: field spawned"), Field) || !TestTrue(TEXT("harness: drops set"), FieldPlotTest::SetDrops(Field, { DropWithClass(EResourceType::Wheat, 1, 2) }))
				|| !AimAt(Field)) { return; }

			Player->CallPrimaryAction();
			FieldPlotTest::ExpectState(*this, TEXT("full inventory"), Field, EFieldState::Empty);
			TestEqual(TEXT("two drops on the ground"), FieldPlotTest::CountDrops(Fx.Base.World), 2);
		});

		// Spec: "sur Empty / Growing: champ inchange et aucun degat". The test field is attackable (it has health): a click that fell through to
		//           the basic attack would hurt it.
		// Mutation (critical): a growing / empty field answers Ignored (the click becomes an attack) -> the field takes SpellDamage: the
		//           health lines turn red; the field is harvested or destroyed by the click -> the state / drop lines turn red.
		It("Criterion 9: the left click on an empty or growing field changes nothing and deals no damage", [this]()
		{
			if (!SpawnPlayer()) { return; }
			ATestTraceableField* Field = SpawnField(100.0, EFieldState::Growing);
			if (!TestNotNull(TEXT("harness: field spawned"), Field) || !TestTrue(TEXT("harness: a harvest would drop something"), FieldPlotTest::SetDrops(Field, { DropWithClass(EResourceType::Wheat, 1, 1) }))
				|| !AimAt(Field)) { return; }

			Player->CallPrimaryAction();
			Advance(6); // a hit lands at most 0.4 s after the click: 6 ticks is clearly beyond
			FieldPlotTest::ExpectState(*this, TEXT("growing field"), Field, EFieldState::Growing);
			ExpectRatio(TEXT("growing field: no damage"), Field->Health, 1.0f);

			FieldPlotTest::SetState(Field, EFieldState::Empty);
			Advance(6); // the swing cooldown of a wrongly started attack is over
			Player->CallPrimaryAction();
			Advance(6);
			FieldPlotTest::ExpectState(*this, TEXT("empty field"), Field, EFieldState::Empty);
			ExpectRatio(TEXT("empty field: no damage"), Field->Health, 1.0f);
			TestEqual(TEXT("no drop"), FieldPlotTest::CountDrops(Fx.Base.World), 0);
		});

		// Spec: "Sans cible reclamant: SpellDamage inflige a la cible attaquable, mana inchangee, y compris sans UManaComponent".
		// Mutation: the attack needs a mana component (nothing happens without it) -> the damage line turns red; the damage is hard-coded
		//           instead of SpellDamage -> the ratio line turns red.
		It("Criterion 9: with nothing to claim the click attacks for SpellDamage even without a mana component", [this]()
		{
			float AfterHit = 0.0f;
			if (!SpawnPlayer() || !ExpectedRatioAfterHit(*this, AfterHit)) { return; }
			TestNull(TEXT("harness: this player has no mana component"), Player->FindComponentByClass<UManaComponent>());
			ATestAttackTarget* Dummy = SpawnAttackTarget(100.0);
			if (!TestNotNull(TEXT("harness: attack target spawned"), Dummy)) { return; }
			Settle();

			Player->CallPrimaryAction();
			AdvanceUntil([Dummy]() { return Dummy->Health->GetHealthPercent() < 1.0f; });
			ExpectRatio(TEXT("the target took SpellDamage"), Dummy->Health, AfterHit);
		});

		// Mutation (critical): SpellManaCost is back to a positive default (or the attack spends mana otherwise) -> the mana is lower than
		//           before the attack, whatever the regeneration: the mana line turns red.
		It("Criterion 9: the basic attack leaves the mana as it was", [this]()
		{
			float AfterHit = 0.0f;
			if (!SpawnPlayer(ATestItemUseManaCharacter::StaticClass()) || !ExpectedRatioAfterHit(*this, AfterHit)) { return; }
			ATestItemUseManaCharacter* ManaPlayer = Cast<ATestItemUseManaCharacter>(Player);
			if (!TestNotNull(TEXT("harness: mana player"), ManaPlayer) || !TestNotNull(TEXT("harness: mana component"), ManaPlayer->Mana.Get())) { return; }
			ATestAttackTarget* Dummy = SpawnAttackTarget(100.0);
			if (!TestNotNull(TEXT("harness: attack target spawned"), Dummy)) { return; }
			TestTrue(TEXT("harness: half of the mana is spent"), ManaPlayer->Mana->TrySpendMana(50.0f));
			const float Before = ManaPlayer->Mana->GetManaRatio();
			Settle();

			Player->CallPrimaryAction();
			AdvanceUntil([Dummy]() { return Dummy->Health->GetHealthPercent() < 1.0f; });
			ExpectRatio(TEXT("the attack landed"), Dummy->Health, AfterHit);
			TestTrue(TEXT("the mana did not go down (it only regenerates)"), ManaPlayer->Mana->GetManaRatio() >= Before - 0.001f);
		});

		// Spec: OnPrimaryInteract: Ignored = fall back to the attack, Claimed = click consumed without effect, Performed = done.
		// A target that is both interactable and attackable shows the arbitration: it is hit only when it answers Ignored.
		// Mutation: Claimed is treated as Ignored (the click still attacks) -> the first damage line turns red; Ignored is treated as Claimed
		//           (no fallback) -> the second damage line turns red; Performed also attacks -> the third line turns red.
		It("Criterion 9: Claimed and Performed end the click while Ignored falls back to the attack", [this]()
		{
			float AfterHit = 0.0f;
			if (!SpawnPlayer() || !ExpectedRatioAfterHit(*this, AfterHit)) { return; }
			ATestUseTarget* Target = SpawnUseTarget(100.0);
			if (!TestNotNull(TEXT("harness: target spawned"), Target) || !AimAt(Target)) { return; }

			Target->PrimaryResult = EPrimaryInteractResult::Claimed;
			Player->CallPrimaryAction();
			Advance(6);
			TestEqual(TEXT("Claimed: the target was asked once"), Target->PrimaryCalls, 1);
			ExpectRatio(TEXT("Claimed: no attack"), Target->Health, 1.0f);

			Target->PrimaryResult = EPrimaryInteractResult::Performed;
			Player->CallPrimaryAction();
			Advance(6);
			TestEqual(TEXT("Performed: the target was asked again"), Target->PrimaryCalls, 2);
			ExpectRatio(TEXT("Performed: no attack"), Target->Health, 1.0f);

			Target->PrimaryResult = EPrimaryInteractResult::Ignored;
			Player->CallPrimaryAction();
			AdvanceUntil([Target]() { return Target->Health->GetHealthPercent() < 1.0f; });
			TestEqual(TEXT("Ignored: the target was asked a third time"), Target->PrimaryCalls, 3);
			ExpectRatio(TEXT("Ignored: the click became an attack"), Target->Health, AfterHit);
		});
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	Describe("OnPrimaryInteract answers of the world objects", [this]()
	{
		// Spec: "AFieldPlot reclame toujours: Grown = recolte (Performed, ou Claimed si refusee), Empty / Growing = Claimed".
		// Mutation: Growing answers Ignored (attack) -> the first line turns red; a refused harvest answers Performed -> the refused line red;
		//           a successful harvest answers Claimed (no interruption of a drink) -> the Performed line red.
		It("API: a field answers Claimed when it does nothing and Performed when it harvests", [this]()
		{
			if (!SpawnPlayer()) { return; }
			AFieldPlot* Field = FieldPlotTest::SpawnField(Fx.Base.World, TEXT("PrimaryResultField"), FVector(5000.0, 0.0, 0.0), EFieldState::Growing);
			if (!TestNotNull(TEXT("harness: field spawned"), Field)) { return; }

			TestTrue(TEXT("Growing: Claimed"), IInteractable::Execute_OnPrimaryInteract(Field, Player) == EPrimaryInteractResult::Claimed);
			FieldPlotTest::SetState(Field, EFieldState::Empty);
			TestTrue(TEXT("Empty: Claimed"), IInteractable::Execute_OnPrimaryInteract(Field, Player) == EPrimaryInteractResult::Claimed);

			// Refused: an entry without DropClass that fits nowhere.
			if (!Stock(EResourceType::Potion, 1, 0) || !FillEverythingButActiveSlot()) { return; }
			FieldPlotTest::SetDrops(Field, { DropWithoutClass(EResourceType::Wheat, 5, 1) });
			FieldPlotTest::SetState(Field, EFieldState::Grown);
			TestTrue(TEXT("Grown but refused: Claimed"), IInteractable::Execute_OnPrimaryInteract(Field, Player) == EPrimaryInteractResult::Claimed);
			FieldPlotTest::ExpectState(*this, TEXT("refused harvest"), Field, EFieldState::Grown);

			FieldPlotTest::SetDrops(Field, { DropWithClass(EResourceType::Wheat, 1, 1) });
			TestTrue(TEXT("Grown and harvested: Performed"), IInteractable::Execute_OnPrimaryInteract(Field, Player) == EPrimaryInteractResult::Performed);
			FieldPlotTest::ExpectState(*this, TEXT("harvested"), Field, EFieldState::Empty);
		});

		// Spec: "AHarvestableResource sans sante: = OnInteract (Performed); avec sante il est casse par l'attaque (Ignored)".
		// Mutation: a node with health is harvested by the click (it never needs the attack) -> the Ignored / valid lines turn red;
		//           a node without health answers Ignored (nothing could harvest it by the left click) -> the Performed line turns red.
		It("API: a harvestable node without health is harvested by the left click and one with health leaves it to the attack", [this]()
		{
			if (!SpawnPlayer()) { return; }
			AHarvestableResource* Plain = Fx.Base.World->SpawnActor<AHarvestableResource>(AHarvestableResource::StaticClass(), FTransform(FVector(5000.0, 0.0, 0.0)));
			ATestHealthHarvestable* Sturdy = Fx.Base.World->SpawnActor<ATestHealthHarvestable>(ATestHealthHarvestable::StaticClass(), FTransform(FVector(6000.0, 0.0, 0.0)));
			if (!TestTrue(TEXT("harness: both nodes spawned"), Plain != nullptr && Sturdy != nullptr)) { return; }

			TestTrue(TEXT("with health: Ignored"), IInteractable::Execute_OnPrimaryInteract(Sturdy, Player) == EPrimaryInteractResult::Ignored);
			TestTrue(TEXT("with health: the node is still there"), IsValid(Sturdy));
			TestTrue(TEXT("without health: Performed"), IInteractable::Execute_OnPrimaryInteract(Plain, Player) == EPrimaryInteractResult::Performed);
			TestFalse(TEXT("without health: the node was harvested and removed"), IsValid(Plain));
		});

		// Spec: "Chaudron, telecommande posee: ignorent le clic gauche". Mutation: the remote claims the left click -> red.
		It("API: the placed remote ignores the left click", [this]()
		{
			if (!SpawnPlayer()) { return; }
			AInventoryRemote* Remote = Fx.Base.World->SpawnActor<AInventoryRemote>(AInventoryRemote::StaticClass(), FTransform(FVector(5000.0, 0.0, 0.0)));
			if (!TestNotNull(TEXT("harness: remote spawned"), Remote)) { return; }
			TestTrue(TEXT("Ignored"), IInteractable::Execute_OnPrimaryInteract(Remote, Player) == EPrimaryInteractResult::Ignored);
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
