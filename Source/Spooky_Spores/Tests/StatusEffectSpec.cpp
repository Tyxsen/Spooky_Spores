// Automation Specs for UStatusEffectComponent (item 11: docs/specs/item-11-freeze-fire.md, removed at merge).
// Written from the spec only ("Comportement", "Criteres d'acceptation", "API exposee", "Cas limites"), never from the implementation.
//
// World: a bare FTestWorldWrapper Game world; the victim is ATestStatusVictim (health + status component); the damage is observed by a
// UStatusDamageRecorder bound to AActor::OnTakeAnyDamage, so the instigator and the causer given to ApplyDamage are visible.
// Time advances by steps of 0.05 s (a world tick is clamped to 0.4 s).
//
// Assumptions that the spec does not state (also listed in the report):
//   - the first tick of a damage effect comes one TickInterval after the application (accumulator model), not at the application;
//   - RemoveEffect of an active effect broadcasts OnEffectEnded (the cancellation of an effect does, and "false si absent" implies a real removal).

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/StatusEffectTestHelpers.h"
#include "AIController.h"
#include "Engine/World.h"
#include "StatusEffects/StatusEffectComponent.h"
#include "StatusEffects/StatusEffectDefinition.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "Tests/AutomationCommon.h"

BEGIN_DEFINE_SPEC(FStatusEffectComponentSpec, "SpookySpores.StatusEffects.Component",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

	TUniquePtr<FTestWorldWrapper> Wrapper;
	UWorld* World = nullptr;
	TArray<TStrongObjectPtr<UObject>> Keep;
	TStrongObjectPtr<UStatusEffectTestListener> Heard;
	TStrongObjectPtr<UStatusDamageRecorder> Damage;
	ATestStatusVictim* Victim = nullptr;
	UStatusEffectComponent* Status = nullptr;

	// Spawns the victim (BeginPlay done) and listens to its status component, its damage, its death and its destruction.
	bool SpawnVictim(bool bDestroyOnDeath);
	AController* SpawnController();
	AActor* SpawnPlainActor();
	UStatusEffectDefinition* MakeDef(float Duration, float Interval, float TickDamage, bool bMove, bool bAttack);
	void TickFor(float Seconds);

END_DEFINE_SPEC(FStatusEffectComponentSpec)

bool FStatusEffectComponentSpec::SpawnVictim(bool bDestroyOnDeath)
{
	if (World == nullptr)
	{
		AddError(TEXT("Test world unavailable: harness problem, the assertions of this test did not run."));
		return false;
	}
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	Victim = World->SpawnActor<ATestStatusVictim>(ATestStatusVictim::StaticClass(), FTransform::Identity, Params);
	if (!TestNotNull(TEXT("harness: victim spawned"), Victim) || !TestNotNull(TEXT("harness: victim has a status component"), Victim->Status.Get()))
	{
		return false;
	}
	Status = Victim->Status;
	Victim->bDestroyOnDeath = bDestroyOnDeath;
	Status->OnEffectStarted.AddDynamic(Heard.Get(), &UStatusEffectTestListener::HandleStarted);
	Status->OnEffectEnded.AddDynamic(Heard.Get(), &UStatusEffectTestListener::HandleEnded);
	Victim->OnTakeAnyDamage.AddDynamic(Damage.Get(), &UStatusDamageRecorder::HandleDamage);
	Victim->OnDestroyed.AddDynamic(Damage.Get(), &UStatusDamageRecorder::HandleDestroyed);
	Victim->Health->OnDeath.AddDynamic(Damage.Get(), &UStatusDamageRecorder::HandleDeath);
	return true;
}

AController* FStatusEffectComponentSpec::SpawnController()
{
	return World->SpawnActor<AAIController>(AAIController::StaticClass(), FTransform::Identity);
}

AActor* FStatusEffectComponentSpec::SpawnPlainActor()
{
	return World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity);
}

UStatusEffectDefinition* FStatusEffectComponentSpec::MakeDef(float Duration, float Interval, float TickDamage, bool bMove, bool bAttack)
{
	return StatusEffectTest::MakeDefinition(Keep, Duration, Interval, TickDamage, bMove, bAttack);
}

void FStatusEffectComponentSpec::TickFor(float Seconds)
{
	StatusEffectTest::TickFor(*Wrapper, Seconds);
}

