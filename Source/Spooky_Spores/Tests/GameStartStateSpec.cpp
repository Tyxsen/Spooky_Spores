// Automation Spec of the "game input mode" seam of ASpooky_SporesPlayerController (ApplyGameInputMode).
// Bug: starting the game from the main menu or pressing Replay left the mouse unusable for the camera (a click was needed). Only the viewport
// input mode (FInputModeGameAndUI of the menu or of the defeat screen) survives OpenLevel: pause and cursor belong to the new world and the
// new controller. A new game controller must therefore apply the game input mode itself at BeginPlay.
// Contract tested: a local game controller calls ApplyGameInputMode exactly once at BeginPlay, BEFORE CreateUIWidgets (an open-at-start
// pausing screen keeps its modal state); BeginPlay no longer goes through ApplyModalState; closing the last pausing screen
// (ApplyModalState(false)) calls it too; the main menu controller overrides it as a no-op.
//
// Written from the bug description and the public headers only, never from the implementation.
//
// Not automated (human test, PIE and standalone): the input mode itself (FInputModeGameOnly): SetInputMode needs a ULocalPlayer, absent in a
// test world, so it has no observable effect here. Scenarios: main menu then Start, defeat then Replay, camera follows the mouse without a click.
//
// The controllers do not touch the save slots at BeginPlay; the real slots are guarded anyway (checked in AfterEach), as in MainMenuSpec.
// Every test lists its mutation: the change of behaviour that must turn it red.

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/GameStartStateTestHelpers.h"
#include "Tests/SaveIsolationHelpers.h"
#include "GameSave/SaveSlotNames.h"
#include "Engine/World.h"
#include "Tests/AutomationCommon.h"

namespace GameStartStatePrivate
{
	const FName PausingScreenId(TEXT("GameStartPausingScreen"));

	// A screen opened at start that pauses the game.
	FUIWidgetEntry MakePausingAtStartEntry()
	{
		FUIWidgetEntry Entry;
		Entry.Id = PausingScreenId;
		Entry.WidgetClass = UTestPlayerUIWidget::StaticClass();
		Entry.bOpenAtStart = true;
		Entry.bPausesGame = true;
		return Entry;
	}
}

