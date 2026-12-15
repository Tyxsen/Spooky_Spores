// Automation Specs for the area spell of item 12 (docs/specs/item-12-spell-light.md, removed at merge): USpellDefinition::AreaRadius > 0,
// resolved by USpellCastingComponent at the hit delay on the living soldiers of UEnemyRegistrySubsystem.
// Written from the spec only ("Comportement", "Criteres d'acceptation", "Cas limites", "API exposee"), never from the implementation.
//
// Worlds: ItemUseTest::FWorldFixture and ATestItemUseManaCharacter (Tests/ItemUseTestHelpers.h) like SpellEffectSpec.cpp. The targets are
// ATestPassiveEnemySoldier (real AEnemySoldier: registered in the registry, real health and status components, nothing acts), plus a
// servant and a destructible as "not enemies". All of them are placed OFF the line of sight of the caster (the eye looks along +X), so a
// resolution that needed an aimed target would find nothing. Time advances by steps of 0.05 s.
//
// Assumptions that the spec does not state (also listed in the report):
//   - the mana is spent at the click (like the single-target spells of SpellEffectSpec.cpp);
//   - a soldier at distance exactly AreaRadius is hit: the points used (360, 480, 0) and (0, 0, 601) are exact in float and double;
//   - the debug marker (SpellDebug::DrawMarker at the caster, radius AreaRadius) has no observable side effect: not tested.

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/StatusEffectTestHelpers.h"
#include "Tests/ItemUseTestHelpers.h"
#include "Tests/ServantCombatTestHelpers.h"
#include "Tests/EnemyTestHelpers.h"
#include "Tests/SpellAreaTestHelpers.h"
#include "Enemies/EnemyRegistrySubsystem.h"
#include "Enemies/EnemySoldier.h"
#include "Health/HealthComponent.h"
#include "Interaction/InteractionComponent.h"
#include "Spells/ManaComponent.h"
#include "Spells/SpellCastingComponent.h"
#include "Spells/SpellDefinition.h"
#include "StatusEffects/StatusEffectComponent.h"
#include "StatusEffects/StatusEffectDefinition.h"
#include "Engine/World.h"
#include "UObject/StrongObjectPtr.h"
#include "Tests/AutomationCommon.h"

