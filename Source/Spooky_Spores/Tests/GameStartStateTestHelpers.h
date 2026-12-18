// Test-only classes for GameStartStateSpec.cpp (the "game input mode" seam ApplyGameInputMode of ASpooky_SporesPlayerController).
// UHT does not accept a UCLASS inside #if WITH_DEV_AUTOMATION_TESTS, so these classes are compiled in every configuration;
// they are NotBlueprintable / NotPlaceable and never used by the game (same approach as PlayerUITestHelpers.h).
//
// - ATestGameStartPlayerController: the recording game controller of PlayerUITestHelpers.h. ApplyGameInputMode is recorded (count and the
//   state of the controller AT THE MOMENT OF THE CALL) and NOT forwarded: the real one calls SetInputMode, which needs a LocalPlayer.
// - ATestGameStartMenuController: the menu controller of MainMenuTestHelpers.h. Its ApplyGameInputMode override FORWARDS to the parent
//   (the menu's own override, expected to be a no-op) and records the cursor before and after that forwarded call, so a menu that lost
//   its no-op override (the base would hide the cursor) is visible even though the menu BeginPlay shows the cursor again afterwards.

#pragma once

#include "CoreMinimal.h"
#include "Tests/MainMenuTestHelpers.h"
#include "Tests/PlayerUITestHelpers.h"
#include "GameStartStateTestHelpers.generated.h"

UCLASS(NotBlueprintable, NotPlaceable, Transient, HideDropdown)
class ATestGameStartPlayerController : public ATestUIPlayerController
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	// Test access to the protected modal state (what closing the last pausing screen triggers).
	void CallApplyModalState(bool bModal)
	{
		ApplyModalState(bModal);
	}

protected:
	virtual void ApplyGameInputMode() override
	{
		++GameInputCalls;
		CreatedCountAtGameInputCall = CreatedIds.Num();
		ModalCountAtGameInputCall = ModalCalls.Num();
		WatchedOpenAtGameInputCall = WatchedId != NAME_None && IsUIOpen(WatchedId);
	}

// -----------PROPERTIES-----------
public:
	// Number of ApplyGameInputMode calls.
	int32 GameInputCalls = 0;

	// State of the controller when ApplyGameInputMode was called (last call): widgets already created, modal states already applied,
	// and whether WatchedId was already open.
	int32 CreatedCountAtGameInputCall = -1;
	int32 ModalCountAtGameInputCall = -1;
	bool WatchedOpenAtGameInputCall = false;

	// Entry id whose open state is sampled at each ApplyGameInputMode call (NAME_None: none).
	FName WatchedId = NAME_None;
};

UCLASS(NotBlueprintable, NotPlaceable, Transient, HideDropdown)
class ATestGameStartMenuController : public ATestMainMenuPlayerController
{
	GENERATED_BODY()

protected:
	virtual void ApplyGameInputMode() override
	{
		++GameInputCalls;
		CursorBeforeParent.Add(bShowMouseCursor != 0);
		Super::ApplyGameInputMode();
		CursorAfterParent.Add(bShowMouseCursor != 0);
	}

// -----------PROPERTIES-----------
public:
	int32 GameInputCalls = 0;

	// For each call: bShowMouseCursor just before and just after the forwarded parent implementation.
	TArray<bool> CursorBeforeParent;
	TArray<bool> CursorAfterParent;
};
