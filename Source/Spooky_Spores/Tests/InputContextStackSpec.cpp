// Automation Spec for UInputContextStack (pure logic, no world, no LocalPlayer).
// Source of truth: docs/specs/9a-1-input-contexts.md (removed at merge), acceptance criteria 1 to 3, the stack part of 9, and its edge cases.
// Every test lists its mutation: the change of behaviour that must turn it red.
//
// Deliberate limits:
// - IsActive is only asserted on contexts that are NOT hidden under a blocking context (the spec does not say whether "active" means
//   "stacked" or "its mappings are enabled").
// - The order of the Removed / Added lists is not asserted (the spec only promises their exact content); the order of
//   GetActiveMappings is (spec: "from the top down").

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/InputContextTestHelpers.h"
#include "Input/InputContextDefinition.h"
#include "Input/InputContextStack.h"
#include "InputMappingContext.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

BEGIN_DEFINE_SPEC(FInputContextStackSpec, "SpookySpores.Input.ContextStack",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

	TStrongObjectPtr<UInputContextStack> Stack;
	InputContextTest::FKeeper Keep;

END_DEFINE_SPEC(FInputContextStackSpec)

void FInputContextStackSpec::Define()
{
	using namespace InputContextTest;

	BeforeEach([this]()
	{
		Keep.Reset();
		Stack.Reset(NewObject<UInputContextStack>(GetTransientPackage(), NAME_None, RF_Transient));
	});

	AfterEach([this]()
	{
		Stack.Reset();
		Keep.Reset();
	});

	// Mutation: GetDepth is not decremented by PopContext (or GetTop returns the first pushed instead of the last) -> the matching lines turn red;
	//           PopContext of a never pushed context returns true -> the "absent" lines turn red.
	It("Criterion 1: push then pop make IsActive and GetTop and GetDepth follow", [this]()
	{
		UInputContextDefinition* A = Keep.MakeDef(0, false, false, 1);
		UInputContextDefinition* B = Keep.MakeDef(10, false, false, 1);
		UInputContextDefinition* NeverPushed = Keep.MakeDef(5, false, false, 1);

		TestEqual(TEXT("empty stack: depth 0"), Stack->GetDepth(), 0);
		TestNull(TEXT("empty stack: no top"), Stack->GetTop());
		TestFalse(TEXT("empty stack: A not active"), Stack->IsActive(A));

		TestTrue(TEXT("push A accepted"), Stack->PushContext(A));
		TestTrue(TEXT("A active"), Stack->IsActive(A));
		TestTrue(TEXT("A is the top"), Stack->GetTop() == A);
		TestEqual(TEXT("depth 1"), Stack->GetDepth(), 1);
		TestFalse(TEXT("B still not active"), Stack->IsActive(B));

		TestTrue(TEXT("push B accepted"), Stack->PushContext(B));
		TestTrue(TEXT("B is the top"), Stack->GetTop() == B);
		TestEqual(TEXT("depth 2"), Stack->GetDepth(), 2);

		TestTrue(TEXT("pop B accepted"), Stack->PopContext(B));
		TestFalse(TEXT("B not active anymore"), Stack->IsActive(B));
		TestTrue(TEXT("A is the top again"), Stack->GetTop() == A);
		TestEqual(TEXT("depth 1 again"), Stack->GetDepth(), 1);

		TestFalse(TEXT("pop of a context that is not stacked: false"), Stack->PopContext(NeverPushed));
		TestFalse(TEXT("pop of an already popped context: false"), Stack->PopContext(B));
		TestEqual(TEXT("depth unchanged by the failed pops"), Stack->GetDepth(), 1);
		TestTrue(TEXT("top unchanged by the failed pops"), Stack->GetTop() == A);

		TestTrue(TEXT("pop A accepted"), Stack->PopContext(A));
		TestEqual(TEXT("empty again"), Stack->GetDepth(), 0);
		TestNull(TEXT("no top again"), Stack->GetTop());
	});

	// Mutation: PopContext only removes the top (or assumes LIFO order) -> popping B leaves B stacked / removes C: red;
	//           the pop removes everything above the context (truncate) -> depth 1 instead of 2: red.
	It("Criterion 1: a context is popped wherever it is in the stack", [this]()
	{
		UInputContextDefinition* A = Keep.MakeDef(0, false, false, 1);
		UInputContextDefinition* B = Keep.MakeDef(10, false, false, 1);
		UInputContextDefinition* C = Keep.MakeDef(20, false, false, 1);
		Stack->PushContext(A);
		Stack->PushContext(B);
		Stack->PushContext(C);

		TestTrue(TEXT("pop of the middle context accepted"), Stack->PopContext(B));
		TestEqual(TEXT("depth 2: only B left"), Stack->GetDepth(), 2);
		TestTrue(TEXT("C is still the top"), Stack->GetTop() == C);
		TestTrue(TEXT("A still active"), Stack->IsActive(A));
		TestTrue(TEXT("C still active"), Stack->IsActive(C));
		TestFalse(TEXT("B gone"), Stack->IsActive(B));

		TestTrue(TEXT("pop of the bottom context accepted"), Stack->PopContext(A));
		TestEqual(TEXT("depth 1"), Stack->GetDepth(), 1);
		TestTrue(TEXT("C is the top"), Stack->GetTop() == C);
	});

	// Mutation: PushContext does not test for null (crash = red) or accepts it (true / depth 1) -> red;
	//           the warning is removed -> the expected message is never seen, red.
	It("Criterion 1: pushing a null context is refused with a warning and leaves the state unchanged", [this]()
	{
		AddExpectedMessage(TEXT(".*"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		UInputContextDefinition* A = Keep.MakeDef(0, true, false, 1);
		Stack->PushContext(A);
		FChangeRecorder Recorder;
		Recorder.Bind(Stack.Get());

		TestFalse(TEXT("push of nullptr returns false"), Stack->PushContext(nullptr));
		TestEqual(TEXT("depth unchanged"), Stack->GetDepth(), 1);
		TestTrue(TEXT("top unchanged"), Stack->GetTop() == A);
		TestEqual(TEXT("no event"), Recorder.Num(), 0);
	});

	// Mutation: a duplicate is stacked a second time (depth 3, A on top) -> red; the warning is removed -> red;
	//           a duplicate push moves the context to the top instead of refusing -> the top line turns red.
	It("Criterion 1: pushing an already stacked context is refused with a warning and leaves the state unchanged", [this]()
	{
		AddExpectedMessage(TEXT(".*"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		UInputContextDefinition* A = Keep.MakeDef(0, false, false, 1);
		UInputContextDefinition* B = Keep.MakeDef(10, false, false, 1);
		Stack->PushContext(A);
		Stack->PushContext(B);
		FChangeRecorder Recorder;
		Recorder.Bind(Stack.Get());

		TestFalse(TEXT("second push of A returns false"), Stack->PushContext(A));
		TestEqual(TEXT("depth unchanged"), Stack->GetDepth(), 2);
		TestTrue(TEXT("B is still the top (A was not moved)"), Stack->GetTop() == B);
		TestEqual(TEXT("no event"), Recorder.Num(), 0);

		TestTrue(TEXT("one pop of A removes it completely"), Stack->PopContext(A));
		TestFalse(TEXT("A is gone (it was not stacked twice)"), Stack->IsActive(A));
	});

	// Mutation: the blocking flag is ignored (always the union) -> the "blocked" line turns red;
	//           the active set is cut one context too early (blocker excluded) or too late (one more below) -> red;
	//           GetActiveMappings appends to OutMappings instead of replacing it -> the pre-filled garbage stays, red;
	//           the top-down order is reversed -> the order lines turn red.
	It("Criterion 2: a blocking context hides the mappings below it and popping it brings them back", [this]()
	{
		UInputContextDefinition* Gameplay = Keep.MakeDef(0, true, false, 1);
		UInputContextDefinition* Screen = Keep.MakeDef(10, true, true, 1);
		TArray<FActiveInputMapping> Active;
		FActiveInputMapping Garbage;
		Garbage.Priority = 999;
		Active.Add(Garbage);

		Stack->PushContext(Gameplay);
		Stack->GetActiveMappings(Active);
		ExpectSameSet(*this, TEXT("gameplay alone (also: the output array is replaced)"), Active, { Map(Gameplay) });

		Stack->PushContext(Screen);
		Stack->GetActiveMappings(Active);
		ExpectSameSet(*this, TEXT("blocking screen on top: only its mappings"), Active, { Map(Screen) });

		Stack->PopContext(Screen);
		Stack->GetActiveMappings(Active);
		ExpectSameSet(*this, TEXT("blocker popped: gameplay is back"), Active, { Map(Gameplay) });
	});

	// Mutation: a non-blocking context is treated as blocking -> the union line turns red; GetActiveMappings sorted by priority instead of
	//           by stack position, or bottom-up -> the order check turns red (priorities are chosen so that both orders differ from top-down).
	It("Criterion 2: a non blocking context adds its mappings to the ones below (top down order)", [this]()
	{
		UInputContextDefinition* Gameplay = Keep.MakeDef(5, true, false, 1);
		UInputContextDefinition* Wheel = Keep.MakeDef(1, false, false, 1);
		Stack->PushContext(Gameplay);
		Stack->PushContext(Wheel);

		TArray<FActiveInputMapping> Active;
		Stack->GetActiveMappings(Active);
		ExpectSameSet(*this, TEXT("union of both contexts"), Active, { Map(Wheel), Map(Gameplay) });
		if (TestEqual(TEXT("two active mappings"), Active.Num(), 2))
		{
			TestTrue(TEXT("top context first"), Active[0] == Map(Wheel));
			TestTrue(TEXT("lower context after"), Active[1] == Map(Gameplay));
		}
	});

	// Mutation: the scan stops at the first non-blocking context, or never stops (a blocker in the middle is ignored) -> red.
	It("Criterion 2: the scan stops at the first blocking context from the top whatever sits above or below", [this]()
	{
		UInputContextDefinition* Gameplay = Keep.MakeDef(0, true, false, 1);
		UInputContextDefinition* Screen = Keep.MakeDef(10, true, true, 1);
		UInputContextDefinition* Tab = Keep.MakeDef(20, false, false, 1);
		UInputContextDefinition* Wheel = Keep.MakeDef(15, false, false, 1);
		TArray<FActiveInputMapping> Active;

		// Gameplay, Screen (blocker), Tab: the tab and the screen are active, gameplay is hidden.
		Stack->PushContext(Gameplay);
		Stack->PushContext(Screen);
		Stack->PushContext(Tab);
		Stack->GetActiveMappings(Active);
		ExpectSameSet(*this, TEXT("blocker in the middle"), Active, { Map(Tab), Map(Screen) });

		// Remove the blocker from under the tab: gameplay and the tab are active again.
		Stack->PopContext(Screen);
		Stack->GetActiveMappings(Active);
		ExpectSameSet(*this, TEXT("blocker popped from under the tab"), Active, { Map(Tab), Map(Gameplay) });

		// Gameplay, Wheel (non blocking), Screen (blocker on top): only the screen.
		Stack->PopContext(Tab);
		Stack->PushContext(Wheel);
		Stack->PushContext(Screen);
		Stack->GetActiveMappings(Active);
		ExpectSameSet(*this, TEXT("blocker on top of a non blocking context"), Active, { Map(Screen) });
	});

	// Mutation: a context without IMC is skipped before the blocking test (it stops blocking) -> the "empty" line turns red.
	It("Criterion 2: a blocking context without IMC still hides the mappings below it", [this]()
	{
		UInputContextDefinition* Gameplay = Keep.MakeDef(0, true, false, 1);
		UInputContextDefinition* Settings = Keep.MakeDef(10, true, true, 0);
		Stack->PushContext(Gameplay);
		Stack->PushContext(Settings);

		TArray<FActiveInputMapping> Active;
		Active.Add(Map(Gameplay));
		Stack->GetActiveMappings(Active);
		TestEqual(TEXT("nothing active (and the output array was emptied)"), Active.Num(), 0);
	});

	// Mutation: Removed or Added is empty / swapped / lists the whole set instead of the diff -> the ExpectSameSet lines turn red;
	//           two broadcasts per push (one for the removal, one for the addition) -> Num() == 2, red.
	It("Criterion 3: each real push or pop broadcasts exactly once with the exact Removed and Added lists", [this]()
	{
		UInputContextDefinition* Gameplay = Keep.MakeDef(0, true, false, 2); // two IMC: one broadcast must carry both
		UInputContextDefinition* Screen = Keep.MakeDef(10, true, true, 1);
		FChangeRecorder Recorder;
		Recorder.Bind(Stack.Get());

		Stack->PushContext(Gameplay);
		if (TestEqual(TEXT("push gameplay: one event"), Recorder.Num(), 1))
		{
			ExpectSameSet(*this, TEXT("push gameplay: Removed"), Recorder.Removed[0], {});
			ExpectSameSet(*this, TEXT("push gameplay: Added"), Recorder.Added[0], { Map(Gameplay, 0), Map(Gameplay, 1) });
		}

		Stack->PushContext(Screen);
		if (TestEqual(TEXT("push blocking screen: exactly one more event"), Recorder.Num(), 2))
		{
			ExpectSameSet(*this, TEXT("push screen: Removed (both gameplay IMC)"), Recorder.Removed[1], { Map(Gameplay, 0), Map(Gameplay, 1) });
			ExpectSameSet(*this, TEXT("push screen: Added"), Recorder.Added[1], { Map(Screen) });
		}

		Stack->PopContext(Screen);
		if (TestEqual(TEXT("pop blocking screen: exactly one more event"), Recorder.Num(), 3))
		{
			ExpectSameSet(*this, TEXT("pop screen: Removed"), Recorder.Removed[2], { Map(Screen) });
			ExpectSameSet(*this, TEXT("pop screen: Added"), Recorder.Added[2], { Map(Gameplay, 0), Map(Gameplay, 1) });
		}
	});

	// Mutation: the event is broadcast at every push / pop regardless of the diff -> every "no event" line turns red;
	//           the diff is computed on the stacked contexts instead of the ACTIVE mappings -> the hidden pop line turns red;
	//           a failed push / pop broadcasts -> red.
	It("Criterion 3: no event when the active set does not change", [this]()
	{
		AddExpectedMessage(TEXT(".*"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1); // refusal warnings are not the point here
		UInputContextDefinition* Gameplay = Keep.MakeDef(0, true, false, 1);
		UInputContextDefinition* NoImc = Keep.MakeDef(20, false, false, 0); // non blocking, no IMC: invisible for Enhanced Input
		UInputContextDefinition* Screen = Keep.MakeDef(10, true, true, 1);
		UInputContextDefinition* Absent = Keep.MakeDef(3, true, false, 1);
		Stack->PushContext(Gameplay);
		FChangeRecorder Recorder;
		Recorder.Bind(Stack.Get());

		Stack->PushContext(NoImc);
		TestEqual(TEXT("push of a non blocking context without IMC: no event"), Recorder.Num(), 0);
		Stack->PopContext(NoImc);
		TestEqual(TEXT("pop of it: no event"), Recorder.Num(), 0);

		Stack->PushContext(Screen);
		TestEqual(TEXT("(control) the blocking screen does broadcast"), Recorder.Num(), 1);
		Stack->PopContext(Gameplay); // hidden under the screen: the active set stays {Screen}
		TestEqual(TEXT("pop of a context hidden under a blocker: no event"), Recorder.Num(), 1);
		TestEqual(TEXT("(but it is really gone)"), Stack->GetDepth(), 1);

		Stack->PushContext(nullptr);
		Stack->PushContext(Screen);
		TestEqual(TEXT("refused pushes (null and duplicate): no event"), Recorder.Num(), 1);
		Stack->PopContext(Absent);
		TestEqual(TEXT("pop of an absent context: no event"), Recorder.Num(), 1);

		Stack->PopContext(Screen);
		if (TestEqual(TEXT("(control) popping the last screen broadcasts"), Recorder.Num(), 2))
		{
			ExpectSameSet(*this, TEXT("Removed: the screen"), Recorder.Removed[1], { Map(Screen) });
			ExpectSameSet(*this, TEXT("Added: nothing (gameplay was popped while hidden)"), Recorder.Added[1], {});
		}
	});

	// Mutation: the diff ignores contexts without IMC (no broadcast when only the blocking changes) -> both sizes stay at 0, red.
	It("Criterion 3: a blocking context without IMC broadcasts the removal of the mappings it hides", [this]()
	{
		UInputContextDefinition* Gameplay = Keep.MakeDef(0, true, false, 1);
		UInputContextDefinition* Settings = Keep.MakeDef(10, true, true, 0);
		Stack->PushContext(Gameplay);
		FChangeRecorder Recorder;
		Recorder.Bind(Stack.Get());

		Stack->PushContext(Settings);
		if (TestEqual(TEXT("push: one event"), Recorder.Num(), 1))
		{
			ExpectSameSet(*this, TEXT("push: Removed"), Recorder.Removed[0], { Map(Gameplay) });
			ExpectSameSet(*this, TEXT("push: Added"), Recorder.Added[0], {});
		}
		Stack->PopContext(Settings);
		if (TestEqual(TEXT("pop: one more event"), Recorder.Num(), 2))
		{
			ExpectSameSet(*this, TEXT("pop: Removed"), Recorder.Removed[1], {});
			ExpectSameSet(*this, TEXT("pop: Added"), Recorder.Added[1], { Map(Gameplay) });
		}
	});

	// Mutation: HasExclusiveScreen only looks at the top (the pushed non exclusive tab hides the screen) -> the second line turns red;
	//           it keeps returning true after the pop (cached flag) -> the last line turns red.
	It("Criterion 5 (stack side): HasExclusiveScreen is true while an exclusive context is stacked anywhere", [this]()
	{
		UInputContextDefinition* Gameplay = Keep.MakeDef(0, true, false, 1);
		UInputContextDefinition* Screen = Keep.MakeDef(10, true, true, 1);
		UInputContextDefinition* Tab = Keep.MakeDef(20, false, false, 1);
		Stack->PushContext(Gameplay);
		TestFalse(TEXT("gameplay only: no exclusive screen"), Stack->HasExclusiveScreen());
		Stack->PushContext(Screen);
		TestTrue(TEXT("exclusive screen on top"), Stack->HasExclusiveScreen());
		Stack->PushContext(Tab);
		TestTrue(TEXT("exclusive screen below a non exclusive tab"), Stack->HasExclusiveScreen());
		Stack->PopContext(Screen);
		TestFalse(TEXT("exclusive screen popped from under the tab"), Stack->HasExclusiveScreen());
	});

	// Extensibility (criterion 9): two contexts created here, no change in Input/, go through the same guarantees.
	// Mutation: the stack special-cases known definitions (e.g. by asset name or an enum) -> the new definitions misbehave, red;
	//           bBlocksLowerContexts / bExclusiveScreen are read from a hard-coded list instead of the definition -> red.
	It("Criterion 9: new definitions (wheel non blocking and management blocking exclusive) get the same guarantees", [this]()
	{
		UInputContextDefinition* Gameplay = Keep.MakeDef(0, true, false, 1);
		UInputContextDefinition* Wheel = Keep.MakeDef(15, false, false, 1);
		UInputContextDefinition* Management = Keep.MakeDef(12, true, true, 2);
		Stack->PushContext(Gameplay);
		FChangeRecorder Recorder;
		Recorder.Bind(Stack.Get());
		TArray<FActiveInputMapping> Active;

		TestTrue(TEXT("wheel accepted"), Stack->PushContext(Wheel));
		Stack->GetActiveMappings(Active);
		ExpectSameSet(*this, TEXT("wheel: union with gameplay"), Active, { Map(Wheel), Map(Gameplay) });
		TestFalse(TEXT("wheel is not exclusive"), Stack->HasExclusiveScreen());

		TestTrue(TEXT("management accepted"), Stack->PushContext(Management));
		Stack->GetActiveMappings(Active);
		ExpectSameSet(*this, TEXT("management: hides both gameplay and wheel"), Active, { Map(Management, 0), Map(Management, 1) });
		TestTrue(TEXT("management is exclusive"), Stack->HasExclusiveScreen());

		Stack->PopContext(Management);
		Stack->GetActiveMappings(Active);
		ExpectSameSet(*this, TEXT("management closed: gameplay and wheel are back"), Active, { Map(Wheel), Map(Gameplay) });
		TestFalse(TEXT("no exclusive screen left"), Stack->HasExclusiveScreen());

		if (TestEqual(TEXT("one event per real change (wheel, management, pop)"), Recorder.Num(), 3))
		{
			ExpectSameSet(*this, TEXT("management push: Removed"), Recorder.Removed[1], { Map(Wheel), Map(Gameplay) });
			ExpectSameSet(*this, TEXT("management push: Added"), Recorder.Added[1], { Map(Management, 0), Map(Management, 1) });
		}
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
