// Automation Specs for spells and mana, item 10a (docs/specs/item-10a-spells-mana.md, removed at merge): UManaComponent (reserve, spend,
// regeneration, OnManaChanged), USpellCastingComponent (slots, selection, TryCastSpell arbitration) and UManaBarWidget.
// Written from the spec only ("Comportement", "Criteres d'acceptation", "API exposee", "Cas limites") plus the public headers for signatures.
// Never from the implementation.
//
// Worlds: the mana and widget Specs use a bare FTestWorldWrapper Game world; the casting Spec uses ItemUseTest::FWorldFixture and
// ATestItemUseManaCharacter (Tests/ItemUseTestHelpers.h), the concrete Character the item use Specs already rely on.
// Every test lists its mutation: the change of behaviour that must turn it red.
//
// Assumptions that the spec does not state (also listed in the report):
//   - the mana cost is spent synchronously inside TryCastSpell (read right after the call, before any tick);
//   - SwingCooldown, HitDelay, SpellDamage and MaxHealth are read from the class default objects by reflection (private UPROPERTYs), as the
//     item use Specs do: the tests never hard-code the swing timings.
//
// Not automated: the visual of the bar (ProgressBar fill), the feel of the regeneration (human test, listed in the spec), the BP instance that
// may keep RegenRate 2 (integration check).

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/SpellManaTestHelpers.h"
#include "Tests/ItemUseTestHelpers.h"
#include "Tests/HotbarTestListener.h"
#include "Tests/SaveSpecTestActors.h"
#include "Spells/ManaComponent.h"
#include "Spells/SpellCastingComponent.h"
#include "Spells/SpellDefinition.h"
#include "Health/HealthComponent.h"
#include "UI/PlayerUIWidget.h"
#include "GameFramework/PlayerController.h"
#include "Engine/World.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"
#include "Tests/AutomationCommon.h"

namespace SpellManaSpecPrivate
{
	// Float value of a private UPROPERTY of a class default object, by reflection.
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
}

// ----------------------------------------------------------------------------------------------------------------------------------
// UManaComponent
// ----------------------------------------------------------------------------------------------------------------------------------

BEGIN_DEFINE_SPEC(FSpellManaComponentSpec, "SpookySpores.Spells.Mana",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

	TUniquePtr<FTestWorldWrapper> Wrapper;
	UWorld* World = nullptr;
	UManaComponent* Mana = nullptr;
	// Reused: a (float, float) listener counting broadcasts; "Health" in its name stands for the first value (here NewMana).
	TStrongObjectPtr<USaveHealthListener> Heard;

	// Spawns an owner, listens to a new component BEFORE it is registered (so the initial fill is heard), registers it (BeginPlay runs).
	bool SpawnMana();
	void ResetHeard();
	void ExpectHeard(const FString& What, int32 Count, float LastMana, float LastMax);
	// Advances the world by Seconds of game time in steps of 0.05 s. A single TickTestWorld(1.0f) would NOT advance one second: UWorld::Tick
	// clamps the frame time to AWorldSettings::MaxUndilatedFrameTime (0.4 s, BaseGame.ini), so one second is lost to 0.4. Returns the ticks made.
	int32 TickWorld(float Seconds);

END_DEFINE_SPEC(FSpellManaComponentSpec)

bool FSpellManaComponentSpec::SpawnMana()
{
	if (World == nullptr)
	{
		AddError(TEXT("Test world unavailable: harness problem, the assertions of this test did not run."));
		return false;
	}
	AActor* Owner = World->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("harness: owner spawned"), Owner))
	{
		return false;
	}
	Mana = NewObject<UManaComponent>(Owner);
	Mana->OnManaChanged.AddDynamic(Heard.Get(), &USaveHealthListener::HandleHealthChanged);
	Mana->RegisterComponent();
	return TestTrue(TEXT("harness: the component has begun play"), Mana->HasBegunPlay());
}

void FSpellManaComponentSpec::ResetHeard()
{
	Heard->ChangedCount = 0;
	Heard->LastNewHealth = -1.0f;
	Heard->LastMaxHealth = -1.0f;
}

void FSpellManaComponentSpec::ExpectHeard(const FString& What, int32 Count, float LastMana, float LastMax)
{
	TestEqual(*FString::Printf(TEXT("%s: number of OnManaChanged broadcasts"), *What), Heard->ChangedCount, Count);
	if (Count > 0)
	{
		TestEqual(*FString::Printf(TEXT("%s: NewMana of the last broadcast"), *What), Heard->LastNewHealth, LastMana, 0.01f);
		TestEqual(*FString::Printf(TEXT("%s: NewMaxMana of the last broadcast"), *What), Heard->LastMaxHealth, LastMax, 0.01f);
	}
}

int32 FSpellManaComponentSpec::TickWorld(float Seconds)
{
	constexpr float TickStep = 0.05f;
	const int32 Steps = FMath::Max(1, FMath::CeilToInt32(Seconds / TickStep - 0.001f));
	for (int32 Index = 0; Index < Steps; ++Index)
	{
		Wrapper->TickTestWorld(TickStep);
	}
	return Steps;
}

