// Automation Spec of the main menu: AMainMenuPlayerController (Start Game / Settings / Quit Game, modal state, save slots flag) and UMainMenuWidget.
// Source of truth: docs/specs/main-menu.md (removed at merge), acceptance criteria 1 to 9. Criterion 10 (the save panel refuses Save and Load when the
// controller says slots are unavailable) lives in SaveSlotsWidgetSpec.cpp, next to the panel's other cases.
//
// Written from the spec and the public headers only (signatures), never from the implementation.
//
// Real objects only: the real USaveSubsystem on a temporary folder (SaveUITest::FSaveUIWorld), a real test world, a real controller child
// (ATestMainMenuPlayerController: TravelToLevel and ExecuteQuit recorded instead of executed, as the spec prescribes), the real files of the slots,
// and a fake participant (USaveTestParticipant, key Demo) whose Int value tells WHICH slot was applied. The real save folder of the developer is
// guarded: the Specs never touch it (SaveIsolation::FRealSlotGuard on the four game slots, checked in AfterEach).
// Slot dates are controlled by rewriting SavedAtUtc in the file, in an order OPPOSITE to the dates where it matters, so that a "most recent file on
// disk" implementation (instead of the most recent header) turns red.
// Every test lists its mutation: the change of behaviour that must turn it red.
//
// Not automated (PIE by Timeo): the real OpenLevel and QuitGame, the Blueprints (UIEntries of BP_MainMenuPlayerController, BP_MainMenuGameMode,
// WBP_MainMenu layout, Is Focusable unchecked), FInputModeGameAndUI / SetHideCursorDuringCapture(false) inside ApplyModalState (a test world has no
// LocalPlayer, so the input mode never reaches an observable state), the real pause (a test world has no GameMode: SetPause is observed through an
// override), the real level reload that applies the pending load.

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/MainMenuTestHelpers.h"
#include "Tests/SaveIsolationHelpers.h"
#include "Tests/SaveUITestHelpers.h"
#include "Dom/JsonObject.h"
#include "GameMapsSettings.h"
#include "GameSave/SaveSlotNames.h"
#include "Misc/DateTime.h"
#include "Misc/PackageName.h"
#include "Save/SaveSubsystem.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

namespace MainMenuSpecPrivate
{
	// Ids of the entries the Blueprint of the menu controller fills (spec: MainMenu then Settings).
	inline const FName MenuEntryId(TEXT("MainMenu"));
	inline const FName SettingsEntryId(TEXT("Settings"));

	// Value of the fake participant before any load: a load that was ignored leaves it untouched.
	inline constexpr int32 NotLoadedValue = -1;

	// Values written in the slots (distinct per slot: the value read back after a load identifies the slot that was applied).
	inline constexpr int32 AutoValue = 111;
	inline constexpr int32 Manual1Value = 222;
	inline constexpr int32 Manual2Value = 333;
	inline constexpr int32 HandDroppedValue = 999;

	inline FDateTime MenuSpecDate(int32 Month, int32 DayOfMonth)
	{
		return FDateTime(2025, Month, DayOfMonth, 12, 0, 0);
	}

	// Rewrites SavedAtUtc of a slot file and proves, through the real header read, that the new date is the one the save system sees.
	// The text format of the field is not in the spec: the existing one is probed (ISO 8601 first, then the engine default).
	inline bool SetSlotDate(const SaveTest::FSaveTestEnv& Env, const FString& Slot, const FDateTime& When)
	{
		const TSharedPtr<FJsonObject> Root = Env.ReadJson(Slot);
		FString Existing;
		FDateTime Probe;
		if (!Root.IsValid() || !Root->TryGetStringField(TEXT("SavedAtUtc"), Existing))
		{
			return false;
		}
		FString Formatted;
		if (FDateTime::ParseIso8601(*Existing, Probe))
		{
			Formatted = When.ToIso8601();
		}
		else if (FDateTime::Parse(Existing, Probe))
		{
			Formatted = When.ToString();
		}
		else
		{
			return false;
		}
		Root->SetStringField(TEXT("SavedAtUtc"), Formatted);
		if (!Env.WriteJson(Slot, Root))
		{
			return false;
		}
		FSaveSlotHeader Header;
		return Env.Save->ReadSlotHeader(Slot, Header) && Header.SavedAtUtc == When;
	}

	// Warning lines of the controller's own category (LogSpooky_Spores) whose text contains Fragment.
	inline int32 CountControllerWarnings(const SaveTest::FSaveLogCapture& Capture, const FString& Fragment)
	{
		GLog->FlushThreadedLogs();
		int32 Count = 0;
		for (const SaveTest::FSaveLogCapture::FLine& Line : Capture.Lines)
		{
			const bool bIsWarning = (Line.Verbosity & ELogVerbosity::VerbosityMask) == ELogVerbosity::Warning;
			Count += (bIsWarning && Line.Category == FName(TEXT("LogSpooky_Spores")) && Line.Text.Contains(Fragment)) ? 1 : 0;
		}
		return Count;
	}
}