void FStatusEffectComponentSpec::Define()
{
	BeforeEach([this]()
	{
		Victim = nullptr;
		Status = nullptr;
		Keep.Reset();
		Heard.Reset(NewObject<UStatusEffectTestListener>(GetTransientPackage()));
		Damage.Reset(NewObject<UStatusDamageRecorder>(GetTransientPackage()));
		Wrapper = MakeUnique<FTestWorldWrapper>();
		World = (Wrapper->CreateTestWorld(EWorldType::Game) && Wrapper->BeginPlayInTestWorld()) ? Wrapper->GetTestWorld() : nullptr;
	});

	AfterEach([this]()
	{
		Victim = nullptr;
		Status = nullptr;
		Wrapper.Reset(); // actors first, then the listeners they were bound to
		World = nullptr;
		Heard.Reset();
		Damage.Reset();
		Keep.Reset();
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// Criterion 1: a blocking effect lasts exactly its Duration.
	// Mutation (critical): the blocked flag is not reset when the effect ends (aggregate computed once, or kept in a cached bool) -> the
	//           "after the end" flag lines turn red; OnEffectEnded broadcast twice or never -> the count line turns red; the tick stays
	//           enabled with no effect left (a permanent per-frame cost) -> the tick line turns red; the duration runs on real time or is
	//           ignored -> the "still blocked at 2.9 s" or the remaining-time lines turn red.
	It("Criterion 1: Freeze blocks movement and attacks for its Duration then ends once with the tick disabled", [this]()
	{
		if (!SpawnVictim(false)) { return; }
		UStatusEffectDefinition* Freeze = MakeDef(3.0f, 0.0f, 0.0f, true, true);

		TestFalse(TEXT("nothing is active at the start: movement"), Status->IsMovementBlocked());
		TestFalse(TEXT("nothing is active at the start: attacks"), Status->IsAttackBlocked());
		TestFalse(TEXT("nothing is active at the start: HasEffect"), Status->HasEffect(Freeze));
		TestEqual(TEXT("GetRemainingTime is 0 for an absent effect"), Status->GetRemainingTime(Freeze), 0.0f, 0.001f);
		TestFalse(TEXT("the tick is off while no effect is active"), Status->IsComponentTickEnabled());

		TestTrue(TEXT("ApplyEffect accepts the effect"), Status->ApplyEffect(Freeze, nullptr, nullptr));
		TestTrue(TEXT("HasEffect"), Status->HasEffect(Freeze));
		TestTrue(TEXT("movement is blocked"), Status->IsMovementBlocked());
		TestTrue(TEXT("attacks are blocked"), Status->IsAttackBlocked());
		TestEqual(TEXT("the remaining time starts at Duration"), Status->GetRemainingTime(Freeze), 3.0f, 0.001f);
		TestTrue(TEXT("the tick is on while an effect is active"), Status->IsComponentTickEnabled());
		TestEqual(TEXT("OnEffectStarted heard once"), Heard->CountStarted(Freeze), 1);
		TestEqual(TEXT("OnEffectEnded not heard yet"), Heard->CountEnded(Freeze), 0);

		TickFor(2.9f);
		TestTrue(TEXT("still blocked at 2.9 s"), Status->IsMovementBlocked() && Status->IsAttackBlocked());
		TestEqual(TEXT("remaining time follows the game time"), Status->GetRemainingTime(Freeze), 0.1f, 0.06f);
		TestEqual(TEXT("not ended before Duration"), Heard->CountEnded(Freeze), 0);

		const bool bEnded = StatusEffectTest::TickUntil(*Wrapper, [this, Freeze]() { return !Status->HasEffect(Freeze); }, 0.3f);
		TestTrue(TEXT("the effect ends once Duration has elapsed"), bEnded);
		TestFalse(TEXT("movement is free again"), Status->IsMovementBlocked());
		TestFalse(TEXT("attacks are free again"), Status->IsAttackBlocked());
		TestEqual(TEXT("GetRemainingTime back to 0"), Status->GetRemainingTime(Freeze), 0.0f, 0.001f);
		TestEqual(TEXT("OnEffectEnded heard exactly once"), Heard->CountEnded(Freeze), 1);
		TestFalse(TEXT("the tick is disabled again"), Status->IsComponentTickEnabled());

		TickFor(1.0f);
		TestEqual(TEXT("no second OnEffectEnded afterwards"), Heard->CountEnded(Freeze), 1);
		TestEqual(TEXT("no second OnEffectStarted"), Heard->CountStarted(Freeze), 1);
	});

	// Aggregation of the two flags: they are independent and recomputed from the effects still active.
	// Mutation: IsMovementBlocked reads bBlocksAttacks (or both flags are one) -> the single-flag lines turn red; the end of one effect
	//           clears the aggregate while another still blocks (flag reset instead of recomputed) -> the "still blocked" line turns red.
	It("Criterion 1: the two block flags are independent and aggregated over the active effects", [this]()
	{
		if (!SpawnVictim(false)) { return; }
		UStatusEffectDefinition* MoveOnly = MakeDef(1.0f, 0.0f, 0.0f, true, false);
		UStatusEffectDefinition* AttackOnly = MakeDef(3.0f, 0.0f, 0.0f, false, true);

		TestTrue(TEXT("apply the movement-only effect"), Status->ApplyEffect(MoveOnly, nullptr, nullptr));
		TestTrue(TEXT("movement-only: movement blocked"), Status->IsMovementBlocked());
		TestFalse(TEXT("movement-only: attacks NOT blocked"), Status->IsAttackBlocked());
		Status->RemoveEffect(MoveOnly);

		TestTrue(TEXT("apply the attack-only effect"), Status->ApplyEffect(AttackOnly, nullptr, nullptr));
		TestFalse(TEXT("attack-only: movement NOT blocked"), Status->IsMovementBlocked());
		TestTrue(TEXT("attack-only: attacks blocked"), Status->IsAttackBlocked());

		TestTrue(TEXT("apply the movement-only effect on top"), Status->ApplyEffect(MoveOnly, nullptr, nullptr));
		TestTrue(TEXT("both effects: movement blocked"), Status->IsMovementBlocked());
		TestTrue(TEXT("both effects: attacks blocked"), Status->IsAttackBlocked());

		// The movement-only effect ends first (1 s); the attack-only one (3 s) is still running.
		TickFor(1.3f);
		TestFalse(TEXT("the movement-only effect ended: movement is free"), Status->IsMovementBlocked());
		TestTrue(TEXT("the attack-only effect is still active: attacks stay blocked"), Status->IsAttackBlocked());
	});

	// RemoveEffect.
	// Mutation: RemoveEffect answers true for an absent effect, or leaves the flags raised, or does not announce the end -> a line turns red.
	It("RemoveEffect answers false for an absent effect and removes an active one with its announcement", [this]()
	{
		if (!SpawnVictim(false)) { return; }
		UStatusEffectDefinition* Freeze = MakeDef(3.0f, 0.0f, 0.0f, true, true);
		UStatusEffectDefinition* Other = MakeDef(3.0f, 0.0f, 0.0f, true, true);

		TestFalse(TEXT("absent effect: false"), Status->RemoveEffect(Freeze));
		TestEqual(TEXT("absent effect: nothing announced"), Heard->Events.Num(), 0);

		TestTrue(TEXT("harness: apply"), Status->ApplyEffect(Freeze, nullptr, nullptr));
		TestFalse(TEXT("another, never applied definition is still absent"), Status->RemoveEffect(Other));
		TestTrue(TEXT("HasEffect is unaffected by the refused removal"), Status->HasEffect(Freeze));

		TestTrue(TEXT("active effect: true"), Status->RemoveEffect(Freeze));
		TestFalse(TEXT("HasEffect false"), Status->HasEffect(Freeze));
		TestFalse(TEXT("movement free"), Status->IsMovementBlocked());
		TestFalse(TEXT("attacks free"), Status->IsAttackBlocked());
		TestEqual(TEXT("OnEffectEnded heard once"), Heard->CountEnded(Freeze), 1);
		TestFalse(TEXT("the tick is disabled again"), Status->IsComponentTickEnabled());
		TestFalse(TEXT("second removal: false"), Status->RemoveEffect(Freeze));
		TestEqual(TEXT("still one OnEffectEnded"), Heard->CountEnded(Freeze), 1);
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// Criterion 2: burn = exactly 5 ticks of 10, attributed to the controller and causer of the cast.
	// Mutation (critical): 4 or 6 ticks (off-by-one in the tick count, or the last tick lost to a float comparison) -> the hit count and the
	//           health lines turn red; the instigator is not forwarded (null) -> the instigator line turns red; the causer is replaced by
	//           the victim or null -> the causer line turns red; the damage per tick is the total or Duration-based -> the amount line
	//           turns red; ticks keep coming after the end -> the count after 3 more seconds turns red.
	It("Criterion 2: a 5 s burn of 10 every second deals exactly 5 ticks of 10 attributed to the given controller and causer", [this]()
	{
		if (!SpawnVictim(false)) { return; }
		AController* Controller = SpawnController();
		AActor* Causer = SpawnPlainActor();
		if (!TestTrue(TEXT("harness: controller and causer"), Controller != nullptr && Causer != nullptr)) { return; }
		UStatusEffectDefinition* Burn = MakeDef(5.0f, 1.0f, 10.0f, false, false);

		TestTrue(TEXT("apply"), Status->ApplyEffect(Burn, Causer, Controller));
		TestFalse(TEXT("a burn alone blocks nothing: movement"), Status->IsMovementBlocked());
		TestFalse(TEXT("a burn alone blocks nothing: attacks"), Status->IsAttackBlocked());

		TickFor(2.5f);
		// The cadence is one tick per second (assumption: the first tick comes one interval after the application).
		TestEqual(TEXT("two ticks after 2.5 s"), Damage->Hits.Num(), 2);

		TickFor(3.0f); // 5.5 s since the application
		TestEqual(TEXT("exactly 5 hits"), Damage->Hits.Num(), 5);
		TestEqual(TEXT("each of 10"), Damage->CountHitsOf(10.0f), 5);
		TestEqual(TEXT("health 100 -> 50"), Victim->Health->GetHealthPercent(), 0.5f, 0.001f);
		bool bAllAttributed = Damage->Hits.Num() > 0;
		for (const StatusEffectTest::FDamageRecord& Hit : Damage->Hits)
		{
			bAllAttributed &= (Hit.InstigatedBy.Get() == Controller) && (Hit.Causer.Get() == Causer);
		}
		TestTrue(TEXT("every hit carries the controller passed as instigator and the causer passed"), bAllAttributed);
		TestFalse(TEXT("the burn is over"), Status->HasEffect(Burn));
		TestEqual(TEXT("OnEffectEnded heard once"), Heard->CountEnded(Burn), 1);

		TickFor(3.0f);
		TestEqual(TEXT("no tick after the end"), Damage->Hits.Num(), 5);
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// Criterion 3: the same effect again restarts the duration, never stacks.
	// Mutation (critical): the duration is added (remaining 4.5, or the effect lasts 6 s) or not restarted (remaining 1.5) -> the remaining
	//           lines turn red; a second instance is created -> OnEffectStarted twice and OnEffectEnded twice (the count lines turn red);
	//           the refresh broadcasts OnEffectStarted again -> the started count turns red.
	It("Criterion 3: reapplying an active effect restarts its Duration without stacking or a second OnEffectStarted", [this]()
	{
		if (!SpawnVictim(false)) { return; }
		UStatusEffectDefinition* Freeze = MakeDef(3.0f, 0.0f, 0.0f, true, true);

		TestTrue(TEXT("first application"), Status->ApplyEffect(Freeze, nullptr, nullptr));
		TickFor(1.5f);
		TestEqual(TEXT("mid-duration: 1.5 s left"), Status->GetRemainingTime(Freeze), 1.5f, 0.06f);

		Status->ApplyEffect(Freeze, nullptr, nullptr);
		TestEqual(TEXT("after the refresh: back to the full Duration, not 4.5"), Status->GetRemainingTime(Freeze), 3.0f, 0.001f);
		TestEqual(TEXT("no second OnEffectStarted"), Heard->CountStarted(Freeze), 1);
		TestEqual(TEXT("the refresh announced no end"), Heard->CountEnded(Freeze), 0);

		// 1.5 + 2.0 = 3.5 s since the first application: it would be over without the refresh.
		TickFor(2.0f);
		TestTrue(TEXT("still frozen where an unrefreshed effect would be over"), Status->HasEffect(Freeze) && Status->IsMovementBlocked());

		const bool bEnded = StatusEffectTest::TickUntil(*Wrapper, [this, Freeze]() { return !Status->HasEffect(Freeze); }, 1.5f);
		TestTrue(TEXT("it ends 3 s after the refresh"), bEnded);
		TestEqual(TEXT("one single OnEffectEnded: one instance only"), Heard->CountEnded(Freeze), 1);
		TickFor(3.5f);
		TestEqual(TEXT("no leftover instance ends later"), Heard->CountEnded(Freeze), 1);
		TestEqual(TEXT("still one OnEffectStarted"), Heard->CountStarted(Freeze), 1);
		TestFalse(TEXT("nothing left"), Status->IsMovementBlocked());
	});

	// Criterion 3, burn half: 5 full ticks after the refresh (not the sum, not the remainder), cadence restarted, instigator updated.
	// Mutation (critical): the tick cadence is not reset by the refresh (the first tick after the refresh comes 0.5 s later instead of 1 s,
	//           the "no hit for 0.8 s" line turns red); the total is the sum of both applications (8) or only the remainder (3) -> the
	//           count after the refresh turns red; the instigator of the first application is kept -> the controller B line turns red.
	It("Criterion 3: a refreshed burn gives 5 full ticks after the refresh from a new cadence with the new instigator", [this]()
	{
		if (!SpawnVictim(false)) { return; }
		AController* ControllerA = SpawnController();
		AController* ControllerB = SpawnController();
		AActor* Causer = SpawnPlainActor();
		if (!TestTrue(TEXT("harness: two controllers and a causer"), ControllerA && ControllerB && Causer && ControllerA != ControllerB)) { return; }
		UStatusEffectDefinition* Burn = MakeDef(5.0f, 1.0f, 10.0f, false, false);

		Status->ApplyEffect(Burn, Causer, ControllerA);
		TickFor(1.5f); // one tick at 1.0 s, the cadence is 0.5 s into the second interval
		if (!TestEqual(TEXT("harness: one tick before the refresh"), Damage->Hits.Num(), 1)) { return; }
		TestTrue(TEXT("harness: that tick is attributed to A"), Damage->Hits[0].InstigatedBy.Get() == ControllerA);

		Status->ApplyEffect(Burn, Causer, ControllerB);
		TestEqual(TEXT("the burn restarts at the full Duration"), Status->GetRemainingTime(Burn), 5.0f, 0.001f);
		const int32 Before = Damage->Hits.Num();

		// With a restarted cadence the next tick is 1.0 s away; with the old cadence it would come after 0.5 s.
		TickFor(0.8f);
		TestEqual(TEXT("no tick within 0.8 s of the refresh (cadence restarted)"), Damage->Hits.Num(), Before);

		TickFor(4.7f); // 5.5 s since the refresh
		TestEqual(TEXT("exactly 5 ticks after the refresh"), Damage->Hits.Num() - Before, 5);
		bool bAllB = true;
		for (int32 Index = Before; Index < Damage->Hits.Num(); ++Index)
		{
			bAllB &= (Damage->Hits[Index].InstigatedBy.Get() == ControllerB);
		}
		TestTrue(TEXT("the ticks after the refresh are attributed to the new controller B"), bAllB);
		TestEqual(TEXT("one OnEffectStarted for the whole story"), Heard->CountStarted(Burn), 1);
		TestEqual(TEXT("one OnEffectEnded"), Heard->CountEnded(Burn), 1);
		TickFor(3.0f);
		TestEqual(TEXT("no tick after the end"), Damage->Hits.Num() - Before, 5);
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// Criterion 4: fire cancels freeze (by the data of the definition).
	// Mutation (critical): fire does not cancel the frozen effect (CancelsEffects ignored) -> Has(Freeze) and the blocked flags turn red;
	//           the cancellation does not broadcast OnEffectEnded -> the Ended line turns red; the cancellation runs AFTER the new effect
	//           started -> the event order line turns red.
	It("Criterion 4: applying the burn on a frozen target cancels the freeze first then burns", [this]()
	{
		if (!SpawnVictim(false)) { return; }
		UStatusEffectDefinition* Freeze = MakeDef(3.0f, 0.0f, 0.0f, true, true);
		UStatusEffectDefinition* Burn = MakeDef(5.0f, 1.0f, 10.0f, false, false);
		Burn->CancelsEffects.Add(Freeze);

		TestTrue(TEXT("harness: frozen"), Status->ApplyEffect(Freeze, nullptr, nullptr));
		TestTrue(TEXT("harness: the target is blocked"), Status->IsMovementBlocked());

		TestTrue(TEXT("apply the burn"), Status->ApplyEffect(Burn, nullptr, nullptr));
		TestFalse(TEXT("the freeze is gone"), Status->HasEffect(Freeze));
		TestTrue(TEXT("the burn is active"), Status->HasEffect(Burn));
		TestFalse(TEXT("movement is unblocked at once"), Status->IsMovementBlocked());
		TestFalse(TEXT("attacks are unblocked at once"), Status->IsAttackBlocked());
		TestEqual(TEXT("OnEffectEnded of the freeze heard once"), Heard->CountEnded(Freeze), 1);

		// Order of the announcements: Started(Freeze), Ended(Freeze), Started(Burn): "retire d'abord, puis applique".
		if (TestEqual(TEXT("three announcements in all"), Heard->Events.Num(), 3))
		{
			TestTrue(TEXT("1: freeze started"), Heard->Events[0].bStarted && Heard->Events[0].Effect == Freeze);
			TestTrue(TEXT("2: freeze ended (before the burn starts)"), !Heard->Events[1].bStarted && Heard->Events[1].Effect == Freeze);
			TestTrue(TEXT("3: burn started"), Heard->Events[2].bStarted && Heard->Events[2].Effect == Burn);
		}

		TickFor(5.5f);
		TestEqual(TEXT("the burn dealt its 5 ticks"), Damage->Hits.Num(), 5);
		TestEqual(TEXT("the freeze did not end a second time"), Heard->CountEnded(Freeze), 1);
	});

	// Criterion 5: freeze does not cancel fire (nothing in its CancelsEffects).
	// Mutation (critical): freeze extinguishes the fire (cancellation hard-coded or symmetric) -> Has(Burn), the early-end line and the
	//           tick count turn red.
	It("Criterion 5: applying the freeze on a burning target leaves the burn running to its last tick", [this]()
	{
		if (!SpawnVictim(false)) { return; }
		UStatusEffectDefinition* Freeze = MakeDef(3.0f, 0.0f, 0.0f, true, true);
		UStatusEffectDefinition* Burn = MakeDef(5.0f, 1.0f, 10.0f, false, false);
		Burn->CancelsEffects.Add(Freeze); // the burn cancels the freeze; the freeze lists nothing

		TestTrue(TEXT("harness: burn"), Status->ApplyEffect(Burn, nullptr, nullptr));
		TickFor(1.5f);
		TestTrue(TEXT("freeze applied on the burning target"), Status->ApplyEffect(Freeze, nullptr, nullptr));
		TestTrue(TEXT("the burn is still active"), Status->HasEffect(Burn));
		TestTrue(TEXT("the freeze is active"), Status->HasEffect(Freeze));
		TestTrue(TEXT("movement blocked by the freeze"), Status->IsMovementBlocked());
		TestEqual(TEXT("the burn announced no end"), Heard->CountEnded(Burn), 0);

		TickFor(4.5f); // 6.0 s since the burn started: the burn is over, the freeze (applied at 1.5 s, 3 s long) too
		TestEqual(TEXT("the burn dealt all its 5 ticks"), Damage->Hits.Num(), 5);
		TestEqual(TEXT("the burn ended once, at its own end"), Heard->CountEnded(Burn), 1);
		TestEqual(TEXT("the freeze ended once"), Heard->CountEnded(Freeze), 1);
		TestFalse(TEXT("nothing is left"), Status->IsMovementBlocked());
	});

	// Edge case: "un effet ne s'annule pas lui-meme".
	// Mutation: the cancellation loop does not skip the effect being applied -> the burn is removed then added (an Ended before its Started,
	//           and a refresh instead of a first application) -> the event lines turn red.
	It("Edge: a self-referencing CancelsEffects is ignored", [this]()
	{
		if (!SpawnVictim(false)) { return; }
		UStatusEffectDefinition* Burn = MakeDef(5.0f, 1.0f, 10.0f, false, false);
		Burn->CancelsEffects.Add(Burn);

		TestTrue(TEXT("apply"), Status->ApplyEffect(Burn, nullptr, nullptr));
		TestTrue(TEXT("the effect is active"), Status->HasEffect(Burn));
		TestEqual(TEXT("one OnEffectStarted"), Heard->CountStarted(Burn), 1);
		TestEqual(TEXT("no OnEffectEnded"), Heard->CountEnded(Burn), 0);
		TestEqual(TEXT("exactly one announcement"), Heard->Events.Num(), 1);

		TickFor(1.5f);
		Status->ApplyEffect(Burn, nullptr, nullptr);
		TestEqual(TEXT("a refresh of a self-referencing effect announces nothing either"), Heard->Events.Num(), 1);
		TestTrue(TEXT("still active"), Status->HasEffect(Burn));
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// Criterion 6: death during the burn.
	// Mutation (critical): the component keeps ticking or applying damage after the fatal tick (no IsValid(this) guard, ticks queued inside
	//           the same frame) -> the hit count passes 2 or the engine crashes; OnDeath heard twice -> the death line turns red;
	//           ApplyEffect accepts an owner that is being destroyed -> the last line turns red.
	It("Criterion 6: a burn that kills its owner stops at the fatal tick with one OnDeath and a destroyed owner refuses new effects", [this]()
	{
		if (!SpawnVictim(true)) { return; }
		UStatusEffectComponent* DyingStatus = Status; // read again after the Destroy: the raw pointer is still valid until the next GC
		AController* Controller = SpawnController();
		UStatusEffectDefinition* Deadly = MakeDef(5.0f, 1.0f, 60.0f, false, false);
		UStatusEffectDefinition* Freeze = MakeDef(3.0f, 0.0f, 0.0f, true, true);
		TWeakObjectPtr<ATestStatusVictim> WeakVictim = Victim;

		TestTrue(TEXT("apply a burn that kills in two ticks (100 -> 40 -> dead)"), DyingStatus->ApplyEffect(Deadly, nullptr, Controller));
		const bool bDestroyed = StatusEffectTest::TickUntil(*Wrapper, [&WeakVictim]() { return !WeakVictim.IsValid(); }, 4.0f);
		TestTrue(TEXT("the owner was destroyed by its own death"), bDestroyed);
		if (!bDestroyed) { return; }
		TestEqual(TEXT("two hits: the second one is fatal"), Damage->Hits.Num(), 2);
		TestEqual(TEXT("OnDeath heard exactly once"), Damage->DeathCount, 1);
		TestEqual(TEXT("OnDestroyed heard exactly once"), Damage->DestroyedCount, 1);

		// The owner is destroyed (its component is not collected yet: no tick ran since).
		TestFalse(TEXT("ApplyEffect on a destroyed owner is refused"), DyingStatus->ApplyEffect(Freeze, nullptr, nullptr));

		TickFor(3.0f);
		TestEqual(TEXT("no damage after the death (the burn had 3 ticks left)"), Damage->Hits.Num(), 2);
		TestEqual(TEXT("OnDeath still heard once"), Damage->DeathCount, 1);
		TestEqual(TEXT("the destruction of the owner announced no end of effect"), Heard->CountEnded(Deadly), 0);
	});

	// Death/destruction from outside in the middle of an effect: EndPlay empties the effects without announcing.
	// Mutation: the tick stays active on a destroyed owner (damage keeps being applied) -> the hit count line turns red; EndPlay broadcasts
	//           OnEffectEnded for each effect (listeners of a dying actor are called back) -> the Ended line turns red.
	It("Criterion 6: an owner destroyed in the middle of a burn gets no more damage and no OnEffectEnded", [this]()
	{
		if (!SpawnVictim(false)) { return; }
		UStatusEffectDefinition* Burn = MakeDef(5.0f, 1.0f, 10.0f, false, false);
		UStatusEffectDefinition* Freeze = MakeDef(3.0f, 0.0f, 0.0f, true, true);
		UStatusEffectComponent* DyingStatus = Status;

		TestTrue(TEXT("harness: burn and freeze active"), DyingStatus->ApplyEffect(Burn, nullptr, nullptr) && DyingStatus->ApplyEffect(Freeze, nullptr, nullptr));
		TickFor(1.5f);
		TestEqual(TEXT("harness: one tick so far"), Damage->Hits.Num(), 1);

		Victim->Destroy();
		TestFalse(TEXT("ApplyEffect on an owner being destroyed is refused"), DyingStatus->ApplyEffect(Freeze, nullptr, nullptr));

		TickFor(4.0f);
		TestEqual(TEXT("no damage after the destruction"), Damage->Hits.Num(), 1);
		TestEqual(TEXT("EndPlay announced no end: burn"), Heard->CountEnded(Burn), 0);
		TestEqual(TEXT("EndPlay announced no end: freeze"), Heard->CountEnded(Freeze), 0);
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
