// Automation Specs for the top-down management view (docs/specs/topdown-view.md, removed at merge): UWaveSpawnerSubsystem::IsWaveActive,
// ASpooky_SporesPlayerController::TryOpenManagementView, AManagementCamera (enter and exit glide, free camera, bounds, zoom) and the zone marker.
// Written from the spec only (acceptance criteria, API, edge cases), never from the implementation.
//
// Harness: ATestUIPlayerController (Tests/PlayerUITestHelpers.h) records the two protected seams ApplyModalState and ApplyManagementViewTarget
// (no pause, no PlayerCameraManager in a test world). The camera is the REAL AManagementCamera spawned by the controller and ticked by the test
// world in steps of 0.05 s (a test world tick is capped at 0.4 s). Tuning values (BlendTime, MoveSpeed...) are read from the camera class defaults
// by reflection, so the tests follow a re-tuning instead of hard-coding a placeholder. The zone sits at (1000,-500,100), NOT at the origin, so a
// height or a bound computed from absolute coordinates cannot pass by coincidence.
//
// Zoom direction (decision of the orchestrator, not of the spec): ZoomInput with a positive axis = wheel up = zoom in = the height DECREASES.
//
// Not automated (human test in PIE): mouse delta of the middle-click chord, cursor hidden then restored, the real pause, the first person
// view of the player body, FOV and quality of the lerp, look of the marker, the assets (IMC_ManagementView, DA_InputContext_ManagementView,
// IA_*, UIEntries of BP_FirstPersonPlayerController, key B in IMC_Gameplay, row of DA_KeyBindingCatalog, WBP_ManagementView HitTestInvisible).
// Every group lists its mutation: the change of behaviour that must turn it red.

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/PlayerUITestHelpers.h"
#include "Tests/InventoryUITestHelpers.h"
#include "Tests/InputContextTestHelpers.h"
#include "Tests/SaveUITestHelpers.h"
#include "Base/BaseZone.h"
#include "Base/ManagementCamera.h"
#include "Core/Controller/Spooky_SporesPlayerController.h"
#include "Enemies/EnemyWaveSpawner.h"
#include "Enemies/WaveSpawnerSubsystem.h"
#include "Settings/SaveSlotsPanelWidget.h"
#include "UI/InventoryScreenWidget.h"
#include "UI/PlayerUIWidget.h"
#include "UI/UIWidgetEntry.h"
#include "EnhancedInputComponent.h"
#include "EngineUtils.h"
#include "InputAction.h"
#include "GameFramework/DefaultPawn.h"
#include "Engine/World.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"
#include "Tests/AutomationCommon.h"

namespace MgmtViewTest
{
	const FName ViewId(TEXT("ManagementView"));
	const FName InventoryId(TEXT("Inventory"));
	const FName SettingsId(TEXT("Settings"));

	constexpr float StepSeconds = 0.05f;

	// Pawn far outside the zone AABB + margin on both axes, and a pawn inside it.
	const FVector PawnOutside(3000.0, 900.0, 200.0);
	const FVector PawnInside(1100.0, -400.0, 200.0);
	const FVector ZoneLocation(1000.0, -500.0, 100.0);

	// Tuning values of AManagementCamera, read by reflection on its class defaults.
	struct FValues
	{
		float BlendTime = 0.0f;
		float MoveSpeed = 0.0f;
		float RotationSpeed = 0.0f;
		float StartPitch = 0.0f;
		float MinPitch = 0.0f;
		float MaxPitch = 0.0f;
		float ZoomSpeed = 0.0f;
		float MinHeight = 0.0f;
		float MaxHeight = 0.0f;
		float StartHeight = 0.0f;
		float BoundsMargin = 0.0f;
	};

	inline bool ReadFloat(const UObject* Object, const TCHAR* Name, float& OutValue)
	{
		const FFloatProperty* Property = FindFProperty<FFloatProperty>(Object->GetClass(), Name);
		if (Property == nullptr)
		{
			return false;
		}
		OutValue = Property->GetPropertyValue_InContainer(Object);
		return true;
	}

	inline bool LoadValues(FValues& Out)
	{
		const UObject* Defaults = GetDefault<AManagementCamera>();
		return ReadFloat(Defaults, TEXT("BlendTime"), Out.BlendTime) && ReadFloat(Defaults, TEXT("MoveSpeed"), Out.MoveSpeed)
			&& ReadFloat(Defaults, TEXT("RotationSpeed"), Out.RotationSpeed) && ReadFloat(Defaults, TEXT("StartPitch"), Out.StartPitch)
			&& ReadFloat(Defaults, TEXT("MinPitch"), Out.MinPitch) && ReadFloat(Defaults, TEXT("MaxPitch"), Out.MaxPitch)
			&& ReadFloat(Defaults, TEXT("ZoomSpeed"), Out.ZoomSpeed) && ReadFloat(Defaults, TEXT("MinHeight"), Out.MinHeight)
			&& ReadFloat(Defaults, TEXT("MaxHeight"), Out.MaxHeight) && ReadFloat(Defaults, TEXT("StartHeight"), Out.StartHeight)
			&& ReadFloat(Defaults, TEXT("BoundsMargin"), Out.BoundsMargin);
	}

	inline bool Near(double A, double B, double Tolerance)
	{
		return FMath::Abs(A - B) <= Tolerance;
	}

	inline bool YawNear(double A, double B, double Tolerance)
	{
		return FMath::Abs(FMath::FindDeltaAngleDegrees(A, B)) <= Tolerance;
	}

	inline void ExpectNear(FAutomationTestBase& Test, const TCHAR* What, double Actual, double Expected, double Tolerance)
	{
		Test.TestTrue(*FString::Printf(TEXT("%s: expected %.3f (+/- %.3f), got %.3f"), What, Expected, Tolerance, Actual), Near(Actual, Expected, Tolerance));
	}

	inline void ExpectNearVec(FAutomationTestBase& Test, const TCHAR* What, const FVector& Actual, const FVector& Expected, double Tolerance)
	{
		Test.TestTrue(*FString::Printf(TEXT("%s: expected %s (+/- %.3f), got %s"), What, *Expected.ToString(), Tolerance, *Actual.ToString()),
			(Actual - Expected).Size() <= Tolerance);
	}

	inline void ExpectYaw(FAutomationTestBase& Test, const TCHAR* What, double Actual, double Expected, double Tolerance)
	{
		Test.TestTrue(*FString::Printf(TEXT("%s: expected yaw %.3f (+/- %.3f), got %.3f"), What, Expected, Tolerance, Actual), YawNear(Actual, Expected, Tolerance));
	}

	inline int32 CountCameras(UWorld* World)
	{
		int32 Count = 0;
		for (TActorIterator<AManagementCamera> It(World); It; ++It)
		{
			Count += IsValid(*It) ? 1 : 0;
		}
		return Count;
	}

	inline AManagementCamera* FindCamera(UWorld* World)
	{
		for (TActorIterator<AManagementCamera> It(World); It; ++It)
		{
			if (IsValid(*It))
			{
				return *It;
			}
		}
		return nullptr;
	}

	// Executes every binding of the action whose trigger event passes the filter. Returns how many ran.
	inline int32 Fire(const UEnhancedInputComponent* Input, const UInputAction* Action, TFunctionRef<bool(ETriggerEvent)> Filter)
	{
		int32 Fired = 0;
		for (const TUniquePtr<FEnhancedInputActionEventBinding>& Binding : Input->GetActionEventBindings())
		{
			if (Binding->GetAction() == Action && Filter(Binding->GetTriggerEvent()))
			{
				Binding->Execute(FInputActionInstance(Action));
				++Fired;
			}
		}
		return Fired;
	}

	struct FRigOptions
	{
		bool bZone = true;
		bool bPawn = true;
		FVector PawnLocation = PawnOutside;
		double PawnYaw = 30.0;
		bool bBindInput = false;
	};

