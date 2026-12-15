// Automation Specs for the effects carried by spells (item 11: docs/specs/item-11-freeze-fire.md, removed at merge): the effect frozen at the
// click and applied by the hit, the impact point of the interaction component, the debug marker and the data assets of the two spells.
// Written from the spec only ("Comportement", "Criteres d'acceptation", "API exposee", "Cas limites"), never from the implementation.
//
// Worlds: the cast Spec uses ItemUseTest::FWorldFixture and ATestItemUseManaCharacter (Tests/ItemUseTestHelpers.h) like SpellManaSpec.cpp;
// the target is seen by the real interaction trace 100 u ahead of the eye (the same layout as the "damage frozen at launch" test of
// SpellManaSpec.cpp). ApplyLastCastEffect (the public seam of the spec) is used where a trace would add nothing.
//
// Assumptions that the spec does not state (also listed in the report):
//   - the causer given to ApplyDamage by a burn started by a spell is the caster (the Character), "comme ResolveHit";
//   - GetAttackImpactPoint returns a point on the trace between the eye and the target centre (the exact point depends on the trace shape);
//   - the data assets live in /Game/Spooky_Spores/Core/Spells/ (the folder of the spec): the asset test is red until they exist.

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/StatusEffectTestHelpers.h"
#include "Tests/ItemUseTestHelpers.h"
#include "Interaction/InteractionComponent.h"
#include "Spells/ManaComponent.h"
#include "Spells/SpellCastingComponent.h"
#include "Spells/SpellDebug.h"
#include "Spells/SpellDefinition.h"
#include "StatusEffects/StatusEffectComponent.h"
#include "StatusEffects/StatusEffectDefinition.h"
#include "Enemies/EnemySoldier.h"
#include "HAL/IConsoleManager.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "Engine/SCS_Node.h"
#include "Engine/SimpleConstructionScript.h"
#include "Engine/World.h"
#include "Materials/Material.h"
#include "Materials/MaterialInterface.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "Tests/AutomationCommon.h"

// ----------------------------------------------------------------------------------------------------------------------------------
// Cast: the effect is frozen at the click, applied by the hit
// ----------------------------------------------------------------------------------------------------------------------------------

BEGIN_DEFINE_SPEC(FSpellEffectCastSpec, "SpookySpores.StatusEffects.SpellCast",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

	ItemUseTest::FWorldFixture Fx;
	ATestItemUseManaCharacter* Player = nullptr;
	TArray<TStrongObjectPtr<UObject>> Keep;
	TStrongObjectPtr<UStatusDamageRecorder> Recorder;

	bool SpawnPlayer();
	USpellDefinition* MakeSpell(float Cost, UStatusEffectDefinition* Effect);
	UStatusEffectDefinition* MakeEffect(float Duration, float Interval, float TickDamage, bool bMove, bool bAttack);
	void SetSlots(const TArray<USpellDefinition*>& Slots);
	ATestStatusAttackTarget* SpawnStatusTarget(const FVector& Location);
	void Advance(int32 Steps);
	// Long enough for the swing in progress (hit delay and cooldown) to be over.
	void WaitOutSwing();

END_DEFINE_SPEC(FSpellEffectCastSpec)

bool FSpellEffectCastSpec::SpawnPlayer()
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
	return TestTrue(TEXT("harness: the mana starts full"), Player->Mana->CanAfford(100.0f));
}

UStatusEffectDefinition* FSpellEffectCastSpec::MakeEffect(float Duration, float Interval, float TickDamage, bool bMove, bool bAttack)
{
	return StatusEffectTest::MakeDefinition(Keep, Duration, Interval, TickDamage, bMove, bAttack);
}

// A spell with no direct damage (the gel and fire spells of the spec): only its effect can change the target.
USpellDefinition* FSpellEffectCastSpec::MakeSpell(float Cost, UStatusEffectDefinition* Effect)
{
	USpellDefinition* Spell = NewObject<USpellDefinition>(GetTransientPackage());
	Spell->ManaCost = Cost;
	Spell->Damage = 0.0f;
	Spell->Effect = Effect;
	Keep.Add(TStrongObjectPtr<UObject>(Spell));
	return Spell;
}

void FSpellEffectCastSpec::SetSlots(const TArray<USpellDefinition*>& Slots)
{
	Player->Spell->SpellSlots.Reset();
	for (USpellDefinition* Entry : Slots)
	{
		Player->Spell->SpellSlots.Add(Entry);
	}
}

ATestStatusAttackTarget* FSpellEffectCastSpec::SpawnStatusTarget(const FVector& Location)
{
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	return Fx.Base.World->SpawnActor<ATestStatusAttackTarget>(ATestStatusAttackTarget::StaticClass(), FTransform(Location), Params);
}

