// Automation Spec for the defeat flow of ASpooky_SporesPlayerController (subscription to UHeartSubsystem::OnHeartDestroyed, deletion of the Auto
// slot, opening of the Defeat screen, Escape guard, retry after a refused opening) and for UDefeatScreenWidget (Replay, ReturnToMainMenu).
// Source of truth: docs/specs/heart-defeat.md (removed at merge), criteria 6 to 10. Written from the spec and the public headers only: no .cpp
// of Source/ was read.
//
// World: SaveSpec::FFixture, so the REAL USaveSubsystem of the world writes to a temporary folder (the developer's real Auto.json is guarded and
// verified in AfterEach). The controller is AHeartTestController (Tests/HeartTestHelpers.h): local, widgets by the CreateUIWidget seam, pause by the
// ApplyModalState seam, deletion by the TryDeleteAutoSlot seam (counted, real unless forced to fail). The defeat is produced by a REAL Heart killed
// through ApplyDamage; a direct Broadcast is used only for "a second diffusion".
// Every test lists its mutation: the change of behaviour that must turn it red.
//
// Not covered here (reason):
// - The real CreateUIWidget of the Defeat entry, ZOrder 20, DA_InputContext_Defeat (priority 10, exclusive), BP entries and WBP_DefeatScreen:
//   Blueprint configuration and CreateWidget need a LocalPlayer, human test (the spec lists them).
// - The real pause and the visible cursor: only the ApplyModalState call is observed (same limit as PlayerUIControllerSpec).
// - "Sub-system absent": the real TryDeleteAutoSlot with no USaveSubsystem cannot be produced in a world that has a GameInstance; only the
//   forced failure (same Warning path) is tested.
// - The real travel of Replay / ReturnToMainMenu (OpenLevel): only the seam OpenLevelByName is observed.
// - "Nothing is logged" when Auto is absent is checked as "no LogSpooky_Spores Warning or Error line during the broadcast"; the other Warning checks also match a fragment of the production text (FWarningCapture), so a foreign warning cannot satisfy them.

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/HeartTestHelpers.h"
#include "Tests/SaveSpecHelpers.h"
#include "Tests/InputContextTestHelpers.h"
#include "Core/Controller/Spooky_SporesPlayerController.h"
#include "Input/InputContextDefinition.h"
#include "UI/UIWidgetEntry.h"
#include "Save/SaveSubsystem.h"
#include "Blueprint/UserWidget.h"
#include "Kismet/GameplayStatics.h"
#include "UObject/StrongObjectPtr.h"

namespace HeartDefeatUISpecPrivate
{
	const FName DefeatId(TEXT("Defeat"));
	const FName SettingsId(TEXT("Settings"));
	const FName OtherId(TEXT("HeartTest_OtherScreen"));
	const FString AutoSlot(TEXT("Auto"));
	const FString ManualSlot(TEXT("Manual1"));
	const TArray<bool> OnlyTrue = { true };
	const TArray<bool> OnlyFalse = { false };
	const TArray<FName> DefaultTravel = { FName(TEXT("Lvl_MainMenu")) };

	FUIWidgetEntry MakeEntry(FName Id, int32 ZOrder, bool bPausesGame, UInputContextDefinition* Context)
	{
		FUIWidgetEntry Entry;
		Entry.Id = Id;
		Entry.WidgetClass = UTestPlainUIWidget::StaticClass();
		Entry.ZOrder = ZOrder;
		Entry.bPausesGame = bPausesGame;
		Entry.Context = Context;
		return Entry;
	}

	int32 CountEvent(const UPlayerUITestListener& Listener, FName Id, bool bIsOpen)
	{
		int32 Count = 0;
		for (int32 Index = 0; Index < Listener.Num(); ++Index)
		{
			Count += (Listener.Ids[Index] == Id && Listener.States[Index] == bIsOpen) ? 1 : 0;
		}
		return Count;
	}
}

