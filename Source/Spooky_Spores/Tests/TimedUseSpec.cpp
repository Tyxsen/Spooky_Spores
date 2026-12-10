// Automation Spec for UTimedUseComponent (item 9b, docs/specs/equippable-items-1-use.md, removed at merge): the "in the middle of a use" state
// of a pawn (a drink): one use at a time, ended by a timer, cancelled by Cancel / an active slot change / EndPlay, movement lock derived from
// the state. Written from the spec ("API exposee", "Comportement", criteria 5 and 6) and the public header of the component.
// World: CursorTest::FFixture (BeginPlay done, hotbar subsystem), the pawn is ATestTimedUsePawn (Tests/ItemUseTestHelpers.h). The world is
// ticked by steps of 0.1 s and the durations are short (0.35 s: never a multiple of the step, so no float boundary).
// Every test lists its mutation: the change of behaviour that must turn it red.

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/ItemUseTestHelpers.h"
#include "Inventory/HotbarSubsystem.h"
#include "Items/TimedUseComponent.h"
#include "Engine/World.h"
#include "UObject/StrongObjectPtr.h"
#include "Tests/AutomationCommon.h"

BEGIN_DEFINE_SPEC(FTimedUseSpec, "SpookySpores.ItemUse.TimedUse",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

	CursorTest::FFixture Fx;
	bool bReady = false;
	TStrongObjectPtr<UTimedUseTestListener> Listener;
	ATestTimedUsePawn* Pawn = nullptr;
	// Incremented by the completion delegates handed to Begin.
	int32 FirstCompleted = 0;
	int32 SecondCompleted = 0;

	bool RequireReady();
	// Spawns the pawn and listens to its component.
	bool SpawnPawn();
	FSimpleDelegate CountInto(int32* Counter);
	void Advance(int32 Steps);

END_DEFINE_SPEC(FTimedUseSpec)

bool FTimedUseSpec::RequireReady()
{
	if (!bReady)
	{
		AddError(TEXT("Test world unavailable: harness problem, the assertions of this test did not run."));
	}
	return bReady;
}

bool FTimedUseSpec::SpawnPawn()
{
	if (!RequireReady())
	{
		return false;
	}
	Pawn = Fx.World->SpawnActor<ATestTimedUsePawn>(ATestTimedUsePawn::StaticClass(), FTransform::Identity);
	if (!TestNotNull(TEXT("harness: pawn spawned"), Pawn) || !TestNotNull(TEXT("harness: the pawn carries a timed use component"), Pawn->TimedUse.Get()))
	{
		return false;
	}
	Pawn->TimedUse->OnTimedUseStarted.AddDynamic(Listener.Get(), &UTimedUseTestListener::HandleStarted);
	Pawn->TimedUse->OnTimedUseFinished.AddDynamic(Listener.Get(), &UTimedUseTestListener::HandleFinished);
	return true;
}

FSimpleDelegate FTimedUseSpec::CountInto(int32* Counter)
{
	return FSimpleDelegate::CreateLambda([Counter]()
	{
		++(*Counter);
	});
}

void FTimedUseSpec::Advance(int32 Steps)
{
	ItemUseTest::Advance(*Fx.Wrapper, Steps);
}

void FTimedUseSpec::Define()
{
	BeforeEach([this]()
	{
		FirstCompleted = 0;
		SecondCompleted = 0;
		Pawn = nullptr;
		Listener.Reset(NewObject<UTimedUseTestListener>(GetTransientPackage()));
		bReady = Fx.Begin(*this, 4, 10);
	});

	AfterEach([this]()
	{
		Pawn = nullptr;
		Listener.Reset();
		Fx.End();
		bReady = false;
	});

	// Spec: "timer C++, delegues OnTimedUseStarted / OnTimedUseFinished(bool bCompleted)". The callback runs at the end, once.
	// Mutation (critical): the timer is not started (or runs on the wrong duration) -> the "completed" lines turn red; the callback runs
	//           at Begin (not at the end) -> the first "not yet" line turns red; Finished(true) is not sent or sent twice -> red.
	It("Criterion 5: Begin starts a use that completes once after its duration", [this]()
	{
		if (!SpawnPawn()) { return; }
		TestTrue(TEXT("Begin accepts the use"), Pawn->TimedUse->Begin(0.35f, CountInto(&FirstCompleted)));
		TestTrue(TEXT("busy"), Pawn->TimedUse->IsBusy());
		TestEqual(TEXT("OnTimedUseStarted once"), Listener->StartedCount, 1);
		TestEqual(TEXT("the callback did not run at Begin"), FirstCompleted, 0);

		Advance(2);
		TestTrue(TEXT("still busy before the duration"), Pawn->TimedUse->IsBusy());
		TestEqual(TEXT("the callback has not run yet"), FirstCompleted, 0);
		TestEqual(TEXT("nothing finished yet"), Listener->Finished.Num(), 0);

		ItemUseTest::AdvanceUntil(*Fx.Wrapper, [this]() { return !Pawn->TimedUse->IsBusy(); });
		TestFalse(TEXT("not busy any more"), Pawn->TimedUse->IsBusy());
		TestEqual(TEXT("the callback ran once"), FirstCompleted, 1);
		TestEqual(TEXT("OnTimedUseFinished(true) once"), Listener->CountFinished(true), 1);
		TestEqual(TEXT("and no cancel"), Listener->CountFinished(false), 0);

		Advance(5);
		TestEqual(TEXT("the callback never runs again"), FirstCompleted, 1);
		TestTrue(TEXT("a new use can start after the end"), Pawn->TimedUse->Begin(0.35f, CountInto(&SecondCompleted)));
	});

	// Spec: "Begin ... (false si deja occupe)". The refused use must not replace the callback nor restart the timer.
	// Mutation (critical): a second Begin replaces the running use -> the second callback runs and the first never does (both count lines red);
	//           it restarts the timer -> the "ended on time" line turns red; it returns true -> the first line turns red.
	It("Criterion 5: Begin while busy is refused and does not disturb the running use", [this]()
	{
		if (!SpawnPawn()) { return; }
		// Timing (a timer armed between two ticks of the test world fires up to 2 ticks late): a 0.6 s use armed at tick 0 ends at tick 8
		// (9 at worst). The refused Begin comes at tick 5; a timer restarted there would end around tick 13. The original use must be over
		// by tick 9 in total.
		TestTrue(TEXT("first Begin"), Pawn->TimedUse->Begin(0.6f, CountInto(&FirstCompleted)));
		Advance(5);
		TestFalse(TEXT("second Begin while busy is refused"), Pawn->TimedUse->Begin(0.6f, CountInto(&SecondCompleted), true));
		TestEqual(TEXT("a refused Begin announces nothing"), Listener->StartedCount, 1);
		TestFalse(TEXT("and does not turn the movement lock on"), Pawn->TimedUse->IsMovementBlocked());

		int32 Steps = 0;
		ItemUseTest::AdvanceUntil(*Fx.Wrapper, [this]() { return !Pawn->TimedUse->IsBusy(); }, 12, &Steps);
		TestTrue(*FString::Printf(TEXT("the first use ended on time (tick %d, 9 at most)"), 5 + Steps), 5 + Steps <= 9 && !Pawn->TimedUse->IsBusy());
		TestEqual(TEXT("the first callback ran"), FirstCompleted, 1);
		TestEqual(TEXT("the refused callback never runs"), SecondCompleted, 0);
	});

	// Header contract of Begin: "Duration (> 0) ... False if ... Duration <= 0" (not in the spec text: signature comment of the public header).
	// Mutation: a zero duration is accepted (a use that never ends or ends at once) -> the Begin lines turn red.
	It("Edge case: a zero or negative duration is refused and nothing starts", [this]()
	{
		if (!SpawnPawn()) { return; }
		TestFalse(TEXT("zero duration"), Pawn->TimedUse->Begin(0.0f, CountInto(&FirstCompleted)));
		TestFalse(TEXT("negative duration"), Pawn->TimedUse->Begin(-1.0f, CountInto(&FirstCompleted)));
		TestFalse(TEXT("not busy"), Pawn->TimedUse->IsBusy());
		TestEqual(TEXT("no OnTimedUseStarted"), Listener->StartedCount, 0);
		Advance(5);
		TestEqual(TEXT("no callback"), FirstCompleted, 0);
	});

	// Spec: Cancel() stops the use, OnTimedUseFinished(false), nothing consumed (the callback is the consumption).
	// Mutation (critical): Cancel runs the callback (it would heal / spend) -> the callback line turns red; the timer survives the cancel ->
	//           the callback runs later (the line after the long wait turns red); Finished(false) is not sent -> red; a stale busy state ->
	//           the "new use after a cancel" line turns red.
	It("Criterion 5: Cancel stops the use without running the callback and the use can start again", [this]()
	{
		if (!SpawnPawn()) { return; }
		TestTrue(TEXT("Begin"), Pawn->TimedUse->Begin(0.35f, CountInto(&FirstCompleted), true));
		Advance(1);
		Pawn->TimedUse->Cancel();
		TestFalse(TEXT("not busy after Cancel"), Pawn->TimedUse->IsBusy());
		TestFalse(TEXT("the movement lock is released by the cancel"), Pawn->TimedUse->IsMovementBlocked());
		TestEqual(TEXT("OnTimedUseFinished(false) once"), Listener->CountFinished(false), 1);
		TestEqual(TEXT("not completed"), Listener->CountFinished(true), 0);

		Advance(10);
		TestEqual(TEXT("the callback never runs, even long after the duration"), FirstCompleted, 0);
		TestEqual(TEXT("no late completion event"), Listener->Finished.Num(), 1);

		TestTrue(TEXT("a new use can start after a cancel"), Pawn->TimedUse->Begin(0.35f, CountInto(&SecondCompleted)));
		ItemUseTest::AdvanceUntil(*Fx.Wrapper, [this]() { return SecondCompleted >= 1; });
		TestEqual(TEXT("and it completes normally"), SecondCompleted, 1);
	});

	// Spec: "Does nothing if not busy". Mutation: Cancel always broadcasts -> a spurious Finished(false): red.
	It("Edge case: Cancel on an idle component does nothing", [this]()
	{
		if (!SpawnPawn()) { return; }
		Pawn->TimedUse->Cancel();
		TestEqual(TEXT("no event"), Listener->Finished.Num(), 0);
		TestFalse(TEXT("not busy"), Pawn->TimedUse->IsBusy());
	});

	// Spec: "IsMovementBlocked ... bBlocksMovement": the lock is derived from the state. A use that does not block (default) never blocks.
	// Mutation: the lock ignores the Begin flag (always on or always off) -> one of the first two lines turns red; the lock is a flag that is
	//           not cleared at the end -> the last line turns red.
	It("Criterion 6: the movement lock follows the Begin flag and ends with the use", [this]()
	{
		if (!SpawnPawn()) { return; }
		TestFalse(TEXT("idle: not blocked"), Pawn->TimedUse->IsMovementBlocked());

		Pawn->TimedUse->Begin(0.35f, CountInto(&FirstCompleted));
		TestTrue(TEXT("a use without the flag is busy"), Pawn->TimedUse->IsBusy());
		TestFalse(TEXT("but does not block the movement"), Pawn->TimedUse->IsMovementBlocked());
		Pawn->TimedUse->Cancel();

		Pawn->TimedUse->Begin(0.35f, CountInto(&FirstCompleted), true);
		TestTrue(TEXT("a use with the flag blocks the movement"), Pawn->TimedUse->IsMovementBlocked());
		ItemUseTest::AdvanceUntil(*Fx.Wrapper, [this]() { return !Pawn->TimedUse->IsMovementBlocked(); });
		TestFalse(TEXT("the lock is released by the end"), Pawn->TimedUse->IsMovementBlocked());
	});

	// Spec: "Annule si l'emplacement actif change (OnActiveSlotChanged, abonne pendant la boisson)". Selecting the active slot again is not a change.
	// After the end the subscription is gone: a later change announces nothing; the next use subscribes again.
	// Mutation (critical): no subscription (or never) -> the cancel line turns red; a subscription kept after the end -> the "no event" line
	//           turns red; a subscription made once for all at the first Begin -> the last cancel line turns red.
	It("Criterion 5: an active slot change cancels the use only while it runs and each use listens again", [this]()
	{
		if (!SpawnPawn()) { return; }
		Pawn->TimedUse->Begin(0.35f, CountInto(&FirstCompleted));
		TestFalse(TEXT("harness: selecting the active slot again changes nothing"), Fx.Hotbar->SetActiveSlot(0));
		TestTrue(TEXT("still busy"), Pawn->TimedUse->IsBusy());
		TestTrue(TEXT("harness: slot 1 becomes active"), Fx.Hotbar->SetActiveSlot(1));
		TestFalse(TEXT("the change cancelled the use"), Pawn->TimedUse->IsBusy());
		TestEqual(TEXT("OnTimedUseFinished(false) once"), Listener->CountFinished(false), 1);
		Advance(8); // non-effect: clearly beyond duration + timer latency
		TestEqual(TEXT("the callback never ran"), FirstCompleted, 0);

		Pawn->TimedUse->Begin(0.35f, CountInto(&SecondCompleted));
		ItemUseTest::AdvanceUntil(*Fx.Wrapper, [this]() { return SecondCompleted >= 1; });
		TestEqual(TEXT("second use completed"), SecondCompleted, 1);
		const int32 EventsAfterEnd = Listener->Finished.Num();
		TestTrue(TEXT("harness: slot 2 becomes active"), Fx.Hotbar->SetActiveSlot(2));
		TestEqual(TEXT("a slot change after the end announces nothing"), Listener->Finished.Num(), EventsAfterEnd);

		Pawn->TimedUse->Begin(0.35f, CountInto(&FirstCompleted));
		TestTrue(TEXT("harness: slot 3 becomes active"), Fx.Hotbar->SetActiveSlot(3));
		TestFalse(TEXT("the third use was cancelled too"), Pawn->TimedUse->IsBusy());
		TestEqual(TEXT("its callback never ran"), FirstCompleted, 0);
	});

	// Spec: "Annule ... a EndPlay" ("le composant meurt avec le pawn (timer annule a EndPlay)"). The callback must not run on a dead pawn:
	// here it increments a counter of the spec, which would show it.
	// Mutation (critical): EndPlay does not clear the timer -> the callback (or a crash on the destroyed component) after the ticks: red;
	//           EndPlay completes the use instead of cancelling it -> Finished(true) arrives: red.
	It("Spec: destroying the pawn during the use cancels it and the callback never runs", [this]()
	{
		if (!SpawnPawn()) { return; }
		Pawn->TimedUse->Begin(0.35f, CountInto(&FirstCompleted), true);
		Advance(1);
		Pawn->Destroy();
		Pawn = nullptr;
		Advance(8);
		TestEqual(TEXT("the callback did not run"), FirstCompleted, 0);
		TestEqual(TEXT("no completion announced"), Listener->CountFinished(true), 0);
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