void FSpellEffectCastSpec::Advance(int32 Steps)
{
	ItemUseTest::Advance(*Fx.Base.Wrapper, Steps);
}

void FSpellEffectCastSpec::WaitOutSwing()
{
	// SwingCooldown 0.5 s + HitDelay 0.2 s by default, plus the late firing of a timer armed between two ticks.
	Advance(12);
}

void FSpellEffectCastSpec::Define()
{
	BeforeEach([this]()
	{
		Player = nullptr;
		Keep.Reset();
		Recorder.Reset(NewObject<UStatusDamageRecorder>(GetTransientPackage()));
		Fx.Begin(*this, 4, 10);
	});

	AfterEach([this]()
	{
		Player = nullptr;
		Fx.End(*this);
		Recorder.Reset();
		Keep.Reset();
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// Criterion 9: the freeze spell, end to end (click -> LastCastEffect -> hit -> effect on the target).
	// Mutation (critical): the effect is not copied at the click (GetLastCastEffect null) or ResolveHit never calls ApplyLastCastEffect ->
	//           the "frozen" line turns red; the mana cost is not the spell's -> the 70 line turns red; the effect is applied at the
	//           click instead of at the hit -> the "not yet" line turns red; a spell without direct damage hurts the target -> the health
	//           line turns red.
	It("Criterion 9: casting the freeze spell spends 30 mana records the effect and freezes the target at the hit", [this]()
	{
		if (!SpawnPlayer()) { return; }
		UStatusEffectDefinition* Freeze = MakeEffect(3.0f, 0.0f, 0.0f, true, true);
		SetSlots({ nullptr, MakeSpell(30.0f, Freeze) });
		TestTrue(TEXT("harness: SelectSlot(1)"), Player->Spell->SelectSlot(1));
		Player->Spell->SetSelectionActive(true);
		ATestStatusAttackTarget* Target = SpawnStatusTarget(FVector(100.0, 0.0, 0.0));
		if (!TestNotNull(TEXT("harness: target"), Target)) { return; }
		Fx.Base.Wrapper->TickTestWorld(0.001f);
		TestNull(TEXT("before any cast there is no effect to apply"), Player->Spell->GetLastCastEffect());

		TestTrue(TEXT("the swing starts"), Player->Spell->TryCastSpell());
		TestEqual(TEXT("the mana went down by 30"), Player->Mana->GetMana(), 70.0f, 0.001f);
		TestTrue(TEXT("GetLastCastEffect is the freeze"), Player->Spell->GetLastCastEffect() == Freeze);
		TestFalse(TEXT("the effect comes with the hit, not with the click"), Target->Status->HasEffect(Freeze));

		const bool bFrozen = ItemUseTest::AdvanceUntil(*Fx.Base.Wrapper, [Target, Freeze]() { return Target->Status->HasEffect(Freeze); });
		TestTrue(TEXT("the target carrying the component is frozen by the hit"), bFrozen);
		TestTrue(TEXT("and blocked"), Target->Status->IsMovementBlocked() && Target->Status->IsAttackBlocked());
		TestEqual(TEXT("the spell has no direct damage: the target keeps its health"), Target->Health->GetHealthPercent(), 1.0f, 0.001f);

		// ApplyLastCastEffect with no target is a no-op, never a crash.
		Player->Spell->ApplyLastCastEffect(nullptr);
		TestTrue(TEXT("the recorded effect survives a call without target"), Player->Spell->GetLastCastEffect() == Freeze);
	});

	// Criterion 9 (insufficient mana) and the stale-effect risk: the basic attack carries NO effect, even right after a spell that had one.
	// Mutation (critical): LastCastEffect is not reset by the free basic attack or by the fallback without mana (the previous spell's
	//           effect is applied by the next blow) -> the "null" line and the "Other is not frozen" line turn red; the fallback still
	//           spends mana -> the 10 line turns red; the fallback is refused -> the "swing starts" line turns red.
	It("Criterion 9: with too little mana the fallback is the basic attack with no effect even after a spell cast", [this]()
	{
		if (!SpawnPlayer()) { return; }
		UStatusEffectDefinition* Freeze = MakeEffect(3.0f, 0.0f, 0.0f, true, true);
		SetSlots({ nullptr, MakeSpell(30.0f, Freeze) });
		TestTrue(TEXT("harness: SelectSlot(1)"), Player->Spell->SelectSlot(1));
		Player->Spell->SetSelectionActive(true);
		ATestStatusAttackTarget* InView = SpawnStatusTarget(FVector(100.0, 0.0, 0.0));
		ATestStatusAttackTarget* Other = SpawnStatusTarget(FVector(0.0, 2000.0, 0.0)); // far out of the line of sight
		if (!TestTrue(TEXT("harness: targets"), InView != nullptr && Other != nullptr)) { return; }
		Fx.Base.Wrapper->TickTestWorld(0.001f);

		TestTrue(TEXT("harness: a first real cast"), Player->Spell->TryCastSpell());
		TestTrue(TEXT("harness: it carries the freeze"), Player->Spell->GetLastCastEffect() == Freeze);
		WaitOutSwing();
		TestTrue(TEXT("harness: the first target is frozen by it"), InView->Status->HasEffect(Freeze));

		// The mana regenerated during the wait: spend what is needed to leave exactly 10 (a spell costs 30).
		TestTrue(TEXT("harness: mana brought down to 10"), Player->Mana->TrySpendMana(Player->Mana->GetMana() - 10.0f));
		const float HealthBefore = InView->Health->GetHealthPercent();
		TestTrue(TEXT("the swing starts with the basic attack"), Player->Spell->TryCastSpell());
		TestEqual(TEXT("the fallback spent nothing"), Player->Mana->GetMana(), 10.0f, 0.001f);
		TestNull(TEXT("the basic attack records no effect"), Player->Spell->GetLastCastEffect());

		WaitOutSwing();
		TestTrue(TEXT("harness: the basic blow landed on the target in view"), InView->Health->GetHealthPercent() < HealthBefore);
		Player->Spell->ApplyLastCastEffect(Other);
		TestFalse(TEXT("nothing is applied to another target by the basic attack"), Other->Status->HasEffect(Freeze));
	});

	// Edge: "Sort selectionne change pendant les 0.2 s de HitDelay : l'effet lance est celui fige au clic."
	// Mutation (critical): ResolveHit reads the effect of the CURRENT selection instead of LastCastEffect -> the target is burned instead
	//           of frozen: the "frozen" line and the "no burn" line turn red; GetLastCastEffect recomputed from the selection -> its line.
	It("Edge: changing the selected spell during the hit delay does not change the effect of the blow", [this]()
	{
		if (!SpawnPlayer()) { return; }
		UStatusEffectDefinition* Freeze = MakeEffect(3.0f, 0.0f, 0.0f, true, true);
		UStatusEffectDefinition* Burn = MakeEffect(5.0f, 1.0f, 10.0f, false, false);
		SetSlots({ nullptr, MakeSpell(30.0f, Freeze), MakeSpell(25.0f, Burn) });
		TestTrue(TEXT("harness: SelectSlot(1)"), Player->Spell->SelectSlot(1));
		Player->Spell->SetSelectionActive(true);
		ATestStatusAttackTarget* Target = SpawnStatusTarget(FVector(100.0, 0.0, 0.0));
		if (!TestNotNull(TEXT("harness: target"), Target)) { return; }
		Fx.Base.Wrapper->TickTestWorld(0.001f);

		TestTrue(TEXT("the swing starts with the freeze"), Player->Spell->TryCastSpell());
		TestTrue(TEXT("the selection changes during the swing"), Player->Spell->SelectSlot(2));
		TestTrue(TEXT("GetLastCastEffect is still the freeze"), Player->Spell->GetLastCastEffect() == Freeze);
		TestEqual(TEXT("only the 30 mana of the freeze were spent"), Player->Mana->GetMana(), 70.0f, 0.001f);

		const bool bFrozen = ItemUseTest::AdvanceUntil(*Fx.Base.Wrapper, [Target, Freeze]() { return Target->Status->HasEffect(Freeze); });
		TestTrue(TEXT("the target gets the effect frozen at the click"), bFrozen);
		TestFalse(TEXT("and not the effect of the newly selected spell"), Target->Status->HasEffect(Burn));
	});

	// Criterion 9 (fire), spec "contrôleur et causeur = ceux du lancer": the burn of a spell is attributed to the caster.
	// Mutation: the causer given to ApplyDamage is not the caster (null or the target) -> the causer line turns red; the burn is not applied
	//           by the spell -> the hit count line turns red.
	It("Criterion 9: the fire spell burns the target and the damage is attributed to the caster", [this]()
	{
		if (!SpawnPlayer()) { return; }
		UStatusEffectDefinition* Burn = MakeEffect(2.0f, 1.0f, 10.0f, false, false);
		SetSlots({ nullptr, nullptr, MakeSpell(25.0f, Burn) });
		TestTrue(TEXT("harness: SelectSlot(2)"), Player->Spell->SelectSlot(2));
		Player->Spell->SetSelectionActive(true);
		ATestStatusAttackTarget* Target = SpawnStatusTarget(FVector(100.0, 0.0, 0.0));
		if (!TestNotNull(TEXT("harness: target"), Target)) { return; }
		Target->OnTakeAnyDamage.AddDynamic(Recorder.Get(), &UStatusDamageRecorder::HandleDamage);
		Fx.Base.Wrapper->TickTestWorld(0.001f);

		TestTrue(TEXT("the swing starts"), Player->Spell->TryCastSpell());
		TestEqual(TEXT("the fire spell costs 25"), Player->Mana->GetMana(), 75.0f, 0.001f);
		TestTrue(TEXT("GetLastCastEffect is the burn"), Player->Spell->GetLastCastEffect() == Burn);
		const bool bBurning = ItemUseTest::AdvanceUntil(*Fx.Base.Wrapper, [Target, Burn]() { return Target->Status->HasEffect(Burn); });
		TestTrue(TEXT("the target burns after the hit"), bBurning);
		TestFalse(TEXT("a burn blocks nothing"), Target->Status->IsMovementBlocked());

		Advance(40); // 4 s: the burn (2 s, one tick per second) is over
		TestEqual(TEXT("two ticks of 10"), Recorder->CountHitsOf(10.0f), 2);
		TestEqual(TEXT("the target lost 20 of its 100 health"), Target->Health->GetHealthPercent(), 0.8f, 0.001f);
		bool bAllFromCaster = true;
		for (const StatusEffectTest::FDamageRecord& Hit : Recorder->Hits)
		{
			bAllFromCaster &= (Hit.Causer.Get() == Player);
		}
		TestTrue(TEXT("every burn tick names the caster as the damage causer"), bAllFromCaster && Recorder->Hits.Num() > 0);
		TestFalse(TEXT("the burn is over"), Target->Status->HasEffect(Burn));
	});

	// Spec: "Cible sans composant (destructible) : effet ignore sans erreur ; la mana est deja depensee au clic."
	// Mutation: the missing component is dereferenced (crash) or reported as an Error (an unexpected Error fails the test); the mana is
	//           refunded or not spent for a target that cannot carry the effect -> the 70 line turns red.
	It("Criterion 9: a target without status component ignores the effect with no error and the mana is spent", [this]()
	{
		if (!SpawnPlayer()) { return; }
		UStatusEffectDefinition* Freeze = MakeEffect(3.0f, 0.0f, 0.0f, true, true);
		SetSlots({ nullptr, MakeSpell(30.0f, Freeze) });
		TestTrue(TEXT("harness: SelectSlot(1)"), Player->Spell->SelectSlot(1));
		Player->Spell->SetSelectionActive(true);
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		ATestAttackTarget* Plain = Fx.Base.World->SpawnActor<ATestAttackTarget>(ATestAttackTarget::StaticClass(), FTransform(FVector(100.0, 0.0, 0.0)), Params);
		if (!TestNotNull(TEXT("harness: a destructible without status component"), Plain)) { return; }
		TestNull(TEXT("harness: it really has no status component"), Plain->FindComponentByClass<UStatusEffectComponent>());
		Fx.Base.Wrapper->TickTestWorld(0.001f);

		TestTrue(TEXT("the swing starts"), Player->Spell->TryCastSpell());
		TestEqual(TEXT("the mana is spent at the click"), Player->Mana->GetMana(), 70.0f, 0.001f);
		WaitOutSwing(); // the hit resolves on a target that cannot carry the effect: nothing must happen, nothing must be logged
		TestEqual(TEXT("the destructible took no damage (the spell has none)"), Plain->Health->GetHealthPercent(), 1.0f, 0.001f);
		// The mana regenerates 5 per second (about 6 over the wait): a refund would bring it back to 100.
		TestTrue(*FString::Printf(TEXT("the mana is not refunded (%.1f)"), Player->Mana->GetMana()), Player->Mana->GetMana() >= 69.99f && Player->Mana->GetMana() <= 80.0f);
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// UInteractionComponent::GetAttackImpactPoint: the point memorised by the trace, never read without a hit.
	// Mutation (critical): the location is read from a hit result that touched nothing (it is (0,0,0), the trap of CLAUDE.md section 8) and
	//           the function answers true -> the "nothing in view: false" lines turn red; the hit is kept after the target is gone
	//           (stale result) -> the "destroyed target" line turns red; the function returns the target position or the origin
	//           instead of the point where the trace met it -> the range line turns red.
	Describe("GetAttackImpactPoint", [this]()
	{
		It("Criterion 9: nothing in view gives false", [this]()
		{
			if (!SpawnPlayer()) { return; }
			Advance(2);
			FVector Point = FVector(123.0, 456.0, 789.0);
			TestFalse(TEXT("no target ahead: no impact point"), Player->Interaction->GetAttackImpactPoint(Point));
		});

		It("Criterion 9: a target in view gives a point between the eye and the target then false once it is gone", [this]()
		{
			if (!SpawnPlayer()) { return; }
			ATestStatusAttackTarget* Target = SpawnStatusTarget(FVector(100.0, 0.0, 0.0));
			if (!TestNotNull(TEXT("harness: target"), Target)) { return; }
			Advance(2);

			FVector Point = FVector::ZeroVector;
			if (!TestTrue(TEXT("an aimed target gives an impact point"), Player->Interaction->GetAttackImpactPoint(Point))) { return; }
			// The target box spans X in [70, 130]: the trace meets it on its near face (the exact value depends on the trace shape).
			TestTrue(*FString::Printf(TEXT("the point is ahead of the eye and not beyond the target centre (X = %.1f)"), Point.X), Point.X > 1.0 && Point.X <= 100.0);
			TestTrue(*FString::Printf(TEXT("the point is on the line of sight (Y = %.1f, Z = %.1f)"), Point.Y, Point.Z), FMath::Abs(Point.Y) < 40.0 && FMath::Abs(Point.Z) < 40.0);

			Target->Destroy();
			Advance(2);
			FVector Gone = FVector(123.0, 456.0, 789.0);
			TestFalse(TEXT("the target is gone: the old hit is not returned"), Player->Interaction->GetAttackImpactPoint(Gone));
		});
	});
}

// ----------------------------------------------------------------------------------------------------------------------------------
// SpellDebug::DrawMarker and its CVar
// ----------------------------------------------------------------------------------------------------------------------------------

namespace SpellEffectSpecPrivate
{
	// The spec does not fix the type of the colour parameter (FColor or FLinearColor): this converts to whichever DrawMarker takes.
	struct FAnyColor
	{
		operator FColor() const { return FColor::Red; }
		operator FLinearColor() const { return FLinearColor::Red; }
	};
}

BEGIN_DEFINE_SPEC(FSpellDebugMarkerSpec, "SpookySpores.StatusEffects.DebugMarker",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

	TUniquePtr<FTestWorldWrapper> Wrapper;
	UWorld* World = nullptr;
	IConsoleVariable* Variable = nullptr;
	int32 SavedValue = 1;

END_DEFINE_SPEC(FSpellDebugMarkerSpec)

void FSpellDebugMarkerSpec::Define()
{
	BeforeEach([this]()
	{
		Wrapper = MakeUnique<FTestWorldWrapper>();
		World = (Wrapper->CreateTestWorld(EWorldType::Game) && Wrapper->BeginPlayInTestWorld()) ? Wrapper->GetTestWorld() : nullptr;
		Variable = IConsoleManager::Get().FindConsoleVariable(TEXT("Spooky.SpellDebug"));
		SavedValue = (Variable != nullptr) ? Variable->GetInt() : 1;
	});

	AfterEach([this]()
	{
		if (Variable != nullptr)
		{
			Variable->Set(*FString::FromInt(SavedValue), ECVF_SetByCode); // restore: the CVar is global to the process
		}
		Variable = nullptr;
		Wrapper.Reset();
		World = nullptr;
	});

	// Criterion 10: the CVar gates the marker and DrawMarker answers whether it drew.
	// Mutation (critical): the CVar is not read (always true or always false) -> one of the two lines turns red; the CVar is not registered
	//           under this name or defaults to 0 -> the NotNull or the "default is 1" line turns red.
	It("Criterion 10: DrawMarker answers true when Spooky.SpellDebug is 1 and false when it is 0", [this]()
	{
		if (World == nullptr) { AddError(TEXT("Test world unavailable: harness problem, the assertions of this test did not run.")); return; }
		if (!TestNotNull(TEXT("the console variable Spooky.SpellDebug exists"), Variable)) { return; }
		TestEqual(TEXT("its default value is 1 (the marker is on by default)"), SavedValue, 1);

		Variable->Set(TEXT("1"), ECVF_SetByCode);
		TestTrue(TEXT("CVar 1: the marker is drawn"), SpellDebug::DrawMarker(World, FVector(100.0, 0.0, 0.0), 15.0f, SpellEffectSpecPrivate::FAnyColor(), 1.0f));

		Variable->Set(TEXT("0"), ECVF_SetByCode);
		TestFalse(TEXT("CVar 0: nothing is drawn"), SpellDebug::DrawMarker(World, FVector(100.0, 0.0, 0.0), 15.0f, SpellEffectSpecPrivate::FAnyColor(), 1.0f));

		Variable->Set(TEXT("1"), ECVF_SetByCode);
		TestTrue(TEXT("CVar back to 1: drawn again (the value is read at each call)"), SpellDebug::DrawMarker(World, FVector::ZeroVector, 15.0f, SpellEffectSpecPrivate::FAnyColor(), 1.0f));
	});
}

// ----------------------------------------------------------------------------------------------------------------------------------
// Data assets of the two spells (placeholders of the spec, balance at item 18)
// ----------------------------------------------------------------------------------------------------------------------------------

namespace SpellEffectSpecPrivate
{
	// The spell component of a Blueprint class as the editor configured it: the component of the class default object when the C++ class
	// creates it, else the template of the Blueprint's construction script (Blueprint-added components are not on the default object).
	inline const USpellCastingComponent* FindSpellComponentTemplate(const UClass* Class)
	{
		if (Class == nullptr)
		{
			return nullptr;
		}
		if (const AActor* DefaultActor = Class->GetDefaultObject<AActor>())
		{
			if (const USpellCastingComponent* Native = DefaultActor->FindComponentByClass<USpellCastingComponent>())
			{
				return Native;
			}
		}
		for (const UClass* Current = Class; Current != nullptr; Current = Current->GetSuperClass())
		{
			const UBlueprintGeneratedClass* Generated = Cast<UBlueprintGeneratedClass>(Current);
			if (Generated == nullptr || Generated->SimpleConstructionScript == nullptr)
			{
				continue;
			}
			for (const USCS_Node* Node : Generated->SimpleConstructionScript->GetAllNodes())
			{
				if (const USpellCastingComponent* Template = (Node != nullptr) ? Cast<USpellCastingComponent>(Node->ComponentTemplate) : nullptr)
				{
					return Template;
				}
			}
		}
		return nullptr;
	}
}

BEGIN_DEFINE_SPEC(FSpellEffectAssetsSpec, "SpookySpores.StatusEffects.Assets",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
END_DEFINE_SPEC(FSpellEffectAssetsSpec)

void FSpellEffectAssetsSpec::Define()
{
	// Criterion 10: the four assets load with the values of the spec. These tests are RED until the assets exist (created at the
	// integration step): a missing asset is a failure, not a skip.
	// Mutation: a wrong value in an asset (mana, duration, flag, cancellation, link between a spell and its effect) -> the line turns red.
	It("Criterion 10: DA_Effect_Freeze and DA_Effect_Burn load with the values of the spec", [this]()
	{
		const UStatusEffectDefinition* Freeze = LoadObject<UStatusEffectDefinition>(nullptr, TEXT("/Game/Spooky_Spores/Core/Spells/DA_Effect_Freeze.DA_Effect_Freeze"));
		const UStatusEffectDefinition* Burn = LoadObject<UStatusEffectDefinition>(nullptr, TEXT("/Game/Spooky_Spores/Core/Spells/DA_Effect_Burn.DA_Effect_Burn"));
		if (!TestNotNull(TEXT("DA_Effect_Freeze loads"), Freeze) || !TestNotNull(TEXT("DA_Effect_Burn loads"), Burn)) { return; }

		TestEqual(TEXT("freeze: Duration 3"), Freeze->Duration, 3.0f, 0.001f);
		TestTrue(TEXT("freeze: blocks movement"), Freeze->bBlocksMovement);
		TestTrue(TEXT("freeze: blocks attacks"), Freeze->bBlocksAttacks);
		TestEqual(TEXT("freeze: does no damage"), Freeze->TickDamage, 0.0f, 0.001f);
		TestEqual(TEXT("freeze cancels nothing (it must not extinguish the fire)"), Freeze->CancelsEffects.Num(), 0);

		TestEqual(TEXT("burn: Duration 5"), Burn->Duration, 5.0f, 0.001f);
		TestEqual(TEXT("burn: TickInterval 1"), Burn->TickInterval, 1.0f, 0.001f);
		TestEqual(TEXT("burn: TickDamage 10"), Burn->TickDamage, 10.0f, 0.001f);
		TestFalse(TEXT("burn: blocks no movement"), Burn->bBlocksMovement);
		TestFalse(TEXT("burn: blocks no attack"), Burn->bBlocksAttacks);
		if (TestEqual(TEXT("burn cancels exactly one effect"), Burn->CancelsEffects.Num(), 1))
		{
			TestTrue(TEXT("and it is the freeze"), Burn->CancelsEffects[0] == Freeze);
		}
	});

	It("Criterion 10: DA_Spell_Freeze and DA_Spell_Fire load with their cost and their effect", [this]()
	{
		const USpellDefinition* FreezeSpell = LoadObject<USpellDefinition>(nullptr, TEXT("/Game/Spooky_Spores/Core/Spells/DA_Spell_Freeze.DA_Spell_Freeze"));
		const USpellDefinition* FireSpell = LoadObject<USpellDefinition>(nullptr, TEXT("/Game/Spooky_Spores/Core/Spells/DA_Spell_Fire.DA_Spell_Fire"));
		const UStatusEffectDefinition* Freeze = LoadObject<UStatusEffectDefinition>(nullptr, TEXT("/Game/Spooky_Spores/Core/Spells/DA_Effect_Freeze.DA_Effect_Freeze"));
		const UStatusEffectDefinition* Burn = LoadObject<UStatusEffectDefinition>(nullptr, TEXT("/Game/Spooky_Spores/Core/Spells/DA_Effect_Burn.DA_Effect_Burn"));
		if (!TestNotNull(TEXT("DA_Spell_Freeze loads"), FreezeSpell) || !TestNotNull(TEXT("DA_Spell_Fire loads"), FireSpell)
			|| !TestNotNull(TEXT("harness: the effect assets load"), Freeze) || !TestNotNull(TEXT("harness: the effect assets load too"), Burn)) { return; }

		TestEqual(TEXT("freeze spell: 30 mana"), FreezeSpell->ManaCost, 30.0f, 0.001f);
		TestEqual(TEXT("freeze spell: no direct damage"), FreezeSpell->Damage, 0.0f, 0.001f);
		TestTrue(TEXT("freeze spell: carries DA_Effect_Freeze"), FreezeSpell->Effect == Freeze);

		TestEqual(TEXT("fire spell: 25 mana"), FireSpell->ManaCost, 25.0f, 0.001f);
		TestEqual(TEXT("fire spell: no direct damage"), FireSpell->Damage, 0.0f, 0.001f);
		TestTrue(TEXT("fire spell: carries DA_Effect_Burn"), FireSpell->Effect == Burn);
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// Item 12 (docs/specs/item-12-spell-light.md): the assets created at the integration step. RED until the editor integration is done:
	// a missing asset is a failure, not a skip.
	// Mutation: a wrong value in an asset (mana, radius, miss chance, duration, colour, flag, link spell -> effect) -> the line turns red.
	It("Item 12: DA_Effect_Blind and DA_Spell_Light load with the values of the spec", [this]()
	{
		const UStatusEffectDefinition* Blind = LoadObject<UStatusEffectDefinition>(nullptr, TEXT("/Game/Spooky_Spores/Core/Spells/DA_Effect_Blind.DA_Effect_Blind"));
		const USpellDefinition* Light = LoadObject<USpellDefinition>(nullptr, TEXT("/Game/Spooky_Spores/Core/Spells/DA_Spell_Light.DA_Spell_Light"));
		if (!TestNotNull(TEXT("DA_Effect_Blind loads"), Blind) || !TestNotNull(TEXT("DA_Spell_Light loads"), Light)) { return; }

		TestEqual(TEXT("blind: Duration 5"), Blind->Duration, 5.0f, 0.001f);
		TestEqual(TEXT("blind: MissChance 0.5"), Blind->MissChance, 0.5f, 0.001f);
		TestFalse(TEXT("blind: blocks no movement"), Blind->bBlocksMovement);
		TestFalse(TEXT("blind: blocks no attack"), Blind->bBlocksAttacks);
		TestEqual(TEXT("blind: does no damage"), Blind->TickDamage, 0.0f, 0.001f);
		TestEqual(TEXT("blind: cancels nothing"), Blind->CancelsEffects.Num(), 0);
		TestTrue(TEXT("blind: tints its owner"), Blind->bTintsOwner);
		TestTrue(TEXT("blind: the tint is the yellow of the spec (1, 0.85, 0.2)"), Blind->TintColor.Equals(FLinearColor(1.0f, 0.85f, 0.2f), 0.01f));

		TestEqual(TEXT("light spell: 20 mana"), Light->ManaCost, 20.0f, 0.001f);
		TestEqual(TEXT("light spell: no direct damage"), Light->Damage, 0.0f, 0.001f);
		TestEqual(TEXT("light spell: AreaRadius 600"), Light->AreaRadius, 600.0f, 0.001f);
		TestTrue(TEXT("light spell: carries DA_Effect_Blind"), Light->Effect == Blind);
		TestTrue(TEXT("light spell: the debug marker is yellow"), Light->DebugColor.R >= 0.8f && Light->DebugColor.G >= 0.8f && Light->DebugColor.B <= 0.4f);
	});

	It("Item 12: DA_Effect_Freeze and DA_Effect_Burn tint their owner in blue and red", [this]()
	{
		const UStatusEffectDefinition* Freeze = LoadObject<UStatusEffectDefinition>(nullptr, TEXT("/Game/Spooky_Spores/Core/Spells/DA_Effect_Freeze.DA_Effect_Freeze"));
		const UStatusEffectDefinition* Burn = LoadObject<UStatusEffectDefinition>(nullptr, TEXT("/Game/Spooky_Spores/Core/Spells/DA_Effect_Burn.DA_Effect_Burn"));
		if (!TestNotNull(TEXT("DA_Effect_Freeze loads"), Freeze) || !TestNotNull(TEXT("DA_Effect_Burn loads"), Burn)) { return; }

		TestTrue(TEXT("freeze: tints its owner"), Freeze->bTintsOwner);
		TestTrue(TEXT("freeze: blue (0.2, 0.5, 1)"), Freeze->TintColor.Equals(FLinearColor(0.2f, 0.5f, 1.0f), 0.01f));
		TestEqual(TEXT("freeze: no miss chance"), Freeze->MissChance, 0.0f, 0.001f);
		TestTrue(TEXT("burn: tints its owner"), Burn->bTintsOwner);
		TestTrue(TEXT("burn: red (1, 0.15, 0.1)"), Burn->TintColor.Equals(FLinearColor(1.0f, 0.15f, 0.1f), 0.01f));
		TestEqual(TEXT("burn: no miss chance"), Burn->MissChance, 0.0f, 0.001f);
	});

	// The fourth slot of the player Blueprint holds the light spell (the wheel reads SpellSlots by index).
	// Mutation: SpellSlots[3] left empty or holding another spell, or the spell put on another index -> the line turns red.
	It("Item 12: the fourth spell slot of BP_FirstPersonCharacter is DA_Spell_Light", [this]()
	{
		const USpellDefinition* Light = LoadObject<USpellDefinition>(nullptr, TEXT("/Game/Spooky_Spores/Core/Spells/DA_Spell_Light.DA_Spell_Light"));
		const UClass* CharacterClass = LoadClass<AActor>(nullptr, TEXT("/Game/Spooky_Spores/Core/Character/BP_FirstPersonCharacter.BP_FirstPersonCharacter_C"));
		if (!TestNotNull(TEXT("DA_Spell_Light loads"), Light) || !TestNotNull(TEXT("BP_FirstPersonCharacter loads"), CharacterClass)) { return; }
		const USpellCastingComponent* Spell = SpellEffectSpecPrivate::FindSpellComponentTemplate(CharacterClass);
		if (!TestNotNull(TEXT("the Blueprint has a spell component"), Spell)) { return; }

		if (TestTrue(TEXT("SpellSlots has four entries"), Spell->SpellSlots.Num() >= 4))
		{
			TestTrue(TEXT("SpellSlots[3] is DA_Spell_Light"), Spell->SpellSlots[3] == Light);
		}
	});

	// The tint material of the soldier: set on the Blueprint, translucent, with the parameter the component writes. A missing parameter or an
	// opaque blend gives no error: the soldier would be white or fully covered.
	// Mutation: TintMaterial left empty on the soldier Blueprint -> the first line turns red; the material is opaque -> the blend line turns red;
	//           the vector parameter is named otherwise than TintColor -> the parameter line turns red (the colour would never reach the material).
	// (The instance placed in the level may carry its own value of TintMaterial: this checks the class, verify the placed soldier in PIE.)
	It("Item 12: BP_EnemySoldier has a translucent unlit tint material with a TintColor parameter", [this]()
	{
		const UClass* SoldierClass = LoadClass<AEnemySoldier>(nullptr, TEXT("/Game/Spooky_Spores/Placeables/Enemies/BP_EnemySoldier.BP_EnemySoldier_C"));
		if (!TestNotNull(TEXT("BP_EnemySoldier loads"), SoldierClass)) { return; }
		const AEnemySoldier* Soldier = SoldierClass->GetDefaultObject<AEnemySoldier>();
		const UStatusEffectComponent* Status = (Soldier != nullptr) ? Soldier->FindComponentByClass<UStatusEffectComponent>() : nullptr;
		if (!TestNotNull(TEXT("the soldier default object has a status effect component"), Status)) { return; }
		const UMaterialInterface* Tint = Status->TintMaterial;
		if (!TestNotNull(TEXT("TintMaterial is set on the soldier"), Tint)) { return; }

		TestEqual(TEXT("the tint material is translucent"), static_cast<int32>(Tint->GetBlendMode()), static_cast<int32>(BLEND_Translucent));
		TestTrue(TEXT("the tint material is unlit"), Tint->GetShadingModels().IsUnlit());
		const UMaterial* Base = Tint->GetMaterial();
		if (TestNotNull(TEXT("the tint material has a base material"), Base))
		{
			TestTrue(TEXT("it is usable with skeletal meshes"), Base->GetUsageByFlag(MATUSAGE_SkeletalMesh));
		}

		TArray<FMaterialParameterInfo> Parameters;
		TArray<FGuid> Ids;
		Tint->GetAllVectorParameterInfo(Parameters, Ids);
		bool bHasTintColor = false;
		for (const FMaterialParameterInfo& Parameter : Parameters)
		{
			bHasTintColor |= (Parameter.Name == FName(TEXT("TintColor")));
		}
		TestTrue(TEXT("it exposes the vector parameter TintColor"), bHasTintColor);
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
