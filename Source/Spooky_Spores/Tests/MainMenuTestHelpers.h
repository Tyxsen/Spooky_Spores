// Test-only classes for the main menu Automation Specs (docs/specs/main-menu.md, removed at merge).
// UHT does not accept a UCLASS inside #if WITH_DEV_AUTOMATION_TESTS, so these classes are compiled in every configuration;
// they are NotBlueprintable / HideDropdown and never used by the game (same approach as PlayerUITestHelpers.h).
//
// Written from the spec and the public headers only (signatures), never from the implementation.
//
// - ATestMainMenuPlayerController: concrete child of the abstract AMainMenuPlayerController. Overrides the test seams of the spec
//   (TravelToLevel, ExecuteQuit: recorded, never executed) and the two seams of the game controller (CreateUIWidget: no CreateWidget,
//   ApplyMappingContext: no LocalPlayer). ApplyModalState is recorded THEN forwarded to the real one, and SetPause is recorded (a test
//   world has no GameMode, so the real pause would silently do nothing and a "the menu pauses" regression would stay invisible).
// - UTestMainMenuWidget: concrete UMainMenuWidget with three real UButton bound by reflection (same technique as UTestSaveTabMenu).
// - ATestNoSaveSlotsController: a game controller (ATestUIPlayerController) whose save slots are unavailable, like the menu controller.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Components/Button.h"
#include "Core/Controller/Spooky_SporesPlayerController.h"
#include "MainMenu/MainMenuPlayerController.h"
#include "MainMenu/MainMenuWidget.h"
#include "Tests/PlayerUITestHelpers.h"
#include "Tests/SettingsTestHelpers.h"
#include "UI/UIWidgetEntry.h"
#include "UObject/UObjectGlobals.h"
#include "MainMenuTestHelpers.generated.h"

UCLASS(NotBlueprintable, NotPlaceable, Transient, HideDropdown)
class ATestMainMenuPlayerController : public AMainMenuPlayerController
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	// Must be called before FinishSpawning (BeginPlay creates the widgets).
	void SetEntries(const TArray<FUIWidgetEntry>& InEntries)
	{
		UIEntries = InEntries;
	}

	// Widgets are only created for local controllers.
	virtual bool IsLocalController() const override
	{
		return true;
	}

	// Test access to the protected Escape handler (what the Escape Input Action triggers).
	void PressEscape()
	{
		HandleEscapeInput();
	}

	// Test access to the protected modal state (what a pausing entry would trigger in the game controller).
	void CallApplyModalState(bool bModal)
	{
		ApplyModalState(bModal);
	}

	FName GetGameLevelNameForTest() const
	{
		return GameLevelName;
	}

	// Before the call under test: lets a test prove that StartGame reads the property and not a hard-coded name.
	void SetGameLevelNameForTest(FName InName)
	{
		GameLevelName = InName;
	}

	// Recorded, never applied: a paused test world would stop the ticks the test drives.
	virtual bool SetPause(bool bPause, FCanUnpause CanUnpauseDelegate = FCanUnpause()) override
	{
		PauseCalls.Add(bPause);
		return false;
	}

protected:
	virtual UUserWidget* CreateUIWidget(const FUIWidgetEntry& Entry) override
	{
		CreatedIds.Add(Entry.Id);
		if (*Entry.WidgetClass == nullptr)
		{
			return nullptr;
		}
		FScopedAllowAbstractClassAllocation AllowAbstract;
		return NewObject<UUserWidget>(this, Entry.WidgetClass, NAME_None, RF_Transient);
	}

	// Recorded instead of applied: a test world has no LocalPlayer, hence no Enhanced Input subsystem.
	virtual void ApplyMappingContext(const UInputMappingContext* IMC, int32 Priority, bool bAdd) override
	{
	}

	virtual void ApplyModalState(bool bModal) override
	{
		ModalCalls.Add(bModal);
		Super::ApplyModalState(bModal);
	}

	virtual void TravelToLevel(FName LevelName) override
	{
		TravelCalls.Add(LevelName);
	}

	virtual void ExecuteQuit() override
	{
		++QuitCalls;
	}

// -----------PROPERTIES-----------
public:
	// Every level asked by TravelToLevel, in order.
	TArray<FName> TravelCalls;

	int32 QuitCalls = 0;

	// Every argument received by ApplyModalState, in order.
	TArray<bool> ModalCalls;

	// Every argument received by SetPause, in order.
	TArray<bool> PauseCalls;

	// Ids passed to CreateUIWidget, in order.
	TArray<FName> CreatedIds;
};

UCLASS(NotBlueprintable, NotBlueprintType, HideDropdown)
class UTestMainMenuWidget : public UMainMenuWidget
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	// The three bound buttons are created at Initialize (before the parent wires their OnClicked in NativeOnInitialized), not as default
	// subobjects: same reasoning as UTestSaveTabMenu.
	virtual bool Initialize() override
	{
		if (!HasAnyFlags(RF_ClassDefaultObject) && TestStartButton == nullptr)
		{
			TestStartButton = NewObject<UButton>(this, TEXT("TestStartButton"));
			TestSettingsButton = NewObject<UButton>(this, TEXT("TestSettingsButton"));
			TestQuitButton = NewObject<UButton>(this, TEXT("TestQuitButton"));
			bBindingsOk = SettingsTestReflection::SetObjectProperty(this, TEXT("StartButton"), TestStartButton)
				&& SettingsTestReflection::SetObjectProperty(this, TEXT("SettingsButton"), TestSettingsButton)
				&& SettingsTestReflection::SetObjectProperty(this, TEXT("QuitButton"), TestQuitButton);
		}
		return Super::Initialize();
	}

	// UUserWidget::Initialize only runs NativeOnInitialized for a widget with a valid PlayerContext (or a Blueprint class that asks for it): a test
	// widget has neither, so the OnClicked wiring of the parent is run explicitly, once, after Initialize.
	void CallNativeOnInitializedForTest()
	{
		NativeOnInitialized();
	}

// -----------PROPERTIES-----------
public:
	UPROPERTY()
	TObjectPtr<UButton> TestStartButton = nullptr;

	UPROPERTY()
	TObjectPtr<UButton> TestSettingsButton = nullptr;

	UPROPERTY()
	TObjectPtr<UButton> TestQuitButton = nullptr;

	bool bBindingsOk = false;
};

UCLASS(NotBlueprintable, NotPlaceable, Transient, HideDropdown)
class ATestNoSaveSlotsController : public ATestUIPlayerController
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	virtual bool AreSaveSlotsAvailable() const override
	{
		return false;
	}
};