BEGIN_DEFINE_SPEC(FSpellAreaSpec, "SpookySpores.Spells.Area",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

	ItemUseTest::FWorldFixture Fx;
	ATestItemUseManaCharacter* Player = nullptr;
	TArray<TStrongObjectPtr<UObject>> Keep;

	bool SpawnPlayer();
	UStatusEffectDefinition* MakeEffect();
	USpellDefinition* MakeSpell(float Cost, float Damage, float Radius, UStatusEffectDefinition* Effect);
	void SetSlots(const TArray<USpellDefinition*>& Slots);
	// Offset from the caster. Names are unique per test (a name given twice fails the spawn).
	ATestPassiveEnemySoldier* SpawnSoldier(const TCHAR* Name, const FVector& Offset);
	ATestStatusAttackTarget* SpawnStatusTarget(const FVector& Offset);
	void TickFor(float Seconds);
	bool TickUntil(TFunctionRef<bool()> Condition, float MaxSeconds);
	// Long enough for the swing in progress (hit delay 0.2 s and cooldown 0.5 s) to be over.
	void WaitOutSwing();
	static UStatusEffectComponent* StatusOf(const AActor* Actor);
	static float HealthOf(const AActor* Actor);

END_DEFINE_SPEC(FSpellAreaSpec)

bool FSpellAreaSpec::SpawnPlayer()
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

UStatusEffectDefinition* FSpellAreaSpec::MakeEffect()
{
	// Long enough never to expire during a test, no tick, blocks nothing.
	return StatusEffectTest::MakeDefinition(Keep, 30.0f, 0.0f, 0.0f, false, false);
}

USpellDefinition* FSpellAreaSpec::MakeSpell(float Cost, float Damage, float Radius, UStatusEffectDefinition* Effect)
{
	USpellDefinition* Spell = NewObject<USpellDefinition>(GetTransientPackage());
	Spell->ManaCost = Cost;
	Spell->Damage = Damage;
	Spell->AreaRadius = Radius;
	Spell->Effect = Effect;
	Keep.Add(TStrongObjectPtr<UObject>(Spell));
	return Spell;
}

void FSpellAreaSpec::SetSlots(const TArray<USpellDefinition*>& Slots)
{
	Player->Spell->SpellSlots.Reset();
	for (USpellDefinition* Entry : Slots)
	{
		Player->Spell->SpellSlots.Add(Entry);
	}
}

ATestPassiveEnemySoldier* FSpellAreaSpec::SpawnSoldier(const TCHAR* Name, const FVector& Offset)
{
	ATestPassiveEnemySoldier* Soldier = ServantCombatTest::SpawnEnemy(Fx.Base.World, Name, Player->GetActorLocation() + Offset);
	TestNotNull(*FString::Printf(TEXT("harness: soldier %s spawned"), Name), Soldier);
	return Soldier;
}

ATestStatusAttackTarget* FSpellAreaSpec::SpawnStatusTarget(const FVector& Offset)
{
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ATestStatusAttackTarget* Target = Fx.Base.World->SpawnActor<ATestStatusAttackTarget>(ATestStatusAttackTarget::StaticClass(),
		FTransform(Player->GetActorLocation() + Offset), Params);
	TestNotNull(TEXT("harness: status target spawned"), Target);
	return Target;
}

void FSpellAreaSpec::TickFor(float Seconds)
{
	StatusEffectTest::TickFor(*Fx.Base.Wrapper, Seconds);
}

bool FSpellAreaSpec::TickUntil(TFunctionRef<bool()> Condition, float MaxSeconds)
{
	return StatusEffectTest::TickUntil(*Fx.Base.Wrapper, Condition, MaxSeconds);
}

void FSpellAreaSpec::WaitOutSwing()
{
	TickFor(1.0f);
}

UStatusEffectComponent* FSpellAreaSpec::StatusOf(const AActor* Actor)
{
	return (Actor != nullptr) ? Actor->FindComponentByClass<UStatusEffectComponent>() : nullptr;
}

float FSpellAreaSpec::HealthOf(const AActor* Actor)
{
	const UHealthComponent* Health = (Actor != nullptr) ? Actor->FindComponentByClass<UHealthComponent>() : nullptr;
	return (Health != nullptr) ? Health->GetHealthPercent() : -1.0f;
}

void FSpellAreaSpec::Define()
{
	BeforeEach([this]()
	{
		Player = nullptr;
		Keep.Reset();
		Fx.Begin(*this, 4, 10);
	});

	AfterEach([this]()
	{
		Player = nullptr;
		Fx.End(*this);
		Keep.Reset();
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// Criterion 4, radius: the effect lands on every living soldier at distance <= AreaRadius, exactly at the radius included, and on no
	// one beyond. None of the soldiers is on the line of sight: the resolution needs no aimed target (criterion 5).
	// Mutation (critical): the test is "<" instead of "<=" -> the soldier at exactly 600 turns red; the distance is 2D (Z ignored) -> the
	//           soldier at (0, 0, 601), 0 u away in the plane, gets the effect: red; the capsule radius or a margin is added to the
	//           reach (surface distance) -> the soldier 1 u beyond gets the effect: red; the area branch needs an aimed target -> the near
	//           soldiers get nothing: red; the radius is ignored (everyone is hit) -> the far soldiers get the effect: red.
	It("Criterion 4: the effect lands on the soldiers within the radius exactly at the radius included and on none beyond", [this]()
	{
		if (!SpawnPlayer()) { return; }
		UStatusEffectDefinition* Effect = MakeEffect();
		SetSlots({ MakeSpell(20.0f, 0.0f, 600.0f, Effect) });
		TestTrue(TEXT("harness: SelectSlot(0)"), Player->Spell->SelectSlot(0));
		Player->Spell->SetSelectionActive(true);
		ATestPassiveEnemySoldier* Near = SpawnSoldier(TEXT("AreaNear"), FVector(0.0, 150.0, 0.0));
		ATestPassiveEnemySoldier* AtRadius = SpawnSoldier(TEXT("AreaAtRadius"), FVector(360.0, 480.0, 0.0)); // 3-4-5: exactly 600
		ATestPassiveEnemySoldier* JustBeyond = SpawnSoldier(TEXT("AreaJustBeyond"), FVector(0.0, 0.0, 601.0));
		ATestPassiveEnemySoldier* Far = SpawnSoldier(TEXT("AreaFar"), FVector(0.0, 5000.0, 0.0));
		if (!TestTrue(TEXT("harness: soldiers and their status components"), StatusOf(Near) && StatusOf(AtRadius) && StatusOf(JustBeyond) && StatusOf(Far))) { return; }
		TestEqual(TEXT("harness: the four soldiers are registered"), Fx.Base.World->GetSubsystem<UEnemyRegistrySubsystem>()->GetLivingEnemies().Num(), 4);
		TestTrue(TEXT("harness: the caster is where the offsets were measured from"), FMath::IsNearlyEqual(Near->GetDistanceTo(Player) , 150.0f, 0.01f));
		Fx.Base.Wrapper->TickTestWorld(0.001f);

		TestTrue(TEXT("the swing starts"), Player->Spell->TryCastSpell());
		TestEqual(TEXT("the area spell costs 20"), Player->Mana->GetMana(), 80.0f, 0.001f);
		TestTrue(TEXT("a soldier in the radius gets the effect at the hit"), TickUntil([Near, Effect]() { return StatusOf(Near)->HasEffect(Effect); }, 2.0f));
		WaitOutSwing();

		TestTrue(TEXT("the soldier exactly at the radius is hit"), StatusOf(AtRadius)->HasEffect(Effect));
		TestFalse(TEXT("the soldier 1 u beyond the radius is not hit"), StatusOf(JustBeyond)->HasEffect(Effect));
		TestFalse(TEXT("the far soldier is not hit"), StatusOf(Far)->HasEffect(Effect));
		TestEqual(TEXT("the spell has no damage: the near soldier keeps its health"), HealthOf(Near), 1.0f, 0.001f);
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// Criterion 4, exclusions: no dead soldier, no servant, no destructible. A living soldier is the positive control: it takes the damage
	// and the effect (damage first, then effect, the same path as the single-target spells).
	// Mutation (critical): the area is resolved over every actor with a health or a status component instead of the registry -> the
	//           servant and the destructible are damaged or affected: red; the dead soldier is not filtered (the registry may still list it) ->
	//           it gets the effect: red; Damage > 0 is not applied to the soldier -> the health line turns red; the damage is applied
	//           to everything in the radius -> the servant or the destructible health lines turn red.
	It("Criterion 4: damage and effect hit a living soldier but never a dead soldier a servant or a destructible", [this]()
	{
		if (!SpawnPlayer()) { return; }
		UStatusEffectDefinition* Effect = MakeEffect();
		SetSlots({ MakeSpell(20.0f, 15.0f, 600.0f, Effect) });
		TestTrue(TEXT("harness: SelectSlot(0)"), Player->Spell->SelectSlot(0));
		Player->Spell->SetSelectionActive(true);

		ATestPassiveEnemySoldier* Alive = SpawnSoldier(TEXT("AreaAlive"), FVector(0.0, 150.0, 0.0));
		ATestPassiveEnemySoldier* Dead = SpawnSoldier(TEXT("AreaDead"), FVector(0.0, -150.0, 0.0));
		ATestCombatServant* Servant = ServantCombatTest::SpawnServant(Fx.Base.World, TEXT("AreaServant"), Player->GetActorLocation() + FVector(0.0, 200.0, 100.0));
		ATestStatusAttackTarget* Destructible = SpawnStatusTarget(FVector(0.0, -200.0, 100.0));
		if (!TestTrue(TEXT("harness: actors spawned"), Alive != nullptr && Dead != nullptr && Servant != nullptr && Destructible != nullptr)) { return; }
		// A servant has no status component of its own: give it one, so that a wrongly targeted effect would be observable.
		UStatusEffectComponent* ServantStatus = NewObject<UStatusEffectComponent>(Servant);
		ServantStatus->RegisterComponent();
		if (!TestTrue(TEXT("harness: the dead soldier lingers dead"), ServantCombatTest::MakeDeathLinger(Dead))) { return; }
		EnemyTest::KillActor(Dead);
		TestTrue(TEXT("harness: it is dead"), Dead->IsDead());
		TestTrue(TEXT("harness: the servant has a health component"), ServantCombatTest::HealthOf(Servant) != nullptr);
		Fx.Base.Wrapper->TickTestWorld(0.001f);

		TestTrue(TEXT("the swing starts"), Player->Spell->TryCastSpell());
		TestTrue(TEXT("the living soldier gets the effect"), TickUntil([Alive, Effect]() { return StatusOf(Alive)->HasEffect(Effect); }, 2.0f));
		WaitOutSwing();

		TestEqual(TEXT("the living soldier took the 15 of the spell"), HealthOf(Alive), 0.85f, 0.001f);
		TestFalse(TEXT("the dead soldier gets no effect"), StatusOf(Dead)->HasEffect(Effect));
		TestFalse(TEXT("the servant gets no effect"), ServantStatus->HasEffect(Effect));
		TestEqual(TEXT("the servant took no damage"), HealthOf(Servant), 1.0f, 0.001f);
		TestFalse(TEXT("the destructible gets no effect"), Destructible->Status->HasEffect(Effect));
		TestEqual(TEXT("the destructible took no damage"), HealthOf(Destructible), 1.0f, 0.001f);
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// Criterion 5, nobody in the radius: the spell resolves without error and the mana is spent.
	// Mutation: the area branch comes after an aim test that refunds or skips the cost -> the mana line after the swing turns red (it
	//           regenerates about 5 per second: a refunded cost brings it back to 100); the resolution on an empty radius is reported as
	//           an Error (an unexpected Error fails the test).
	It("Criterion 5: an area spell with nobody in the radius resolves silently and keeps its mana cost", [this]()
	{
		if (!SpawnPlayer()) { return; }
		UStatusEffectDefinition* Effect = MakeEffect();
		SetSlots({ MakeSpell(20.0f, 0.0f, 600.0f, Effect) });
		TestTrue(TEXT("harness: SelectSlot(0)"), Player->Spell->SelectSlot(0));
		Player->Spell->SetSelectionActive(true);
		ATestPassiveEnemySoldier* Beyond = SpawnSoldier(TEXT("AreaBeyond"), FVector(0.0, 0.0, 601.0));
		if (Beyond == nullptr) { return; }
		Fx.Base.Wrapper->TickTestWorld(0.001f);

		TestTrue(TEXT("the swing starts with nothing aimed and nobody in the radius"), Player->Spell->TryCastSpell());
		TestEqual(TEXT("the mana was spent at the click"), Player->Mana->GetMana(), 80.0f, 0.001f);
		WaitOutSwing();
		TestFalse(TEXT("the soldier beyond the radius is untouched"), StatusOf(Beyond)->HasEffect(Effect));
		TestTrue(*FString::Printf(TEXT("the mana is not refunded (%.1f)"), Player->Mana->GetMana()), Player->Mana->GetMana() >= 79.99f && Player->Mana->GetMana() <= 90.0f);
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// Criterion 5, AreaRadius 0: single target as before. The aimed target takes the effect, a soldier close to the caster does not.
	// Mutation (critical): the area branch is taken for AreaRadius 0 (test ">= 0" or a missing test) -> the close soldier gets the effect
	//           and the aimed target does not: both lines turn red.
	It("Criterion 5: a spell with AreaRadius 0 keeps hitting the aimed target only", [this]()
	{
		if (!SpawnPlayer()) { return; }
		UStatusEffectDefinition* Effect = MakeEffect();
		SetSlots({ MakeSpell(20.0f, 0.0f, 0.0f, Effect) });
		TestTrue(TEXT("harness: SelectSlot(0)"), Player->Spell->SelectSlot(0));
		Player->Spell->SetSelectionActive(true);
		ATestStatusAttackTarget* Aimed = SpawnStatusTarget(FVector(100.0, 0.0, 0.0));
		ATestPassiveEnemySoldier* Close = SpawnSoldier(TEXT("AreaClose"), FVector(0.0, 150.0, 0.0));
		if (!TestTrue(TEXT("harness: actors spawned"), Aimed != nullptr && Close != nullptr && StatusOf(Close) != nullptr)) { return; }
		Fx.Base.Wrapper->TickTestWorld(0.001f);

		TestTrue(TEXT("the swing starts"), Player->Spell->TryCastSpell());
		TestTrue(TEXT("the aimed target gets the effect"), TickUntil([Aimed, Effect]() { return Aimed->Status->HasEffect(Effect); }, 2.0f));
		WaitOutSwing();
		TestFalse(TEXT("the soldier close to the caster but not aimed does not"), StatusOf(Close)->HasEffect(Effect));
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// Edge "Rayon fige au lancer": the spell selected during the hit delay does not change what the blow does.
	// Mutation (critical): ResolveHit reads AreaRadius (or the effect) of the CURRENT selection instead of the values frozen at the click ->
	//           the second spell has radius 0: the blow becomes a single-target one that finds nobody aimed and the soldier gets nothing:
	//           the first line turns red; the effect of the second spell is applied -> the second line turns red.
	It("Edge: changing the selected spell during the hit delay does not change the radius or the effect of the blow", [this]()
	{
		if (!SpawnPlayer()) { return; }
		UStatusEffectDefinition* AreaEffect = MakeEffect();
		UStatusEffectDefinition* SingleEffect = MakeEffect();
		SetSlots({ MakeSpell(20.0f, 0.0f, 600.0f, AreaEffect), MakeSpell(20.0f, 0.0f, 0.0f, SingleEffect) });
		TestTrue(TEXT("harness: SelectSlot(0)"), Player->Spell->SelectSlot(0));
		Player->Spell->SetSelectionActive(true);
		ATestPassiveEnemySoldier* Soldier = SpawnSoldier(TEXT("AreaFrozen"), FVector(0.0, 300.0, 0.0));
		if (Soldier == nullptr) { return; }
		Fx.Base.Wrapper->TickTestWorld(0.001f);

		TestTrue(TEXT("the swing starts with the area spell"), Player->Spell->TryCastSpell());
		TestTrue(TEXT("the selection changes during the swing"), Player->Spell->SelectSlot(1));
		TickUntil([Soldier, AreaEffect]() { return StatusOf(Soldier)->HasEffect(AreaEffect); }, 2.0f);
		WaitOutSwing();
		TestTrue(TEXT("the soldier got the effect of the area spell cast at the click"), StatusOf(Soldier)->HasEffect(AreaEffect));
		TestFalse(TEXT("and not the effect of the newly selected spell"), StatusOf(Soldier)->HasEffect(SingleEffect));
		TestEqual(TEXT("only the 20 mana of the first spell were spent"), Player->Mana->GetMana(), 80.0f, 6.5f);
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// Risk of the frozen state: a free basic attack after an area cast must stay single target (the radius is frozen at each launch).
	// Mutation (critical): the radius frozen by the area cast is not reset when the next swing is the basic attack (fallback without mana)
	//           -> the basic attack of 10 hits every soldier in 600 u: the soldier next to the caster loses health: red.
	It("Edge: the basic attack that follows an area cast hits the aimed target only", [this]()
	{
		if (!SpawnPlayer()) { return; }
		UStatusEffectDefinition* Effect = MakeEffect();
		SetSlots({ MakeSpell(20.0f, 0.0f, 600.0f, Effect) });
		TestTrue(TEXT("harness: SelectSlot(0)"), Player->Spell->SelectSlot(0));
		Player->Spell->SetSelectionActive(true);
		ATestStatusAttackTarget* Aimed = SpawnStatusTarget(FVector(100.0, 0.0, 0.0));
		ATestPassiveEnemySoldier* Close = SpawnSoldier(TEXT("AreaBystander"), FVector(0.0, 150.0, 0.0));
		if (!TestTrue(TEXT("harness: actors spawned"), Aimed != nullptr && Close != nullptr && StatusOf(Close) != nullptr)) { return; }
		Fx.Base.Wrapper->TickTestWorld(0.001f);

		TestTrue(TEXT("harness: the area cast starts"), Player->Spell->TryCastSpell());
		TestTrue(TEXT("harness: the soldier is affected by it"), TickUntil([Close, Effect]() { return StatusOf(Close)->HasEffect(Effect); }, 2.0f));
		WaitOutSwing();
		StatusOf(Close)->RemoveEffect(Effect);

		// Too little mana for the spell (20): the next click is the free basic attack.
		TestTrue(TEXT("harness: mana brought down to 10"), Player->Mana->TrySpendMana(Player->Mana->GetMana() - 10.0f));
		const float AimedBefore = HealthOf(Aimed);
		TestTrue(TEXT("the swing starts with the basic attack"), Player->Spell->TryCastSpell());
		WaitOutSwing();
		TestTrue(TEXT("harness: the basic blow landed on the aimed target"), HealthOf(Aimed) < AimedBefore);
		TestEqual(TEXT("the soldier next to the caster took no damage from the basic attack"), HealthOf(Close), 1.0f, 0.001f);
		TestFalse(TEXT("and got no effect"), StatusOf(Close)->HasEffect(Effect));
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// Edge "Soldat tue par Damage en cours de boucle": a lethal area damage destroys the soldiers one after the other; the loop goes on
	// over the copy of the list, ignores the destroyed ones and reaches the next one.
	// Guarantees: both soldiers in the radius die and are destroyed, the one beyond survives, and nothing crashes or logs an Error.
	// Limits: a soldier killed by ApplyDamage stays valid until the next tick, so a loop that stops at the first destroyed soldier
	//           would still reach the second one: this test does NOT detect that mutation.
	// Mutation: a destroyed soldier is dereferenced unsafely -> crash or ensure; the effect applied to an actor being destroyed logs an
	//           Error -> the test fails on the unexpected Error; the damage is not applied to every soldier in the radius -> the gone line.
	It("Edge: a lethal area damage destroys every soldier in the radius and leaves the ones beyond", [this]()
	{
		if (!SpawnPlayer()) { return; }
		UStatusEffectDefinition* Effect = MakeEffect();
		SetSlots({ MakeSpell(20.0f, 100000.0f, 600.0f, Effect) });
		TestTrue(TEXT("harness: SelectSlot(0)"), Player->Spell->SelectSlot(0));
		Player->Spell->SetSelectionActive(true);
		TWeakObjectPtr<ATestPassiveEnemySoldier> First = SpawnSoldier(TEXT("AreaDoomedA"), FVector(0.0, 150.0, 0.0));
		TWeakObjectPtr<ATestPassiveEnemySoldier> Second = SpawnSoldier(TEXT("AreaDoomedB"), FVector(0.0, -150.0, 0.0));
		ATestPassiveEnemySoldier* Beyond = SpawnSoldier(TEXT("AreaSurvivor"), FVector(0.0, 0.0, 601.0));
		if (!TestTrue(TEXT("harness: soldiers spawned"), First.IsValid() && Second.IsValid() && Beyond != nullptr)) { return; }
		Fx.Base.Wrapper->TickTestWorld(0.001f);

		TestTrue(TEXT("the swing starts"), Player->Spell->TryCastSpell());
		const bool bBothGone = TickUntil([&First, &Second]() { return !First.IsValid() && !Second.IsValid(); }, 2.0f);
		TestTrue(TEXT("both soldiers in the radius were killed and destroyed by the spell"), bBothGone);
		WaitOutSwing();
		TestTrue(TEXT("the soldier beyond the radius is alive"), IsValid(Beyond) && !Beyond->IsDead());
		TestFalse(TEXT("and has no effect"), StatusOf(Beyond)->HasEffect(Effect));
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// Edge "Sans composant d'interaction sur le lanceur, la zone se resout quand meme".
	// Mutation (critical): the area branch asks the caster for its interaction component (to read an impact point or a target) and returns
	//           when it is missing -> the soldier gets nothing: red.
	It("Edge: a caster without interaction component still resolves its area spell", [this]()
	{
		if (!Fx.bReady) { AddError(TEXT("Test world, game instance or settings unavailable: harness problem, the assertions of this test did not run.")); return; }
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		ATestAreaCaster* Caster = Fx.Base.World->SpawnActor<ATestAreaCaster>(ATestAreaCaster::StaticClass(), FTransform(FVector::ZeroVector), Params);
		if (!TestTrue(TEXT("harness: caster with spell and mana components"), Caster != nullptr && Caster->Spell != nullptr && Caster->Mana != nullptr)) { return; }
		TestNull(TEXT("harness: it has no interaction component"), Caster->FindComponentByClass<UInteractionComponent>());

		UStatusEffectDefinition* Effect = MakeEffect();
		Caster->Spell->SpellSlots.Reset();
		Caster->Spell->SpellSlots.Add(MakeSpell(20.0f, 0.0f, 600.0f, Effect));
		TestTrue(TEXT("harness: SelectSlot(0)"), Caster->Spell->SelectSlot(0));
		Caster->Spell->SetSelectionActive(true);
		ATestPassiveEnemySoldier* Soldier = ServantCombatTest::SpawnEnemy(Fx.Base.World, TEXT("AreaNoInteraction"), FVector(0.0, 300.0, 0.0));
		if (!TestTrue(TEXT("harness: soldier"), Soldier != nullptr && StatusOf(Soldier) != nullptr)) { return; }
		Fx.Base.Wrapper->TickTestWorld(0.001f);

		TestTrue(TEXT("the swing starts"), Caster->Spell->TryCastSpell());
		TestTrue(TEXT("the soldier in the radius gets the effect"), TickUntil([Soldier, Effect]() { return StatusOf(Soldier)->HasEffect(Effect); }, 2.0f));
		TestEqual(TEXT("the mana was spent"), Caster->Mana->GetMana(), 80.0f, 6.5f);
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