void FSpellManaComponentSpec::Define()
{
	BeforeEach([this]()
	{
		Mana = nullptr;
		Heard.Reset(NewObject<USaveHealthListener>(GetTransientPackage()));
		Wrapper = MakeUnique<FTestWorldWrapper>();
		World = (Wrapper->CreateTestWorld(EWorldType::Game) && Wrapper->BeginPlayInTestWorld()) ? Wrapper->GetTestWorld() : nullptr;
	});

	AfterEach([this]()
	{
		if (Mana != nullptr && Heard.IsValid())
		{
			Mana->OnManaChanged.RemoveAll(Heard.Get());
		}
		Mana = nullptr;
		Heard.Reset();
		Wrapper.Reset();
		World = nullptr;
	});

	// Spec criterion 1 and "remplissage initial": a new component starts full and announces that fill once.
	// Mutation: the reserve starts empty or at another value (MaxMana default changed) -> a value line turns red; the initial fill does not
	//           broadcast (value written directly) -> the broadcast count turns red.
	It("Criterion 1: a new component starts full at 100 and announces the initial fill once", [this]()
	{
		if (!SpawnMana()) { return; }
		TestEqual(TEXT("GetMana"), Mana->GetMana(), 100.0f, 0.001f);
		TestEqual(TEXT("GetMaxMana"), Mana->GetMaxMana(), 100.0f, 0.001f);
		TestEqual(TEXT("GetManaRatio"), Mana->GetManaRatio(), 1.0f, 0.001f);
		ExpectHeard(TEXT("initial fill"), 1, 100.0f, 100.0f);
	});

	// Spec criterion 2: exact spend, refusal without side effect, exact-stock boundary.
	// Mutation (critical): the check is "Mana > Cost" instead of ">=" -> the exact-stock spend is refused, its lines turn red; a refused spend
	//           still lowers the mana or broadcasts -> the "refused" lines turn red; the broadcast carries the old value -> (75, 100) turns red.
	It("Criterion 2: TrySpendMana spends exactly, refuses beyond the stock without effect, accepts the exact stock", [this]()
	{
		if (!SpawnMana()) { return; }
		ResetHeard();

		TestTrue(TEXT("spend 25 from 100"), Mana->TrySpendMana(25.0f));
		TestEqual(TEXT("mana after the spend"), Mana->GetMana(), 75.0f, 0.001f);
		ExpectHeard(TEXT("spend 25"), 1, 75.0f, 100.0f);

		TestFalse(TEXT("spend 80 with 75 left is refused"), Mana->TrySpendMana(80.0f));
		TestEqual(TEXT("a refused spend leaves the mana"), Mana->GetMana(), 75.0f, 0.001f);
		TestEqual(TEXT("a refused spend does not broadcast"), Heard->ChangedCount, 1);

		TestTrue(TEXT("CanAfford the exact stock"), Mana->CanAfford(75.0f));
		TestFalse(TEXT("CanAfford above the stock"), Mana->CanAfford(75.5f));
		TestEqual(TEXT("CanAfford has no side effect"), Heard->ChangedCount, 1);

		TestTrue(TEXT("spending the exact stock is accepted"), Mana->TrySpendMana(75.0f));
		TestEqual(TEXT("mana is empty"), Mana->GetMana(), 0.0f, 0.001f);
		ExpectHeard(TEXT("spend of the exact stock"), 2, 0.0f, 100.0f);

		TestFalse(TEXT("nothing is affordable at 0"), Mana->TrySpendMana(0.5f));
		TestEqual(TEXT("still empty"), Mana->GetMana(), 0.0f, 0.001f);
		TestEqual(TEXT("no broadcast for the refusal at 0"), Heard->ChangedCount, 2);
	});

	// Spec criterion 3: 5 per second, one broadcast per change, none at full reserve, never above the maximum.
	// The spec says "a tick of 1 s", but the engine clamps one frame to 0.4 s: the rate is checked on ONE tick of 0.2 s (one change, one
	// broadcast) and over one real second made of 20 ticks of 0.05 s (one broadcast per tick, each tick changes the value).
	// Mutation (critical): the rate is the old 2 per second -> 75.4 after 0.2 s and 77 after one second instead of 76 and 80; the regeneration
	//           is not capped -> 103 instead of 100; the regeneration broadcasts even at full reserve -> the "full" broadcast count turns red.
	It("Criterion 3: regeneration gives 5 per second, announces each change, stops at the maximum", [this]()
	{
		if (!SpawnMana()) { return; }
		TestTrue(TEXT("harness: spend 25"), Mana->TrySpendMana(25.0f));
		ResetHeard();

		Wrapper->TickTestWorld(0.2f);
		TestEqual(TEXT("75 + 0.2 s of regeneration"), Mana->GetMana(), 76.0f, 0.01f);
		ExpectHeard(TEXT("one tick of regeneration"), 1, 76.0f, 100.0f);

		Mana->SetManaRatio(0.75f);
		TestEqual(TEXT("harness: back to 75 through the ratio"), Mana->GetMana(), 75.0f, 0.01f);
		ResetHeard();
		const int32 Steps = TickWorld(1.0f);
		TestEqual(TEXT("75 + one real second of regeneration"), Mana->GetMana(), 80.0f, 0.01f);
		ExpectHeard(TEXT("one second of regeneration"), Steps, 80.0f, 100.0f);

		// At 98 a second of regeneration would reach 103: it must stop at 100. The reserve is full after 8 ticks of 0.25 (9 if the sum
		// falls a hair short of 100), then nothing more is announced.
		Mana->SetManaRatio(0.98f);
		TestEqual(TEXT("harness: 98 through the ratio"), Mana->GetMana(), 98.0f, 0.01f);
		ResetHeard();
		const int32 CapSteps = TickWorld(1.0f);
		TestEqual(TEXT("capped at the maximum"), Mana->GetMana(), 100.0f, 0.001f);
		TestTrue(TEXT("never above GetMaxMana"), Mana->GetMana() <= Mana->GetMaxMana());
		TestEqual(TEXT("the last broadcast is the full reserve"), Heard->LastNewHealth, 100.0f, 0.001f);
		TestTrue(*FString::Printf(TEXT("announcements stop once full (%d broadcasts over %d ticks)"), Heard->ChangedCount, CapSteps),
			Heard->ChangedCount >= 8 && Heard->ChangedCount <= 9);

		ResetHeard();
		TickWorld(2.0f);
		TestEqual(TEXT("still full"), Mana->GetMana(), 100.0f, 0.001f);
		TestEqual(TEXT("no broadcast at full reserve"), Heard->ChangedCount, 0);
	});

	// Spec criterion 4: SetManaRatio announces a change, never a repetition; the header documents the clamp to [0, 1].
	// Mutation: the same-value guard is removed -> the repeated 0.5 and the 1.0 at full reserve broadcast, their count lines turn red;
	//           the ratio is not clamped -> the over-range lines turn red (mana 300 or -200).
	It("Criterion 4: SetManaRatio announces a change once and ignores the same value", [this]()
	{
		if (!SpawnMana()) { return; }
		ResetHeard();

		Mana->SetManaRatio(1.0f);
		TestEqual(TEXT("ratio 1 at full reserve changes nothing: no broadcast"), Heard->ChangedCount, 0);

		Mana->SetManaRatio(0.5f);
		TestEqual(TEXT("mana from the ratio"), Mana->GetMana(), 50.0f, 0.001f);
		TestEqual(TEXT("GetManaRatio"), Mana->GetManaRatio(), 0.5f, 0.001f);
		ExpectHeard(TEXT("ratio 0.5"), 1, 50.0f, 100.0f);

		Mana->SetManaRatio(0.5f);
		TestEqual(TEXT("the same ratio again does not broadcast"), Heard->ChangedCount, 1);

		Mana->SetManaRatio(3.0f);
		TestEqual(TEXT("a ratio above 1 is clamped to the maximum"), Mana->GetMana(), 100.0f, 0.001f);
		ExpectHeard(TEXT("ratio 3"), 2, 100.0f, 100.0f);

		Mana->SetManaRatio(-2.0f);
		TestEqual(TEXT("a negative ratio is clamped to 0"), Mana->GetMana(), 0.0f, 0.001f);
		ExpectHeard(TEXT("ratio -2"), 3, 0.0f, 100.0f);
	});
}