	// Everything a test needs: a base zone, a pawn, the controller with its three exclusive screens (management view, inventory, settings).
	struct FRig
	{
		InputContextTest::FKeeper Keep;
		FTestWorldWrapper* Wrapper = nullptr;
		UWorld* World = nullptr;
		ATestUIPlayerController* Controller = nullptr;
		ABaseZone* Zone = nullptr;
		ADefaultPawn* Pawn = nullptr;
		UEnhancedInputComponent* Input = nullptr;
		FValues V;
		TStrongObjectPtr<UManagementViewTestListener> Refused;
		TStrongObjectPtr<UInputAction> OpenAction;
		TStrongObjectPtr<UInputAction> MoveAction;
		TStrongObjectPtr<UInputAction> LookAction;
		TStrongObjectPtr<UInputAction> ZoomAction;

		bool Build(FAutomationTestBase& Test, FTestWorldWrapper* InWrapper, UWorld* InWorld, const FRigOptions& Options)
		{
			Wrapper = InWrapper;
			World = InWorld;
			if (!Test.TestTrue(TEXT("harness: the tuning values of AManagementCamera are readable by reflection"), LoadValues(V)))
			{
				return false;
			}
			// Headroom needed by the tests (not a behaviour under test).
			if (!Test.TestTrue(TEXT("harness: StartHeight is strictly inside [MinHeight, MaxHeight] and StartPitch inside [MinPitch, MaxPitch]"),
					V.MinHeight < V.StartHeight && V.StartHeight < V.MaxHeight && V.MinPitch < V.StartPitch && V.StartPitch < V.MaxPitch
					&& V.MoveSpeed > 0.0f && V.RotationSpeed > 0.0f && V.ZoomSpeed > 0.0f && V.BlendTime > 0.0f))
			{
				return false;
			}
			if (Options.bZone)
			{
				Zone = World->SpawnActor<ABaseZone>(ABaseZone::StaticClass(), FTransform(ZoneLocation));
				if (!Test.TestNotNull(TEXT("harness: zone spawned"), Zone))
				{
					return false;
				}
			}
			if (Options.bPawn)
			{
				FActorSpawnParameters Params;
				Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
				Pawn = World->SpawnActor<ADefaultPawn>(ADefaultPawn::StaticClass(), FTransform(FRotator(0.0, Options.PawnYaw, 0.0), Options.PawnLocation), Params);
				if (!Test.TestNotNull(TEXT("harness: pawn spawned"), Pawn))
				{
					return false;
				}
			}

			UInputContextDefinition* ViewContext = Keep.MakeDef(10, true, true, 1);
			UInputContextDefinition* InventoryContext = Keep.MakeDef(10, true, true, 1);
			UInputContextDefinition* SettingsContext = Keep.MakeDef(10, true, true, 1);
			UInputContextDefinition* GameplayContext = Keep.MakeDef(0, true, false, 1);

			ATestUIPlayerController* Spawned = World->SpawnActorDeferred<ATestUIPlayerController>(
				ATestUIPlayerController::StaticClass(), FTransform::Identity, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
			if (!Test.TestNotNull(TEXT("harness: controller spawned"), Spawned))
			{
				return false;
			}
			Spawned->SetEntries({ MakeEntry(ViewId, ViewContext), MakeEntry(InventoryId, InventoryContext, true), MakeEntry(SettingsId, SettingsContext) });
			Spawned->SetEscapeMenuId(SettingsId);
			if (Options.bBindInput)
			{
				OpenAction.Reset(NewObject<UInputAction>(GetTransientPackage(), NAME_None, RF_Transient));
				MoveAction.Reset(NewObject<UInputAction>(GetTransientPackage(), NAME_None, RF_Transient));
				LookAction.Reset(NewObject<UInputAction>(GetTransientPackage(), NAME_None, RF_Transient));
				ZoomAction.Reset(NewObject<UInputAction>(GetTransientPackage(), NAME_None, RF_Transient));
				Spawned->SetManagementActions(OpenAction.Get(), MoveAction.Get(), LookAction.Get(), ZoomAction.Get());
				Spawned->SetGameplayContext(GameplayContext);
			}
			if (Pawn != nullptr)
			{
				// Same trick as the other specs: SetPawn is enough for "the controller currently has this pawn".
				Spawned->SetPawn(Pawn);
			}
			Spawned->FinishSpawning(FTransform::Identity);
			Controller = Spawned;
			if (!Test.TestTrue(TEXT("harness: the management view id of the controller is the one of the spec"), Controller->GetManagementViewId() == ViewId))
			{
				return false;
			}
			if (Options.bBindInput)
			{
				Input = Controller->RunInputSetup();
				if (!Test.TestNotNull(TEXT("harness: Enhanced Input component after SetupInputComponent"), Input))
				{
					return false;
				}
			}
			Refused.Reset(NewObject<UManagementViewTestListener>(GetTransientPackage()));
			Controller->OnManagementViewRefused.AddDynamic(Refused.Get(), &UManagementViewTestListener::HandleRefused);
			return true;
		}

		FUIWidgetEntry MakeEntry(FName Id, UInputContextDefinition* Context, bool bInventory = false) const
		{
			FUIWidgetEntry Entry;
			Entry.Id = Id;
			Entry.WidgetClass = bInventory ? TSubclassOf<UUserWidget>(UTestInventoryScreenWidget::StaticClass()) : TSubclassOf<UUserWidget>(UTestPlayerUIWidget::StaticClass());
			Entry.bPausesGame = true;
			Entry.Context = Context;
			return Entry;
		}

		void TickSteps(int32 Steps) const
		{
			for (int32 Index = 0; Index < Steps; ++Index)
			{
				Wrapper->TickTestWorld(StepSeconds);
			}
		}

		// Enough steps for a glide to be over (a little more than BlendTime: float accumulation must not leave it a hair short).
		int32 BlendSteps() const
		{
			return FMath::CeilToInt(V.BlendTime / StepSeconds) + 2;
		}

		int32 HalfBlendSteps() const
		{
			return FMath::RoundToInt(V.BlendTime * 0.5f / StepSeconds);
		}

		void GetEyes(FVector& OutLocation, FRotator& OutRotation) const
		{
			Pawn->GetActorEyesViewPoint(OutLocation, OutRotation);
		}

		double ZoneZ() const
		{
			return Zone->GetActorLocation().Z;
		}

		// World XY bounds the camera must stay in: the zone AABB grown by the margin.
		FVector2D BoundsMin() const
		{
			return FVector2D(Zone->GetActorLocation().X - Zone->GetZoneExtent().X - V.BoundsMargin, Zone->GetActorLocation().Y - Zone->GetZoneExtent().Y - V.BoundsMargin);
		}

		FVector2D BoundsMax() const
		{
			return FVector2D(Zone->GetActorLocation().X + Zone->GetZoneExtent().X + V.BoundsMargin, Zone->GetActorLocation().Y + Zone->GetZoneExtent().Y + V.BoundsMargin);
		}

		// The pose the camera must reach at the end of the enter glide: eyes XY brought into the bounds, StartHeight above the zone.
		FVector ExpectedTargetLocation() const
		{
			FVector Eyes;
			FRotator EyesRotation;
			GetEyes(Eyes, EyesRotation);
			const FVector2D Min = BoundsMin();
			const FVector2D Max = BoundsMax();
			return FVector(FMath::Clamp(Eyes.X, Min.X, Max.X), FMath::Clamp(Eyes.Y, Min.Y, Max.Y), ZoneZ() + V.StartHeight);
		}

		// Opens the view and plays the whole enter glide. Null (and a reported failure) if anything of the harness fails.
		AManagementCamera* OpenAndFinish(FAutomationTestBase& Test)
		{
			if (!Test.TestTrue(TEXT("harness: the view opens"), Controller->TryOpenManagementView()))
			{
				return nullptr;
			}
			TickSteps(BlendSteps());
			AManagementCamera* Camera = FindCamera(World);
			if (!Test.TestNotNull(TEXT("harness: a management camera exists"), Camera))
			{
				return nullptr;
			}
			if (!Test.TestFalse(TEXT("harness: the enter glide is over"), Camera->IsBlending()))
			{
				return nullptr;
			}
			return Camera;
		}

		// Displacement produced by one tick of the held axis (the axis is released afterwards).
		FVector MoveOnce(AManagementCamera* Camera, FVector2D Axis) const
		{
			const FVector Before = Camera->GetActorLocation();
			Camera->SetMoveAxis(Axis);
			TickSteps(1);
			Camera->SetMoveAxis(FVector2D::ZeroVector);
			return Camera->GetActorLocation() - Before;
		}

		// Displacement produced by one tick, without touching the held axis (to observe what the controller left in it).
		FVector TickDisplacement(AManagementCamera* Camera) const
		{
			const FVector Before = Camera->GetActorLocation();
			TickSteps(1);
			return Camera->GetActorLocation() - Before;
		}

		// True if the controller ever made the pawn the view target.
		bool GaveViewToPawn() const
		{
			for (const TWeakObjectPtr<AActor>& Call : Controller->ViewTargetCalls)
			{
				if (Call.Get() == Pawn)
				{
					return true;
				}
			}
			return false;
		}

		// What the spec says one tick of an axis must do: MoveSpeed * dt along the yaw, flat, axis clamped to a norm of 1.
		FVector ExpectedMove(double Yaw, FVector2D Axis) const
		{
			if (Axis.SizeSquared() > 1.0)
			{
				Axis = Axis.GetSafeNormal();
			}
			return FRotator(0.0, Yaw, 0.0).RotateVector(FVector(Axis.X, Axis.Y, 0.0)) * (V.MoveSpeed * StepSeconds);
		}
	};
}

// -------------------------------------------------------------------------------------------------------------------------------------
// Controller, camera, marker (plain test world)
// -------------------------------------------------------------------------------------------------------------------------------------

BEGIN_DEFINE_SPEC(FManagementViewSpec, "SpookySpores.ManagementView",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

	TUniquePtr<FTestWorldWrapper> Wrapper;
	UWorld* World = nullptr;
	bool bWorldReady = false;
	MgmtViewTest::FRig Rig;

	bool RequireWorld();
	bool Setup(const MgmtViewTest::FRigOptions& Options = MgmtViewTest::FRigOptions());

END_DEFINE_SPEC(FManagementViewSpec)

bool FManagementViewSpec::RequireWorld()
{
	if (!bWorldReady)
	{
		AddError(TEXT("Test world unavailable: harness problem, the assertions of this test did not run."));
	}
	return bWorldReady;
}

bool FManagementViewSpec::Setup(const MgmtViewTest::FRigOptions& Options)
{
	return RequireWorld() && Rig.Build(*this, Wrapper.Get(), World, Options);
}

void FManagementViewSpec::Define()
{
	using namespace MgmtViewTest;

	BeforeEach([this]()
	{
		Rig = FRig();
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
		Rig = FRig();
		Wrapper.Reset();
		World = nullptr;
		bWorldReady = false;
	});

	// =====================================================================================================================================
	// Entry and refusals
	// =====================================================================================================================================

	// Mutation: bShouldPerformFullTickWhenPaused is not set -> the FullTick line is red; ApplyModalState is called BEFORE the view is registered as
	//           open (or twice) -> the ViewOpenAtModalCall or the ModalCalls line is red; the camera is spawned but never made the view target, or
	//           spawned without PrimaryActorTick.bTickEvenWhenPaused -> red; the inventory is allowed to open over the view (non exclusive context
	//           or exclusivity ignored) -> the OpenInventoryOnTab / OpenUI(Settings) lines are red; the camera is not owned by the controller -> red.
	It("Entry outside a wave: the view opens and pauses and the camera becomes the view target and the exclusive screens are refused", [this]()
	{
		if (!Setup()) { return; }

		TestTrue(TEXT("TryOpenManagementView returns true"), Rig.Controller->TryOpenManagementView());
		TestTrue(TEXT("the view is open"), Rig.Controller->IsUIOpen(ViewId));
		if (!TestEqual(TEXT("ApplyModalState called exactly once"), Rig.Controller->ModalCalls.Num(), 1)) { return; }
		TestTrue(TEXT("ApplyModalState(true)"), Rig.Controller->ModalCalls[0]);
		TestTrue(TEXT("the view was already open when ApplyModalState ran (the cursor mode reads it)"), Rig.Controller->ViewOpenAtModalCall[0]);
		TestTrue(TEXT("bShouldPerformFullTickWhenPaused is on"), Rig.Controller->GetFullTickWhenPaused());
		TestEqual(TEXT("exactly one management camera"), CountCameras(World), 1);
		AManagementCamera* Camera = FindCamera(World);
		if (!TestNotNull(TEXT("a management camera exists"), Camera)) { return; }
		TestTrue(TEXT("the camera is the view target"), Rig.Controller->GetLastViewTarget() == Camera);
		TestTrue(TEXT("the camera ticks while paused"), Camera->PrimaryActorTick.bCanEverTick && Camera->PrimaryActorTick.bTickEvenWhenPaused);
		TestTrue(TEXT("the camera is owned by the controller (its exit glide targets the eyes of the controller pawn)"), Camera->GetOwner() == Rig.Controller);
		TestEqual(TEXT("no refusal event"), Rig.Refused->RefusedCount, 0);

		TestFalse(TEXT("OpenInventoryOnTab is refused while the view is open"), Rig.Controller->OpenInventoryOnTab(EInventoryTab::Inventory));
		TestFalse(TEXT("the inventory is closed"), Rig.Controller->IsUIOpen(InventoryId));
		TestFalse(TEXT("the settings screen refuses to open over the view"), Rig.Controller->OpenUI(SettingsId));
		TestTrue(TEXT("the view is still open"), Rig.Controller->IsUIOpen(ViewId));
	});

	// Mutation: the pawn check is removed (the camera is built from a null pawn, or the view opens anyway) -> red; the refusal does not broadcast
	//           -> the event line is red; the camera is spawned before the check and left orphan -> the camera count is red.
	It("Refusal without a pawn: nothing opens and one refusal event", [this]()
	{
		FRigOptions Options;
		Options.bPawn = false;
		if (!Setup(Options)) { return; }

		TestFalse(TEXT("TryOpenManagementView returns false"), Rig.Controller->TryOpenManagementView());
		TestFalse(TEXT("the view is closed"), Rig.Controller->IsUIOpen(ViewId));
		TestEqual(TEXT("no camera"), CountCameras(World), 0);
		TestEqual(TEXT("ApplyModalState not called"), Rig.Controller->ModalCalls.Num(), 0);
		TestEqual(TEXT("the view target seam not called"), Rig.Controller->ViewTargetCalls.Num(), 0);
		TestFalse(TEXT("bShouldPerformFullTickWhenPaused stays off"), Rig.Controller->GetFullTickWhenPaused());
		TestEqual(TEXT("OnManagementViewRefused broadcast once"), Rig.Refused->RefusedCount, 1);
	});

	// Mutation: the zone check is removed (null zone dereferenced, or the view opens with a camera that has no bounds) -> red;
	//           the refusal does not broadcast -> the event line is red.
	It("Refusal without a base zone: nothing opens and one refusal event", [this]()
	{
		FRigOptions Options;
		Options.bZone = false;
		if (!Setup(Options)) { return; }

		TestFalse(TEXT("TryOpenManagementView returns false"), Rig.Controller->TryOpenManagementView());
		TestFalse(TEXT("the view is closed"), Rig.Controller->IsUIOpen(ViewId));
		TestEqual(TEXT("no camera"), CountCameras(World), 0);
		TestEqual(TEXT("ApplyModalState not called"), Rig.Controller->ModalCalls.Num(), 0);
		TestEqual(TEXT("the view target seam not called"), Rig.Controller->ViewTargetCalls.Num(), 0);
		TestFalse(TEXT("bShouldPerformFullTickWhenPaused stays off"), Rig.Controller->GetFullTickWhenPaused());
		TestEqual(TEXT("OnManagementViewRefused broadcast once"), Rig.Refused->RefusedCount, 1);
	});

	// Edge case of the header (OpenUI refused by another exclusive screen): the camera is not spawned before the OpenUI verdict.
	// Mutation: the camera is spawned first and OpenUI refused afterwards -> an orphan camera is left (count 1), the full tick stays on, red.
	It("Refusal while another exclusive screen is open: no camera and no extra modal call", [this]()
	{
		if (!Setup()) { return; }
		if (!TestTrue(TEXT("harness: the settings screen opens"), Rig.Controller->OpenUI(SettingsId))) { return; }

		TestFalse(TEXT("TryOpenManagementView returns false"), Rig.Controller->TryOpenManagementView());
		TestFalse(TEXT("the view is closed"), Rig.Controller->IsUIOpen(ViewId));
		TestTrue(TEXT("the settings screen is still open"), Rig.Controller->IsUIOpen(SettingsId));
		TestEqual(TEXT("no camera left behind"), CountCameras(World), 0);
		TestEqual(TEXT("ApplyModalState only called for the settings screen"), Rig.Controller->ModalCalls.Num(), 1);
		TestFalse(TEXT("bShouldPerformFullTickWhenPaused stays off"), Rig.Controller->GetFullTickWhenPaused());
	});

	// =====================================================================================================================================
	// Enter glide
	// =====================================================================================================================================

	// Mutation (critical): the yaw of the target is 0 or the pitch is the eyes one -> the final yaw / pitch lines are red; the XY are not brought back
	//           into the bounds (or the margin is forgotten) -> the final location is red; the camera teleports to the target (no glide) -> the
	//           initial pose and the mid-glide lines are red; the height is the absolute Z instead of the Z above the zone actor (zone at Z=100)
	//           -> red; SetMoveAxis / LookInput / ZoomInput are honoured during the glide -> the final yaw, height or XY lines are red.
	It("Enter: the camera starts at the eyes and is strictly between at half the blend and ends at the target and ignores inputs meanwhile", [this]()
	{
		FRigOptions Options;
		Options.PawnYaw = 30.0;
		if (!Setup(Options)) { return; }
		FVector Eyes;
		FRotator EyesRotation;
		Rig.GetEyes(Eyes, EyesRotation);
		const FVector Target = Rig.ExpectedTargetLocation();
		if (!TestTrue(TEXT("harness: the eyes are outside the bounds on both axes (so that the clamp is exercised)"),
				Eyes.X > Rig.BoundsMax().X + 1.0 && Eyes.Y > Rig.BoundsMax().Y + 1.0)) { return; }
		if (!TestTrue(TEXT("harness: the eyes yaw is the one of the pawn (30)"), YawNear(EyesRotation.Yaw, 30.0, 0.5))) { return; }

		TestTrue(TEXT("TryOpenManagementView"), Rig.Controller->TryOpenManagementView());
		AManagementCamera* Camera = FindCamera(World);
		if (!TestNotNull(TEXT("camera"), Camera)) { return; }
		TestTrue(TEXT("blending"), Camera->IsBlending());
		ExpectNearVec(*this, TEXT("initial location = eyes"), Camera->GetActorLocation(), Eyes, 1.0);
		ExpectYaw(*this, TEXT("initial yaw = eyes"), Camera->GetActorRotation().Yaw, EyesRotation.Yaw, 0.5);
		ExpectNear(*this, TEXT("initial pitch = eyes"), Camera->GetActorRotation().Pitch, EyesRotation.Pitch, 0.5);

		Rig.TickSteps(Rig.HalfBlendSteps());
		const FVector Mid = Camera->GetActorLocation();
		TestTrue(TEXT("still blending at half the blend time"), Camera->IsBlending());
		TestTrue(TEXT("Z is strictly between start and target at half the blend"), Mid.Z > Eyes.Z + 1.0 && Mid.Z < Target.Z - 1.0);
		TestTrue(TEXT("X is strictly between start and target at half the blend"), Mid.X < Eyes.X - 1.0 && Mid.X > Target.X + 1.0);
		TestTrue(TEXT("Y is strictly between start and target at half the blend"), Mid.Y < Eyes.Y - 1.0 && Mid.Y > Target.Y + 1.0);

		// Inputs during the glide: ignored (the move axis stays held to the end).
		Camera->SetMoveAxis(FVector2D(1.0, 0.0));
		Camera->LookInput(FVector2D(500.0, 500.0));
		Camera->ZoomInput(3.0f);
		Rig.TickSteps(Rig.BlendSteps() - Rig.HalfBlendSteps());
		Camera->SetMoveAxis(FVector2D::ZeroVector);

		TestFalse(TEXT("the glide is over"), Camera->IsBlending());
		ExpectNearVec(*this, TEXT("final location = target (eyes XY clamped into the bounds, StartHeight above the zone)"), Camera->GetActorLocation(), Target, 1.0);
		ExpectYaw(*this, TEXT("final yaw = yaw of the eyes (no brutal rotation)"), Camera->GetActorRotation().Yaw, EyesRotation.Yaw, 0.5);
		ExpectNear(*this, TEXT("final pitch = StartPitch"), Camera->GetActorRotation().Pitch, Rig.V.StartPitch, 0.5);
		ExpectNear(*this, TEXT("GetHeight = StartHeight"), Camera->GetHeight(), Rig.V.StartHeight, 1.0);
		TestTrue(TEXT("the zone marker is visible (shown at the start of the entry)"), Rig.Zone->IsZoneMarkerVisible());
	});

	// Mutation: the XY are always clamped to a bound or to the zone center, or the clamp is applied even to a player inside the base -> the XY line is red.
	It("Enter with the player inside the base: the target XY are the eyes XY", [this]()
	{
		FRigOptions Options;
		Options.PawnLocation = PawnInside;
		Options.PawnYaw = 0.0;
		if (!Setup(Options)) { return; }
		AManagementCamera* Camera = Rig.OpenAndFinish(*this);
		if (Camera == nullptr) { return; }
		FVector Eyes;
		FRotator EyesRotation;
		Rig.GetEyes(Eyes, EyesRotation);

		ExpectNear(*this, TEXT("X = eyes X"), Camera->GetActorLocation().X, Eyes.X, 1.0);
		ExpectNear(*this, TEXT("Y = eyes Y"), Camera->GetActorLocation().Y, Eyes.Y, 1.0);
		ExpectNear(*this, TEXT("Z = zone Z + StartHeight"), Camera->GetActorLocation().Z, Rig.ZoneZ() + Rig.V.StartHeight, 1.0);
	});

	// =====================================================================================================================================
	// Exit glide
	// =====================================================================================================================================

	// Mutation (critical): the exit target is read once at BeginExit instead of at every tick -> the pawn moved during the glide, the final pose
	//           differs from the current eyes, red; the view target goes back to the pawn at the start of the exit -> the "still the camera" and
	//           the "not given back to the pawn yet" line is red; the camera is not destroyed or OnExitFinished fires twice -> red; the full tick stays on
	//           after the close -> red; the marker stays visible during the exit -> red.
	It("Exit: full tick off at once and camera still view target and ends on the current eyes then view back to the pawn and camera destroyed", [this]()
	{
		if (!Setup()) { return; }
		AManagementCamera* Camera = Rig.OpenAndFinish(*this);
		if (Camera == nullptr) { return; }
		if (!TestTrue(TEXT("precondition: the marker is visible in the view"), Rig.Zone->IsZoneMarkerVisible())) { return; }

		// Pose of the camera at the very moment the exit is announced (the controller destroys it right after, in its own handler).
		struct FExitRecord
		{
			int32 Fired = 0;
			FVector Location = FVector::ZeroVector;
			FRotator Rotation = FRotator::ZeroRotator;
		};
		const TSharedRef<FExitRecord> Record = MakeShared<FExitRecord>();
		// Raw pointer on purpose: the controller handler (bound first) may already have destroyed the actor, whose memory lives until the next GC.
		const AManagementCamera* RawCamera = Camera;
		Camera->OnExitFinished.AddLambda([Record, RawCamera]()
		{
			Record->Location = RawCamera->GetActorLocation();
			Record->Rotation = RawCamera->GetActorRotation();
			++Record->Fired;
		});

		TestTrue(TEXT("CloseUI"), Rig.Controller->CloseUI(ViewId));
		TestFalse(TEXT("the view is closed"), Rig.Controller->IsUIOpen(ViewId));
		TestFalse(TEXT("bShouldPerformFullTickWhenPaused is off right after the close"), Rig.Controller->GetFullTickWhenPaused());
		TestTrue(TEXT("the camera is still the view target during the glide"), Rig.Controller->GetLastViewTarget() == Camera);
		TestFalse(TEXT("the view target was not given back to the pawn yet"), Rig.GaveViewToPawn());
		TestTrue(TEXT("the camera is alive and gliding"), IsValid(Camera) && Camera->IsBlending());
		TestFalse(TEXT("the marker is hidden from the start of the exit"), Rig.Zone->IsZoneMarkerVisible());
		if (!TestEqual(TEXT("ApplyModalState(false) after the true"), Rig.Controller->ModalCalls.Num(), 2)) { return; }
		TestFalse(TEXT("the second modal call is false"), Rig.Controller->ModalCalls[1]);

		// The pawn moves and turns during the glide: the exit must follow the CURRENT eyes.
		Rig.TickSteps(Rig.HalfBlendSteps() / 2);
		TestTrue(TEXT("still gliding and not destroyed a quarter of the way"), IsValid(Camera) && Camera->IsBlending());
		Rig.Pawn->SetActorLocation(FVector(3500.0, -200.0, 300.0));
		Rig.Pawn->SetActorRotation(FRotator(0.0, -70.0, 0.0));
		Rig.TickSteps(Rig.BlendSteps());

		FVector Eyes;
		FRotator EyesRotation;
		Rig.GetEyes(Eyes, EyesRotation);
		TestEqual(TEXT("OnExitFinished fired exactly once"), Record->Fired, 1);
		ExpectNearVec(*this, TEXT("pose at the end of the exit = current eyes (location)"), Record->Location, Eyes, 1.0);
		ExpectYaw(*this, TEXT("pose at the end of the exit = current eyes (yaw)"), Record->Rotation.Yaw, EyesRotation.Yaw, 0.5);
		ExpectNear(*this, TEXT("pose at the end of the exit = current eyes (pitch)"), Record->Rotation.Pitch, EyesRotation.Pitch, 0.5);
		TestFalse(TEXT("the camera is destroyed"), IsValid(Camera));
		TestEqual(TEXT("no camera left in the world"), CountCameras(World), 0);
		TestTrue(TEXT("the view target is the pawn again"), Rig.Controller->GetLastViewTarget() == Rig.Pawn);
	});

	// Mutation: one of the three routes does not reach the exit (Escape opens the settings instead of closing the exclusive screen, ToggleUI
	//           does not close) -> its lines are red; the view of a route is not fully torn down (camera kept, tick on) -> red.
	It("Exit routes: CloseUI and ToggleUI and Escape each close the view and play the exit and Escape never opens the settings", [this]()
	{
		if (!Setup()) { return; }

		auto RunRoute = [this](const TCHAR* Label, TFunctionRef<void()> Close)
		{
			AManagementCamera* Camera = Rig.OpenAndFinish(*this);
			if (Camera == nullptr) { return; }
			Close();
			TestFalse(*FString::Printf(TEXT("%s: the view is closed"), Label), Rig.Controller->IsUIOpen(ViewId));
			TestFalse(*FString::Printf(TEXT("%s: the settings screen did not open"), Label), Rig.Controller->IsUIOpen(SettingsId));
			TestFalse(*FString::Printf(TEXT("%s: full tick off"), Label), Rig.Controller->GetFullTickWhenPaused());
			TestTrue(*FString::Printf(TEXT("%s: the camera is still the view target"), Label), Rig.Controller->GetLastViewTarget() == Camera && IsValid(Camera));
			Rig.TickSteps(Rig.BlendSteps());
			TestEqual(*FString::Printf(TEXT("%s: camera destroyed after the glide"), Label), CountCameras(World), 0);
			TestTrue(*FString::Printf(TEXT("%s: the view target is the pawn"), Label), Rig.Controller->GetLastViewTarget() == Rig.Pawn);
		};

		RunRoute(TEXT("CloseUI"), [this]() { TestTrue(TEXT("CloseUI returns true"), Rig.Controller->CloseUI(ViewId)); });
		RunRoute(TEXT("ToggleUI"), [this]() { TestTrue(TEXT("ToggleUI returns true"), Rig.Controller->ToggleUI(ViewId)); });
		RunRoute(TEXT("Escape"), [this]() { Rig.Controller->PressEscape(); });
		TestEqual(TEXT("three full cycles: true,false x3 in the modal calls"), Rig.Controller->ModalCalls.Num(), 6);
	});

	// Mutation (critical): reopening during the exit spawns a second camera -> the count and identity lines are red; the stale exit-finished still
	//           fires after the reopen (camera destroyed and view given back to the pawn while the view is open) -> the "alive" and "no pawn
	//           view target" lines are red; the camera restarts from the eyes or from the target instead of its current pose -> the continuity
	//           line is red; the marker is not shown again -> red.
	It("Reopening during the exit keeps the same camera and restarts from its pose and survives the old exit", [this]()
	{
		if (!Setup()) { return; }
		AManagementCamera* Camera = Rig.OpenAndFinish(*this);
		if (Camera == nullptr) { return; }
		Rig.Controller->CloseUI(ViewId);
		Rig.TickSteps(Rig.HalfBlendSteps() / 2 + 1);
		if (!TestTrue(TEXT("harness: the camera is mid-exit"), IsValid(Camera) && Camera->IsBlending())) { return; }
		const FVector PoseBeforeReopen = Camera->GetActorLocation();
		TestFalse(TEXT("the marker is hidden during the exit"), Rig.Zone->IsZoneMarkerVisible());

		TestTrue(TEXT("TryOpenManagementView during the exit succeeds"), Rig.Controller->TryOpenManagementView());
		TestTrue(TEXT("the view is open"), Rig.Controller->IsUIOpen(ViewId));
		TestEqual(TEXT("one camera only"), CountCameras(World), 1);
		TestTrue(TEXT("the same instance is the view target"), FindCamera(World) == Camera && Rig.Controller->GetLastViewTarget() == Camera);
		TestTrue(TEXT("full tick on again"), Rig.Controller->GetFullTickWhenPaused());
		TestTrue(TEXT("the marker is visible again"), Rig.Zone->IsZoneMarkerVisible());
		ExpectNearVec(*this, TEXT("the camera restarts from its current pose, not from the eyes or the target"), Camera->GetActorLocation(), PoseBeforeReopen, 1.0);
		TestTrue(TEXT("the camera glides again"), Camera->IsBlending());

		// Long enough for the OLD exit to have ended if it were still running.
		Rig.TickSteps(Rig.BlendSteps() * 2);
		TestTrue(TEXT("the camera is still alive after the old exit would have ended"), IsValid(Camera));
		TestEqual(TEXT("still one camera"), CountCameras(World), 1);
		TestFalse(TEXT("the view target was never given back to the pawn"), Rig.GaveViewToPawn());
		TestTrue(TEXT("the view is still open"), Rig.Controller->IsUIOpen(ViewId));
		TestFalse(TEXT("the enter glide is over"), Camera->IsBlending());
		ExpectNearVec(*this, TEXT("the camera reached the target"), Camera->GetActorLocation(), Rig.ExpectedTargetLocation(), 1.0);
	});

	// Mutation: the camera, or its held axis / pitch / height, survives the exit (state not reset) -> the reopened pose is not the target, red;
	//           the zone marker or the full tick is not restored on the second opening -> red.
	It("Close then reopen after the end: no residual state from the first cycle", [this]()
	{
		FRigOptions Options;
		Options.PawnLocation = PawnInside;
		Options.PawnYaw = 0.0;
		if (!Setup(Options)) { return; }
		AManagementCamera* First = Rig.OpenAndFinish(*this);
		if (First == nullptr) { return; }
		// Leave the first camera in a dirty state: key held, looking up, zoomed in.
		First->SetMoveAxis(FVector2D(1.0, 0.0));
		First->LookInput(FVector2D(0.0, 100000.0));
		First->ZoomInput(1.0f);
		Rig.Controller->CloseUI(ViewId);
		Rig.TickSteps(Rig.BlendSteps());
		if (!TestEqual(TEXT("harness: the first camera is gone"), CountCameras(World), 0)) { return; }

		TestTrue(TEXT("TryOpenManagementView again"), Rig.Controller->TryOpenManagementView());
		TestEqual(TEXT("one camera"), CountCameras(World), 1);
		AManagementCamera* Second = FindCamera(World);
		if (!TestNotNull(TEXT("second camera"), Second)) { return; }
		FVector Eyes;
		FRotator EyesRotation;
		Rig.GetEyes(Eyes, EyesRotation);
		ExpectNearVec(*this, TEXT("the second glide starts at the eyes"), Second->GetActorLocation(), Eyes, 1.0);
		TestTrue(TEXT("full tick on"), Rig.Controller->GetFullTickWhenPaused());
		TestTrue(TEXT("marker visible"), Rig.Zone->IsZoneMarkerVisible());
		Rig.TickSteps(Rig.BlendSteps() + 2);
		ExpectNearVec(*this, TEXT("the second glide ends at the target (no drift from a held key)"), Second->GetActorLocation(), Rig.ExpectedTargetLocation(), 1.0);
		ExpectNear(*this, TEXT("pitch back to StartPitch"), Second->GetActorRotation().Pitch, Rig.V.StartPitch, 0.5);
		ExpectNear(*this, TEXT("height back to StartHeight"), Second->GetHeight(), Rig.V.StartHeight, 1.0);
		TestEqual(TEXT("modal calls: true false true"), Rig.Controller->ModalCalls.Num(), 3);
	});

	// =====================================================================================================================================
	// Free camera
	// =====================================================================================================================================

	// Mutation (critical): the movement ignores the yaw (always along world X/Y) -> the yaw 90 lines are red; the movement follows the full view
	//           direction instead of the flat one -> the Z line is red at MinPitch and MaxPitch (and the horizontal length is wrong); the axis is not
	//           clamped to a norm of 1 -> the (1,1) line is red; SetMoveAxis moves at once instead of in Tick (no dt) -> the "not before the
	//           tick" line is red; Y and X swapped or right/left inverted -> the right line is red.
	It("Free camera: movement is MoveSpeed times dt along the yaw and flat at any pitch and axis clamped to a norm of 1", [this]()
	{
		FRigOptions Options;
		Options.PawnLocation = PawnInside;
		Options.PawnYaw = 90.0;
		if (!Setup(Options)) { return; }
		AManagementCamera* Camera = Rig.OpenAndFinish(*this);
		if (Camera == nullptr) { return; }
		if (!TestTrue(TEXT("harness: the camera yaw is 90"), YawNear(Camera->GetActorRotation().Yaw, 90.0, 0.5))) { return; }
		const double Yaw = Camera->GetActorRotation().Yaw;
		const double Tolerance = Rig.V.MoveSpeed * StepSeconds * 0.02 + 0.05;

		const FVector BeforeCall = Camera->GetActorLocation();
		Camera->SetMoveAxis(FVector2D(1.0, 0.0));
		ExpectNearVec(*this, TEXT("SetMoveAxis alone does not move the camera (the Tick does)"), Camera->GetActorLocation(), BeforeCall, 0.01);
		Camera->SetMoveAxis(FVector2D::ZeroVector);

		ExpectNearVec(*this, TEXT("forward at StartPitch: along the yaw"), Rig.MoveOnce(Camera, FVector2D(1.0, 0.0)), Rig.ExpectedMove(Yaw, FVector2D(1.0, 0.0)), Tolerance);
		ExpectNearVec(*this, TEXT("backward"), Rig.MoveOnce(Camera, FVector2D(-1.0, 0.0)), Rig.ExpectedMove(Yaw, FVector2D(-1.0, 0.0)), Tolerance);
		ExpectNearVec(*this, TEXT("right of the yaw"), Rig.MoveOnce(Camera, FVector2D(0.0, 1.0)), Rig.ExpectedMove(Yaw, FVector2D(0.0, 1.0)), Tolerance);
		ExpectNearVec(*this, TEXT("left of the yaw"), Rig.MoveOnce(Camera, FVector2D(0.0, -1.0)), Rig.ExpectedMove(Yaw, FVector2D(0.0, -1.0)), Tolerance);
		ExpectNearVec(*this, TEXT("diagonal (1,1) is clamped to a norm of 1"), Rig.MoveOnce(Camera, FVector2D(1.0, 1.0)), Rig.ExpectedMove(Yaw, FVector2D(1.0, 1.0)), Tolerance);
		ExpectNearVec(*this, TEXT("(3,0) is clamped to a norm of 1"), Rig.MoveOnce(Camera, FVector2D(3.0, 0.0)), Rig.ExpectedMove(Yaw, FVector2D(3.0, 0.0)), Tolerance);

		// Constant height at both pitch extremes.
		const float ZBefore = Camera->GetActorLocation().Z;
		Camera->LookInput(FVector2D(0.0, -1000000.0));
		ExpectNear(*this, TEXT("harness: pitch at MinPitch"), Camera->GetActorRotation().Pitch, Rig.V.MinPitch, 0.05);
		const FVector AtMin = Rig.MoveOnce(Camera, FVector2D(1.0, 0.0));
		ExpectNear(*this, TEXT("MinPitch: height constant"), AtMin.Z, 0.0, 0.01);
		ExpectNearVec(*this, TEXT("MinPitch: flat displacement along the yaw"), AtMin, Rig.ExpectedMove(Yaw, FVector2D(1.0, 0.0)), Tolerance);
		Camera->LookInput(FVector2D(0.0, 2000000.0));
		ExpectNear(*this, TEXT("harness: pitch at MaxPitch"), Camera->GetActorRotation().Pitch, Rig.V.MaxPitch, 0.05);
		const FVector AtMax = Rig.MoveOnce(Camera, FVector2D(0.0, 1.0));
		ExpectNear(*this, TEXT("MaxPitch: height constant"), AtMax.Z, 0.0, 0.01);
		ExpectNearVec(*this, TEXT("MaxPitch: flat displacement along the yaw"), AtMax, Rig.ExpectedMove(Yaw, FVector2D(0.0, 1.0)), Tolerance);
		ExpectNear(*this, TEXT("the height of the camera never changed"), Camera->GetActorLocation().Z, ZBefore, 0.01);
		ExpectNear(*this, TEXT("GetHeight is unchanged by moving"), Camera->GetHeight(), Rig.V.StartHeight, 0.01);
	});

	// Mutation (critical): the margin is retired (bounds = the zone AABB: X stops 300 short) -> the limit lines are red; no clamp at all -> the camera
	//           keeps going, red; only one side is clamped (min or max) -> the matching direction is red; the clamp also pulls Z -> the Z line is red.
	It("Free camera: the position is brought back into the zone AABB plus the margin on all four sides", [this]()
	{
		FRigOptions Options;
		Options.PawnLocation = PawnInside;
		Options.PawnYaw = 0.0;
		if (!Setup(Options)) { return; }
		AManagementCamera* Camera = Rig.OpenAndFinish(*this);
		if (Camera == nullptr) { return; }
		if (!TestTrue(TEXT("harness: yaw 0"), YawNear(Camera->GetActorRotation().Yaw, 0.0, 0.5))) { return; }
		const FVector2D Min = Rig.BoundsMin();
		const FVector2D Max = Rig.BoundsMax();
		const double Z = Camera->GetActorLocation().Z;
		const int32 LongRun = FMath::CeilToInt((Max.X - Min.X) / (Rig.V.MoveSpeed * StepSeconds)) + 10;

		// Yaw 0: forward = +X, right = +Y.
		auto Hold = [this, Camera, LongRun](FVector2D Axis)
		{
			Camera->SetMoveAxis(Axis);
			Rig.TickSteps(LongRun);
			Camera->SetMoveAxis(FVector2D::ZeroVector);
		};
		const double Y0 = Camera->GetActorLocation().Y;
		Hold(FVector2D(1.0, 0.0));
		ExpectNear(*this, TEXT("forward: X stops at the max bound + margin"), Camera->GetActorLocation().X, Max.X, 0.5);
		ExpectNear(*this, TEXT("forward: Y untouched"), Camera->GetActorLocation().Y, Y0, 0.5);
		Hold(FVector2D(-1.0, 0.0));
		ExpectNear(*this, TEXT("backward: X stops at the min bound - margin"), Camera->GetActorLocation().X, Min.X, 0.5);
		Hold(FVector2D(0.0, 1.0));
		ExpectNear(*this, TEXT("right: Y stops at the max bound + margin"), Camera->GetActorLocation().Y, Max.Y, 0.5);
		Hold(FVector2D(0.0, -1.0));
		ExpectNear(*this, TEXT("left: Y stops at the min bound - margin"), Camera->GetActorLocation().Y, Min.Y, 0.5);
		ExpectNear(*this, TEXT("Z untouched by the bounds"), Camera->GetActorLocation().Z, Z, 0.01);
	});

	// Mutation: the sign of X or Y is inverted -> the +/- lines are red; a clamp on the yaw (like the pitch) -> the big yaw line is red; the pitch is
	//           not clamped, or clamped on one side only -> the extreme lines are red; the speed factor is ignored (1 degree per pixel) -> red.
	It("Free camera: LookInput adds delta times RotationSpeed to yaw and pitch and pitch is clamped at both ends and yaw is unbounded", [this]()
	{
		if (!Setup()) { return; }
		AManagementCamera* Camera = Rig.OpenAndFinish(*this);
		if (Camera == nullptr) { return; }
		const double Speed = Rig.V.RotationSpeed;

		double Yaw = Camera->GetActorRotation().Yaw;
		double Pitch = Camera->GetActorRotation().Pitch;
		Camera->LookInput(FVector2D(10.0, 0.0));
		ExpectNear(*this, TEXT("(10,0): yaw += 10*RotationSpeed"), FMath::FindDeltaAngleDegrees(Yaw, Camera->GetActorRotation().Yaw), 10.0 * Speed, 0.01);
		ExpectNear(*this, TEXT("(10,0): pitch unchanged"), Camera->GetActorRotation().Pitch, Pitch, 0.01);

		Yaw = Camera->GetActorRotation().Yaw;
		Camera->LookInput(FVector2D(-10.0, 0.0));
		ExpectNear(*this, TEXT("(-10,0): yaw -= 10*RotationSpeed"), FMath::FindDeltaAngleDegrees(Yaw, Camera->GetActorRotation().Yaw), -10.0 * Speed, 0.01);

		Yaw = Camera->GetActorRotation().Yaw;
		Camera->LookInput(FVector2D(0.0, 10.0));
		ExpectNear(*this, TEXT("(0,10): pitch += 10*RotationSpeed"), Camera->GetActorRotation().Pitch, Pitch + 10.0 * Speed, 0.01);
		ExpectNear(*this, TEXT("(0,10): yaw unchanged"), FMath::FindDeltaAngleDegrees(Yaw, Camera->GetActorRotation().Yaw), 0.0, 0.01);
		Camera->LookInput(FVector2D(0.0, -10.0));
		ExpectNear(*this, TEXT("(0,-10): back to the start pitch"), Camera->GetActorRotation().Pitch, Pitch, 0.01);

		Camera->LookInput(FVector2D(0.0, 1000000.0));
		ExpectNear(*this, TEXT("pitch clamped at MaxPitch"), Camera->GetActorRotation().Pitch, Rig.V.MaxPitch, 0.01);
		Camera->LookInput(FVector2D(0.0, -1000000.0));
		ExpectNear(*this, TEXT("pitch clamped at MinPitch"), Camera->GetActorRotation().Pitch, Rig.V.MinPitch, 0.01);
		Camera->LookInput(FVector2D(0.0, 10.0));
		ExpectNear(*this, TEXT("leaves MinPitch upwards (the clamp is not sticky)"), Camera->GetActorRotation().Pitch, Rig.V.MinPitch + 10.0 * Speed, 0.01);

		// 10000 pixels = 1500 degrees at the placeholder speed: more than four full turns, the net rotation is 1500 mod 360 (60).
		Yaw = Camera->GetActorRotation().Yaw;
		Camera->LookInput(FVector2D(10000.0, 0.0));
		ExpectNear(*this, TEXT("yaw is not bounded: a 10000 pixel drag turns by 10000*RotationSpeed (modulo 360)"),
			FMath::FindDeltaAngleDegrees(Yaw, Camera->GetActorRotation().Yaw), FMath::FindDeltaAngleDegrees(0.0, 10000.0 * Speed), 0.05);
	});

	// Mutation: the zoom direction is inverted (positive axis raises) -> the first lines are red; no clamp at one end -> the matching extreme line
	//           is red; ZoomSpeed ignored -> the step lines are red; GetHeight computed from the absolute Z instead of Z above the zone actor
	//           (zone at Z=100) -> the consistency line is red.
	It("Zoom: positive axis lowers the camera by Axis times ZoomSpeed and the height is clamped at MinHeight and MaxHeight", [this]()
	{
		if (!Setup()) { return; }
		AManagementCamera* Camera = Rig.OpenAndFinish(*this);
		if (Camera == nullptr) { return; }
		const double Speed = Rig.V.ZoomSpeed;

		Camera->ZoomInput(1.0f);
		ExpectNear(*this, TEXT("ZoomInput(1): zoom in, the height decreases by ZoomSpeed"), Camera->GetHeight(), Rig.V.StartHeight - Speed, 0.5);
		Camera->ZoomInput(-1.0f);
		ExpectNear(*this, TEXT("ZoomInput(-1): back to the start height"), Camera->GetHeight(), Rig.V.StartHeight, 0.5);
		Camera->ZoomInput(-2.0f);
		ExpectNear(*this, TEXT("ZoomInput(-2): zoom out, the height increases by 2*ZoomSpeed"), Camera->GetHeight(), Rig.V.StartHeight + 2.0 * Speed, 0.5);
		ExpectNear(*this, TEXT("GetHeight is the camera Z above the ZONE actor (not the absolute Z)"), Camera->GetActorLocation().Z - Rig.ZoneZ(), Camera->GetHeight(), 0.5);

		Camera->ZoomInput(100000.0f);
		ExpectNear(*this, TEXT("clamped at MinHeight"), Camera->GetHeight(), Rig.V.MinHeight, 0.5);
		Camera->ZoomInput(-100000.0f);
		ExpectNear(*this, TEXT("clamped at MaxHeight"), Camera->GetHeight(), Rig.V.MaxHeight, 0.5);
		Camera->ZoomInput(1.0f);
		ExpectNear(*this, TEXT("leaves MaxHeight downwards (the clamp is not sticky)"), Camera->GetHeight(), Rig.V.MaxHeight - Speed, 0.5);
		ExpectNear(*this, TEXT("Z above the zone stays consistent with GetHeight"), Camera->GetActorLocation().Z - Rig.ZoneZ(), Camera->GetHeight(), 0.5);
	});

	// =====================================================================================================================================
	// Zone marker
	// =====================================================================================================================================

	// Mutation: the marker is visible by default -> the first line is red; SetZoneMarkerVisible does nothing or IsZoneMarkerVisible is stuck -> the
	//           API lines are red; the camera shows it late (after the glide) or hides it late (at the end of the exit) -> the "before any tick"
	//           lines are red.
	It("Marker: hidden at BeginPlay and shown at the start of the entry and hidden at the start of the exit", [this]()
	{
		if (!Setup()) { return; }
		TestFalse(TEXT("hidden at BeginPlay"), Rig.Zone->IsZoneMarkerVisible());
		Rig.Zone->SetZoneMarkerVisible(true);
		TestTrue(TEXT("SetZoneMarkerVisible(true)"), Rig.Zone->IsZoneMarkerVisible());
		Rig.Zone->SetZoneMarkerVisible(false);
		TestFalse(TEXT("SetZoneMarkerVisible(false)"), Rig.Zone->IsZoneMarkerVisible());

		TestTrue(TEXT("TryOpenManagementView"), Rig.Controller->TryOpenManagementView());
		TestTrue(TEXT("visible from the start of the entry (no tick yet)"), Rig.Zone->IsZoneMarkerVisible());
		Rig.TickSteps(Rig.BlendSteps());
		TestTrue(TEXT("still visible in the view"), Rig.Zone->IsZoneMarkerVisible());
		Rig.Controller->CloseUI(ViewId);
		TestFalse(TEXT("hidden from the start of the exit (no tick yet)"), Rig.Zone->IsZoneMarkerVisible());
		Rig.TickSteps(Rig.BlendSteps());
		TestFalse(TEXT("still hidden after the exit"), Rig.Zone->IsZoneMarkerVisible());
	});

	// =====================================================================================================================================
	// Input bindings
	// =====================================================================================================================================

	// Mutation: the move action is not bound on Completed (or on Canceled) -> the camera keeps drifting after the key is released, red;
	//           the open action is not bound -> the binding count line is red; it opens twice -> the camera count line is red.
	It("Bindings: the open action opens the view and the release of the move action zeroes the held axis", [this]()
	{
		FRigOptions Options;
		Options.bBindInput = true;
		Options.PawnLocation = PawnInside;
		Options.PawnYaw = 0.0;
		if (!Setup(Options)) { return; }

		const int32 OpenFired = Fire(Rig.Input, Rig.OpenAction.Get(), [](ETriggerEvent Event) { return Event == ETriggerEvent::Started || Event == ETriggerEvent::Triggered; });
		TestTrue(TEXT("the open action has a binding on Started or Triggered"), OpenFired >= 1);
		TestTrue(TEXT("the open action opened the view"), Rig.Controller->IsUIOpen(ViewId));
		TestEqual(TEXT("exactly one camera"), CountCameras(World), 1);
		Rig.TickSteps(Rig.BlendSteps());
		AManagementCamera* Camera = FindCamera(World);
		if (!TestNotNull(TEXT("camera"), Camera)) { return; }
		if (!TestFalse(TEXT("harness: the enter glide is over"), Camera->IsBlending())) { return; }

		Camera->SetMoveAxis(FVector2D(1.0, 0.0));
		const int32 CompletedFired = Fire(Rig.Input, Rig.MoveAction.Get(), [](ETriggerEvent Event) { return Event == ETriggerEvent::Completed; });
		TestTrue(TEXT("the move action has a binding on Completed"), CompletedFired >= 1);
		ExpectNearVec(*this, TEXT("after Completed a tick moves nothing"), Rig.TickDisplacement(Camera), FVector::ZeroVector, 0.01);

		Camera->SetMoveAxis(FVector2D(1.0, 0.0));
		const int32 CanceledFired = Fire(Rig.Input, Rig.MoveAction.Get(), [](ETriggerEvent Event) { return Event == ETriggerEvent::Canceled; });
		TestTrue(TEXT("the move action has a binding on Canceled"), CanceledFired >= 1);
		ExpectNearVec(*this, TEXT("after Canceled a tick moves nothing"), Rig.TickDisplacement(Camera), FVector::ZeroVector, 0.01);
	});
}

// -------------------------------------------------------------------------------------------------------------------------------------
// Wave gate: IsWaveActive and the refusal during a wave (real wave spawner and real save panel)
// -------------------------------------------------------------------------------------------------------------------------------------

BEGIN_DEFINE_SPEC(FManagementViewWaveGateSpec, "SpookySpores.ManagementView.WaveGate",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

	SaveUITest::FSaveUIWorld Ctx;
	bool bReady = false;
	MgmtViewTest::FRig Rig;

	bool Setup(const MgmtViewTest::FRigOptions& Options);

END_DEFINE_SPEC(FManagementViewWaveGateSpec)

bool FManagementViewWaveGateSpec::Setup(const MgmtViewTest::FRigOptions& Options)
{
	if (!bReady)
	{
		AddError(TEXT("Harness problem (save environment or world unavailable): the assertions of this test did not run."));
		return false;
	}
	return Rig.Build(*this, Ctx.Wrapper.Get(), Ctx.World, Options);
}

void FManagementViewWaveGateSpec::Define()
{
	using namespace MgmtViewTest;

	BeforeEach([this]()
	{
		Rig = FRig();
		bReady = Ctx.Start(*this);
	});

	AfterEach([this]()
	{
		Rig = FRig();
		Ctx.Stop();
		bReady = false;
	});

	// The shared "in combat" criterion. Mutation: a registered but idle spawner counts as a wave -> step 2 red; the flag is not reset between
	//           waves or at the end -> steps 4 and 6 red; the subsystem ignores the spawner state (always false) -> step 3 red; the save panel keeps
	//           its own criterion that drifts from the subsystem -> an equality line is red.
	It("IsWaveActive: false without spawner or idle or between waves or after the last one and true during a wave and same value as IsWriteLocked", [this]()
	{
		FRigOptions Options;
		Options.bZone = false;
		Options.bPawn = false;
		if (!Setup(Options)) { return; }
		UWaveSpawnerSubsystem* Waves = Ctx.World->GetSubsystem<UWaveSpawnerSubsystem>();
		if (!TestNotNull(TEXT("harness: the wave spawner subsystem"), Waves)) { return; }
		TStrongObjectPtr<UTestSaveSlotsPanel> Panel(NewObject<UTestSaveSlotsPanel>(Ctx.Env.GameInstance.Get(), UTestSaveSlotsPanel::StaticClass(), NAME_None, RF_Transient));
		if (!TestTrue(TEXT("harness: save panel"), Panel.IsValid())) { return; }
		IPlayerUIWidget::Execute_InitializeForPlayer(Panel.Get(), Rig.Controller, nullptr);

		auto Expect = [this, &Waves, &Panel](const TCHAR* State, bool bExpected)
		{
			TestTrue(*FString::Printf(TEXT("%s: IsWaveActive is %d"), State, bExpected ? 1 : 0), Waves->IsWaveActive() == bExpected);
			TestTrue(*FString::Printf(TEXT("%s: IsWriteLocked gives the same value"), State), Panel->IsWriteLocked() == bExpected);
		};

		Expect(TEXT("1 no spawner"), false);
		AEnemyWaveSpawner* Spawner = SaveUITest::SpawnWaveSpawner(Ctx.World, { SaveUITest::MakeWaveEntry(1), SaveUITest::MakeWaveEntry(1) }, 5.0);
		if (!TestNotNull(TEXT("harness: spawner"), Spawner)) { return; }
		Expect(TEXT("2 spawner registered but stopped"), false);
		Spawner->StartWaves();
		Expect(TEXT("3 wave in progress"), true);
		SaveUITest::DestroySoldiers(Ctx.World);
		Expect(TEXT("4 between two waves"), false);
		Ctx.Tick(110); // 5.5 s: the second wave starts after the 5 s interval
		Expect(TEXT("5 second wave"), true);
		SaveUITest::DestroySoldiers(Ctx.World);
		Ctx.Tick(20);
		Expect(TEXT("6 after the last wave"), false);
	});

	// Mutation: the wave check is missing -> TryOpen succeeds during the wave, red; the refusal is not broadcast, or broadcast twice -> the event
	//           line is red; the refusal leaves a camera or the modal state -> red; the check reads a cached value (first answer kept) -> the
	//           "between two waves" opening is red.
	It("Wave gate: TryOpenManagementView is refused during a wave and allowed between two waves", [this]()
	{
		if (!Setup(FRigOptions())) { return; }
		AEnemyWaveSpawner* Spawner = SaveUITest::SpawnWaveSpawner(Ctx.World, { SaveUITest::MakeWaveEntry(1), SaveUITest::MakeWaveEntry(1) }, 5.0);
		if (!TestNotNull(TEXT("harness: spawner"), Spawner)) { return; }
		Spawner->StartWaves();
		if (!TestTrue(TEXT("harness: a wave is in progress"), Ctx.World->GetSubsystem<UWaveSpawnerSubsystem>()->IsWaveActive())) { return; }

		TestFalse(TEXT("TryOpenManagementView returns false during the wave"), Rig.Controller->TryOpenManagementView());
		TestFalse(TEXT("the view is closed"), Rig.Controller->IsUIOpen(ViewId));
		TestEqual(TEXT("no camera"), CountCameras(Ctx.World), 0);
		TestEqual(TEXT("ApplyModalState not called"), Rig.Controller->ModalCalls.Num(), 0);
		TestEqual(TEXT("the view target seam not called"), Rig.Controller->ViewTargetCalls.Num(), 0);
		TestFalse(TEXT("bShouldPerformFullTickWhenPaused stays off"), Rig.Controller->GetFullTickWhenPaused());
		TestEqual(TEXT("OnManagementViewRefused broadcast once"), Rig.Refused->RefusedCount, 1);

		SaveUITest::DestroySoldiers(Ctx.World);
		TestTrue(TEXT("between two waves the view opens"), Rig.Controller->TryOpenManagementView());
		TestTrue(TEXT("the view is open"), Rig.Controller->IsUIOpen(ViewId));
		TestEqual(TEXT("one camera"), CountCameras(Ctx.World), 1);
		TestEqual(TEXT("no new refusal event"), Rig.Refused->RefusedCount, 1);
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
