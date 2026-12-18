// Automation Specs for the effect of a status on an enemy soldier (item 11: docs/specs/item-11-freeze-fire.md, removed at merge):
// AEnemyAIController while blocked (Transit, Engage, attack timer) and the burn that kills a real soldier.
// Written from the spec only; the controller keeps no public view of DistanceAlongSpline / bIsMovingToTarget (plain C++ members, not
// reflected), so the tests observe their consequences: the position, the chosen target, the move requests of the seam, the claims.
//
// Worlds: bare FTestWorldWrapper Game world. Soldiers are ATestStatusSoldier (flying, no NavMesh, Engage move seam of EnemyTestActors.h,
// whose StopMovement can report the abort synchronously like a real move in progress). Layout as in EnemyTargetReservationSpec.cpp:
// zone centred on (4000, 0), X in [2000, 6000]; a soldier spawned at the origin follows its spline then chooses a target in the zone.
// Time advances by steps of 0.05 s.
//
// Assumption not stated by the spec: during a Transit the DistanceAlongSpline advances at about MoveSpeed (300 u/s); the Transit test
// relies on a spline short enough that an advancing distance would reach its end (Engage, target chosen) while the soldier is frozen.

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/StatusEffectTestHelpers.h"
#include "Tests/EnemyTestActors.h"
#include "Tests/EnemyTestHelpers.h"
#include "Base/BaseZone.h"
#include "Enemies/EnemyAIController.h"
#include "Enemies/EnemyPathSpline.h"
#include "Enemies/EnemySoldier.h"
#include "Enemies/EnemyTargetSubsystem.h"
#include "CollisionChannels.h"
#include "Components/CapsuleComponent.h"
#include "Engine/EngineTypes.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Health/HealthComponent.h"
#include "StatusEffects/StatusEffectComponent.h"
#include "StatusEffects/StatusEffectDefinition.h"
#include "UObject/StrongObjectPtr.h"
#include "Tests/AutomationCommon.h"