BEGIN_DEFINE_SPEC(FGameStartStateSpec, "SpookySpores.UI.GameStartState",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

	TUniquePtr<FTestWorldWrapper> Wrapper;
	UWorld* World = nullptr;
	bool bWorldReady = false;
	TArray<SaveIsolation::FRealSlotGuard> RealGuards;

	bool RequireWorld();
	// Deferred spawn: entries and flags are set before FinishSpawning, which runs BeginPlay.
	ATestGameStartPlayerController* SpawnGameController(const TArray<FUIWidgetEntry>& Entries, bool bLocal);
	// bPrimeCursor: bShowMouseCursor set to true before BeginPlay, only to make a hide by the base implementation observable.
	ATestGameStartMenuController* SpawnMenuController(bool bPrimeCursor);

END_DEFINE_SPEC(FGameStartStateSpec)

bool FGameStartStateSpec::RequireWorld()
{
	if (!bWorldReady)
	{
		AddError(TEXT("Test world unavailable: harness problem, the assertions of this test did not run."));
	}
	return bWorldReady;
}

ATestGameStartPlayerController* FGameStartStateSpec::SpawnGameController(const TArray<FUIWidgetEntry>& Entries, bool bLocal)
{
	ATestGameStartPlayerController* Spawned = World->SpawnActorDeferred<ATestGameStartPlayerController>(
		ATestGameStartPlayerController::StaticClass(), FTransform::Identity, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (Spawned == nullptr)
	{
		return nullptr;
	}
	Spawned->SetEntries(Entries);
	Spawned->bReportLocal = bLocal;
	Spawned->WatchedId = GameStartStatePrivate::PausingScreenId;
	Spawned->FinishSpawning(FTransform::Identity);
	return Spawned;
}

ATestGameStartMenuController* FGameStartStateSpec::SpawnMenuController(bool bPrimeCursor)
{
	ATestGameStartMenuController* Spawned = World->SpawnActorDeferred<ATestGameStartMenuController>(
		ATestGameStartMenuController::StaticClass(), FTransform::Identity, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (Spawned == nullptr)
	{
		return nullptr;
	}
	Spawned->SetEntries({});
	Spawned->bShowMouseCursor = bPrimeCursor;
	Spawned->FinishSpawning(FTransform::Identity);
	return Spawned;
}

void FGameStartStateSpec::Define()
{
	using namespace GameStartStatePrivate;

	BeforeEach([this]()
	{
		RealGuards.Reset();
		for (const FName SlotName : SaveSlotNames::GetAllInOrder())
		{
			SaveIsolation::FRealSlotGuard& Guard = RealGuards.AddDefaulted_GetRef();
			Guard.Capture(SlotName.ToString());
		}
		Wrapper = MakeUnique<FTestWorldWrapper>();
		bWorldReady = Wrapper->CreateTestWorld(EWorldType::Game) && Wrapper->BeginPlayInTestWorld();
		World = Wrapper->GetTestWorld();
		if (!bWorldReady)
		{
			TArray<FString> Messages;
			Wrapper->AppendErrorMessages(Messages);
			for (const FString& Message : Messages)
			{
				AddError(FString::Printf(TEXT("FTestWorldWrapper: %s"), *Message));
			}
		}
	});

	AfterEach([this]()
	{
		Wrapper.Reset();
		World = nullptr;
		bWorldReady = false;
		for (const SaveIsolation::FRealSlotGuard& Guard : RealGuards)
		{
			Guard.Verify(*this);
		}
	});

	// Mutation (critical): the BeginPlay no longer calls ApplyGameInputMode (the fix removed: the stale GameAndUI mode survives OpenLevel)
	//           -> 0 call, red; called twice (BeginPlay and a second route) -> 2 calls, red; called for a non-local controller
	//           (a remote pawn's controller touching an input mode it does not own) -> the second line is red.
	It("Case 1: a local game controller applies the game input mode exactly once at BeginPlay and a non-local one never", [this]()
	{
		if (!RequireWorld()) { return; }
		ATestGameStartPlayerController* Local = SpawnGameController({}, true);
		ATestGameStartPlayerController* Remote = SpawnGameController({}, false);
		if (!TestNotNull(TEXT("harness: local controller spawned"), Local)) { return; }
		if (!TestNotNull(TEXT("harness: non-local controller spawned"), Remote)) { return; }

		TestEqual(TEXT("local controller: ApplyGameInputMode called once"), Local->GameInputCalls, 1);
		TestEqual(TEXT("non-local controller: ApplyGameInputMode never called"), Remote->GameInputCalls, 0);
	});

	// Mutation (critical): the call is moved AFTER CreateUIWidgets (end of BeginPlay) -> at the call the pausing screen is already created and
	//           open and its modal state already recorded: the three "at the call" lines are red (in production it would overwrite the
	//           cursor and input mode set by the screen open at start); the call is removed -> the count line is red.
	It("Case 2: the game input mode is applied before any widget is created so an open-at-start pausing screen keeps its modal state", [this]()
	{
		if (!RequireWorld()) { return; }
		ATestGameStartPlayerController* Game = SpawnGameController({ MakePausingAtStartEntry() }, true);
		if (!TestNotNull(TEXT("harness: game controller spawned"), Game)) { return; }

		TestEqual(TEXT("ApplyGameInputMode called once"), Game->GameInputCalls, 1);
		TestEqual(TEXT("no widget created yet at the call"), Game->CreatedCountAtGameInputCall, 0);
		TestEqual(TEXT("no modal state applied yet at the call"), Game->ModalCountAtGameInputCall, 0);
		TestFalse(TEXT("the pausing screen was not open yet at the call"), Game->WatchedOpenAtGameInputCall);

		// Sanity of the comparison: the screen did get created, opened, and modal, afterwards.
		TestTrue(TEXT("the pausing screen is open at the end of BeginPlay"), Game->IsUIOpen(PausingScreenId));
		TestTrue(TEXT("the pausing screen was created"), Game->CreatedIds.Contains(PausingScreenId));
		TestEqual(TEXT("its modal state is the only one applied"), Game->ModalCalls.Num(), 1);
		TestTrue(TEXT("and it is the opening one"), Game->ModalCalls.Num() == 1 && Game->ModalCalls[0]);
	});

	// Design guard, NOT a test of the mouse-focus bug: BeginPlay never called ApplyModalState(false) in the committed code, so this
	// passes before and after the fix. It protects against a hypothetical future regression where BeginPlay applies the game state
	// through ApplyModalState (the seam recorded in ModalCalls), which would break the exact ModalCalls assertions of other specs
	// (PlayerUIControllerSpec, InputContextControllerSpec, ManagementViewSpec, HeartDefeatUISpec).
	// Mutation: BeginPlay calls ApplyModalState(false) -> ModalCalls == { false }, not empty, red.
	It("Case 3: BeginPlay of a controller without screen does not go through ApplyModalState", [this]()
	{
		if (!RequireWorld()) { return; }
		ATestGameStartPlayerController* Game = SpawnGameController({}, true);
		if (!TestNotNull(TEXT("harness: game controller spawned"), Game)) { return; }

		TestEqual(TEXT("no ApplyModalState call at BeginPlay"), Game->ModalCalls.Num(), 0);
	});

	// Mutation: AMainMenuPlayerController loses its no-op override -> the base implementation hides the cursor during the forwarded call
	//           (primed to visible here): CursorAfterParent holds false, red.
	// Detects: the menu's ApplyGameInputMode does not hide the cursor. Does NOT detect: a menu override that does something else on
	// the input mode (not observable without a LocalPlayer), nor a route that hides the cursor outside ApplyGameInputMode and is
	// then undone by the menu's own modal state (the final state is visible in all cases, hence the observation at the seam).
	It("Case 4: the main menu controller keeps its cursor visible through ApplyGameInputMode and ends with the menu modal state", [this]()
	{
		if (!RequireWorld()) { return; }
		ATestGameStartMenuController* Menu = SpawnMenuController(true);
		if (!TestNotNull(TEXT("harness: menu controller spawned"), Menu)) { return; }

		if (TestTrue(TEXT("the seam is reached through BeginPlay of the menu"), Menu->GameInputCalls >= 1))
		{
			for (int32 Index = 0; Index < Menu->CursorAfterParent.Num(); ++Index)
			{
				TestEqual(TEXT("the parent implementation left the cursor as it was"), Menu->CursorAfterParent[Index], Menu->CursorBeforeParent[Index]);
				TestTrue(TEXT("the cursor is still visible after the parent implementation"), Menu->CursorAfterParent[Index]);
			}
		}
		TestTrue(TEXT("the cursor is visible at the end of BeginPlay"), Menu->bShowMouseCursor);
		TestEqual(TEXT("the menu modal state is applied once"), Menu->ModalCalls.Num(), 1);
		TestTrue(TEXT("and it is the opening one"), Menu->ModalCalls.Num() == 1 && Menu->ModalCalls[0]);
	});

	// Mutation: the closing branch of ApplyModalState stops calling ApplyGameInputMode (duplicated inline code that drifts, or removed) -> red;
	//           the opening branch calls it too (it would put GameOnly over a screen) -> the "opening" line is red.
	It("Case 5: closing the last pausing screen applies the game input mode again and opening one does not", [this]()
	{
		if (!RequireWorld()) { return; }
		ATestGameStartPlayerController* Game = SpawnGameController({}, true);
		if (!TestNotNull(TEXT("harness: game controller spawned"), Game)) { return; }
		TestEqual(TEXT("harness: one call from BeginPlay"), Game->GameInputCalls, 1);

		// The real modal state (pause, cursor): the production branch under test, not the recording-only seam.
		Game->bCallRealModal = true;
		Game->CallApplyModalState(true);
		TestEqual(TEXT("opening a modal screen does not apply the game input mode"), Game->GameInputCalls, 1);
		Game->CallApplyModalState(false);
		TestEqual(TEXT("closing the last modal screen applies the game input mode once more"), Game->GameInputCalls, 2);
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