BEGIN_DEFINE_SPEC(FHeartDefeatUISpec, "SpookySpores.Heart.DefeatUI",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

	SaveSpec::FFixture Fx;
	InputContextTest::FKeeper Keep;
	AHeartTestController* Controller = nullptr;
	TStrongObjectPtr<UPlayerUITestListener> Listener;

	// Starts the world and spawns the local controller with the Defeat entry (exclusive, pausing), a Settings entry and, optionally, another
	// exclusive pausing screen. The Listener is bound after BeginPlay (events of the start are not counted).
	bool Open(bool bWithOtherExclusive = false);
	bool WriteSlot(const FString& Slot);
	bool SlotExists(const FString& Slot) const;
	USaveSubsystem* Save() const { return Fx.Env.Save; }

END_DEFINE_SPEC(FHeartDefeatUISpec)

bool FHeartDefeatUISpec::Open(bool bWithOtherExclusive)
{
	using namespace HeartDefeatUISpecPrivate;
	if (!Fx.StartWorld(*this))
	{
		return false;
	}
	TArray<FUIWidgetEntry> Entries;
	Entries.Add(MakeEntry(DefeatId, 20, true, Keep.MakeDef(10, true, true, 0)));
	Entries.Add(MakeEntry(SettingsId, 15, false, nullptr));
	if (bWithOtherExclusive)
	{
		Entries.Add(MakeEntry(OtherId, 12, true, Keep.MakeDef(5, true, true, 0)));
	}
	Controller = Fx.World->SpawnActorDeferred<AHeartTestController>(AHeartTestController::StaticClass(), FTransform::Identity, nullptr, nullptr,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!TestNotNull(TEXT("harness: controller spawned"), Controller))
	{
		return false;
	}
	Controller->SetEntries(Entries);
	Controller->bReportLocal = true; // the subscription to OnHeartDestroyed is made by local controllers only
	Controller->FinishSpawning(FTransform::Identity);
	Listener.Reset(NewObject<UPlayerUITestListener>());
	Controller->OnUIOpenChanged.AddDynamic(Listener.Get(), &UPlayerUITestListener::HandleUIOpenChanged);
	return TestNotNull(TEXT("harness: heart subsystem"), Fx.World->GetSubsystem<UHeartSubsystem>());
}

bool FHeartDefeatUISpec::WriteSlot(const FString& Slot)
{
	return TestTrue(*FString::Printf(TEXT("harness: slot %s written"), *Slot), Save() != nullptr && Save()->SaveGame(Slot));
}

bool FHeartDefeatUISpec::SlotExists(const FString& Slot) const
{
	return Save() != nullptr && Save()->DoesSlotExist(Slot);
}

void FHeartDefeatUISpec::Define()
{
	using namespace HeartDefeatUISpecPrivate;

	BeforeEach([this]()
	{
		Keep.Reset();
		Controller = nullptr;
		Fx.Begin();
	});

	AfterEach([this]()
	{
		Listener.Reset();
		Controller = nullptr;
		Fx.End(*this);
		Keep.Reset();
	});

	Describe("Defeat screen (criterion 6)", [this]()
	{
		It("opens Defeat once on a real lethal hit and pauses and a wounded Heart or a second diffusion opens nothing", [this]()
		{
			// Mutation: the controller does not subscribe (BeginPlay of a local controller), or subscribes on OnHealthChanged (the wounded step
			// opens it), or OpenUI is given another id, or bPausesGame is not honoured (ModalCalls empty), or the handler opens a second time
			// (two events / a second modal call).
			if (!Open()) { return; }
			AHeart* Heart = HeartTest::SpawnHeart(Fx.World);
			if (!TestNotNull(TEXT("harness: heart spawned"), Heart)) { return; }

			HeartTest::Damage(Heart, 30.0f);
			TestFalse(TEXT("a wounded Heart does not open the defeat screen"), Controller->IsUIOpen(DefeatId));
			TestEqual(TEXT("and no event at all"), Listener->Num(), 0);

			HeartTest::Damage(Heart, 1000.0f);
			TestTrue(TEXT("the lethal hit opens Defeat"), Controller->IsUIOpen(DefeatId));
			TestEqual(TEXT("exactly one open event"), CountEvent(*Listener, DefeatId, true), 1);
			TestTrue(TEXT("the game is paused through the modal seam (one call true)"), Controller->ModalCalls == OnlyTrue);

			UHeartSubsystem* Registry = Fx.World->GetSubsystem<UHeartSubsystem>();
			Registry->OnHeartDestroyed.Broadcast();
			TestEqual(TEXT("a second diffusion reopens nothing"), Listener->Num(), 1);
			TestTrue(TEXT("and does not touch the modal state again"), Controller->ModalCalls == OnlyTrue);
			TestTrue(TEXT("Defeat is still open"), Controller->IsUIOpen(DefeatId));
		});

		It("Escape does not close the defeat screen and opens nothing", [this]()
		{
			// Mutation: HandleEscapeInput loses its IsUIOpen(DefeatScreenId) guard: Escape closes the exclusive Defeat screen (and the pause)
			// on a world without Heart; or it falls through and opens Settings.
			if (!Open()) { return; }
			AHeart* Heart = HeartTest::SpawnHeart(Fx.World);
			if (!TestNotNull(TEXT("harness: heart spawned"), Heart)) { return; }
			HeartTest::Damage(Heart, 1000.0f);
			if (!TestTrue(TEXT("precondition: Defeat is open"), Controller->IsUIOpen(DefeatId))) { return; }
			const int32 EventsBefore = Listener->Num();
			const int32 ModalBefore = Controller->ModalCalls.Num();

			Controller->PressEscape();
			Controller->PressEscape();
			TestTrue(TEXT("Defeat is still open after Escape"), Controller->IsUIOpen(DefeatId));
			TestFalse(TEXT("the settings menu was not opened"), Controller->IsUIOpen(SettingsId));
			TestEqual(TEXT("no open or close event"), Listener->Num(), EventsBefore);
			TestEqual(TEXT("the pause was not released"), Controller->ModalCalls.Num(), ModalBefore);
		});

		It("a refused opening is retried when the blocking exclusive screen closes", [this]()
		{
			// Mutation: no retry (Defeat never opens: the player is stuck in a dead run with no screen), the retry is attempted on any event
			// (opens while Other is still open: impossible, refused again) or on OPEN events only, or it is lost after the first refusal,
			// or the refusal logs no LogSpooky_Spores Warning containing "was refused" (a foreign warning no longer satisfies it).
			using namespace HeartDefeatUISpecPrivate;
			if (!Open(true)) { return; }
			AHeart* Heart = HeartTest::SpawnHeart(Fx.World);
			if (!TestNotNull(TEXT("harness: heart spawned"), Heart)) { return; }
			if (!TestTrue(TEXT("harness: the other exclusive screen opens"), Controller->OpenUI(OtherId))) { return; }

			int32 Warnings = 0;
			{
				HeartTest::FWarningCapture Capture(TEXT("was refused"));
				HeartTest::Damage(Heart, 1000.0f);
				Warnings = Capture.Num();
			}
			TestFalse(TEXT("the opening was refused while the other exclusive screen is open"), Controller->IsUIOpen(DefeatId));
			TestTrue(TEXT("the refusal logged a Warning"), Warnings >= 1);
			TestEqual(TEXT("no Defeat event yet"), CountEvent(*Listener, DefeatId, true), 0);

			TestTrue(TEXT("closing the other screen"), Controller->CloseUI(OtherId));
			TestTrue(TEXT("Defeat opens at the next screen closing"), Controller->IsUIOpen(DefeatId));
			TestEqual(TEXT("exactly one Defeat open event"), CountEvent(*Listener, DefeatId, true), 1);

			// The retry is consumed: another closing opens nothing more.
			TestTrue(TEXT("harness: other screen opens again"), Controller->CloseUI(DefeatId) && Controller->OpenUI(OtherId));
			const int32 Before = CountEvent(*Listener, DefeatId, true);
			Controller->CloseUI(OtherId);
			TestEqual(TEXT("a consumed retry does not reopen Defeat later"), CountEvent(*Listener, DefeatId, true), Before);
		});
	});

	Describe("Auto slot deletion (criteria 7 to 9)", [this]()
	{
		It("deletes Auto as soon as the defeat is broadcast before the screen opens and leaves Manual1 intact", [this]()
		{
			// Mutation: the deletion moves into the widget buttons (Auto still exists at diffusion), or after OpenUI (DefeatOpenAtDeleteCall is
			// true), or the handler deletes every slot / calls a "delete all" (Manual1 gone), or rewrites Manual1 (bytes differ), or deletes
			// twice (DeleteCalls 2).
			if (!Open()) { return; }
			AHeart* Heart = HeartTest::SpawnHeart(Fx.World);
			if (!TestNotNull(TEXT("harness: heart spawned"), Heart)) { return; }
			if (!WriteSlot(AutoSlot) || !WriteSlot(ManualSlot)) { return; }
			TArray<uint8> ManualBefore;
			if (!TestTrue(TEXT("harness: Manual1 bytes read"), Fx.Env.ReadBytes(ManualSlot, ManualBefore))) { return; }

			HeartTest::Damage(Heart, 1000.0f);
			TestFalse(TEXT("Auto is gone at the diffusion, before any click"), SlotExists(AutoSlot));
			TestTrue(TEXT("Manual1 still exists"), SlotExists(ManualSlot));
			TArray<uint8> ManualAfter;
			TestTrue(TEXT("Manual1 can be read"), Fx.Env.ReadBytes(ManualSlot, ManualAfter));
			TestTrue(TEXT("Manual1 is byte for byte unchanged"), ManualAfter == ManualBefore);
			TestEqual(TEXT("TryDeleteAutoSlot was called exactly once"), Controller->DeleteCalls, 1);
			TestTrue(TEXT("it was called before the screen was open"), Controller->DefeatOpenAtDeleteCall == OnlyFalse);
			TestTrue(TEXT("and the screen is open afterwards"), Controller->IsUIOpen(DefeatId));
		});

		It("a Heart that is only wounded deletes nothing", [this]()
		{
			// Mutation: the handler is bound to OnHealthChanged or deletes on any damage: Auto disappears or DeleteCalls is 1.
			if (!Open()) { return; }
			AHeart* Heart = HeartTest::SpawnHeart(Fx.World);
			if (!TestNotNull(TEXT("harness: heart spawned"), Heart)) { return; }
			if (!WriteSlot(AutoSlot) || !WriteSlot(ManualSlot)) { return; }

			HeartTest::Damage(Heart, 99.0f);
			TestTrue(TEXT("Auto still exists"), SlotExists(AutoSlot));
			TestTrue(TEXT("Manual1 still exists"), SlotExists(ManualSlot));
			TestEqual(TEXT("TryDeleteAutoSlot never called"), Controller->DeleteCalls, 0);
		});

		It("a refused then retried defeat calls TryDeleteAutoSlot exactly once in total", [this]()
		{
			// Mutation: the deletion lives in the retry path or in OpenUI success only (0 calls while refused), or in both (2 calls), or the
			// handler deletes before the retry AND the retry deletes again; a second diffusion calling it again (3).
			using namespace HeartDefeatUISpecPrivate;
			if (!Open(true)) { return; }
			AHeart* Heart = HeartTest::SpawnHeart(Fx.World);
			if (!TestNotNull(TEXT("harness: heart spawned"), Heart)) { return; }
			if (!WriteSlot(AutoSlot) || !WriteSlot(ManualSlot)) { return; }
			if (!TestTrue(TEXT("harness: the other exclusive screen opens"), Controller->OpenUI(OtherId))) { return; }

			HeartTest::Damage(Heart, 1000.0f);
			TestFalse(TEXT("opening refused"), Controller->IsUIOpen(DefeatId));
			TestEqual(TEXT("Auto was deleted at once, although the screen is refused"), Controller->DeleteCalls, 1);
			TestFalse(TEXT("Auto is gone"), SlotExists(AutoSlot));

			Controller->CloseUI(OtherId);
			TestTrue(TEXT("the retry opened Defeat"), Controller->IsUIOpen(DefeatId));
			TestEqual(TEXT("TryDeleteAutoSlot was not called again by the retry"), Controller->DeleteCalls, 1);

			Fx.World->GetSubsystem<UHeartSubsystem>()->OnHeartDestroyed.Broadcast();
			TestEqual(TEXT("a second diffusion does not call it again"), Controller->DeleteCalls, 1);
			TestTrue(TEXT("Manual1 untouched through all of it"), SlotExists(ManualSlot));
		});

		It("a forced deletion failure logs a Warning and the defeat screen still opens", [this]()
		{
			// Mutation: the failure is ignored silently (no Warning), logged as an Error (fails the test by itself), or aborts the handler
			// before OpenUI (Defeat never opens).
			if (!Open()) { return; }
			Controller->bForceDeleteFailure = true;
			AHeart* Heart = HeartTest::SpawnHeart(Fx.World);
			if (!TestNotNull(TEXT("harness: heart spawned"), Heart)) { return; }
			if (!WriteSlot(AutoSlot)) { return; }

			int32 Warnings = 0;
			{
				HeartTest::FWarningCapture Capture(TEXT("could not be deleted"));
				HeartTest::Damage(Heart, 1000.0f);
				Warnings = Capture.Num();
			}
			TestEqual(TEXT("the deletion was attempted once"), Controller->DeleteCalls, 1);
			TestTrue(TEXT("a Warning was logged"), Warnings >= 1);
			TestTrue(TEXT("the defeat screen opened anyway"), Controller->IsUIOpen(DefeatId));
		});

		It("without an Auto slot TryDeleteAutoSlot is not called and nothing is logged", [this]()
		{
			// Mutation: the handler calls TryDeleteAutoSlot without checking DoesSlotExist (DeleteCalls 1, and a Warning because the slot is
			// absent), or logs "nothing to delete".
			if (!Open()) { return; }
			AHeart* Heart = HeartTest::SpawnHeart(Fx.World);
			if (!TestNotNull(TEXT("harness: heart spawned"), Heart)) { return; }
			if (!WriteSlot(ManualSlot)) { return; }
			TestFalse(TEXT("precondition: no Auto slot"), SlotExists(AutoSlot));

			int32 Warnings = 0;
			{
				HeartTest::FWarningCapture Capture(TEXT(""));
				HeartTest::Damage(Heart, 1000.0f);
				Warnings = Capture.Num();
			}
			TestEqual(TEXT("TryDeleteAutoSlot not called"), Controller->DeleteCalls, 0);
			TestEqual(TEXT("no LogSpooky_Spores Warning or Error logged"), Warnings, 0);
			TestTrue(TEXT("the screen opens"), Controller->IsUIOpen(DefeatId));
			TestTrue(TEXT("Manual1 untouched"), SlotExists(ManualSlot));
		});
	});

	Describe("Buttons (criterion 10)", [this]()
	{
		It("Replay travels to the current level without any pending load and leaves Auto alone", [this]()
		{
			// Mutation: Replay calls RequestLoad (HasPendingLoad true: the run would restart from a save), travels to another name (main menu
			// or empty), or deletes Auto (the slot recreated before the click is gone).
			if (!Open()) { return; }
			if (!WriteSlot(AutoSlot)) { return; }
			TArray<uint8> AutoBefore;
			if (!TestTrue(TEXT("harness: Auto bytes read"), Fx.Env.ReadBytes(AutoSlot, AutoBefore))) { return; }
			UHeartTestDefeatScreen* Widget = NewObject<UHeartTestDefeatScreen>(Controller);
			if (!TestNotNull(TEXT("harness: widget"), Widget)) { return; }
			const FName Expected(*UGameplayStatics::GetCurrentLevelName(Fx.World, true));
			if (!TestFalse(TEXT("harness: the test world has a level name"), Expected.IsNone() || Expected == FName(TEXT("Lvl_MainMenu")))) { return; }

			Widget->Replay();
			if (!TestEqual(TEXT("exactly one travel"), Widget->Travels.Num(), 1)) { return; }
			TestTrue(TEXT("to the current level"), Widget->Travels[0] == Expected);
			TestFalse(TEXT("no load is pending: the world restarts from its default values"), Save()->HasPendingLoad());
			TestTrue(TEXT("Auto still exists"), SlotExists(AutoSlot));
			TArray<uint8> AutoAfter;
			TestTrue(TEXT("Auto is byte for byte unchanged"), Fx.Env.ReadBytes(AutoSlot, AutoAfter) && AutoAfter == AutoBefore);
		});

		It("ReturnToMainMenu travels to MainMenuLevelName and leaves Auto alone", [this]()
		{
			// Mutation: the name is hard-coded (the edited value is ignored), the default is not Lvl_MainMenu, the button travels to the
			// current level, requests a load, or deletes Auto.
			if (!Open()) { return; }
			if (!WriteSlot(AutoSlot)) { return; }
			UHeartTestDefeatScreen* Widget = NewObject<UHeartTestDefeatScreen>(Controller);
			if (!TestNotNull(TEXT("harness: widget"), Widget)) { return; }

			Widget->ReturnToMainMenu();
			TestTrue(TEXT("default value Lvl_MainMenu and one travel"), Widget->Travels == DefaultTravel);
			Widget->SetMainMenuLevel(FName(TEXT("Lvl_HeartTestOther")));
			Widget->ReturnToMainMenu();
			if (!TestEqual(TEXT("two travels in total"), Widget->Travels.Num(), 2)) { return; }
			TestTrue(TEXT("the edited MainMenuLevelName is used"), Widget->Travels[1] == FName(TEXT("Lvl_HeartTestOther")));
			TestFalse(TEXT("no load is pending"), Save()->HasPendingLoad());
			TestTrue(TEXT("Auto still exists"), SlotExists(AutoSlot));
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
