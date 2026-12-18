// Automation Spec for the world teardown guard of ASpooky_SporesPlayerController: while UWorld::bIsTearingDown is true,
// OnPossess / OnUnPossess must NOT call IPlayerUIWidget::InitializeForPlayer on the widgets.
// Why: on a level reload the pawn destruction calls OnUnPossess in a dying world, and the inventory grid creates widgets there,
// which raises an engine ensure (UserWidget.cpp:2796).
//
// Same harness as PlayerUIControllerSpec (Tests/PlayerUITestHelpers.h): ATestUIPlayerController + UTestPlayerUIWidget that records its calls.
// The "normal world" tests are the counter-proof: without them the teardown tests would also pass if the notification no longer existed at all.
//
// Test world hygiene: bIsTearingDown is forced to true by the tests. It is reset in AfterEach (runs even after a failed assertion),
// before the world wrapper is destroyed, otherwise the cleanup of the test world warns "BeginTearingDown called twice".

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/PlayerUITestHelpers.h"
#include "Core/Controller/Spooky_SporesPlayerController.h"
#include "UI/PlayerUIWidget.h"
#include "UI/UIWidgetEntry.h"
#include "Blueprint/UserWidget.h"
#include "GameFramework/DefaultPawn.h"
#include "Engine/World.h"
#include "Engine/EngineTypes.h"
#include "Tests/AutomationCommon.h"