BEGIN_DEFINE_SPEC(FEnemyStatusSpec, "SpookySpores.StatusEffects.Enemy",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

	TUniquePtr<FTestWorldWrapper> Wrapper;
	UWorld* World = nullptr;
	bool bWorldReady = false;
	TArray<TStrongObjectPtr<UObject>> Keep;
	TStrongObjectPtr<UStatusDamageRecorder> Recorder;

	bool RequireWorld();
	void TickFor(float Seconds);
	bool TickUntil(TFunctionRef<bool()> Condition, float MaxSeconds);
	UStatusEffectDefinition* MakeDef(float Duration, float Interval, float TickDamage, bool bMove, bool bAttack);
	ABaseZone* SpawnZone(const FVector& Center, const FVector& Scale);
	ABaseZone* SpawnLayoutZone();
	ATestDestructible* SpawnTarget(const FVector& Location);
	ATestStatusSoldier* SpawnSoldier(const FVector& Location, double SplineLength);
	// Spawns a soldier and ticks until it has chosen a target. Null (and an error) when it never does.
	ATestStatusSoldier* SpawnChosenSoldier(const FVector& Location, double SplineLength);
	UEnemyTargetSubsystem* Claims() const;
	static ATestStatusAIController* SeamOf(const APawn* Soldier);
	static AEnemyAIController* ControllerOf(const APawn* Soldier);
	// Shared body of the "frozen in range" tests: Effect must block attacks.
	void RunFrozenInRange(UStatusEffectDefinition* Effect);

END_DEFINE_SPEC(FEnemyStatusSpec)

bool FEnemyStatusSpec::RequireWorld()
{
	if (!bWorldReady)
	{
		AddError(TEXT("Test world could not be created or started: harness problem, the assertions of this test did not run."));
	}
	return bWorldReady;
}

void FEnemyStatusSpec::TickFor(float Seconds)
{
	StatusEffectTest::TickFor(*Wrapper, Seconds);
}

bool FEnemyStatusSpec::TickUntil(TFunctionRef<bool()> Condition, float MaxSeconds)
{
	return StatusEffectTest::TickUntil(*Wrapper, Condition, MaxSeconds);
}

UStatusEffectDefinition* FEnemyStatusSpec::MakeDef(float Duration, float Interval, float TickDamage, bool bMove, bool bAttack)
{
	return StatusEffectTest::MakeDefinition(Keep, Duration, Interval, TickDamage, bMove, bAttack);
}

ABaseZone* FEnemyStatusSpec::SpawnZone(const FVector& Center, const FVector& Scale)
{
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ABaseZone* Zone = World->SpawnActor<ABaseZone>(ABaseZone::StaticClass(), FTransform(Center), Params);
	if (Zone != nullptr) { Zone->GetZoneBox()->SetWorldScale3D(Scale); }
	return Zone;
}

ABaseZone* FEnemyStatusSpec::SpawnLayoutZone()
{
	return SpawnZone(FVector(4000.0, 0.0, 0.0), FVector(4.0, 2.0, 1.0));
}

ATestDestructible* FEnemyStatusSpec::SpawnTarget(const FVector& Location)
{
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	return World->SpawnActor<ATestDestructible>(ATestDestructible::StaticClass(), FTransform(Location), Params);
}

ATestStatusSoldier* FEnemyStatusSpec::SpawnSoldier(const FVector& Location, double SplineLength)
{
	AEnemyPathSpline* Spline = EnemyTest::SpawnSpline(World, Location, FVector(1.0, 0.0, 0.0), SplineLength);
	if (!TestNotNull(TEXT("harness: spline spawned"), Spline)) { return nullptr; }
	// Same sequence as the wave spawner: the spline is set before FinishSpawning so OnPossess sees it.
	ATestStatusSoldier* Soldier = World->SpawnActorDeferred<ATestStatusSoldier>(ATestStatusSoldier::StaticClass(), FTransform(Location), nullptr,
		nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!TestNotNull(TEXT("harness: soldier spawned"), Soldier)) { return nullptr; }
	Soldier->SetPathSplineActor(Spline);
	Soldier->FinishSpawning(FTransform(Location));
	Soldier->GetCharacterMovement()->SetMovementMode(MOVE_Flying);
	return Soldier;
}

ATestStatusSoldier* FEnemyStatusSpec::SpawnChosenSoldier(const FVector& Location, double SplineLength)
{
	ATestStatusSoldier* Soldier = SpawnSoldier(Location, SplineLength);
	if (Soldier == nullptr) { return nullptr; }
	const AEnemyAIController* Controller = ControllerOf(Soldier);
	if (!TestNotNull(TEXT("harness: the soldier is possessed by the status test controller"), SeamOf(Soldier))) { return nullptr; }
	if (!TestTrue(TEXT("harness: the soldier chose a target"), TickUntil([Controller]() { return Controller->GetCurrentTarget() != nullptr; }, 30.0f)))
	{
		return nullptr;
	}
	return Soldier;
}

UEnemyTargetSubsystem* FEnemyStatusSpec::Claims() const
{
	return World->GetSubsystem<UEnemyTargetSubsystem>();
}

ATestStatusAIController* FEnemyStatusSpec::SeamOf(const APawn* Soldier)
{
	return (Soldier != nullptr) ? Cast<ATestStatusAIController>(Soldier->GetController()) : nullptr;
}

AEnemyAIController* FEnemyStatusSpec::ControllerOf(const APawn* Soldier)
{
	return (Soldier != nullptr) ? Cast<AEnemyAIController>(Soldier->GetController()) : nullptr;
}

void FEnemyStatusSpec::RunFrozenInRange(UStatusEffectDefinition* Effect)
{
	if (!RequireWorld()) { return; }
	if (!TestNotNull(TEXT("harness: zone"), SpawnZone(FVector(130.0, 0.0, 0.0), FVector::OneVector))) { return; }
	// The soldier spline ends at X = 60 and the target box starts at X = 80: in attack range from the choice, no move request.
	ATestDestructible* Target = SpawnTarget(FVector(130.0, 0.0, 0.0));
	if (Target == nullptr) { return; }
	ATestStatusSoldier* Soldier = SpawnChosenSoldier(FVector::ZeroVector, 60.0);
	if (Soldier == nullptr) { return; }
	ATestStatusAIController* Seam = SeamOf(Soldier);
	UStatusEffectComponent* Status = Soldier->FindComponentByClass<UStatusEffectComponent>();
	if (!TestNotNull(TEXT("harness: the soldier carries a status effect component"), Status)) { return; }

	if (!TestTrue(TEXT("precondition: the soldier attacks"), TickUntil([Target]() { return Target->GetHealthPercent() < 1.0f; }, 30.0f))) { return; }
	const float HealthBefore = Target->GetHealthPercent();
	const double Interval = Soldier->GetAttackInterval();
	if (!TestTrue(TEXT("harness: a usable attack interval shorter than the effect"), Interval > 0.1 && Interval < 2.5)) { return; }
	if (!TestTrue(TEXT("harness: the target survives the whole test"), HealthBefore > 0.5f)) { return; }
	const AActor* TargetBefore = Seam->GetCurrentTarget();

	TestTrue(TEXT("harness: apply the effect"), Status->ApplyEffect(Effect, nullptr, nullptr));
	// The effect lasts 3 s: the timer of the attack fires at least once while it is active (interval < 2.5 s).
	TickFor(2.8f);
	TestTrue(TEXT("the effect is still active at the end of the observation"), Status->IsAttackBlocked());
	TestEqual(TEXT("Attack was never applied during the effect: the target kept its health"), Target->GetHealthPercent(), HealthBefore);
	TestTrue(TEXT("the target did not change during the effect"), Seam->GetCurrentTarget() == TargetBefore);
	TestEqual(TEXT("the reservation did not change during the effect"), Claims()->GetClaimCount(Target), 1);
	TestEqual(TEXT("an in-range soldier sent no move request"), Seam->RequestedTargets.Num(), 0);

	// The timer was kept: the hits resume within one interval of the end, without a new target or claim.
	TestTrue(TEXT("the effect ends"), TickUntil([Status]() { return !Status->IsAttackBlocked(); }, 0.5f));
	const bool bResumed = TickUntil([Target, HealthBefore]() { return Target->GetHealthPercent() < HealthBefore; }, static_cast<float>(Interval) + 0.3f);
	TestTrue(TEXT("the attacks resume within one interval after the effect"), bResumed);
	TestTrue(TEXT("same target after the effect"), Seam->GetCurrentTarget() == TargetBefore);
	TestEqual(TEXT("same reservation after the effect"), Claims()->GetClaimCount(Target), 1);
}

void FEnemyStatusSpec::Define()
{
	BeforeEach([this]()
	{
		Keep.Reset();
		Recorder.Reset(NewObject<UStatusDamageRecorder>(GetTransientPackage()));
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
		Recorder.Reset();
		Keep.Reset();
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// The soldier carries the component with no Blueprint work ("sous-objet par defaut de AEnemySoldier").
	// Mutation: the component is not created by the C++ soldier constructor -> the NotNull line turns red; its tick is left on -> the tick line.
	It("Criterion 7: a soldier carries a status effect component by default with its tick off", [this]()
	{
		if (!RequireWorld()) { return; }
		ATestStatusSoldier* Soldier = SpawnSoldier(FVector::ZeroVector, 6000.0);
		if (Soldier == nullptr) { return; }
		const UStatusEffectComponent* Status = Soldier->FindComponentByClass<UStatusEffectComponent>();
		if (!TestNotNull(TEXT("the soldier has a UStatusEffectComponent"), Status)) { return; }
		TestFalse(TEXT("nothing is active: not blocked"), Status->IsMovementBlocked() || Status->IsAttackBlocked());
		TestFalse(TEXT("the tick is off while no effect is active"), Status->IsComponentTickEnabled());
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// Capsule seen by the aiming trace: the capsule is of object type Interactable (the type, never the profile name: PhysicsInteractable
	// is a redirector) AND an object-type trace on that channel hits this very soldier. No tick: the soldier stays where it spawned.
	// Mutation (critical): the constructor line setting the capsule object type is removed (the capsule is a Pawn again) -> both the
	// object-type line and the trace line turn red (the trace hits nothing); the type is set on the mesh instead of the capsule -> idem
	//           for the capsule line; the trace is "hit anything" -> impossible here: the hit actor must be the soldier itself.
	It("Item 11: the capsule of a fresh soldier is an Interactable object and an Interactable trace hits the soldier", [this]()
	{
		if (!RequireWorld()) { return; }
		ATestStatusSoldier* Soldier = SpawnSoldier(FVector::ZeroVector, 6000.0);
		if (Soldier == nullptr) { return; }
		const UCapsuleComponent* Capsule = Soldier->GetCapsuleComponent();
		if (!TestNotNull(TEXT("the soldier has a capsule"), Capsule)) { return; }
		TestEqual(TEXT("the capsule object type is Interactable"), Capsule->GetCollisionObjectType(), static_cast<ECollisionChannel>(COLLISION_INTERACTABLE));
		TestTrue(TEXT("harness: the capsule answers queries"), Capsule->GetCollisionEnabled() != ECollisionEnabled::NoCollision
			&& Capsule->GetCollisionEnabled() != ECollisionEnabled::PhysicsOnly);

		// Horizontal line through the capsule centre, from 300 u on one side to 300 u on the other: it must cross the capsule.
		const FVector Centre = Capsule->GetComponentLocation();
		FHitResult Hit;
		const bool bHit = World->LineTraceSingleByObjectType(Hit, Centre - FVector(300.0, 0.0, 0.0), Centre + FVector(300.0, 0.0, 0.0),
			FCollisionObjectQueryParams(COLLISION_INTERACTABLE));
		TestTrue(TEXT("the Interactable object trace hits something"), bHit);
		TestTrue(TEXT("and what it hits is the soldier"), Hit.GetActor() == Soldier);
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// Criterion 7, Transit: a frozen soldier neither moves nor advances along its spline; it goes on afterwards.
	// The spline is short (400) and the zone has a target: if the guard did not stop the Transit logic, the distance along the spline would
	// keep advancing during the freeze (about 300 u/s, so well past 400 within the 2.6 s observed, even at half speed or with a slow start),
	// reach the end and the soldier would enter Engage and CHOOSE a target while frozen.
	// Mutation (critical): the frozen soldier still advances DistanceAlongSpline (guard placed after TickTransit, or only the movement input
	//           is cut) -> it reaches Engage while frozen: the "no target during the freeze" line turns red; the soldier is not stopped
	//           (StopMovementImmediately missing, momentum kept) -> the position or velocity lines turn red; the blocked flag is not read
	//           at all -> everything turns red; the guard never lets go (no resume) -> the resume lines turn red.
	It("Criterion 7: a soldier frozen in Transit keeps its position and spline progress then resumes", [this]()
	{
		if (!RequireWorld()) { return; }
		if (!TestNotNull(TEXT("harness: zone"), SpawnLayoutZone())) { return; }
		ATestDestructible* Target = SpawnTarget(FVector(2500.0, 0.0, 0.0));
		if (Target == nullptr) { return; }
		ATestStatusSoldier* Soldier = SpawnSoldier(FVector::ZeroVector, 400.0);
		ATestStatusAIController* Seam = SeamOf(Soldier);
		if (!TestNotNull(TEXT("harness: soldier with the status test controller"), Seam)) { return; }
		UStatusEffectComponent* Status = Soldier->FindComponentByClass<UStatusEffectComponent>();
		if (!TestNotNull(TEXT("harness: status component"), Status)) { return; }
		UStatusEffectDefinition* Freeze = MakeDef(3.0f, 0.0f, 0.0f, true, true);

		TickFor(0.5f);
		const double StartX = Soldier->GetActorLocation().X;
		TestTrue(*FString::Printf(TEXT("harness: the soldier walks its spline before the freeze (X = %.1f)"), StartX), StartX > 50.0);
		TestNull(TEXT("harness: still in Transit (no target yet)"), Seam->GetCurrentTarget());

		TestTrue(TEXT("apply the freeze"), Status->ApplyEffect(Freeze, nullptr, nullptr));
		TickFor(0.1f); // one or two frames to settle the momentum
		const FVector Frozen = Soldier->GetActorLocation();
		TestTrue(TEXT("the freeze zeroed the velocity"), Soldier->GetCharacterMovement()->Velocity.SizeSquared() < 1.0);

		TickFor(2.5f); // up to about 2.6 s of the 3 s
		TestTrue(TEXT("still frozen"), Status->IsMovementBlocked());
		const FVector After = Soldier->GetActorLocation();
		TestTrue(*FString::Printf(TEXT("the position did not change during the freeze (moved %.2f u)"), FVector::Dist(Frozen, After)), FVector::Dist(Frozen, After) < 1.0);
		TestTrue(TEXT("the velocity is still zero"), Soldier->GetCharacterMovement()->Velocity.SizeSquared() < 1.0);
		TestNull(TEXT("no target was chosen during the freeze: the spline progress did not advance to its end"), Seam->GetCurrentTarget());
		TestEqual(TEXT("no move request during the freeze"), Seam->RequestedTargets.Num(), 0);

		// After the end of the freeze the soldier walks again.
		TestTrue(TEXT("the freeze ends"), TickUntil([Status]() { return !Status->IsMovementBlocked(); }, 1.0f));
		const double ThawX = Soldier->GetActorLocation().X;
		TickFor(0.5f);
		TestTrue(*FString::Printf(TEXT("the soldier resumes its walk (X %.1f -> %.1f)"), ThawX, Soldier->GetActorLocation().X),
			Soldier->GetActorLocation().X > ThawX + 30.0);
		TestTrue(TEXT("and the Transit still ends in Engage (a target is chosen)"), TickUntil([Seam]() { return Seam->GetCurrentTarget() != nullptr; }, 8.0f));
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// Criterion 7, Engage in motion: the flag "move requested" goes down BEFORE StopMovement. The seam makes StopMovement report the abort
	// synchronously (as a real move in progress does): with the flag still up the production handler would treat the abort as a failed move
	// (target excluded, claim released, Error logged) instead of ignoring it.
	// Mutation (critical): bIsMovingToTarget is lowered after StopMovement (or not at all) -> the synchronous callback finds the flag up:
	//           the target is dropped (claim 0, target changes) or an unexpected Error fails the test; the guard does not stop the
	//           Engage logic -> new move requests during the freeze (the request count turns red); the flag is never lowered -> no new
	//           request after the thaw (the "asks again" line turns red).
	It("Criterion 7: a soldier frozen in Engage on the move keeps target and claim then asks again after the thaw", [this]()
	{
		if (!RequireWorld()) { return; }
		if (!TestNotNull(TEXT("harness: zone"), SpawnLayoutZone())) { return; }
		ATestDestructible* Target = SpawnTarget(FVector(2500.0, 0.0, 0.0));
		if (Target == nullptr) { return; }
		ATestStatusSoldier* Soldier = SpawnChosenSoldier(FVector::ZeroVector, 60.0);
		if (Soldier == nullptr) { return; }
		ATestStatusAIController* Seam = SeamOf(Soldier);
		UStatusEffectComponent* Status = Soldier->FindComponentByClass<UStatusEffectComponent>();
		if (!TestNotNull(TEXT("harness: status component"), Status)) { return; }
		UStatusEffectDefinition* Freeze = MakeDef(3.0f, 0.0f, 0.0f, true, true);

		TickFor(StatusEffectTest::TickStep);
		if (!TestEqual(TEXT("precondition: one move request towards the target"), Seam->RequestedTargets.Num(), 1)) { return; }
		TestTrue(TEXT("precondition: the target is the only one"), Seam->GetCurrentTarget() == Target);
		TestEqual(TEXT("precondition: one claim"), Claims()->GetClaimCount(Target), 1);

		// Momentum to be killed, and a move "in progress" whose abort is reported inside StopMovement.
		Soldier->GetCharacterMovement()->Velocity = FVector(1000.0, 0.0, 0.0);
		Seam->bReportAbortSynchronously = true;
		TestTrue(TEXT("apply the freeze"), Status->ApplyEffect(Freeze, nullptr, nullptr));
		TickFor(StatusEffectTest::TickStep);
		TestTrue(TEXT("the freeze asked the controller to stop the move"), Seam->StopCalls >= 1);
		TestTrue(TEXT("the velocity was zeroed"), Soldier->GetCharacterMovement()->Velocity.SizeSquared() < 1.0);
		TestTrue(TEXT("the target is kept (the synchronous abort was not read as an unreachable target)"), Seam->GetCurrentTarget() == Target);
		TestEqual(TEXT("the reservation is kept"), Claims()->GetClaimCount(Target), 1);

		TickFor(2.4f);
		TestTrue(TEXT("still frozen"), Status->IsMovementBlocked());
		TestEqual(TEXT("no new move request during the freeze"), Seam->RequestedTargets.Num(), 1);
		TestTrue(TEXT("same target during the freeze"), Seam->GetCurrentTarget() == Target);
		TestEqual(TEXT("same reservation during the freeze"), Claims()->GetClaimCount(Target), 1);

		// After the thaw the Engage logic asks again by itself (the move flag is down), once.
		Seam->bReportAbortSynchronously = false;
		TestTrue(TEXT("the freeze ends"), TickUntil([Status]() { return !Status->IsMovementBlocked(); }, 1.0f));
		TestTrue(TEXT("a new move request is sent after the thaw"), TickUntil([Seam]() { return Seam->RequestedTargets.Num() >= 2; }, 1.0f));
		TickFor(1.0f);
		TestEqual(TEXT("exactly one new request"), Seam->RequestedTargets.Num(), 2);
		TestTrue(TEXT("towards the same target"), Seam->RequestedTargets.Last().Get() == Target);
		TestEqual(TEXT("same reservation after the thaw"), Claims()->GetClaimCount(Target), 1);
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// Criterion 8: attack skipped while frozen, same target and reservation afterwards.
	// Mutation (critical): HandleAttackTimer does not read IsAttackBlocked (the target loses health during the freeze); the skipped hit
	//           cancels the timer for good (no resume: the resume line turns red); the freeze releases the claim or changes the target
	//           (the claim and target lines turn red).
	It("Criterion 8: a frozen soldier in range deals no damage then resumes on the same target and claim", [this]()
	{
		UStatusEffectDefinition* Freeze = MakeDef(3.0f, 0.0f, 0.0f, true, true);
		RunFrozenInRange(Freeze);
	});

	// The attack timer reads the ATTACK flag (not the movement one): an effect that blocks attacks only stops the hits too.
	// Mutation: HandleAttackTimer reads IsMovementBlocked instead of IsAttackBlocked (works with a freeze, fails with this effect).
	It("Criterion 8: an effect that blocks attacks only also stops the hits of a soldier in range", [this]()
	{
		UStatusEffectDefinition* AttackOnly = MakeDef(3.0f, 0.0f, 0.0f, false, true);
		RunFrozenInRange(AttackOnly);
	});

	// An effect that blocks movement only leaves the soldier hitting.
	// Mutation: HandleAttackTimer reads IsMovementBlocked -> the target keeps its health, the line turns red.
	It("Criterion 8: an effect that blocks movement only does not stop the hits of a soldier in range", [this]()
	{
		if (!RequireWorld()) { return; }
		if (!TestNotNull(TEXT("harness: zone"), SpawnZone(FVector(130.0, 0.0, 0.0), FVector::OneVector))) { return; }
		ATestDestructible* Target = SpawnTarget(FVector(130.0, 0.0, 0.0));
		if (Target == nullptr) { return; }
		ATestStatusSoldier* Soldier = SpawnChosenSoldier(FVector::ZeroVector, 60.0);
		if (Soldier == nullptr) { return; }
		UStatusEffectComponent* Status = Soldier->FindComponentByClass<UStatusEffectComponent>();
		if (!TestNotNull(TEXT("harness: status component"), Status)) { return; }
		if (!TestTrue(TEXT("precondition: the soldier attacks"), TickUntil([Target]() { return Target->GetHealthPercent() < 1.0f; }, 30.0f))) { return; }
		const float HealthBefore = Target->GetHealthPercent();
		const double Interval = Soldier->GetAttackInterval();
		if (!TestTrue(TEXT("harness: the target survives"), HealthBefore > 0.5f && Interval > 0.1 && Interval < 2.5)) { return; }

		UStatusEffectDefinition* MoveOnly = MakeDef(3.0f, 0.0f, 0.0f, true, false);
		TestTrue(TEXT("apply the movement-only effect"), Status->ApplyEffect(MoveOnly, nullptr, nullptr));
		TestTrue(TEXT("the soldier keeps hitting during the movement-only effect"),
			TickUntil([Target, HealthBefore]() { return Target->GetHealthPercent() < HealthBefore; }, static_cast<float>(Interval) + 0.3f));
		TestTrue(TEXT("the effect is still active when the hit lands"), Status->IsMovementBlocked());
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// Criterion 6, edge "brulure tuant le dernier soldat": a burn that kills a REAL soldier: OnDeath -> Destroy once, no crash, no damage after.
	// Mutation (critical): the component keeps applying damage or touching its state after the fatal tick (no IsValid(this) guard) -> a
	//           crash, or a hit count above 2; the destruction is announced twice (Destroy called again, or the death handled twice) ->
	//           the OnDestroyed / OnDeath lines turn red; the soldier is not destroyed by the burn death -> the destroyed line turns red.
	It("Criterion 6: a burn that kills a soldier destroys it once with one death and no later damage", [this]()
	{
		if (!RequireWorld()) { return; }
		ATestStatusSoldier* Soldier = SpawnSoldier(FVector::ZeroVector, 6000.0);
		if (Soldier == nullptr) { return; }
		UStatusEffectComponent* Status = Soldier->FindComponentByClass<UStatusEffectComponent>();
		UHealthComponent* Health = Soldier->FindComponentByClass<UHealthComponent>();
		if (!TestTrue(TEXT("harness: the soldier has a status component and a health component"), Status != nullptr && Health != nullptr)) { return; }
		TWeakObjectPtr<ATestStatusSoldier> WeakSoldier = Soldier;
		Soldier->OnTakeAnyDamage.AddDynamic(Recorder.Get(), &UStatusDamageRecorder::HandleDamage);
		Soldier->OnDestroyed.AddDynamic(Recorder.Get(), &UStatusDamageRecorder::HandleDestroyed);
		Health->OnDeath.AddDynamic(Recorder.Get(), &UStatusDamageRecorder::HandleDeath);

		// The default health is 100 and the burn takes 60 per tick: dead on the second tick (the 5 s duration has 3 ticks left).
		UStatusEffectDefinition* Deadly = MakeDef(5.0f, 1.0f, 60.0f, false, false);
		TestTrue(TEXT("apply the lethal burn"), Status->ApplyEffect(Deadly, nullptr, nullptr));
		const bool bGone = TickUntil([&WeakSoldier]() { return !WeakSoldier.IsValid(); }, 4.0f);
		TestTrue(TEXT("the soldier is destroyed by its death"), bGone);
		TestEqual(TEXT("two hits, the second one fatal"), Recorder->Hits.Num(), 2);
		TestEqual(TEXT("OnDeath heard once"), Recorder->DeathCount, 1);
		TestEqual(TEXT("OnDestroyed heard once"), Recorder->DestroyedCount, 1);

		TickFor(4.0f);
		TestEqual(TEXT("no damage after the death"), Recorder->Hits.Num(), 2);
		TestEqual(TEXT("still one OnDestroyed"), Recorder->DestroyedCount, 1);
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
