// Automation Specs for the blindness of item 12 (docs/specs/item-12-spell-light.md, removed at merge): the aggregate
// UStatusEffectComponent::GetAttackMissChance and the miss roll of AEnemyAIController::HandleAttackTimer.
// Written from the spec only ("Comportement", "Criteres d'acceptation", "API exposee", "Cas limites"), never from the implementation.
//
// Worlds: bare FTestWorldWrapper Game world. The aggregate is read on ATestStatusVictim (health + status component, no AI). The
// controller Specs use ATestBlindSoldier (flying, no NavMesh, Engage move seam, RollAttackMiss seam of BlindnessTestHelpers.h) in the
// layout of EnemyStatusSpec.cpp: a soldier whose spline ends 20 u from a destructible chooses it and is in attack range at once.
// Time advances by steps of 0.05 s (a world tick is clamped to 0.4 s, CLAUDE.md section 8).
//
// Assumptions that the spec does not state (also listed in the report):
//   - the spec does not say whether RollAttackMiss is called when the aggregate is 0: no test depends on it;
//   - a blinded soldier misses at the next AttackInterval of the looping attack timer ("timer inchange").

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/StatusEffectTestHelpers.h"
#include "Tests/BlindnessTestHelpers.h"
#include "Tests/EnemyTestActors.h"
#include "Tests/EnemyTestHelpers.h"
#include "Base/BaseZone.h"
#include "Components/BoxComponent.h"
#include "Enemies/EnemyAIController.h"
#include "Enemies/EnemyPathSpline.h"
#include "Enemies/EnemySoldier.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "StatusEffects/StatusEffectComponent.h"
#include "StatusEffects/StatusEffectDefinition.h"
#include "UObject/StrongObjectPtr.h"
#include "Tests/AutomationCommon.h"

// ----------------------------------------------------------------------------------------------------------------------------------
// Aggregate: UStatusEffectComponent::GetAttackMissChance
// ----------------------------------------------------------------------------------------------------------------------------------