BEGIN_DEFINE_SPEC(FMainMenuSpec, "SpookySpores.MainMenu",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

	SaveUITest::FSaveUIWorld Ctx;
	bool bReady = false;
	ATestMainMenuPlayerController* Menu = nullptr;
	TStrongObjectPtr<USaveTestParticipant> Participant;
	TArray<SaveIsolation::FRealSlotGuard> RealGuards;

	bool RequireHarness();
	TArray<FUIWidgetEntry> MakeMenuEntries() const;
	ATestMainMenuPlayerController* SpawnMenu();
	// Saves the participant with Value into Slot, then forces the SavedAtUtc of the file to When.
	bool WriteSlot(const FString& Slot, int32 Value, const FDateTime& When);
	// Cuts the file of the slot in half: the header can no longer be read.
	bool TruncateSlot(const FString& Slot);
	// FindMostRecentSlot names ExpectedSlot, StartGame travels once to the game level and queues the load, and applying it restores ExpectedValue.
	void ExpectResumes(const TCHAR* Label, const FString& ExpectedSlot, int32 ExpectedValue);
	UTestMainMenuWidget* MakeWidget(TStrongObjectPtr<UTestMainMenuWidget>& Holder, bool bGiveController);

END_DEFINE_SPEC(FMainMenuSpec)

bool FMainMenuSpec::RequireHarness()
{
	if (!bReady)
	{
		AddError(TEXT("Harness problem (save environment, world, controller or participant unavailable): the assertions of this test did not run."));
	}
	return bReady;
}

TArray<FUIWidgetEntry> FMainMenuSpec::MakeMenuEntries() const
{
	// What the Blueprint fills (spec): MainMenu open at start without Context and without pause, Settings hiding MainMenu while open.
	FUIWidgetEntry MenuEntry;
	MenuEntry.Id = MainMenuSpecPrivate::MenuEntryId;
	MenuEntry.WidgetClass = UTestPlayerUIWidget::StaticClass();
	MenuEntry.ZOrder = 5;
	MenuEntry.bOpenAtStart = true;
	MenuEntry.bPausesGame = false;

	FUIWidgetEntry SettingsEntry;
	SettingsEntry.Id = MainMenuSpecPrivate::SettingsEntryId;
	SettingsEntry.WidgetClass = UTestPlayerUIWidget::StaticClass();
	SettingsEntry.ZOrder = 15;
	SettingsEntry.bPausesGame = false;
	SettingsEntry.HideWhileOpen = { MainMenuSpecPrivate::MenuEntryId };

	return { MenuEntry, SettingsEntry };
}

ATestMainMenuPlayerController* FMainMenuSpec::SpawnMenu()
{
	ATestMainMenuPlayerController* Spawned = Ctx.World->SpawnActorDeferred<ATestMainMenuPlayerController>(
		ATestMainMenuPlayerController::StaticClass(), FTransform::Identity, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (Spawned == nullptr)
	{
		return nullptr;
	}
	Spawned->SetEntries(MakeMenuEntries());
	Spawned->FinishSpawning(FTransform::Identity);
	return Spawned;
}

bool FMainMenuSpec::WriteSlot(const FString& Slot, int32 Value, const FDateTime& When)
{
	Participant->IntValue = Value;
	if (!Ctx.Env.Save->SaveGame(Slot))
	{
		AddError(FString::Printf(TEXT("Harness problem: slot %s could not be saved."), *Slot));
		return false;
	}
	if (!MainMenuSpecPrivate::SetSlotDate(Ctx.Env, Slot, When))
	{
		AddError(FString::Printf(TEXT("Harness problem: the SavedAtUtc of slot %s could not be rewritten and read back."), *Slot));
		return false;
	}
	return true;
}

bool FMainMenuSpec::TruncateSlot(const FString& Slot)
{
	TArray<uint8> Bytes;
	if (!Ctx.Env.ReadBytes(Slot, Bytes) || Bytes.Num() < 4)
	{
		AddError(FString::Printf(TEXT("Harness problem: slot %s could not be read for truncation."), *Slot));
		return false;
	}
	Bytes.SetNum(Bytes.Num() / 2);
	if (!SaveTest::WriteFileBytes(Ctx.Env.SlotFile(Slot), Bytes))
	{
		AddError(FString::Printf(TEXT("Harness problem: slot %s could not be truncated."), *Slot));
		return false;
	}
	FSaveSlotHeader Header;
	if (Ctx.Env.Save->ReadSlotHeader(Slot, Header))
	{
		AddError(FString::Printf(TEXT("Harness problem: the truncated slot %s is still readable."), *Slot));
		return false;
	}
	return true;
}

void FMainMenuSpec::ExpectResumes(const TCHAR* Label, const FString& ExpectedSlot, int32 ExpectedValue)
{
	FString Found;
	if (TestTrue(FString::Printf(TEXT("%s: FindMostRecentSlot finds a usable slot"), Label), Menu->FindMostRecentSlot(Found)))
	{
		TestEqual(FString::Printf(TEXT("%s: FindMostRecentSlot names the slot with the latest SavedAtUtc"), Label), Found, ExpectedSlot);
	}

	Participant->IntValue = MainMenuSpecPrivate::NotLoadedValue;
	Menu->StartGame();

	if (TestEqual(FString::Printf(TEXT("%s: TravelToLevel called once"), Label), Menu->TravelCalls.Num(), 1))
	{
		TestTrue(FString::Printf(TEXT("%s: the level is GameLevelName"), Label), Menu->TravelCalls[0] == Menu->GetGameLevelNameForTest());
	}
	if (!TestTrue(FString::Printf(TEXT("%s: a load is pending"), Label), Ctx.Env.Save->HasPendingLoad()))
	{
		return;
	}
	TestTrue(FString::Printf(TEXT("%s: the pending load applies"), Label), Ctx.Env.Save->ApplyPendingLoad());
	TestEqual(FString::Printf(TEXT("%s: the value of the most recent slot was restored"), Label), Participant->IntValue, ExpectedValue);
	TestFalse(FString::Printf(TEXT("%s: the pending load was consumed"), Label), Ctx.Env.Save->HasPendingLoad());
}

UTestMainMenuWidget* FMainMenuSpec::MakeWidget(TStrongObjectPtr<UTestMainMenuWidget>& Holder, bool bGiveController)
{
	Holder.Reset(NewObject<UTestMainMenuWidget>(Ctx.Env.GameInstance.Get(), UTestMainMenuWidget::StaticClass(), NAME_None, RF_Transient));
	if (!Holder.IsValid())
	{
		return nullptr;
	}
	Holder->Initialize();
	if (!Holder->bBindingsOk)
	{
		AddError(TEXT("Harness problem: the three buttons could not be bound by reflection (StartButton, SettingsButton, QuitButton)."));
		return nullptr;
	}
	// Not run by Initialize in a test (no PlayerContext): this is what wires the three OnClicked.
	Holder->CallNativeOnInitializedForTest();
	if (bGiveController)
	{
		IPlayerUIWidget::Execute_InitializeForPlayer(Holder.Get(), Menu, nullptr);
	}
	return Holder.Get();
}

void FMainMenuSpec::Define()
{
	using namespace MainMenuSpecPrivate;

	BeforeEach([this]()
	{
		bReady = false;
		Menu = nullptr;
		RealGuards.Reset();
		for (const FName SlotName : SaveSlotNames::GetAllInOrder())
		{
			SaveIsolation::FRealSlotGuard& Guard = RealGuards.AddDefaulted_GetRef();
			Guard.Capture(SlotName.ToString());
		}
		if (!Ctx.Start(*this))
		{
			return;
		}
		Participant.Reset(NewObject<USaveTestParticipant>(GetTransientPackage()));
		Participant->Key = FName(TEXT("Demo"));
		Participant->IntValue = NotLoadedValue;
		if (!Ctx.Env.Save->RegisterParticipant(Participant.Get()))
		{
			return;
		}
		Menu = SpawnMenu();
		bReady = Menu != nullptr;
	});

	AfterEach([this]()
	{
		Menu = nullptr;
		Participant.Reset();
		Ctx.Stop();
		bReady = false;
		for (const SaveIsolation::FRealSlotGuard& Guard : RealGuards)
		{
			Guard.Verify(*this);
		}
	});

	// ---------------------------------------------------------------------------------------------------------------------
	// Criterion 1: configuration
	// ---------------------------------------------------------------------------------------------------------------------

	// Mutation: GameDefaultMap still pointing at Lvl_Principal (the build would open in the cabin) -> red; Lvl_MainMenu not created or misspelled
	//           in the ini -> DoesPackageExist false, red; GameLevelName default misspelled (OpenLevel would fail silently at runtime) -> the
	//           Lvl_Principal package lookup is red.
	It("C1 the default map is Lvl_MainMenu and the two level packages exist", [this]()
	{
		const FString MapObjectPath = UGameMapsSettings::GetGameDefaultMap();
		FString MapPackage = MapObjectPath;
		MapObjectPath.Split(TEXT("."), &MapPackage, nullptr);
		TestEqual(TEXT("GameDefaultMap designates Lvl_MainMenu"), FPackageName::GetShortName(*MapPackage), FString(TEXT("Lvl_MainMenu")));
		TestTrue(FString::Printf(TEXT("the package of the default map exists (%s)"), *MapPackage), FPackageName::DoesPackageExist(MapPackage));

		// The level StartGame travels to, by its short name, next to the menu map (Maps/).
		const FName GameLevel = GetDefault<ATestMainMenuPlayerController>()->GetGameLevelNameForTest();
		TestEqual(TEXT("GameLevelName default"), GameLevel.ToString(), FString(TEXT("Lvl_Principal")));
		const FString GamePackage = FPackageName::GetLongPackagePath(MapPackage) / GameLevel.ToString();
		TestTrue(FString::Printf(TEXT("the package of the game level exists (%s)"), *GamePackage), FPackageName::DoesPackageExist(GamePackage));
	});

	// ---------------------------------------------------------------------------------------------------------------------
	// Criterion 2: Start without any slot
	// ---------------------------------------------------------------------------------------------------------------------

	// Mutation: StartGame always asks for a load (a slot that does not exist, or "Auto") -> HasPendingLoad true, red; StartGame does not travel -> red;
	//           the level name taken from the current level or hard coded instead of GameLevelName -> the second travel is red; two travels -> red.
	It("C2 Start without any slot travels to the game level once and queues no load", [this]()
	{
		if (!RequireHarness()) { return; }
		FString Unused;
		TestFalse(TEXT("harness: no slot exists, FindMostRecentSlot is false"), Menu->FindMostRecentSlot(Unused));

		Menu->StartGame();
		if (TestEqual(TEXT("TravelToLevel called once"), Menu->TravelCalls.Num(), 1))
		{
			TestTrue(TEXT("the level is GameLevelName (Lvl_Principal)"), Menu->TravelCalls[0] == FName(TEXT("Lvl_Principal")));
		}
		TestFalse(TEXT("a new game queues no load"), Ctx.Env.Save->HasPendingLoad());
		TestEqual(TEXT("StartGame never quits"), Menu->QuitCalls, 0);

		// The name comes from the property, not from a constant.
		Menu->SetGameLevelNameForTest(FName(TEXT("Lvl_ElsewhereForTest")));
		Menu->StartGame();
		if (TestEqual(TEXT("second StartGame: one more travel"), Menu->TravelCalls.Num(), 2))
		{
			TestTrue(TEXT("second StartGame: the level follows GameLevelName"), Menu->TravelCalls[1] == FName(TEXT("Lvl_ElsewhereForTest")));
		}
		TestFalse(TEXT("still no pending load"), Ctx.Env.Save->HasPendingLoad());
	});

	// ---------------------------------------------------------------------------------------------------------------------
	// Criterion 3: Start with several slots
	// ---------------------------------------------------------------------------------------------------------------------

	// The Auto file is rewritten FIRST: its file time is the OLDEST while its header date is the NEWEST.
	// Mutation (critical): the save is ignored (new game) -> HasPendingLoad false, red; the oldest slot is taken -> Participant value wrong, red;
	//           the first slot of the list is taken whatever the date -> Auto here: this one stays green, the manual case below turns red;
	//           the LAST slot of the list is taken -> Manual2Value, red here; the most recent FILE on disk is taken instead of the most recent
	//           header -> Manual2 (rewritten last), red; Auto excluded from the candidates (the spec includes it) -> Manual2Value, red.
	It("C3 Start resumes the most recent slot when it is Auto", [this]()
	{
		if (!RequireHarness()) { return; }
		if (!WriteSlot(TEXT("Auto"), AutoValue, MenuSpecDate(3, 3))) { return; }
		if (!WriteSlot(TEXT("Manual1"), Manual1Value, MenuSpecDate(1, 1))) { return; }
		if (!WriteSlot(TEXT("Manual2"), Manual2Value, MenuSpecDate(2, 2))) { return; }

		ExpectResumes(TEXT("Auto newest"), TEXT("Auto"), AutoValue);
	});

	// Manual2 is rewritten FIRST (oldest file time, newest header); Auto is the oldest header and the newest file.
	// Mutation (critical): the first existing slot of the list is taken (Auto) -> AutoValue, red; the most recent file on disk is taken -> Auto, red;
	//           Auto always preferred as "the autosave" -> red; the dates compared as text or reversed (oldest wins) -> Manual1Value or AutoValue, red.
	It("C3 Start resumes the most recent slot when it is a manual one", [this]()
	{
		if (!RequireHarness()) { return; }
		if (!WriteSlot(TEXT("Manual2"), Manual2Value, MenuSpecDate(3, 3))) { return; }
		if (!WriteSlot(TEXT("Manual1"), Manual1Value, MenuSpecDate(2, 2))) { return; }
		if (!WriteSlot(TEXT("Auto"), AutoValue, MenuSpecDate(1, 1))) { return; }

		ExpectResumes(TEXT("Manual2 newest"), TEXT("Manual2"), Manual2Value);
	});

	// Spec: "Egalite : le premier de GetAllInOrder()".
	// Mutation: the comparison is >= (the last of the tied slots wins) -> Manual1Value or Manual2Value, red; the iteration order is reversed -> red.
	It("C3 on equal dates the first slot of the display order wins", [this]()
	{
		if (!RequireHarness()) { return; }
		if (!WriteSlot(TEXT("Manual2"), Manual2Value, MenuSpecDate(3, 3))) { return; }
		if (!WriteSlot(TEXT("Manual1"), Manual1Value, MenuSpecDate(3, 3))) { return; }
		if (!WriteSlot(TEXT("Auto"), AutoValue, MenuSpecDate(3, 3))) { return; }

		ExpectResumes(TEXT("tie"), TEXT("Auto"), AutoValue);
	});

	// Spec: "pas ListSlots, qui renverrait aussi un fichier depose a la main".
	// Mutation: the candidates come from ListSlots (every file of the folder) -> the dropped file is the newest, HandDroppedValue is restored, red.
	It("C3 a slot file dropped by hand outside the four game slots is never resumed", [this]()
	{
		if (!RequireHarness()) { return; }
		if (!WriteSlot(TEXT("Auto"), AutoValue, MenuSpecDate(1, 1))) { return; }
		if (!WriteSlot(TEXT("DroppedByHand"), HandDroppedValue, MenuSpecDate(6, 6))) { return; }

		ExpectResumes(TEXT("hand dropped file"), TEXT("Auto"), AutoValue);
	});

	// ---------------------------------------------------------------------------------------------------------------------
	// Criterion 4: corrupted slots
	// ---------------------------------------------------------------------------------------------------------------------

	// The header of a truncated file has no date: Auto was the newest BEFORE the truncation. The remaining slots keep their order, Manual2 being
	// more recent than Manual1 while coming AFTER it in the list: only "the most recent usable one" gives Manual2Value.
	// Mutation (critical): a corrupted newest slot aborts the choice and starts a new game -> no pending load, red; the corrupted slot is queued
	//           anyway (RequestLoad before checking the header) -> the load fails, value stays NotLoadedValue, red; the fallback takes the first
	//           readable slot of the list instead of the most recent one -> Manual1Value, red; no LogSpooky_Spores Warning naming the ignored slot (an engine or LogSave warning no longer satisfies it) -> red; an Error
	//           logged by the controller -> unexpected error, red (only the "refused" error of the save core is declared).
	It("C4 a corrupted most recent slot is ignored with a warning and the next most recent one is resumed", [this]()
	{
		if (!RequireHarness()) { return; }
		// Declared before any read of the broken file: the core logs an Error for each refused file (at least once, count not pinned).
		AddExpectedMessagePlain(TEXT("refused"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 0);
		if (!WriteSlot(TEXT("Auto"), AutoValue, MenuSpecDate(3, 3))) { return; }
		if (!WriteSlot(TEXT("Manual1"), Manual1Value, MenuSpecDate(1, 1))) { return; }
		if (!WriteSlot(TEXT("Manual2"), Manual2Value, MenuSpecDate(2, 2))) { return; }
		if (!TruncateSlot(TEXT("Auto"))) { return; }

		SaveTest::FSaveLogCapture Capture;
		ExpectResumes(TEXT("corrupted Auto"), TEXT("Manual2"), Manual2Value);
		TestTrue(TEXT("the controller warned (LogSpooky_Spores Warning) that the Auto slot was ignored"),
			CountControllerWarnings(Capture, TEXT("save slot 'Auto' ignored")) >= 1);
	});

	// Mutation: all slots unusable still queues a load -> pending true, red; an unreadable slot treated as "the most recent" and queued -> red;
	//           FindMostRecentSlot true with only broken slots -> red; no travel (the game would stay on the menu) -> red; two travels -> red.
	It("C4 when every slot is corrupted Start begins a new game without any pending load", [this]()
	{
		if (!RequireHarness()) { return; }
		AddExpectedMessagePlain(TEXT("refused"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 0);
		if (!WriteSlot(TEXT("Auto"), AutoValue, MenuSpecDate(3, 3))) { return; }
		if (!WriteSlot(TEXT("Manual1"), Manual1Value, MenuSpecDate(1, 1))) { return; }
		if (!WriteSlot(TEXT("Manual2"), Manual2Value, MenuSpecDate(2, 2))) { return; }
		if (!TruncateSlot(TEXT("Auto")) || !TruncateSlot(TEXT("Manual1")) || !TruncateSlot(TEXT("Manual2"))) { return; }

		FString Unused;
		TestFalse(TEXT("FindMostRecentSlot reports no usable slot"), Menu->FindMostRecentSlot(Unused));
		Participant->IntValue = NotLoadedValue;
		Menu->StartGame();

		if (TestEqual(TEXT("TravelToLevel called once"), Menu->TravelCalls.Num(), 1))
		{
			TestTrue(TEXT("the level is GameLevelName"), Menu->TravelCalls[0] == Menu->GetGameLevelNameForTest());
		}
		TestFalse(TEXT("no pending load: a new game"), Ctx.Env.Save->HasPendingLoad());
		TestEqual(TEXT("nothing was applied"), Participant->IntValue, NotLoadedValue);
	});

	// ---------------------------------------------------------------------------------------------------------------------
	// Criterion 5: Quit
	// ---------------------------------------------------------------------------------------------------------------------

	// A valid slot exists on purpose: Quit must not resume anything either.
	// Mutation: QuitGame does not reach ExecuteQuit -> 0, red; it is called twice -> 2, red; QuitGame also starts the game (travel or load) -> red.
	It("C5 Quit calls ExecuteQuit once and does not travel or load", [this]()
	{
		if (!RequireHarness()) { return; }
		if (!WriteSlot(TEXT("Manual1"), Manual1Value, MenuSpecDate(1, 1))) { return; }

		Menu->QuitGame();
		TestEqual(TEXT("ExecuteQuit called once"), Menu->QuitCalls, 1);
		TestEqual(TEXT("no travel"), Menu->TravelCalls.Num(), 0);
		TestFalse(TEXT("no load queued"), Ctx.Env.Save->HasPendingLoad());
	});

	// ---------------------------------------------------------------------------------------------------------------------
	// Criteria 6 and 7: UI entries and Escape
	// ---------------------------------------------------------------------------------------------------------------------

	// Mutation: MainMenu not opened at start (the controller does not open the entry) -> red; Settings open at start -> red; OpenSettings opening
	//           another id (SettingsId ignored) -> Settings stays closed, red; the menu not hidden while Settings is open (HideWhileOpen lost) -> red;
	//           OpenSettings closing MainMenu instead of hiding it -> IsUIOpen(MainMenu) false, red; closing Settings leaving MainMenu hidden -> red;
	//           a second OpenSettings returning true -> red.
	It("C6 the menu is open at start and Settings opens over it then gives it back", [this]()
	{
		if (!RequireHarness()) { return; }
		TestTrue(TEXT("the MainMenu entry was created"), Menu->GetUIWidget(MenuEntryId) != nullptr);
		TestTrue(TEXT("after BeginPlay the MainMenu is open"), Menu->IsUIOpen(MenuEntryId));
		TestFalse(TEXT("after BeginPlay the MainMenu is not hidden"), Menu->IsUIHidden(MenuEntryId));
		TestFalse(TEXT("after BeginPlay Settings is closed"), Menu->IsUIOpen(SettingsEntryId));

		TestTrue(TEXT("OpenSettings succeeds"), Menu->OpenSettings());
		TestTrue(TEXT("Settings is open"), Menu->IsUIOpen(SettingsEntryId));
		TestTrue(TEXT("the MainMenu is hidden under Settings"), Menu->IsUIHidden(MenuEntryId));
		TestTrue(TEXT("the MainMenu is still open under Settings"), Menu->IsUIOpen(MenuEntryId));
		TestFalse(TEXT("opening Settings twice is refused (already open)"), Menu->OpenSettings());
		TestTrue(TEXT("still open after the refused call"), Menu->IsUIOpen(SettingsEntryId));

		TestTrue(TEXT("CloseUI(Settings) succeeds"), Menu->CloseUI(SettingsEntryId));
		TestFalse(TEXT("Settings is closed"), Menu->IsUIOpen(SettingsEntryId));
		TestFalse(TEXT("the MainMenu is no longer hidden"), Menu->IsUIHidden(MenuEntryId));
		TestTrue(TEXT("the MainMenu is still open"), Menu->IsUIOpen(MenuEntryId));
	});

	// Mutation: HandleEscapeInput overridden so that the first press does nothing or opens something else -> red; the second press not closing Settings
	//           -> red; Escape closing MainMenu too (or Settings close dropping MainMenu) -> red; the hide counter leaking across presses (third press) -> red.
	It("C7 Escape opens Settings then closes it and leaves the menu open", [this]()
	{
		if (!RequireHarness()) { return; }
		Menu->PressEscape();
		TestTrue(TEXT("first Escape opens Settings"), Menu->IsUIOpen(SettingsEntryId));
		TestTrue(TEXT("first Escape: the MainMenu is hidden"), Menu->IsUIHidden(MenuEntryId));

		Menu->PressEscape();
		TestFalse(TEXT("second Escape closes Settings"), Menu->IsUIOpen(SettingsEntryId));
		TestTrue(TEXT("second Escape: the MainMenu stays open"), Menu->IsUIOpen(MenuEntryId));
		TestFalse(TEXT("second Escape: the MainMenu is visible again"), Menu->IsUIHidden(MenuEntryId));

		Menu->PressEscape();
		TestTrue(TEXT("third Escape opens Settings again"), Menu->IsUIOpen(SettingsEntryId));
	});

	// ---------------------------------------------------------------------------------------------------------------------
	// Criterion 8: widget
	// ---------------------------------------------------------------------------------------------------------------------

	// The public functions of the widget, an initialization repeated (idempotent) and each action isolated from the two others.
	// Mutation: a widget function forwarding to the wrong controller action (Start/Settings/Quit swapped) -> the cross counters are red;
	//           an action doing nothing -> red; an action forwarded twice (a second listener added by the repeated InitializeForPlayer) -> counts 2, red.
	It("C8 the initialized widget forwards StartGame OpenSettings and QuitGame to the controller once each", [this]()
	{
		if (!RequireHarness()) { return; }
		TStrongObjectPtr<UTestMainMenuWidget> Holder;
		UTestMainMenuWidget* Widget = MakeWidget(Holder, true);
		if (!TestNotNull(TEXT("harness: widget built"), Widget)) { return; }
		IPlayerUIWidget::Execute_InitializeForPlayer(Widget, Menu, nullptr);

		Widget->StartGame();
		TestEqual(TEXT("StartGame: one travel"), Menu->TravelCalls.Num(), 1);
		TestEqual(TEXT("StartGame: no quit"), Menu->QuitCalls, 0);
		TestFalse(TEXT("StartGame: Settings stays closed"), Menu->IsUIOpen(SettingsEntryId));

		Widget->OpenSettings();
		TestTrue(TEXT("OpenSettings: Settings is open"), Menu->IsUIOpen(SettingsEntryId));
		TestEqual(TEXT("OpenSettings: no extra travel"), Menu->TravelCalls.Num(), 1);
		TestEqual(TEXT("OpenSettings: no quit"), Menu->QuitCalls, 0);

		Widget->QuitGame();
		TestEqual(TEXT("QuitGame: one quit"), Menu->QuitCalls, 1);
		TestEqual(TEXT("QuitGame: no extra travel"), Menu->TravelCalls.Num(), 1);
	});

	// Mutation: a button bound to the wrong handler -> the crossed counters are red; a button not wired in NativeOnInitialized -> its action is 0, red;
	//           a handler wired on two buttons -> a counter reaches 2 or a foreign action fires, red.
	It("C8 each button triggers its own action of the controller and only that one", [this]()
	{
		if (!RequireHarness()) { return; }
		TStrongObjectPtr<UTestMainMenuWidget> Holder;
		UTestMainMenuWidget* Widget = MakeWidget(Holder, true);
		if (!TestNotNull(TEXT("harness: widget built"), Widget)) { return; }

		Widget->TestSettingsButton->OnClicked.Broadcast();
		TestTrue(TEXT("the Settings button opens Settings"), Menu->IsUIOpen(SettingsEntryId));
		TestEqual(TEXT("the Settings button does not travel"), Menu->TravelCalls.Num(), 0);
		TestEqual(TEXT("the Settings button does not quit"), Menu->QuitCalls, 0);

		Widget->TestQuitButton->OnClicked.Broadcast();
		TestEqual(TEXT("the Quit button quits once"), Menu->QuitCalls, 1);
		TestEqual(TEXT("the Quit button does not travel"), Menu->TravelCalls.Num(), 0);

		Widget->TestStartButton->OnClicked.Broadcast();
		TestEqual(TEXT("the Start button travels once"), Menu->TravelCalls.Num(), 1);
		TestEqual(TEXT("the Start button does not quit again"), Menu->QuitCalls, 1);
	});

	// A widget that never received its controller (InitializeForPlayer not called) must do nothing and must not crash: the controller exists and
	// would show any action.
	// Mutation: the widget looks its controller up by itself (first player controller) -> the actions reach it, red; a null dereference -> crash, red.
	It("C8 a widget that was never initialized does nothing and does not crash", [this]()
	{
		if (!RequireHarness()) { return; }
		TStrongObjectPtr<UTestMainMenuWidget> Holder;
		UTestMainMenuWidget* Widget = MakeWidget(Holder, false);
		if (!TestNotNull(TEXT("harness: widget built"), Widget)) { return; }

		Widget->StartGame();
		Widget->OpenSettings();
		Widget->QuitGame();
		Widget->TestStartButton->OnClicked.Broadcast();
		Widget->TestSettingsButton->OnClicked.Broadcast();
		Widget->TestQuitButton->OnClicked.Broadcast();

		TestEqual(TEXT("no travel"), Menu->TravelCalls.Num(), 0);
		TestEqual(TEXT("no quit"), Menu->QuitCalls, 0);
		TestFalse(TEXT("Settings never opened"), Menu->IsUIOpen(SettingsEntryId));
		TestFalse(TEXT("no load queued"), Ctx.Env.Save->HasPendingLoad());
	});

	// ---------------------------------------------------------------------------------------------------------------------
	// Criterion 9: modal state and save slots flag
	// ---------------------------------------------------------------------------------------------------------------------

	// BeginPlay already ran in BeforeEach: the menu is not a pausing entry, so only its own BeginPlay can have asked for the modal state.
	// Mutation (critical): BeginPlay does not call ApplyModalState(true) -> ModalCalls empty and the cursor hidden, red; ApplyModalState(false)
	//           inherited from the game controller (hides the cursor) -> red; the override pausing the world -> PauseCalls holds true, red;
	//           opening Settings (not pausing) triggering a modal change -> ModalCalls grows, red.
	It("C9 the menu controller keeps the cursor visible and never pauses", [this]()
	{
		if (!RequireHarness()) { return; }
		TestTrue(TEXT("BeginPlay asked for the modal state once (true)"), Menu->ModalCalls == TArray<bool>({ true }));
		TestTrue(TEXT("the cursor is visible once the menu is up"), Menu->bShowMouseCursor);

		Menu->CallApplyModalState(false);
		TestTrue(TEXT("ApplyModalState(false): the cursor stays visible"), Menu->bShowMouseCursor);
		Menu->CallApplyModalState(true);
		TestTrue(TEXT("ApplyModalState(true): the cursor is visible"), Menu->bShowMouseCursor);

		Menu->OpenSettings();
		Menu->CloseUI(SettingsEntryId);
		TestTrue(TEXT("after closing Settings the cursor is still visible"), Menu->bShowMouseCursor);
		TestEqual(TEXT("opening and closing Settings does not touch the modal state"), Menu->ModalCalls.Num(), 3);
		TestFalse(TEXT("the world was never paused"), Menu->PauseCalls.Contains(true));
	});

	// The game controller keeps the behaviour the menu override must never leak into (the override must not be moved up into the parent), and the
	// virtual flag differs between the two, also seen through a pointer to the common parent (the type the save panel holds).
	// Mutation: the menu override of ApplyModalState moved into ASpooky_SporesPlayerController (cursor never hidden) -> the "hidden" line is red;
	//           the base AreSaveSlotsAvailable returning false -> red; the menu not overriding it -> true, red; AreSaveSlotsAvailable non virtual
	//           (the call through the parent type returns the parent value) -> red.
	It("C9 the game controller still hides the cursor when the last modal closes and keeps its save slots available", [this]()
	{
		if (!RequireHarness()) { return; }
		FUIWidgetEntry Pausing;
		Pausing.Id = FName(TEXT("PausingScreen"));
		Pausing.WidgetClass = UTestPlayerUIWidget::StaticClass();
		Pausing.bPausesGame = true;

		ATestUIPlayerController* Game = Ctx.World->SpawnActorDeferred<ATestUIPlayerController>(
			ATestUIPlayerController::StaticClass(), FTransform::Identity, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (!TestNotNull(TEXT("harness: game controller spawned"), Game)) { return; }
		Game->SetEntries({ Pausing });
		Game->bCallRealModal = true;
		Game->FinishSpawning(FTransform::Identity);

		TestFalse(TEXT("precondition: the game controller starts with a hidden cursor"), Game->bShowMouseCursor);
		Game->OpenUI(Pausing.Id);
		TestTrue(TEXT("a pausing screen shows the cursor"), Game->bShowMouseCursor);
		Game->CloseUI(Pausing.Id);
		TestFalse(TEXT("closing the last pausing screen hides the cursor again (game behaviour kept)"), Game->bShowMouseCursor);

		const ASpooky_SporesPlayerController* GameAsBase = Game;
		const ASpooky_SporesPlayerController* MenuAsBase = Menu;
		TestTrue(TEXT("the game controller offers its save slots"), GameAsBase->AreSaveSlotsAvailable());
		TestFalse(TEXT("the menu controller does not (seen through the parent type)"), MenuAsBase->AreSaveSlotsAvailable());
		TestFalse(TEXT("the menu controller does not (direct call)"), Menu->AreSaveSlotsAvailable());
	});

	// The real folder of the developer must be untouched after all of the above: checked in AfterEach by the guards (the four game slots).
}

#endif // WITH_DEV_AUTOMATION_TESTS