// ----------------------------------------------------------------------------------------------------------------------------------
// USpellCastingComponent: selection and TryCastSpell
// ----------------------------------------------------------------------------------------------------------------------------------

BEGIN_DEFINE_SPEC(FSpellCastingSpec, "SpookySpores.Spells.Casting",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

	ItemUseTest::FWorldFixture Fx;
	ATestItemUseManaCharacter* Player = nullptr;
	TArray<TStrongObjectPtr<UObject>> Keep;
	// Reused: its ActiveChanges array records every int32 it hears; bound here to OnSelectedSlotChanged.
	TStrongObjectPtr<UHotbarTestListener> SelectionHeard;

	bool SpawnPlayer();
	USpellDefinition* MakeSpell(float Cost, float Damage);
	// Replaces the slots of the component by exactly these entries (nullptr = empty).
	void SetSlots(const TArray<USpellDefinition*>& Slots);
	void Advance(int32 Steps);
	// Ticks long enough for the swing in progress (hit delay and cooldown) to be over.
	void WaitOutSwing();
	// SpellDamage of the basic attack, read from the defaults; it must differ from the damages the tests give to spells.
	bool ReadBasicDamage(float& OutDamage);
	void ExpectSelection(const FString& What, int32 Expected);
	void ExpectAnnounced(const FString& What, const TArray<int32>& Expected);

END_DEFINE_SPEC(FSpellCastingSpec)

bool FSpellCastingSpec::SpawnPlayer()
{
	if (!Fx.bReady)
	{
		AddError(TEXT("Test world, game instance or settings unavailable: harness problem, the assertions of this test did not run."));
		return false;
	}
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	Player = Fx.Base.World->SpawnActor<ATestItemUseManaCharacter>(ATestItemUseManaCharacter::StaticClass(), FTransform(FVector::ZeroVector), Params);
	if (!TestNotNull(TEXT("harness: the player is spawned"), Player) || !TestNotNull(TEXT("harness: it has a spell component"), Player->Spell.Get())
		|| !TestNotNull(TEXT("harness: it has a mana component"), Player->Mana.Get()))
	{
		return false;
	}
	Player->Spell->OnSelectedSlotChanged.AddDynamic(SelectionHeard.Get(), &UHotbarTestListener::HandleActiveChanged);
	return TestTrue(TEXT("harness: the mana starts full (a cost of 25 is affordable)"), Player->Mana->CanAfford(100.0f));
}

USpellDefinition* FSpellCastingSpec::MakeSpell(float Cost, float Damage)
{
	USpellDefinition* Spell = NewObject<USpellDefinition>(GetTransientPackage());
	Spell->ManaCost = Cost;
	Spell->Damage = Damage;
	Keep.Add(TStrongObjectPtr<UObject>(Spell));
	return Spell;
}

void FSpellCastingSpec::SetSlots(const TArray<USpellDefinition*>& Slots)
{
	Player->Spell->SpellSlots.Reset();
	for (USpellDefinition* Entry : Slots)
	{
		Player->Spell->SpellSlots.Add(Entry);
	}
}

void FSpellCastingSpec::Advance(int32 Steps)
{
	ItemUseTest::Advance(*Fx.Base.Wrapper, Steps);
}

void FSpellCastingSpec::WaitOutSwing()
{
	float Cooldown = 0.5f;
	float HitDelay = 0.2f;
	const USpellCastingComponent* Defaults = GetDefault<USpellCastingComponent>();
	const bool bRead = SpellManaSpecPrivate::ReadFloat(Defaults, TEXT("SwingCooldown"), Cooldown) && SpellManaSpecPrivate::ReadFloat(Defaults, TEXT("HitDelay"), HitDelay);
	TestTrue(TEXT("harness: SwingCooldown and HitDelay are readable"), bRead);
	// A timer armed between two ticks of the harness fires up to two ticks late: three spare ticks.
	Advance(FMath::CeilToInt((Cooldown + HitDelay) / 0.1f) + 3);
}

bool FSpellCastingSpec::ReadBasicDamage(float& OutDamage)
{
	const bool bRead = SpellManaSpecPrivate::ReadFloat(GetDefault<USpellCastingComponent>(), TEXT("SpellDamage"), OutDamage);
	return TestTrue(TEXT("harness: SpellDamage is readable and differs from 30 and 50 (the damages given to test spells)"),
	                bRead && OutDamage > 0.0f && !FMath::IsNearlyEqual(OutDamage, 30.0f) && !FMath::IsNearlyEqual(OutDamage, 50.0f));
}

void FSpellCastingSpec::ExpectSelection(const FString& What, int32 Expected)
{
	TestEqual(*FString::Printf(TEXT("%s: GetSelectedSlot"), *What), Player->Spell->GetSelectedSlot(), Expected);
}

void FSpellCastingSpec::ExpectAnnounced(const FString& What, const TArray<int32>& Expected)
{
	const TArray<int32>& Heard = SelectionHeard->ActiveChanges;
	if (!TestEqual(*FString::Printf(TEXT("%s: number of OnSelectedSlotChanged broadcasts"), *What), Heard.Num(), Expected.Num()))
	{
		return;
	}
	for (int32 Index = 0; Index < Expected.Num(); ++Index)
	{
		TestEqual(*FString::Printf(TEXT("%s: broadcast %d"), *What, Index), Heard[Index], Expected[Index]);
	}
}

void FSpellCastingSpec::Define()
{
	BeforeEach([this]()
	{
		Player = nullptr;
		Keep.Reset();
		SelectionHeard.Reset(NewObject<UHotbarTestListener>(GetTransientPackage()));
		Fx.Begin(*this, 4, 10);
	});

	AfterEach([this]()
	{
		if (Player != nullptr && Player->Spell != nullptr && SelectionHeard.IsValid())
		{
			Player->Spell->OnSelectedSlotChanged.RemoveAll(SelectionHeard.Get());
		}
		Player = nullptr;
		SelectionHeard.Reset();
		Keep.Reset();
		Fx.End(*this);
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	Describe("Selection", [this]()
	{
		// Spec criterion 5: SelectSlot on a filled slot.
		// Mutation: SelectSlot does not store the slot, or broadcasts nothing / the old value / twice -> a selection or broadcast line turns red;
		//           the default selection is 0 instead of -1, or the selection starts active -> the first lines turn red.
		It("Criterion 5: SelectSlot on a filled slot selects it and announces it once", [this]()
		{
			if (!SpawnPlayer()) { return; }
			USpellDefinition* SpellA = MakeSpell(25.0f, 30.0f);
			USpellDefinition* SpellB = MakeSpell(25.0f, 50.0f);
			SetSlots({ nullptr, SpellA, nullptr, SpellB });

			ExpectSelection(TEXT("fresh component"), -1);
			TestFalse(TEXT("the selection starts inactive"), Player->Spell->IsSelectionActive());
			TestNull(TEXT("no selected spell"), Player->Spell->GetSelectedSpell());
			TestTrue(TEXT("GetSpellAtSlot reads the slot"), Player->Spell->GetSpellAtSlot(1) == SpellA);

			TestTrue(TEXT("SelectSlot(1)"), Player->Spell->SelectSlot(1));
			ExpectSelection(TEXT("after SelectSlot(1)"), 1);
			TestTrue(TEXT("GetSelectedSpell is the spell of slot 1"), Player->Spell->GetSelectedSpell() == SpellA);
			ExpectAnnounced(TEXT("SelectSlot(1)"), { 1 });

			TestTrue(TEXT("SelectSlot(3)"), Player->Spell->SelectSlot(3));
			ExpectSelection(TEXT("after SelectSlot(3)"), 3);
			TestTrue(TEXT("GetSelectedSpell follows"), Player->Spell->GetSelectedSpell() == SpellB);
			ExpectAnnounced(TEXT("SelectSlot(3)"), { 1, 3 });
		});

		// Spec criterion 5 and edge "moins de 4 entrees ou des entrees nulles": refusals change nothing, whatever the state before.
		// Mutation (critical): an empty or out-of-range slot is accepted (or selected anyway, e.g. -1 / 4 pass an unchecked index) -> a "false"
		//           line or the "selection unchanged" line turns red; a refusal broadcasts -> the broadcast list turns red.
		It("Criterion 5: SelectSlot refuses an empty, missing, negative or too high slot and changes nothing", [this]()
		{
			if (!SpawnPlayer()) { return; }
			USpellDefinition* SpellA = MakeSpell(25.0f, 30.0f);
			SetSlots({ nullptr, SpellA }); // slot 0 is a null entry, slots 2 and 3 do not exist in the array
			const int32 Refused[] = { 0, 2, 3, -1, 4 };

			for (const int32 Index : Refused)
			{
				TestFalse(*FString::Printf(TEXT("from no selection: SelectSlot(%d) is refused"), Index), Player->Spell->SelectSlot(Index));
			}
			ExpectSelection(TEXT("after the refusals from -1"), -1);
			ExpectAnnounced(TEXT("refusals from -1"), {});

			TestTrue(TEXT("harness: SelectSlot(1)"), Player->Spell->SelectSlot(1));
			for (const int32 Index : Refused)
			{
				TestFalse(*FString::Printf(TEXT("from slot 1: SelectSlot(%d) is refused"), Index), Player->Spell->SelectSlot(Index));
			}
			ExpectSelection(TEXT("after the refusals from slot 1"), 1);
			ExpectAnnounced(TEXT("refusals from slot 1"), { 1 });

			TestNull(TEXT("GetSpellAtSlot: null entry"), Player->Spell->GetSpellAtSlot(0));
			TestNull(TEXT("GetSpellAtSlot: slot missing from a short array (2)"), Player->Spell->GetSpellAtSlot(2));
			TestNull(TEXT("GetSpellAtSlot: slot missing from a short array (3)"), Player->Spell->GetSpellAtSlot(3));
			TestNull(TEXT("GetSpellAtSlot(-1)"), Player->Spell->GetSpellAtSlot(-1));
			TestNull(TEXT("GetSpellAtSlot(4)"), Player->Spell->GetSpellAtSlot(4));
		});

		// Spec edge: "au-dela de 4 : ignores".
		// Mutation (critical): the range check is the array size instead of SpellSlotCount -> slots 4 and 5 are readable and selectable,
		//           their lines turn red.
		It("Criterion 5: entries beyond the 4 slots are ignored", [this]()
		{
			if (!SpawnPlayer()) { return; }
			USpellDefinition* SpellA = MakeSpell(25.0f, 30.0f);
			USpellDefinition* SpellC = MakeSpell(25.0f, 50.0f);
			USpellDefinition* Extra = MakeSpell(25.0f, 70.0f);
			TestEqual(TEXT("harness: SpellSlotCount"), USpellCastingComponent::SpellSlotCount, 4);
			SetSlots({ SpellA, nullptr, nullptr, SpellC, Extra, Extra });

			TestTrue(TEXT("slot 0 is read"), Player->Spell->GetSpellAtSlot(0) == SpellA);
			TestTrue(TEXT("slot 3 is read"), Player->Spell->GetSpellAtSlot(3) == SpellC);
			TestNull(TEXT("slot 4 is ignored"), Player->Spell->GetSpellAtSlot(4));
			TestNull(TEXT("slot 5 is ignored"), Player->Spell->GetSpellAtSlot(5));
			TestFalse(TEXT("SelectSlot(4) is refused although the array holds a spell there"), Player->Spell->SelectSlot(4));
			TestFalse(TEXT("SelectSlot(5) is refused"), Player->Spell->SelectSlot(5));
			ExpectSelection(TEXT("after the refusals"), -1);
			TestTrue(TEXT("SelectSlot(3), the last valid slot, works"), Player->Spell->SelectSlot(3));
		});

		// Review of 10a: selecting the slot that is already selected is not a refusal and not a change. SelectSlot is NOT a toggle (the wheel of 10b
		// does the deselection itself with ClearSelection): true both times, one broadcast only.
		// Mutation (critical): the reselection is refused as "no change" (second call false) -> the second line red; it broadcasts again -> the
		//           announced list { 1, 1 } turns red; it toggles the selection off (back to -1) -> the selection line red.
		It("Criterion 5: selecting the same slot twice answers true both times and announces it once", [this]()
		{
			if (!SpawnPlayer()) { return; }
			SetSlots({ nullptr, MakeSpell(25.0f, 30.0f) });

			TestTrue(TEXT("first SelectSlot(1)"), Player->Spell->SelectSlot(1));
			TestTrue(TEXT("second SelectSlot(1), same slot: still accepted"), Player->Spell->SelectSlot(1));
			ExpectSelection(TEXT("after the two selections"), 1);
			ExpectAnnounced(TEXT("the same slot twice"), { 1 });
		});

		// Spec criterion 5: ClearSelection goes back to -1 and announces only a real change.
		// Mutation: ClearSelection always broadcasts (the second call adds an entry) or never does (the -1 entry is missing) -> red.
		It("Criterion 5: ClearSelection goes back to -1 and announces only a change", [this]()
		{
			if (!SpawnPlayer()) { return; }
			SetSlots({ nullptr, MakeSpell(25.0f, 30.0f) });
			Player->Spell->ClearSelection();
			ExpectAnnounced(TEXT("clear without selection"), {});

			TestTrue(TEXT("harness: SelectSlot(1)"), Player->Spell->SelectSlot(1));
			Player->Spell->ClearSelection();
			ExpectSelection(TEXT("after ClearSelection"), -1);
			TestNull(TEXT("no selected spell any more"), Player->Spell->GetSelectedSpell());
			ExpectAnnounced(TEXT("clear after a selection"), { 1, -1 });

			Player->Spell->ClearSelection();
			ExpectAnnounced(TEXT("second clear"), { 1, -1 });
		});
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	Describe("TryCastSpell", [this]()
	{
		// Spec criterion 6: the selection only replaces the basic attack while active; it is kept when inactive.
		// Mutation (critical): the activity flag is ignored (a selected spell always fires) -> the first cast spends 25 and carries 30, red;
		//           activating does not switch to the spell's cost / damage -> the last lines turn red; SetSelectionActive(false) clears the
		//           selection -> the "kept" lines turn red.
		It("Criterion 6: an inactive selection fires the free basic attack, an active one the spell", [this]()
		{
			float Basic = 0.0f;
			if (!SpawnPlayer() || !ReadBasicDamage(Basic)) { return; }
			SetSlots({ nullptr, MakeSpell(25.0f, 30.0f) });
			TestTrue(TEXT("harness: SelectSlot(1)"), Player->Spell->SelectSlot(1));
			TestFalse(TEXT("harness: the selection is inactive by default"), Player->Spell->IsSelectionActive());

			TestTrue(TEXT("the swing starts"), Player->Spell->TryCastSpell());
			TestEqual(TEXT("inactive: the damage is the basic attack"), Player->Spell->GetLastCastDamage(), Basic, 0.001f);
			TestEqual(TEXT("inactive: no mana spent"), Player->Mana->GetMana(), 100.0f, 0.001f);
			ExpectSelection(TEXT("the selection is kept while inactive"), 1);

			WaitOutSwing();
			Player->Spell->SetSelectionActive(true);
			TestTrue(TEXT("IsSelectionActive"), Player->Spell->IsSelectionActive());
			const float Before = Player->Mana->GetMana();
			TestTrue(TEXT("the swing starts"), Player->Spell->TryCastSpell());
			TestEqual(TEXT("active: the damage is the spell's"), Player->Spell->GetLastCastDamage(), 30.0f, 0.001f);
			TestEqual(TEXT("active: the spell cost is spent"), Player->Mana->GetMana(), Before - 25.0f, 0.001f);

			WaitOutSwing();
			Player->Spell->SetSelectionActive(false);
			ExpectSelection(TEXT("deactivating keeps the selection"), 1);
			const float BeforeInactive = Player->Mana->GetMana();
			TestTrue(TEXT("the swing starts"), Player->Spell->TryCastSpell());
			TestEqual(TEXT("inactive again: basic attack damage"), Player->Spell->GetLastCastDamage(), Basic, 0.001f);
			TestEqual(TEXT("inactive again: mana untouched"), Player->Mana->GetMana(), BeforeInactive, 0.001f);
		});

		// Spec rule 3: no selected spell (-1) with an active selection is the basic attack.
		// Mutation: -1 is read as slot 0 / dereferenced, or the fallback costs mana -> the damage or mana line turns red.
		It("Criterion 6: an active selection with nothing selected fires the basic attack", [this]()
		{
			float Basic = 0.0f;
			if (!SpawnPlayer() || !ReadBasicDamage(Basic)) { return; }
			SetSlots({ MakeSpell(25.0f, 30.0f), MakeSpell(25.0f, 50.0f) });
			Player->Spell->SetSelectionActive(true);
			ExpectSelection(TEXT("harness"), -1);

			TestTrue(TEXT("the swing starts"), Player->Spell->TryCastSpell());
			TestEqual(TEXT("damage is the basic attack"), Player->Spell->GetLastCastDamage(), Basic, 0.001f);
			TestEqual(TEXT("no mana spent"), Player->Mana->GetMana(), 100.0f, 0.001f);
		});

		// Spec criterion 7: insufficient mana falls back to the basic attack (true, no spend, cooldown consumed), then the spell fires once
		// the mana has regenerated.
		// Mutation (critical): the fallback is refused (TryCastSpell false) or still spends the cost (mana below 20) or does not take the
		//           cooldown (the immediate second cast succeeds) -> the matching line turns red; after regeneration the spell never fires
		//           (a "sticky" fallback) -> the 30 damage line turns red.
		It("Criterion 7: with too little mana the basic attack fires for free, then the spell once the mana is back", [this]()
		{
			float Basic = 0.0f;
			if (!SpawnPlayer() || !ReadBasicDamage(Basic)) { return; }
			SetSlots({ nullptr, MakeSpell(25.0f, 30.0f) });
			TestTrue(TEXT("harness: SelectSlot(1)"), Player->Spell->SelectSlot(1));
			Player->Spell->SetSelectionActive(true);
			TestTrue(TEXT("harness: 80 mana spent, 20 left"), Player->Mana->TrySpendMana(80.0f));

			TestTrue(TEXT("TryCastSpell is true: the swing starts with the basic attack"), Player->Spell->TryCastSpell());
			TestEqual(TEXT("damage is the basic attack"), Player->Spell->GetLastCastDamage(), Basic, 0.001f);
			TestEqual(TEXT("the mana is unchanged"), Player->Mana->GetMana(), 20.0f, 0.001f);
			TestFalse(TEXT("the fallback consumed the swing cooldown"), Player->Spell->TryCastSpell());
			TestEqual(TEXT("the refused call spent nothing"), Player->Mana->GetMana(), 20.0f, 0.001f);
			ExpectSelection(TEXT("the selection is kept"), 1);

			const bool bAffordable = ItemUseTest::AdvanceUntil(*Fx.Base.Wrapper, [this]() { return Player->Mana->CanAfford(25.0f); }, 40);
			if (!TestTrue(TEXT("harness: the mana regenerates up to the cost"), bAffordable)) { return; }
			const float Before = Player->Mana->GetMana();
			TestTrue(TEXT("the next swing starts"), Player->Spell->TryCastSpell());
			TestEqual(TEXT("it is the spell: its damage"), Player->Spell->GetLastCastDamage(), 30.0f, 0.001f);
			TestEqual(TEXT("it is the spell: its cost is spent"), Player->Mana->GetMana(), Before - 25.0f, 0.001f);
		});

		// Review of 10a: a Character without mana component (ATestItemUseCharacter) with a selected spell and an active selection: the cast
		// falls back to the free basic attack, without dereferencing the missing component. The real Character in a Blueprint may lack the
		// component; "no mana to spend" must not turn a left click into a crash or a free spell.
		// Mutation (critical): the missing component is dereferenced -> crash; it is read as "cannot afford" and the cast is refused ->
		//           the "swing starts" line red; it is read as "nothing to pay" and the spell fires for free -> the damage line turns red (30).
		It("Criterion 7: without a mana component an active selected spell falls back to the basic attack", [this]()
		{
			float Basic = 0.0f;
			if (!Fx.bReady) { AddError(TEXT("Test world, game instance or settings unavailable: harness problem, the assertions of this test did not run.")); return; }
			if (!ReadBasicDamage(Basic)) { return; }
			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			ATestItemUseCharacter* NoMana = Fx.Base.World->SpawnActor<ATestItemUseCharacter>(ATestItemUseCharacter::StaticClass(), FTransform(FVector::ZeroVector), Params);
			if (!TestNotNull(TEXT("harness: the player without mana is spawned"), NoMana) || !TestNotNull(TEXT("harness: it has a spell component"), NoMana->Spell.Get())) { return; }
			if (!TestNull(TEXT("harness: it really has no mana component"), NoMana->FindComponentByClass<UManaComponent>())) { return; }

			NoMana->Spell->SpellSlots.Reset();
			NoMana->Spell->SpellSlots.Add(MakeSpell(25.0f, 30.0f));
			TestTrue(TEXT("harness: SelectSlot(0)"), NoMana->Spell->SelectSlot(0));
			NoMana->Spell->SetSelectionActive(true);

			TestTrue(TEXT("the swing starts"), NoMana->Spell->TryCastSpell());
			TestEqual(TEXT("the damage is the basic attack, not the spell's 30"), NoMana->Spell->GetLastCastDamage(), Basic, 0.001f);
			TestEqual(TEXT("the selection is kept"), NoMana->Spell->GetSelectedSlot(), 0);
		});

		// Spec: "mana suffisant" with exactly the cost.
		// Mutation (critical): the comparison is strict (Mana > Cost) -> the spell is replaced by the basic attack, the damage line and the mana
		//           line turn red.
		It("Criterion 7: a mana stock equal to the cost is enough", [this]()
		{
			float Basic = 0.0f;
			if (!SpawnPlayer() || !ReadBasicDamage(Basic)) { return; }
			SetSlots({ nullptr, MakeSpell(25.0f, 30.0f) });
			TestTrue(TEXT("harness: SelectSlot(1)"), Player->Spell->SelectSlot(1));
			Player->Spell->SetSelectionActive(true);
			TestTrue(TEXT("harness: 75 mana spent, exactly 25 left"), Player->Mana->TrySpendMana(75.0f));

			TestTrue(TEXT("the swing starts"), Player->Spell->TryCastSpell());
			TestEqual(TEXT("the spell fires: its damage"), Player->Spell->GetLastCastDamage(), 30.0f, 0.001f);
			TestEqual(TEXT("the whole stock was spent"), Player->Mana->GetMana(), 0.0f, 0.001f);
		});

		// Spec criterion 8: a second cast inside the cooldown is refused and spends nothing, for a spell and for the fallback.
		// Mutation (critical): the cooldown is not checked for spells (the second call spends again, mana 50) or the refusal comes after the
		//           spend -> the mana line turns red; the cooldown never ends -> the third call is refused, its line turns red.
		It("Criterion 8: a second cast inside the swing cooldown is refused without spending", [this]()
		{
			float Basic = 0.0f;
			if (!SpawnPlayer() || !ReadBasicDamage(Basic)) { return; }
			SetSlots({ nullptr, MakeSpell(25.0f, 30.0f) });
			TestTrue(TEXT("harness: SelectSlot(1)"), Player->Spell->SelectSlot(1));
			Player->Spell->SetSelectionActive(true);

			TestTrue(TEXT("first cast (spell)"), Player->Spell->TryCastSpell());
			TestEqual(TEXT("first cast spent 25"), Player->Mana->GetMana(), 75.0f, 0.001f);
			TestFalse(TEXT("second cast inside the cooldown is refused"), Player->Spell->TryCastSpell());
			TestEqual(TEXT("the refused cast spent nothing"), Player->Mana->GetMana(), 75.0f, 0.001f);
			TestEqual(TEXT("the refused cast did not touch the damage"), Player->Spell->GetLastCastDamage(), 30.0f, 0.001f);

			WaitOutSwing();
			const float Before = Player->Mana->GetMana();
			TestTrue(TEXT("after the cooldown a cast is accepted again"), Player->Spell->TryCastSpell());
			TestEqual(TEXT("and spends once"), Player->Mana->GetMana(), Before - 25.0f, 0.001f);

			// Same rule for the fallback (inactive selection).
			WaitOutSwing();
			Player->Spell->SetSelectionActive(false);
			const float BeforeFallback = Player->Mana->GetMana();
			TestTrue(TEXT("fallback cast"), Player->Spell->TryCastSpell());
			TestFalse(TEXT("second fallback cast inside the cooldown is refused"), Player->Spell->TryCastSpell());
			TestEqual(TEXT("neither fallback spent mana"), Player->Mana->GetMana(), BeforeFallback, 0.001f);
			TestEqual(TEXT("damage is still the basic attack"), Player->Spell->GetLastCastDamage(), Basic, 0.001f);
		});

		// Spec criterion 9: the damage is frozen at launch. Observed on the real hit: a target 100 uu ahead of the eye takes the damage of the
		// spell fired, not the one of the slot selected during the hit delay.
		// Mutation (critical): ResolveHit reads the CURRENT selection instead of the damage frozen at launch -> the target loses 50 instead of 30:
		//           ONLY the target health line turns red (GetLastCastDamage keeps its frozen value, the "still 30" line stays green);
		//           GetLastCastDamage recomputed from the current selection at every read -> only the "GetLastCastDamage is still" line turns red.
		It("Criterion 9: changing the selection during the swing does not change the damage of the blow", [this]()
		{
			if (!SpawnPlayer()) { return; }
			float MaxHealth = 0.0f;
			if (!TestTrue(TEXT("harness: MaxHealth is readable"), SpellManaSpecPrivate::ReadFloat(GetDefault<UHealthComponent>(), TEXT("MaxHealth"), MaxHealth) && MaxHealth > 50.0f)) { return; }
			SetSlots({ nullptr, MakeSpell(25.0f, 30.0f), MakeSpell(25.0f, 50.0f) });
			TestTrue(TEXT("harness: SelectSlot(1)"), Player->Spell->SelectSlot(1));
			Player->Spell->SetSelectionActive(true);

			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			ATestAttackTarget* Target = Fx.Base.World->SpawnActor<ATestAttackTarget>(ATestAttackTarget::StaticClass(), FTransform(FVector(100.0, 0.0, 0.0)), Params);
			if (!TestNotNull(TEXT("harness: target spawned"), Target)) { return; }
			Fx.Base.Wrapper->TickTestWorld(0.001f);

			TestTrue(TEXT("the swing starts"), Player->Spell->TryCastSpell());
			TestTrue(TEXT("the selection changes during the swing"), Player->Spell->SelectSlot(2));
			TestEqual(TEXT("GetLastCastDamage is still the damage of the spell fired"), Player->Spell->GetLastCastDamage(), 30.0f, 0.001f);

			const bool bHit = ItemUseTest::AdvanceUntil(*Fx.Base.Wrapper, [Target]() { return Target->Health->GetHealthPercent() < 1.0f; });
			TestTrue(TEXT("harness: the blow landed"), bHit);
			TestEqual(TEXT("the target lost the damage of the spell fired"), Target->Health->GetHealthPercent(), 1.0f - 30.0f / MaxHealth, 0.001f);
		});
	});
}

// ----------------------------------------------------------------------------------------------------------------------------------
// UManaBarWidget
// ----------------------------------------------------------------------------------------------------------------------------------

BEGIN_DEFINE_SPEC(FSpellManaBarSpec, "SpookySpores.Spells.ManaBar",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

	TUniquePtr<FTestWorldWrapper> Wrapper;
	UWorld* World = nullptr;
	APlayerController* Controller = nullptr;
	TArray<TStrongObjectPtr<UObject>> Keep;

	bool RequireWorld();
	ASpellManaTestPawn* SpawnPawn(float SpentMana);
	USpellManaTestBarWidget* MakeBar();
	void Init(USpellManaTestBarWidget* Bar, APawn* Pawn);

END_DEFINE_SPEC(FSpellManaBarSpec)

bool FSpellManaBarSpec::RequireWorld()
{
	if (World == nullptr || Controller == nullptr)
	{
		AddError(TEXT("Test world unavailable: harness problem, the assertions of this test did not run."));
		return false;
	}
	return true;
}

// A pawn with BeginPlay done whose mana already went down by SpentMana (so its ratio is told apart from the other pawns').
ASpellManaTestPawn* FSpellManaBarSpec::SpawnPawn(float SpentMana)
{
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ASpellManaTestPawn* Pawn = World->SpawnActor<ASpellManaTestPawn>(ASpellManaTestPawn::StaticClass(), FTransform::Identity, Params);
	if (!TestNotNull(TEXT("harness: pawn spawned"), Pawn) || !TestNotNull(TEXT("harness: pawn has mana"), Pawn->Mana.Get()))
	{
		return nullptr;
	}
	if (SpentMana > 0.0f && !TestTrue(TEXT("harness: initial spend"), Pawn->Mana->TrySpendMana(SpentMana)))
	{
		return nullptr;
	}
	return Pawn;
}

USpellManaTestBarWidget* FSpellManaBarSpec::MakeBar()
{
	USpellManaTestBarWidget* Bar = NewObject<USpellManaTestBarWidget>(World, USpellManaTestBarWidget::StaticClass(), NAME_None, RF_Transient);
	Keep.Add(TStrongObjectPtr<UObject>(Bar));
	return Bar;
}

void FSpellManaBarSpec::Init(USpellManaTestBarWidget* Bar, APawn* Pawn)
{
	IPlayerUIWidget::Execute_InitializeForPlayer(Bar, Controller, Pawn);
}

void FSpellManaBarSpec::Define()
{
	BeforeEach([this]()
	{
		Controller = nullptr;
		Wrapper = MakeUnique<FTestWorldWrapper>();
		World = (Wrapper->CreateTestWorld(EWorldType::Game) && Wrapper->BeginPlayInTestWorld()) ? Wrapper->GetTestWorld() : nullptr;
		if (World != nullptr)
		{
			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			Controller = World->SpawnActor<APlayerController>(APlayerController::StaticClass(), FTransform::Identity, Params);
		}
	});

	AfterEach([this]()
	{
		Keep.Reset();
		Controller = nullptr;
		Wrapper.Reset();
		World = nullptr;
	});

	// Spec criterion 10: the bar shows the current ratio at init, then follows each change by exactly one refresh.
	// Mutation (critical): the init shows nothing or a fixed value (1.0) -> the 0.5 line turns red; the widget does not subscribe to
	//           OnManaChanged, or shows the mana instead of the ratio (25 instead of 0.25) -> the later lines turn red.
	It("Criterion 10: InitializeForPlayer shows the current ratio and a spend updates it", [this]()
	{
		if (!RequireWorld()) { return; }
		ASpellManaTestPawn* Pawn = SpawnPawn(50.0f);
		if (Pawn == nullptr) { return; }
		USpellManaTestBarWidget* Bar = MakeBar();

		Init(Bar, Pawn);
		TestEqual(TEXT("the bar shows the current ratio (50 of 100)"), Bar->GetLastRatio(), 0.5f, 0.001f);

		const int32 Baseline = Bar->Ratios.Num();
		TestTrue(TEXT("harness: spend 25"), Pawn->Mana->TrySpendMana(25.0f));
		TestEqual(TEXT("one refresh for the spend"), Bar->Ratios.Num(), Baseline + 1);
		TestEqual(TEXT("the bar shows the new ratio"), Bar->GetLastRatio(), 0.25f, 0.001f);
	});

	// Spec criterion 10: a null Pawn shows 0 and detaches.
	// Mutation: a null pawn leaves the previous ratio on screen, or leaves the subscription in place (a later spend refreshes the bar) -> red.
	It("Criterion 10: a null Pawn resets the bar to 0 and detaches it", [this]()
	{
		if (!RequireWorld()) { return; }
		USpellManaTestBarWidget* Fresh = MakeBar();
		Init(Fresh, nullptr);
		TestEqual(TEXT("a fresh bar given no pawn shows 0"), Fresh->GetLastRatio(), 0.0f, 0.001f);

		ASpellManaTestPawn* Pawn = SpawnPawn(25.0f);
		if (Pawn == nullptr) { return; }
		USpellManaTestBarWidget* Bar = MakeBar();
		Init(Bar, Pawn);
		TestEqual(TEXT("harness: the bar shows 0.75"), Bar->GetLastRatio(), 0.75f, 0.001f);

		Init(Bar, nullptr);
		TestEqual(TEXT("a null pawn resets the bar to 0"), Bar->GetLastRatio(), 0.0f, 0.001f);

		const int32 Baseline = Bar->Ratios.Num();
		TestTrue(TEXT("harness: spend 25 on the former pawn"), Pawn->Mana->TrySpendMana(25.0f));
		TestEqual(TEXT("a later spend does not refresh the detached bar"), Bar->Ratios.Num(), Baseline);
		TestEqual(TEXT("and the bar still shows 0"), Bar->GetLastRatio(), 0.0f, 0.001f);
	});

	// Spec criterion 10: initializing twice in a row binds once.
	// Mutation (critical): the binding stops being unique (AddUniqueDynamic replaced by AddDynamic) AND InitializeForPlayer no longer unbinds
	//           first -> a second entry is added, one spend refreshes the bar twice, the count line turns red.
	// NOT detected here: removing the unbind alone. The bind is AddUniqueDynamic, which drops the duplicate by itself, so the count stays right
	//           (same limit as the hotbar widget Spec). The unbind is checked by the tests "a null Pawn resets the bar" (above) and "changing the pawn" (below).
	It("Criterion 10: two initializations in a row give one refresh per change", [this]()
	{
		if (!RequireWorld()) { return; }
		ASpellManaTestPawn* Pawn = SpawnPawn(0.0f);
		if (Pawn == nullptr) { return; }
		USpellManaTestBarWidget* Bar = MakeBar();

		Init(Bar, Pawn);
		Init(Bar, Pawn);
		const int32 Baseline = Bar->Ratios.Num();
		TestTrue(TEXT("harness: spend 40"), Pawn->Mana->TrySpendMana(40.0f));
		TestEqual(TEXT("one refresh for one change"), Bar->Ratios.Num(), Baseline + 1);
		TestEqual(TEXT("the bar shows the new ratio"), Bar->GetLastRatio(), 0.6f, 0.001f);
	});

	// Spec criterion 10: changing the pawn detaches the old one.
	// Mutation (critical): the previous pawn is not unbound -> a spend on the old pawn refreshes the bar with the OLD pawn's ratio and the
	//           count line turns red; the new pawn is not bound or its ratio not shown -> the 0.25 / 0.15 lines turn red.
	It("Criterion 10: changing the pawn follows the new pawn and ignores the old one", [this]()
	{
		if (!RequireWorld()) { return; }
		ASpellManaTestPawn* First = SpawnPawn(50.0f);
		ASpellManaTestPawn* Second = SpawnPawn(75.0f);
		if (First == nullptr || Second == nullptr) { return; }
		USpellManaTestBarWidget* Bar = MakeBar();

		Init(Bar, First);
		TestEqual(TEXT("harness: first pawn ratio"), Bar->GetLastRatio(), 0.5f, 0.001f);
		Init(Bar, Second);
		TestEqual(TEXT("the bar shows the ratio of the new pawn"), Bar->GetLastRatio(), 0.25f, 0.001f);

		const int32 Baseline = Bar->Ratios.Num();
		TestTrue(TEXT("harness: spend 25 on the old pawn"), First->Mana->TrySpendMana(25.0f));
		TestEqual(TEXT("the old pawn no longer refreshes the bar"), Bar->Ratios.Num(), Baseline);
		TestTrue(TEXT("harness: spend 10 on the new pawn"), Second->Mana->TrySpendMana(10.0f));
		TestEqual(TEXT("the new pawn refreshes the bar once"), Bar->Ratios.Num(), Baseline + 1);
		TestEqual(TEXT("with its own ratio"), Bar->GetLastRatio(), 0.15f, 0.001f);
	});

	// Spec: "NativeDestruct detache, NativeConstruct rattache" (a widget removed from the screen then added again).
	// Mutation: NativeDestruct keeps the subscription (the spend while removed refreshes) -> the first count line turns red; NativeConstruct
	//           does not rebind -> the last count line turns red.
	It("Criterion 10: NativeDestruct detaches and NativeConstruct binds again", [this]()
	{
		if (!RequireWorld()) { return; }
		ASpellManaTestPawn* Pawn = SpawnPawn(0.0f);
		if (Pawn == nullptr) { return; }
		USpellManaTestBarWidget* Bar = MakeBar();
		Init(Bar, Pawn);

		Bar->CallNativeDestruct();
		const int32 Removed = Bar->Ratios.Num();
		TestTrue(TEXT("harness: spend 20 while removed"), Pawn->Mana->TrySpendMana(20.0f));
		TestEqual(TEXT("a removed bar is not refreshed"), Bar->Ratios.Num(), Removed);

		Bar->CallNativeConstruct();
		const int32 Added = Bar->Ratios.Num();
		TestTrue(TEXT("harness: spend 20 once added again"), Pawn->Mana->TrySpendMana(20.0f));
		TestEqual(TEXT("an added bar is refreshed once"), Bar->Ratios.Num(), Added + 1);
		TestEqual(TEXT("with the current ratio"), Bar->GetLastRatio(), 0.6f, 0.001f);
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