BEGIN_DEFINE_SPEC(FBlindnessAggregateSpec, "SpookySpores.StatusEffects.Blindness",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

	TUniquePtr<FTestWorldWrapper> Wrapper;
	UWorld* World = nullptr;
	bool bWorldReady = false;
	TArray<TStrongObjectPtr<UObject>> Keep;
	TStrongObjectPtr<UStatusEffectTestListener> Listener;

	bool RequireWorld();
	ATestStatusVictim* SpawnVictim();
	// A transient effect with a MissChance, blocking nothing, no damage.
	UStatusEffectDefinition* MakeBlind(float MissChance, float Duration);

END_DEFINE_SPEC(FBlindnessAggregateSpec)

bool FBlindnessAggregateSpec::RequireWorld()
{
	if (!bWorldReady)
	{
		AddError(TEXT("Test world could not be created or started: harness problem, the assertions of this test did not run."));
	}
	return bWorldReady;
}

ATestStatusVictim* FBlindnessAggregateSpec::SpawnVictim()
{
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ATestStatusVictim* Victim = World->SpawnActor<ATestStatusVictim>(ATestStatusVictim::StaticClass(), FTransform(FVector::ZeroVector), Params);
	TestNotNull(TEXT("harness: victim spawned"), Victim);
	return Victim;
}

UStatusEffectDefinition* FBlindnessAggregateSpec::MakeBlind(float MissChance, float Duration)
{
	UStatusEffectDefinition* Definition = StatusEffectTest::MakeDefinition(Keep, Duration, 0.0f, 0.0f, false, false);
	Definition->MissChance = MissChance;
	return Definition;
}

void FBlindnessAggregateSpec::Define()
{
	BeforeEach([this]()
	{
		Keep.Reset();
		Listener.Reset(NewObject<UStatusEffectTestListener>(GetTransientPackage()));
		Wrapper = MakeUnique<FTestWorldWrapper>();
		bWorldReady = Wrapper->CreateTestWorld(EWorldType::Game) && Wrapper->BeginPlayInTestWorld();
		World = Wrapper->GetTestWorld();
		if (!bWorldReady)
		{
			TArray<FString> Messages;
			Wrapper->AppendErrorMessages(Messages);
			for (const FString& Message : Messages) { AddError(FString::Printf(TEXT("FTestWorldWrapper: %s"), *Message)); }
		}
	});

	AfterEach([this]()
	{
		Wrapper.Reset(); // actors first, then what they were bound to
		World = nullptr;
		bWorldReady = false;
		Listener.Reset();
		Keep.Reset();
	});

	// Criterion 1: 0 without effect, the MissChance of the active effect, the extremes 0 and 1 are kept as they are.
	// Mutation (critical): the aggregate answers a constant (1 or 0.5) as soon as any effect is active, or ignores the value of the
	//           effect -> the 0.4 and 1.0 lines turn red; a freeze (MissChance left at its default 0) makes the owner miss -> the "0 for an
	//           effect with no MissChance" line turns red; the value is clamped or rounded -> the 0.4 line turns red; the aggregate is
	//           not 0 without effect (uninitialised) -> the first line turns red.
	It("Criterion 1: the miss chance is 0 without effect and follows the active effect", [this]()
	{
		if (!RequireWorld()) { return; }
		ATestStatusVictim* Victim = SpawnVictim();
		if (Victim == nullptr) { return; }

		TestEqual(TEXT("no effect: 0"), Victim->Status->GetAttackMissChance(), 0.0f, 0.0001f);

		UStatusEffectDefinition* Freeze = StatusEffectTest::MakeDefinition(Keep, 5.0f, 0.0f, 0.0f, true, true);
		TestTrue(TEXT("apply an effect with no MissChance"), Victim->Status->ApplyEffect(Freeze, nullptr, nullptr));
		TestEqual(TEXT("an active effect with MissChance 0 gives 0"), Victim->Status->GetAttackMissChance(), 0.0f, 0.0001f);
		Victim->Status->RemoveEffect(Freeze);

		UStatusEffectDefinition* Partial = MakeBlind(0.4f, 5.0f);
		TestTrue(TEXT("apply an effect with MissChance 0.4"), Victim->Status->ApplyEffect(Partial, nullptr, nullptr));
		TestEqual(TEXT("one active effect: its own MissChance"), Victim->Status->GetAttackMissChance(), 0.4f, 0.0001f);
		TestFalse(TEXT("blindness does not block movement"), Victim->Status->IsMovementBlocked());
		TestFalse(TEXT("blindness does not block attacks"), Victim->Status->IsAttackBlocked());
		Victim->Status->RemoveEffect(Partial);

		UStatusEffectDefinition* Total = MakeBlind(1.0f, 5.0f);
		TestTrue(TEXT("apply an effect with MissChance 1"), Victim->Status->ApplyEffect(Total, nullptr, nullptr));
		TestEqual(TEXT("MissChance 1 is kept as 1"), Victim->Status->GetAttackMissChance(), 1.0f, 0.0001f);
	});

	// Criterion 1: several effects, the strongest applies (no sum, no "last wins"), retirement gives back the remaining one.
	// Mutation (critical): the aggregate adds the chances (0.9 instead of 0.6, the spec forbids the drift towards 100 %) -> the max lines
	//           turn red; it takes the last applied (0.3 on the first victim) or the first applied (0.3 on the second victim) -> one of the
	//           two orders turns red; it is not recomputed at the retirement of the strongest -> the "0.3 once the 0.6 is removed" line
	//           turns red; it is stuck at the highest value ever seen -> same line.
	It("Criterion 1: with two effects the strongest applies in both orders and the retirement gives back the other", [this]()
	{
		if (!RequireWorld()) { return; }
		ATestStatusVictim* First = SpawnVictim();
		ATestStatusVictim* Second = SpawnVictim();
		if (First == nullptr || Second == nullptr) { return; }
		UStatusEffectDefinition* Weak = MakeBlind(0.3f, 5.0f);
		UStatusEffectDefinition* Strong = MakeBlind(0.6f, 5.0f);

		// Weak first, strong second.
		TestTrue(TEXT("harness: apply weak"), First->Status->ApplyEffect(Weak, nullptr, nullptr));
		TestEqual(TEXT("weak alone: 0.3"), First->Status->GetAttackMissChance(), 0.3f, 0.0001f);
		TestTrue(TEXT("harness: apply strong"), First->Status->ApplyEffect(Strong, nullptr, nullptr));
		TestEqual(TEXT("0.3 then 0.6: the max, 0.6 (not the sum 0.9)"), First->Status->GetAttackMissChance(), 0.6f, 0.0001f);
		TestTrue(TEXT("harness: remove strong"), First->Status->RemoveEffect(Strong));
		TestEqual(TEXT("0.3 once the 0.6 effect is removed"), First->Status->GetAttackMissChance(), 0.3f, 0.0001f);
		TestTrue(TEXT("harness: remove weak"), First->Status->RemoveEffect(Weak));
		TestEqual(TEXT("both removed: 0"), First->Status->GetAttackMissChance(), 0.0f, 0.0001f);

		// Strong first, weak second.
		TestTrue(TEXT("harness: apply strong first"), Second->Status->ApplyEffect(Strong, nullptr, nullptr));
		TestTrue(TEXT("harness: apply weak second"), Second->Status->ApplyEffect(Weak, nullptr, nullptr));
		TestEqual(TEXT("0.6 then 0.3: the max, 0.6"), Second->Status->GetAttackMissChance(), 0.6f, 0.0001f);
		TestTrue(TEXT("harness: remove weak"), Second->Status->RemoveEffect(Weak));
		TestEqual(TEXT("removing the weaker effect keeps 0.6"), Second->Status->GetAttackMissChance(), 0.6f, 0.0001f);
	});

	// Criterion 1: expiry. The aggregate goes back to 0 by itself.
	// Mutation: the aggregate is cached at the application and not recomputed when the effect expires (the tick path of EndEffect) ->
	//           the "0 after the expiry" line turns red; the effect is never ended -> the HasEffect line turns red.
	It("Criterion 1: the miss chance goes back to 0 when the effect expires", [this]()
	{
		if (!RequireWorld()) { return; }
		ATestStatusVictim* Victim = SpawnVictim();
		if (Victim == nullptr) { return; }
		UStatusEffectDefinition* Blind = MakeBlind(0.5f, 0.3f);
		TestTrue(TEXT("harness: apply"), Victim->Status->ApplyEffect(Blind, nullptr, nullptr));
		StatusEffectTest::TickFor(*Wrapper, 0.1f);
		TestEqual(TEXT("still active after 0.1 s: 0.5"), Victim->Status->GetAttackMissChance(), 0.5f, 0.0001f);
		StatusEffectTest::TickFor(*Wrapper, 0.4f);
		TestFalse(TEXT("the effect expired"), Victim->Status->HasEffect(Blind));
		TestEqual(TEXT("0 after the expiry"), Victim->Status->GetAttackMissChance(), 0.0f, 0.0001f);
	});

	// Criterion 1: the same effect applied again is refreshed: no stacking of the chance, no second OnEffectStarted.
	// Mutation (critical): a re-application adds a second entry or adds the chance to itself (1.0 instead of 0.5) -> the 0.5 lines turn red;
	//           OnEffectStarted is broadcast again -> the started count turns red; the refresh does not restore the duration -> the
	//           remaining time line turns red.
	It("Criterion 1: applying the same blindness again refreshes it without stacking or a second start event", [this]()
	{
		if (!RequireWorld()) { return; }
		ATestStatusVictim* Victim = SpawnVictim();
		if (Victim == nullptr) { return; }
		Victim->Status->OnEffectStarted.AddDynamic(Listener.Get(), &UStatusEffectTestListener::HandleStarted);
		UStatusEffectDefinition* Blind = MakeBlind(0.5f, 2.0f);

		TestTrue(TEXT("harness: first application"), Victim->Status->ApplyEffect(Blind, nullptr, nullptr));
		StatusEffectTest::TickFor(*Wrapper, 1.0f);
		const float Before = Victim->Status->GetRemainingTime(Blind);
		TestTrue(*FString::Printf(TEXT("harness: about one second used (%.2f left)"), Before), Before < 1.2f && Before > 0.8f);

		TestTrue(TEXT("the second application is accepted"), Victim->Status->ApplyEffect(Blind, nullptr, nullptr));
		TestEqual(TEXT("the chance is 0.5, not stacked to 1.0"), Victim->Status->GetAttackMissChance(), 0.5f, 0.0001f);
		TestEqual(TEXT("a single start event"), Listener->CountStarted(Blind), 1);
		TestTrue(*FString::Printf(TEXT("the duration was refreshed (%.2f left)"), Victim->Status->GetRemainingTime(Blind)),
			Victim->Status->GetRemainingTime(Blind) > 1.8f);

		TestTrue(TEXT("harness: a single removal ends it"), Victim->Status->RemoveEffect(Blind));
		TestEqual(TEXT("no second entry was left behind: 0 after one removal"), Victim->Status->GetAttackMissChance(), 0.0f, 0.0001f);
	});
}

// ----------------------------------------------------------------------------------------------------------------------------------
// Miss roll of the enemy controller
// ----------------------------------------------------------------------------------------------------------------------------------

namespace BlindnessSpecPrivate
{
	// What a controller test needs: a soldier that has chosen a target, its seam and its status component.
	struct FBlindScene
	{
		ATestDestructible* Target = nullptr;
		ATestBlindSoldier* Soldier = nullptr;
		ATestBlindAIController* Seam = nullptr;
		UStatusEffectComponent* Status = nullptr;
	};
}

BEGIN_DEFINE_SPEC(FBlindnessEnemySpec, "SpookySpores.StatusEffects.BlindnessEnemy",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

	TUniquePtr<FTestWorldWrapper> Wrapper;
	UWorld* World = nullptr;
	bool bWorldReady = false;
	TArray<TStrongObjectPtr<UObject>> Keep;

	bool RequireWorld();
	void TickFor(float Seconds);
	bool TickUntil(TFunctionRef<bool()> Condition, float MaxSeconds);
	UStatusEffectDefinition* MakeEffect(float MissChance, float Duration, bool bBlocksAttacks);
	ATestBlindSoldier* SpawnSoldier(const FVector& Location, double SplineLength);
	// Zone, destructible and soldier; ticks until the soldier has chosen its target.
	bool BuildScene(BlindnessSpecPrivate::FBlindScene& Scene, const FVector& TargetLocation, const FVector& ZoneCenter, const FVector& ZoneScale);
	// Target 20 u beyond the end of the spline of the soldier: in attack range from the choice, no move request.
	bool BuildInRangeScene(BlindnessSpecPrivate::FBlindScene& Scene);
	// Ticks until the first hit landed. OutHealth = health after it, OutDrop = health lost by one hit (a ratio).
	bool WaitFirstHit(const BlindnessSpecPrivate::FBlindScene& Scene, float& OutHealth, float& OutDrop);
	// Number of hits the target took since Health0, given the health lost by one hit.
	static int32 HitsSince(const ATestDestructible& Target, float Health0, float Drop);

END_DEFINE_SPEC(FBlindnessEnemySpec)

bool FBlindnessEnemySpec::RequireWorld()
{
	if (!bWorldReady)
	{
		AddError(TEXT("Test world could not be created or started: harness problem, the assertions of this test did not run."));
	}
	return bWorldReady;
}

void FBlindnessEnemySpec::TickFor(float Seconds)
{
	StatusEffectTest::TickFor(*Wrapper, Seconds);
}

bool FBlindnessEnemySpec::TickUntil(TFunctionRef<bool()> Condition, float MaxSeconds)
{
	return StatusEffectTest::TickUntil(*Wrapper, Condition, MaxSeconds);
}

UStatusEffectDefinition* FBlindnessEnemySpec::MakeEffect(float MissChance, float Duration, bool bBlocksAttacks)
{
	UStatusEffectDefinition* Definition = StatusEffectTest::MakeDefinition(Keep, Duration, 0.0f, 0.0f, false, bBlocksAttacks);
	Definition->MissChance = MissChance;
	return Definition;
}

ATestBlindSoldier* FBlindnessEnemySpec::SpawnSoldier(const FVector& Location, double SplineLength)
{
	AEnemyPathSpline* Spline = EnemyTest::SpawnSpline(World, Location, FVector(1.0, 0.0, 0.0), SplineLength);
	if (!TestNotNull(TEXT("harness: spline spawned"), Spline)) { return nullptr; }
	// Same sequence as the wave spawner: the spline is set before FinishSpawning so OnPossess sees it.
	ATestBlindSoldier* Soldier = World->SpawnActorDeferred<ATestBlindSoldier>(ATestBlindSoldier::StaticClass(), FTransform(Location), nullptr,
		nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!TestNotNull(TEXT("harness: soldier spawned"), Soldier)) { return nullptr; }
	Soldier->SetPathSplineActor(Spline);
	Soldier->FinishSpawning(FTransform(Location));
	Soldier->GetCharacterMovement()->SetMovementMode(MOVE_Flying);
	return Soldier;
}

bool FBlindnessEnemySpec::BuildScene(BlindnessSpecPrivate::FBlindScene& Scene, const FVector& TargetLocation, const FVector& ZoneCenter, const FVector& ZoneScale)
{
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ABaseZone* Zone = World->SpawnActor<ABaseZone>(ABaseZone::StaticClass(), FTransform(ZoneCenter), Params);
	if (!TestNotNull(TEXT("harness: zone"), Zone)) { return false; }
	Zone->GetZoneBox()->SetWorldScale3D(ZoneScale);
	Scene.Target = World->SpawnActor<ATestDestructible>(ATestDestructible::StaticClass(), FTransform(TargetLocation), Params);
	if (!TestNotNull(TEXT("harness: target"), Scene.Target)) { return false; }
	Scene.Soldier = SpawnSoldier(FVector::ZeroVector, 60.0);
	if (Scene.Soldier == nullptr) { return false; }
	Scene.Seam = Cast<ATestBlindAIController>(Scene.Soldier->GetController());
	Scene.Status = Scene.Soldier->FindComponentByClass<UStatusEffectComponent>();
	if (!TestTrue(TEXT("harness: the soldier has the blindness test controller and a status component"), Scene.Seam != nullptr && Scene.Status != nullptr))
	{
		return false;
	}
	const AEnemyAIController* Controller = Scene.Seam;
	return TestTrue(TEXT("harness: the soldier chose a target"), TickUntil([Controller]() { return Controller->GetCurrentTarget() != nullptr; }, 30.0f));
}

bool FBlindnessEnemySpec::BuildInRangeScene(BlindnessSpecPrivate::FBlindScene& Scene)
{
	// The soldier spline ends at X = 60 and the target box starts at X = 80 (extent 50 around 130).
	return BuildScene(Scene, FVector(130.0, 0.0, 0.0), FVector(130.0, 0.0, 0.0), FVector::OneVector);
}

bool FBlindnessEnemySpec::WaitFirstHit(const BlindnessSpecPrivate::FBlindScene& Scene, float& OutHealth, float& OutDrop)
{
	const ATestDestructible* Target = Scene.Target;
	if (!TestTrue(TEXT("precondition: the soldier attacks"), TickUntil([Target]() { return Target->GetHealthPercent() < 1.0f; }, 30.0f)))
	{
		return false;
	}
	OutHealth = Scene.Target->GetHealthPercent();
	OutDrop = 1.0f - OutHealth;
	return TestTrue(TEXT("harness: one hit takes health and the target survives several"), OutDrop > 0.001f && OutHealth > 0.5f);
}

int32 FBlindnessEnemySpec::HitsSince(const ATestDestructible& Target, float Health0, float Drop)
{
	return FMath::RoundToInt((Health0 - Target.GetHealthPercent()) / Drop);
}

void FBlindnessEnemySpec::Define()
{
	BeforeEach([this]()
	{
		Keep.Reset();
		Wrapper = MakeUnique<FTestWorldWrapper>();
		bWorldReady = Wrapper->CreateTestWorld(EWorldType::Game) && Wrapper->BeginPlayInTestWorld();
		World = Wrapper->GetTestWorld();
		if (!bWorldReady)
		{
			TArray<FString> Messages;
			Wrapper->AppendErrorMessages(Messages);
			for (const FString& Message : Messages) { AddError(FString::Printf(TEXT("FTestWorldWrapper: %s"), *Message)); }
		}
	});

	AfterEach([this]()
	{
		Wrapper.Reset(); // actors first, then what they were bound to
		World = nullptr;
		bWorldReady = false;
		Keep.Reset();
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// Criterion 2, MissChance 1 (the production roll: FRand is in [0,1), so 1 always misses).
	// Mutation (critical): HandleAttackTimer does not read the aggregate (or passes a constant 0) -> the target loses health during the
	//           blindness; the comparison is inverted (FRand > MissChance) -> a MissChance 1 never misses: red; a miss cancels the timer for good
	//           or retargets -> the "hits resume on the same target" lines turn red; the effect also blocks attacks (a copy-paste of the
	//           freeze flags) -> the "not blocked" lines turn red; fewer than two tries were made (the timer was stopped by the miss) -> the
	//           roll count line turns red.
	It("Criterion 2: a soldier blinded with MissChance 1 deals no damage for several intervals then resumes on the same target", [this]()
	{
		if (!RequireWorld()) { return; }
		BlindnessSpecPrivate::FBlindScene Scene;
		if (!BuildInRangeScene(Scene)) { return; }
		float Health0 = 0.0f, Drop = 0.0f;
		if (!WaitFirstHit(Scene, Health0, Drop)) { return; }
		const float Interval = Scene.Soldier->GetAttackInterval();
		if (!TestTrue(TEXT("harness: a usable attack interval"), Interval > 0.1f && Interval < 2.0f)) { return; }
		const AActor* TargetBefore = Scene.Seam->GetCurrentTarget();

		// Long enough for at least two attack tries to fall inside the blindness.
		const float Duration = 2.0f * Interval + 0.9f;
		UStatusEffectDefinition* Blind = MakeEffect(1.0f, Duration, false);
		Scene.Seam->RollArguments.Reset();
		TestTrue(TEXT("harness: apply the blindness"), Scene.Status->ApplyEffect(Blind, nullptr, nullptr));

		TickFor(Duration - 0.1f);
		TestTrue(TEXT("the blindness is still active at the end of the observation"), Scene.Status->HasEffect(Blind));
		TestFalse(TEXT("blindness does not block movement"), Scene.Status->IsMovementBlocked());
		TestFalse(TEXT("blindness does not block attacks"), Scene.Status->IsAttackBlocked());
		TestEqual(TEXT("no hit landed during the blindness: the target kept its health"), Scene.Target->GetHealthPercent(), Health0);
		TestTrue(*FString::Printf(TEXT("the soldier kept trying to attack (%d rolls)"), Scene.Seam->RollArguments.Num()), Scene.Seam->RollArguments.Num() >= 2);
		bool bAllOne = Scene.Seam->RollArguments.Num() > 0;
		for (const float Argument : Scene.Seam->RollArguments) { bAllOne &= FMath::IsNearlyEqual(Argument, 1.0f, 0.0001f); }
		TestTrue(TEXT("every roll received the aggregate, 1"), bAllOne);
		TestTrue(TEXT("same target during the blindness"), Scene.Seam->GetCurrentTarget() == TargetBefore);

		TestTrue(TEXT("the blindness ends"), TickUntil([&Scene, Blind]() { return !Scene.Status->HasEffect(Blind); }, 0.5f));
		const bool bResumed = TickUntil([&Scene, Health0]() { return Scene.Target->GetHealthPercent() < Health0; }, Interval + 0.3f);
		TestTrue(TEXT("the hits resume within one interval after the blindness"), bResumed);
		TestTrue(TEXT("same target after the blindness"), Scene.Seam->GetCurrentTarget() == TargetBefore);
	});

	// Criterion 2, MissChance 0: one hit per interval, as without any effect.
	// Mutation: a chance of 0 still misses (comparison inverted, or a floor on the chance) -> the hit count turns red; the effect with
	//           MissChance 0 blocks the attacks -> the count is 0; a miss also postpones the next try (the timer is restarted) -> the
	//           count is below 2.
	It("Criterion 2: a soldier under an effect with MissChance 0 still hits once per interval", [this]()
	{
		if (!RequireWorld()) { return; }
		BlindnessSpecPrivate::FBlindScene Scene;
		if (!BuildInRangeScene(Scene)) { return; }
		float Health0 = 0.0f, Drop = 0.0f;
		if (!WaitFirstHit(Scene, Health0, Drop)) { return; }
		const float Interval = Scene.Soldier->GetAttackInterval();
		if (!TestTrue(TEXT("harness: a usable attack interval"), Interval > 0.1f && Interval < 1.6f)) { return; }

		UStatusEffectDefinition* Harmless = MakeEffect(0.0f, 10.0f, false);
		TestTrue(TEXT("harness: apply the effect"), Scene.Status->ApplyEffect(Harmless, nullptr, nullptr));
		// Two tries fall inside this window (about Interval and 2 * Interval after the first hit), the third is a full interval later.
		TickFor(2.0f * Interval + 0.2f);
		TestFalse(TEXT("not blocked"), Scene.Status->IsMovementBlocked() || Scene.Status->IsAttackBlocked());
		TestEqual(TEXT("two hits in two intervals"), HitsSince(*Scene.Target, Health0, Drop), 2);
	});

	// Criterion 3: forced roll. "Miss" skips the blow, "hit" carries it, the argument is the aggregate, the timer is untouched by a miss.
	// Mutation (critical): the argument is the MissChance of the last applied effect (0.3, the effects are applied 0.6 then 0.3) or the
	//           sum (0.9) instead of the max -> the argument line turns red; a "miss" still calls Attack -> the no-damage line turns red;
	//           a "hit" is skipped (result inverted) -> the resume line turns red; a miss restarts the timer with another delay or retries at
	//           once (next tick) -> the spacing line between two rolls turns red; a miss drops the target -> the same-target line turns red.
	It("Criterion 3: a forced miss skips the blow and a forced hit lands it with the aggregate as argument and an unchanged timer", [this]()
	{
		if (!RequireWorld()) { return; }
		BlindnessSpecPrivate::FBlindScene Scene;
		if (!BuildInRangeScene(Scene)) { return; }
		float Health0 = 0.0f, Drop = 0.0f;
		if (!WaitFirstHit(Scene, Health0, Drop)) { return; }
		const float Interval = Scene.Soldier->GetAttackInterval();
		if (!TestTrue(TEXT("harness: a usable attack interval"), Interval > 0.1f && Interval < 2.0f)) { return; }
		const AActor* TargetBefore = Scene.Seam->GetCurrentTarget();

		UStatusEffectDefinition* Strong = MakeEffect(0.6f, 30.0f, false);
		UStatusEffectDefinition* Weak = MakeEffect(0.3f, 30.0f, false);
		TestTrue(TEXT("harness: apply the strong effect first"), Scene.Status->ApplyEffect(Strong, nullptr, nullptr));
		TestTrue(TEXT("harness: then the weak one"), Scene.Status->ApplyEffect(Weak, nullptr, nullptr));
		Scene.Seam->RollArguments.Reset();
		Scene.Seam->RollTimes.Reset();

		Scene.Seam->Mode = BlindnessTest::ERollMode::ForceMiss;
		TickFor(2.0f * Interval + 0.2f);
		TestEqual(TEXT("forced misses: no damage"), Scene.Target->GetHealthPercent(), Health0);
		TestTrue(*FString::Printf(TEXT("the soldier tried at least twice (%d rolls)"), Scene.Seam->RollArguments.Num()), Scene.Seam->RollArguments.Num() >= 2);
		TestTrue(TEXT("the target did not change after the misses"), Scene.Seam->GetCurrentTarget() == TargetBefore);

		Scene.Seam->Mode = BlindnessTest::ERollMode::ForceHit;
		const bool bLanded = TickUntil([&Scene, Health0]() { return Scene.Target->GetHealthPercent() < Health0; }, Interval + 0.3f);
		TestTrue(TEXT("a forced hit lands the blow"), bLanded);
		TestTrue(TEXT("same target"), Scene.Seam->GetCurrentTarget() == TargetBefore);

		bool bAllMax = Scene.Seam->RollArguments.Num() > 0;
		for (const float Argument : Scene.Seam->RollArguments) { bAllMax &= FMath::IsNearlyEqual(Argument, 0.6f, 0.0001f); }
		TestTrue(TEXT("every roll received the aggregate, the max 0.6"), bAllMax);

		// The attack timer is untouched by a miss: consecutive tries stay one AttackInterval apart.
		bool bSpacingKept = Scene.Seam->RollTimes.Num() >= 2;
		for (int32 Index = 1; Index < Scene.Seam->RollTimes.Num(); ++Index)
		{
			bSpacingKept &= FMath::Abs((Scene.Seam->RollTimes[Index] - Scene.Seam->RollTimes[Index - 1]) - Interval) < 0.11;
		}
		TestTrue(TEXT("two consecutive tries are one attack interval apart"), bSpacingKept);
	});

	// Criterion 3 order of the tests: the roll comes AFTER the existing ones. An attack blocked by an effect never reaches the roll.
	// Mutation: the roll is drawn before the IsAttackBlocked test (a blocked soldier still rolls) -> the roll count turns red; the roll
	//           replaces the blocked test (a blind and frozen soldier hits when the roll says "hit") -> the health line turns red.
	It("Criterion 3: an attack blocked by an effect never reaches the miss roll", [this]()
	{
		if (!RequireWorld()) { return; }
		BlindnessSpecPrivate::FBlindScene Scene;
		if (!BuildInRangeScene(Scene)) { return; }
		float Health0 = 0.0f, Drop = 0.0f;
		if (!WaitFirstHit(Scene, Health0, Drop)) { return; }
		const float Interval = Scene.Soldier->GetAttackInterval();
		if (!TestTrue(TEXT("harness: a usable attack interval"), Interval > 0.1f && Interval < 2.0f)) { return; }

		Scene.Seam->Mode = BlindnessTest::ERollMode::ForceHit; // if a roll were consulted, it says "the blow lands"
		UStatusEffectDefinition* BlockingBlind = MakeEffect(0.5f, 2.0f * Interval + 0.5f, true);
		Scene.Seam->RollArguments.Reset();
		TestTrue(TEXT("harness: apply the blocking effect"), Scene.Status->ApplyEffect(BlockingBlind, nullptr, nullptr));
		TickFor(2.0f * Interval);
		TestTrue(TEXT("harness: still blocked"), Scene.Status->IsAttackBlocked());
		TestEqual(TEXT("no roll was drawn while the attack was blocked"), Scene.Seam->RollArguments.Num(), 0);
		TestEqual(TEXT("and no damage"), Scene.Target->GetHealthPercent(), Health0);
	});

	// Criterion 3 order of the tests, range. A soldier engaged but out of range never rolls.
	// Mutation: the roll is drawn before the range test -> the roll count turns red (only if the attack timer runs while out of range:
	//           if the implementation arms the timer only once in range, this test passes whatever the order and only guards the damage).
	It("Criterion 3: an engaged soldier out of attack range does not reach the miss roll", [this]()
	{
		if (!RequireWorld()) { return; }
		BlindnessSpecPrivate::FBlindScene Scene;
		// Zone X in [2000, 6000], target 2440 u from the soldier: the seam never moves it.
		if (!BuildScene(Scene, FVector(2500.0, 0.0, 0.0), FVector(4000.0, 0.0, 0.0), FVector(4.0, 2.0, 1.0))) { return; }
		TestTrue(TEXT("harness: engaged on the far target"), Scene.Seam->GetCurrentTarget() == Scene.Target);
		const float Interval = Scene.Soldier->GetAttackInterval();
		if (!TestTrue(TEXT("harness: a usable attack interval"), Interval > 0.1f && Interval < 2.0f)) { return; }

		UStatusEffectDefinition* Blind = MakeEffect(0.5f, 10.0f, false);
		Scene.Seam->RollArguments.Reset();
		TestTrue(TEXT("harness: apply the blindness"), Scene.Status->ApplyEffect(Blind, nullptr, nullptr));
		TickFor(2.0f * Interval + 0.2f);
		TestEqual(TEXT("no roll out of range"), Scene.Seam->RollArguments.Num(), 0);
		TestEqual(TEXT("the target is untouched"), Scene.Target->GetHealthPercent(), 1.0f);
	});

	// Edge "Aveugle en Transit: aucune consequence".
	// Mutation: the blindness blocks the movement (flags copied from the freeze) -> the walked distance line turns red; a roll is drawn
	//           outside Engage -> the roll count turns red (if the timer exists there).
	It("Edge: a blinded soldier in Transit walks its spline as usual and rolls nothing", [this]()
	{
		if (!RequireWorld()) { return; }
		ATestBlindSoldier* Soldier = SpawnSoldier(FVector::ZeroVector, 6000.0);
		if (Soldier == nullptr) { return; }
		ATestBlindAIController* Seam = Cast<ATestBlindAIController>(Soldier->GetController());
		UStatusEffectComponent* Status = Soldier->FindComponentByClass<UStatusEffectComponent>();
		if (!TestTrue(TEXT("harness: controller and status component"), Seam != nullptr && Status != nullptr)) { return; }

		TickFor(0.5f);
		const double StartX = Soldier->GetActorLocation().X;
		UStatusEffectDefinition* Blind = MakeEffect(1.0f, 5.0f, false);
		TestTrue(TEXT("harness: apply the blindness"), Status->ApplyEffect(Blind, nullptr, nullptr));
		TickFor(1.5f);
		TestTrue(TEXT("the blindness is still active"), Status->HasEffect(Blind));
		const double Walked = Soldier->GetActorLocation().X - StartX;
		TestTrue(*FString::Printf(TEXT("the soldier kept walking along its spline (%.1f u in 1.5 s)"), Walked), Walked > 250.0);
		TestEqual(TEXT("no roll in Transit"), Seam->RollArguments.Num(), 0);
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