BEGIN_DEFINE_SPEC(FPlayerUITeardownSpec, "SpookySpores.UI.PlayerControllerTeardown",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

	TUniquePtr<FTestWorldWrapper> Wrapper;
	UWorld* World = nullptr;
	bool bWorldReady = false;
	ATestUIPlayerController* Controller = nullptr;
	UTestPlayerUIWidget* Widget = nullptr;

	bool RequireWorld();
	ADefaultPawn* SpawnPawn(const TCHAR* Name);
	// Spawns the controller with one interface widget (created at BeginPlay, so its creation call is already in Calls). False on harness failure.
	bool SpawnControllerWithWidget();

END_DEFINE_SPEC(FPlayerUITeardownSpec)

bool FPlayerUITeardownSpec::RequireWorld()
{
	if (!bWorldReady)
	{
		AddError(TEXT("Test world unavailable: harness problem, the assertions of this test did not run."));
	}
	return bWorldReady;
}

ADefaultPawn* FPlayerUITeardownSpec::SpawnPawn(const TCHAR* Name)
{
	FActorSpawnParameters Params;
	Params.Name = FName(Name);
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	return World->SpawnActor<ADefaultPawn>(ADefaultPawn::StaticClass(), FTransform(FVector(0.0, 0.0, 5000.0)), Params);
}

bool FPlayerUITeardownSpec::SpawnControllerWithWidget()
{
	const FName Id(TEXT("UI_Teardown"));
	ATestUIPlayerController* Spawned = World->SpawnActorDeferred<ATestUIPlayerController>(
		ATestUIPlayerController::StaticClass(), FTransform::Identity, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!TestNotNull(TEXT("harness: controller spawned"), Spawned))
	{
		return false;
	}
	FUIWidgetEntry Entry;
	Entry.Id = Id;
	Entry.WidgetClass = UTestPlayerUIWidget::StaticClass();
	Spawned->SetEntries({ Entry });
	Spawned->FinishSpawning(FTransform::Identity);
	Controller = Spawned;
	Widget = Cast<UTestPlayerUIWidget>(Controller->GetUIWidget(Id));
	return TestNotNull(TEXT("harness: interface widget created"), Widget);
}

void FPlayerUITeardownSpec::Define()
{
	BeforeEach([this]()
	{
		Wrapper = MakeUnique<FTestWorldWrapper>();
		bWorldReady = Wrapper->CreateTestWorld(EWorldType::Game) && Wrapper->BeginPlayInTestWorld();
		World = Wrapper->GetTestWorld();
		Controller = nullptr;
		Widget = nullptr;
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
		// Mandatory, even after a failed assertion: see the file header.
		if (World != nullptr)
		{
			World->bIsTearingDown = false;
		}
		Controller = nullptr;
		Widget = nullptr;
		Wrapper.Reset();
		World = nullptr;
		bWorldReady = false;
	});

	// Counter-proof of the two teardown tests.
	// Mutation: OnUnPossess no longer notifies the widgets (or the guard is inverted: skips when NOT tearing down) -> red.
	It("Normal world: OnUnPossess still notifies the widget with a null pawn", [this]()
	{
		if (!RequireWorld()) { return; }
		ADefaultPawn* Pawn = SpawnPawn(TEXT("TeardownPawnNormal"));
		if (!TestNotNull(TEXT("harness: pawn spawned"), Pawn)) { return; }
		if (!SpawnControllerWithWidget()) { return; }
		TestFalse(TEXT("precondition: the world is not tearing down"), World->bIsTearingDown);

		Controller->Possess(Pawn);
		if (!TestTrue(TEXT("harness: the controller owns the pawn"), Controller->GetPawn() == Pawn)) { return; }

		const int32 CallsBefore = Widget->Calls.Num();
		Controller->UnPossess();
		TestTrue(TEXT("harness: the pawn was released"), Controller->GetPawn() == nullptr);
		TestTrue(TEXT("OnUnPossess notified the widget"), Widget->Calls.Num() > CallsBefore);
		if (Widget->Calls.Num() > CallsBefore)
		{
			TestTrue(TEXT("the notification carries a null pawn"), Widget->Calls.Last().Pawn.Get() == nullptr);
		}
	});

	// Mutation: remove the bIsTearingDown guard from OnUnPossess (or from the shared helper InitializeWidgetsForPawn) -> the count grows
	//           and the last call carries a null pawn: red. Guard applied only in OnPossess -> red.
	It("Tearing down world: OnUnPossess does not call InitializeForPlayer on the widget", [this]()
	{
		if (!RequireWorld()) { return; }
		ADefaultPawn* Pawn = SpawnPawn(TEXT("TeardownPawnUnpossess"));
		if (!TestNotNull(TEXT("harness: pawn spawned"), Pawn)) { return; }
		if (!SpawnControllerWithWidget()) { return; }

		// Possess while the world is alive, as in a real session; the teardown starts afterwards.
		Controller->Possess(Pawn);
		if (!TestTrue(TEXT("harness: the controller owns the pawn"), Controller->GetPawn() == Pawn)) { return; }

		const int32 CallsBefore = Widget->Calls.Num();
		World->bIsTearingDown = true;
		Controller->UnPossess();
		World->bIsTearingDown = false;

		TestTrue(TEXT("harness: the pawn was released"), Controller->GetPawn() == nullptr);
		TestEqual(TEXT("no InitializeForPlayer call during the teardown"), Widget->Calls.Num(), CallsBefore);
		for (int32 Index = CallsBefore; Index < Widget->Calls.Num(); ++Index)
		{
			TestTrue(TEXT("no call with a null pawn during the teardown"), Widget->Calls[Index].Pawn.Get() != nullptr);
		}
	});

	// Counter-proof of the OnPossess test: outside a teardown a Possess does notify with the new pawn.
	// Mutation: OnPossess no longer notifies -> red.
	It("Normal world: OnPossess still notifies the widget with the new pawn", [this]()
	{
		if (!RequireWorld()) { return; }
		ADefaultPawn* Pawn = SpawnPawn(TEXT("TeardownPawnPossessNormal"));
		if (!TestNotNull(TEXT("harness: pawn spawned"), Pawn)) { return; }
		if (!SpawnControllerWithWidget()) { return; }

		const int32 CallsBefore = Widget->Calls.Num();
		Controller->Possess(Pawn);
		TestTrue(TEXT("harness: the controller owns the pawn"), Controller->GetPawn() == Pawn);
		TestTrue(TEXT("OnPossess notified the widget"), Widget->Calls.Num() > CallsBefore);
		if (Widget->Calls.Num() > CallsBefore)
		{
			TestTrue(TEXT("the notification carries the new pawn"), Widget->Calls.Last().Pawn.Get() == Pawn);
		}
	});

	// Mutation: remove the bIsTearingDown guard from OnPossess (or from the shared helper) -> the count grows: red. Guard applied only in OnUnPossess -> red.
	It("Tearing down world: OnPossess does not call InitializeForPlayer on the widget", [this]()
	{
		if (!RequireWorld()) { return; }
		ADefaultPawn* Pawn = SpawnPawn(TEXT("TeardownPawnPossess"));
		if (!TestNotNull(TEXT("harness: pawn spawned"), Pawn)) { return; }
		if (!SpawnControllerWithWidget()) { return; }

		const int32 CallsBefore = Widget->Calls.Num();
		World->bIsTearingDown = true;
		Controller->Possess(Pawn);
		World->bIsTearingDown = false;

		// The guard only concerns the UI notification: the possession itself must still happen.
		TestTrue(TEXT("the controller still owns the pawn"), Controller->GetPawn() == Pawn);
		TestEqual(TEXT("no InitializeForPlayer call during the teardown"), Widget->Calls.Num(), CallsBefore);
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
