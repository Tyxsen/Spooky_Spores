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
// Pass 14b of docs/specs/construction-bar.md (removed at merge) REPLACES the cursor behaviour of this item (the view used to hide the cursor from
// its opening): ApplyModalState no longer hides it, only the held middle button does, through the protected seam ApplyCursorCaptureHide
// (recorded by ATestBuildController, BuildingTestHelpers.h). The "Cursor" and "Build inputs" tests below follow the new decision of Timeo.
// Observable here: which calls reach the seam, and when. NOT observable in a test world: that FInputModeGameAndUI is built with
// SetHideCursorDuringCapture(false) (no LocalPlayer, no viewport), nor the engine reading it at the start of the capture (the spec itself
// flags the first instant of the middle click as unverified): both stay human tests in PIE.
//
// Not automated (human test in PIE): mouse delta of the middle-click chord, cursor really hidden then restored, the real pause, the first person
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
#include "Tests/BuildingTestHelpers.h"
#include "Base/BaseZone.h"
#include "Base/ManagementCamera.h"
#include "Core/Controller/Spooky_SporesPlayerController.h"
#include "Enemies/EnemyWaveSpawner.h"
#include "Enemies/WaveSpawnerSubsystem.h"
#include "Settings/SaveSlotsPanelWidget.h"
#include "UI/InventoryScreenWidget.h"
#include "UI/PlayerUIWidget.h"
#include "UI/UIWidgetEntry.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "EnhancedInputComponent.h"
#include "EngineUtils.h"
#include "InputAction.h"
#include "GameFramework/DefaultPawn.h"
#include "GameFramework/PlayerInput.h"
#include "GameFramework/InputSettings.h"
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

	// Number of bindings of the action on exactly this trigger event.
	inline int32 CountBindings(const UEnhancedInputComponent* Input, const UInputAction* Action, ETriggerEvent Event)
	{
		int32 Count = 0;
		for (const TUniquePtr<FEnhancedInputActionEventBinding>& Binding : Input->GetActionEventBindings())
		{
			Count += (Binding->GetAction() == Action && Binding->GetTriggerEvent() == Event) ? 1 : 0;
		}
		return Count;
	}

	// Number of bindings of the action, whatever the event.
	inline int32 CountAllBindings(const UEnhancedInputComponent* Input, const UInputAction* Action)
	{
		int32 Count = 0;
		for (const TUniquePtr<FEnhancedInputActionEventBinding>& Binding : Input->GetActionEventBindings())
		{
			Count += (Binding->GetAction() == Action) ? 1 : 0;
		}
		return Count;
	}

	// An action instance carrying a value, as the engine would hand it to a Triggered binding. FInputActionInstance has no public way to set
	// its value (protected members: a derived struct can), and GetValue() is zero unless the event is Triggered.
	struct FValuedInstance : public FInputActionInstance
	{
		FValuedInstance(const UInputAction* Action, const FInputActionValue& InValue)
			: FInputActionInstance(Action)
		{
			TriggerEvent = ETriggerEvent::Triggered;
			Value = InValue;
		}
	};

	// Executes every Triggered binding of the action with the given value. Returns how many ran.
	inline int32 FireTriggered(const UEnhancedInputComponent* Input, const UInputAction* Action, const FInputActionValue& Value)
	{
		int32 Fired = 0;
		for (const TUniquePtr<FEnhancedInputActionEventBinding>& Binding : Input->GetActionEventBindings())
		{
			if (Binding->GetAction() == Action && Binding->GetTriggerEvent() == ETriggerEvent::Triggered)
			{
				Binding->Execute(FValuedInstance(Action, Value));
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
		// Zero = keep the default box extent of ABaseZone. Unscaled local half extents.
		FVector ZoneExtent = FVector::ZeroVector;
		double ZoneYaw = 0.0;
		// Zero = keep the default of ABaseZone.
		float MarkerHeightOffset = 0.0f;
		// Null = ATestUIPlayerController. Pass 14b: ATestBuildController records the cursor seam.
		TSubclassOf<ATestUIPlayerController> ControllerClass = nullptr;
		// Called on the deferred controller, before FinishSpawning and before RunInputSetup (actions to give, catalog to set...).
		TFunction<void(ATestUIPlayerController&)> PreFinish;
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
				const FTransform ZoneTransform(FRotator(0.0, Options.ZoneYaw, 0.0), ZoneLocation);
				ABaseZone* DeferredZone = World->SpawnActorDeferred<ABaseZone>(ABaseZone::StaticClass(), ZoneTransform);
				if (!Test.TestNotNull(TEXT("harness: zone spawned"), DeferredZone))
				{
					return false;
				}
				if (!Options.ZoneExtent.IsZero())
				{
					DeferredZone->GetZoneBox()->SetBoxExtent(Options.ZoneExtent);
				}
				if (Options.MarkerHeightOffset != 0.0f)
				{
					const FFloatProperty* OffsetProperty = FindFProperty<FFloatProperty>(ABaseZone::StaticClass(), TEXT("MarkerHeightOffset"));
					if (!Test.TestNotNull(TEXT("harness: MarkerHeightOffset is readable by reflection"), OffsetProperty))
					{
						return false;
					}
					OffsetProperty->SetPropertyValue_InContainer(DeferredZone, Options.MarkerHeightOffset);
				}
				DeferredZone->FinishSpawning(ZoneTransform);
				Zone = DeferredZone;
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

			UClass* ControllerClass = *Options.ControllerClass != nullptr ? *Options.ControllerClass : ATestUIPlayerController::StaticClass();
			ATestUIPlayerController* Spawned = World->SpawnActorDeferred<ATestUIPlayerController>(
				ControllerClass, FTransform::Identity, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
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
				MoveAction->ValueType = EInputActionValueType::Axis2D;
				LookAction->ValueType = EInputActionValueType::Axis2D;
				ZoomAction->ValueType = EInputActionValueType::Axis1D;
				Spawned->SetManagementActions(OpenAction.Get(), MoveAction.Get(), LookAction.Get(), ZoomAction.Get());
				Spawned->SetGameplayContext(GameplayContext);
			}
			if (Pawn != nullptr)
			{
				// Same trick as the other specs: SetPawn is enough for "the controller currently has this pawn".
				Spawned->SetPawn(Pawn);
			}
			if (Options.PreFinish)
			{
				Options.PreFinish(*Spawned);
			}
			Spawned->FinishSpawning(FTransform::Identity);
			Controller = Spawned;
			if (!Test.TestTrue(TEXT("harness: the management view id of the controller is the one of the spec"), Controller->GetManagementViewId() == ViewId))
			{
				return false;
			}
			if (Options.bBindInput)
			{
				// RunInputSetup binds by hand but never creates PlayerInput. Without it, the first world tick runs
				// APlayerController::TickActor -> InitInputSystem -> SetupInputComponent again on the SAME component, which doubles every
				// BindAction (a real game creates PlayerInput in ReceivedPlayer, before any tick). With PlayerInput set, the tick no longer
				// re-runs the setup; an empty Enhanced input mapping set makes the resulting input processing a no-op.
				Controller->PlayerInput = NewObject<UPlayerInput>(Controller, UInputSettings::GetDefaultPlayerInputClass());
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

		// World AABB (XY) of the ORIENTED zone box: the AABB of its 4 corners, computed here from the box transform and the scaled half
		// extents (the spec asks for the world AABB of ZoneBox, not for the oriented half extents laid on the world axes).
		FBox2D ZoneAabb() const
		{
			const UBoxComponent* Box = Zone->GetZoneBox();
			const FVector Center = Box->GetComponentLocation();
			const FQuat Rotation = Box->GetComponentQuat();
			const FVector Extent = Zone->GetZoneExtent();
			FBox2D Result(ForceInit);
			for (const double SignX : { -1.0, 1.0 })
			{
				for (const double SignY : { -1.0, 1.0 })
				{
					const FVector Corner = Center + Rotation.RotateVector(FVector(SignX * Extent.X, SignY * Extent.Y, 0.0));
					Result += FVector2D(Corner.X, Corner.Y);
				}
			}
			return Result;
		}

		// World XY bounds the camera must stay in: the zone AABB grown by the margin.
		FVector2D BoundsMin() const
		{
			return ZoneAabb().Min - FVector2D(V.BoundsMargin, V.BoundsMargin);
		}

		FVector2D BoundsMax() const
		{
			return ZoneAabb().Max + FVector2D(V.BoundsMargin, V.BoundsMargin);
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

	// Walks a camera of yaw 0 (forward = +X, right = +Y) into the four sides and checks it stops on the AABB plus margin.
	inline void ExpectReachesBounds(FAutomationTestBase& Test, const FRig& Rig, AManagementCamera* Camera)
	{
		const FVector2D Min = Rig.BoundsMin();
		const FVector2D Max = Rig.BoundsMax();
		const double Z = Camera->GetActorLocation().Z;
		const int32 LongRun = FMath::CeilToInt((Max.X - Min.X + Max.Y - Min.Y) / (Rig.V.MoveSpeed * StepSeconds)) + 10;
		auto Hold = [&Rig, Camera, LongRun](FVector2D Axis)
		{
			Camera->SetMoveAxis(Axis);
			Rig.TickSteps(LongRun);
			Camera->SetMoveAxis(FVector2D::ZeroVector);
		};
		Hold(FVector2D(1.0, 0.0));
		ExpectNear(Test, TEXT("forward: X stops at the max bound + margin"), Camera->GetActorLocation().X, Max.X, 0.5);
		Hold(FVector2D(-1.0, 0.0));
		ExpectNear(Test, TEXT("backward: X stops at the min bound - margin"), Camera->GetActorLocation().X, Min.X, 0.5);
		Hold(FVector2D(0.0, 1.0));
		ExpectNear(Test, TEXT("right: Y stops at the max bound + margin"), Camera->GetActorLocation().Y, Max.Y, 0.5);
		Hold(FVector2D(0.0, -1.0));
		ExpectNear(Test, TEXT("left: Y stops at the min bound - margin"), Camera->GetActorLocation().Y, Min.Y, 0.5);
		ExpectNear(Test, TEXT("Z untouched by the bounds"), Camera->GetActorLocation().Z, Z, 0.01);
	}

	// Pass 14b: the five actions the construction adds to the controller (confirm = left click, cancel = right click, rotate, demolish, and the
	// middle-button hold of the look chord), and the rig options that bind them on an ATestBuildController. A catalog may be given to the
	// controller's own placement component (set by reflection before its BeginPlay).
	struct FBuildActions
	{
		TStrongObjectPtr<UInputAction> Confirm;
		TStrongObjectPtr<UInputAction> Cancel;
		TStrongObjectPtr<UInputAction> Rotate;
		TStrongObjectPtr<UInputAction> Demolish;
		TStrongObjectPtr<UInputAction> LookHold;

		FBuildActions()
		{
			Confirm.Reset(NewObject<UInputAction>(GetTransientPackage(), NAME_None, RF_Transient));
			Cancel.Reset(NewObject<UInputAction>(GetTransientPackage(), NAME_None, RF_Transient));
			Rotate.Reset(NewObject<UInputAction>(GetTransientPackage(), NAME_None, RF_Transient));
			Demolish.Reset(NewObject<UInputAction>(GetTransientPackage(), NAME_None, RF_Transient));
			LookHold.Reset(NewObject<UInputAction>(GetTransientPackage(), NAME_None, RF_Transient));
		}

		FRigOptions MakeOptions(FAutomationTestBase& Test, UBuildingCatalog* Catalog) const
		{
			FRigOptions Options;
			Options.bBindInput = true;
			Options.PawnLocation = PawnInside;
			Options.PawnYaw = 0.0;
			Options.ControllerClass = ATestBuildController::StaticClass();
			UInputAction* ConfirmAction = Confirm.Get();
			UInputAction* CancelAction = Cancel.Get();
			UInputAction* RotateAction = Rotate.Get();
			UInputAction* DemolishAction = Demolish.Get();
			UInputAction* LookHoldAction = LookHold.Get();
			FAutomationTestBase* TestPtr = &Test;
			Options.PreFinish = [=](ATestUIPlayerController& Controller)
			{
				ATestBuildController* Build = Cast<ATestBuildController>(&Controller);
				if (Build == nullptr)
				{
					return;
				}
				Build->SetBuildActions(ConfirmAction, CancelAction, RotateAction, DemolishAction, LookHoldAction);
				if (Catalog != nullptr)
				{
					BuildingTest::SetPlacementCatalog(*TestPtr, Build->GetBuildPlacement(), Catalog);
				}
			};
			return Options;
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
	//           -> red. Inputs during the glide: the glide rewrites the pose at every tick, so only a check made BEFORE the next tick can see a
	//           missing guard: LookInput / ZoomInput honoured while blending -> the "immediately after the call" yaw / pitch / height lines are red;
	//           SetMoveAxis honoured while blending (axis kept until the glide is over) -> the camera drifts during the free ticks that follow the
	//           glide, the final location line is red.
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

		// Inputs during the glide: ignored. Look and zoom are checked right after the call, before any tick (the glide would overwrite
		// them at the next tick and hide a missing guard).
		const FRotator RotationBeforeInputs = Camera->GetActorRotation();
		const float HeightBeforeInputs = Camera->GetHeight();
		Camera->SetMoveAxis(FVector2D(1.0, 0.0));
		Camera->LookInput(FVector2D(500.0, 500.0));
		Camera->ZoomInput(3.0f);
		ExpectYaw(*this, TEXT("LookInput ignored while blending: yaw unchanged right after the call"), Camera->GetActorRotation().Yaw, RotationBeforeInputs.Yaw, 0.01);
		ExpectNear(*this, TEXT("LookInput ignored while blending: pitch unchanged right after the call"), Camera->GetActorRotation().Pitch, RotationBeforeInputs.Pitch, 0.01);
		ExpectNear(*this, TEXT("ZoomInput ignored while blending: height unchanged right after the call"), Camera->GetHeight(), HeightBeforeInputs, 0.01);
		// The move axis stays "held" to the end of the glide: if it was stored, the free ticks after the glide would move the camera.
		Rig.TickSteps(Rig.BlendSteps() - Rig.HalfBlendSteps());
		Camera->SetMoveAxis(FVector2D::ZeroVector);

		TestFalse(TEXT("the glide is over"), Camera->IsBlending());
		ExpectNearVec(*this, TEXT("final location = target (eyes XY clamped into the bounds, StartHeight above the zone)"), Camera->GetActorLocation(), Target, 1.0);
		ExpectYaw(*this, TEXT("final yaw = yaw of the eyes (no brutal rotation)"), Camera->GetActorRotation().Yaw, EyesRotation.Yaw, 0.5);
		ExpectNear(*this, TEXT("final pitch = StartPitch"), Camera->GetActorRotation().Pitch, Rig.V.StartPitch, 0.5);
		ExpectNear(*this, TEXT("GetHeight = StartHeight"), Camera->GetHeight(), Rig.V.StartHeight, 1.0);
		TestTrue(TEXT("the zone marker is visible (shown at the start of the entry)"), Rig.Zone->IsZoneMarkerVisible());
	});

	// Mutation: the XY are always clamped to a bound or replaced by the zone center (instead of the eyes XY when they are already inside) -> the XY lines are red.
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

	// Mutation (critical): the exit target is read once at BeginExit instead of at every tick -> the pawn moved by about 1200 uu during the
	//           glide, so the last pose is far from the current eyes (the "last pose before the end" line, and the exact end pose line when
	//           it could be read) is red; the view target goes back to the pawn at the start of the exit -> the "still the camera" and
	//           the "not given back to the pawn yet" line is red; the camera is not destroyed or OnExitFinished fires twice -> red; the full tick stays on
	//           after the close -> red; the marker stays visible during the exit -> red.
	It("Exit: full tick off at once and camera still view target and ends on the current eyes then view back to the pawn and camera destroyed", [this]()
	{
		if (!Setup()) { return; }
		AManagementCamera* Camera = Rig.OpenAndFinish(*this);
		if (Camera == nullptr) { return; }
		if (!TestTrue(TEXT("precondition: the marker is visible in the view"), Rig.Zone->IsZoneMarkerVisible())) { return; }

		// The order of the OnExitFinished listeners is not guaranteed: the controller handler may already have destroyed the camera when this
		// lambda runs. The pose is therefore read only through a weak pointer (null once destroyed) and the strict check is made only if it was read.
		struct FExitRecord
		{
			int32 Fired = 0;
			bool bPoseRead = false;
			FVector Location = FVector::ZeroVector;
			FRotator Rotation = FRotator::ZeroRotator;
		};
		const TSharedRef<FExitRecord> Record = MakeShared<FExitRecord>();
		const TWeakObjectPtr<AManagementCamera> WeakCamera(Camera);
		Camera->OnExitFinished.AddLambda([Record, WeakCamera]()
		{
			if (const AManagementCamera* Alive = WeakCamera.Get())
			{
				Record->bPoseRead = true;
				Record->Location = Alive->GetActorLocation();
				Record->Rotation = Alive->GetActorRotation();
			}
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
		TestFalse(TEXT("the view was already closed when ApplyModalState(false) ran (the cursor mode reads it)"), Rig.Controller->ViewOpenAtModalCall[1]);

		// The pawn moves and turns during the glide: the exit must follow the CURRENT eyes.
		Rig.TickSteps(Rig.HalfBlendSteps() / 2);
		TestTrue(TEXT("still gliding and not destroyed a quarter of the way"), IsValid(Camera) && Camera->IsBlending());
		const FVector PoseAtPawnMove = Camera->GetActorLocation();
		FVector OldEyes;
		FRotator OldEyesRotation;
		Rig.GetEyes(OldEyes, OldEyesRotation);
		Rig.Pawn->SetActorLocation(FVector(3500.0, -200.0, 300.0));
		Rig.Pawn->SetActorRotation(FRotator(0.0, -70.0, 0.0));
		FVector Eyes;
		FRotator EyesRotation;
		Rig.GetEyes(Eyes, EyesRotation);

		// Tick one step at a time and remember the pose of the last tick at which the camera still existed.
		FVector LastLocation = PoseAtPawnMove;
		for (int32 Step = 0; Step < Rig.BlendSteps() + 4; ++Step)
		{
			if (IsValid(Camera))
			{
				LastLocation = Camera->GetActorLocation();
			}
			Rig.TickSteps(1);
		}
		// Fallback check, independent of the listener order: one tick before the end the camera is already close to the CURRENT eyes (the
		// pawn moved by far more than this tolerance, so a target read once at BeginExit is caught).
		const double Tolerance = 0.15 * (Eyes - PoseAtPawnMove).Size();
		TestTrue(TEXT("harness: the pawn moved by more than twice the tolerance"), (Eyes - OldEyes).Size() > 2.0 * Tolerance);
		ExpectNearVec(*this, TEXT("last pose before the end of the exit is close to the current eyes"), LastLocation, Eyes, Tolerance);

		TestEqual(TEXT("OnExitFinished fired exactly once"), Record->Fired, 1);
		if (Record->bPoseRead)
		{
			ExpectNearVec(*this, TEXT("pose at the end of the exit = current eyes (location)"), Record->Location, Eyes, 1.0);
			ExpectYaw(*this, TEXT("pose at the end of the exit = current eyes (yaw)"), Record->Rotation.Yaw, EyesRotation.Yaw, 0.5);
			ExpectNear(*this, TEXT("pose at the end of the exit = current eyes (pitch)"), Record->Rotation.Pitch, EyesRotation.Pitch, 0.5);
		}
		else
		{
			AddInfo(TEXT("OnExitFinished: the controller handler ran first and destroyed the camera: the exact end pose could not be read, only the last-tick check ran."));
		}
		TestFalse(TEXT("the camera is destroyed"), IsValid(Camera));
		TestEqual(TEXT("no camera left in the world"), CountCameras(World), 0);
		TestTrue(TEXT("the view target is the pawn again"), Rig.Controller->GetLastViewTarget() == Rig.Pawn);
	});

	// Mutation: the close during the entry is ignored (the camera keeps gliding to the top-down target) -> the distance to the eyes grows, red;
	//           the camera snaps to the eyes, or the exit restarts from the eyes / the target instead of the current pose -> the continuity
	//           line is red; the view target is given back to the pawn at once, or the camera is not destroyed at the end, or the full tick
	//           stays on -> the matching line is red.
	It("Closing during the enter glide: the camera leaves from its current pose toward the eyes then the view goes back to the pawn", [this]()
	{
		if (!Setup()) { return; }
		TestTrue(TEXT("TryOpenManagementView"), Rig.Controller->TryOpenManagementView());
		AManagementCamera* Camera = FindCamera(World);
		if (!TestNotNull(TEXT("camera"), Camera)) { return; }
		Rig.TickSteps(Rig.HalfBlendSteps() / 2);
		if (!TestTrue(TEXT("harness: still entering"), Camera->IsBlending())) { return; }
		FVector Eyes;
		FRotator EyesRotation;
		Rig.GetEyes(Eyes, EyesRotation);
		const FVector Pose = Camera->GetActorLocation();
		const double DistanceToEyes = (Eyes - Pose).Size();
		if (!TestTrue(TEXT("harness: the camera has left the eyes"), DistanceToEyes > 100.0)) { return; }

		TestTrue(TEXT("CloseUI"), Rig.Controller->CloseUI(ViewId));
		TestFalse(TEXT("full tick off at once"), Rig.Controller->GetFullTickWhenPaused());
		TestTrue(TEXT("the camera is still the view target"), Rig.Controller->GetLastViewTarget() == Camera);
		TestFalse(TEXT("the view target was not given back to the pawn yet"), Rig.GaveViewToPawn());
		TestTrue(TEXT("the camera keeps gliding"), Camera->IsBlending());
		TestFalse(TEXT("the marker is hidden from the start of the exit"), Rig.Zone->IsZoneMarkerVisible());
		ExpectNearVec(*this, TEXT("no teleport at the close: the pose is the current one"), Camera->GetActorLocation(), Pose, 0.01);

		Rig.TickSteps(1);
		const FVector AfterOneTick = Camera->GetActorLocation();
		TestTrue(TEXT("one tick later the camera is closer to the eyes than when the close happened (it turned back, it does not go on to the target)"),
			(Eyes - AfterOneTick).Size() < DistanceToEyes);
		TestTrue(TEXT("one tick later the camera is still near its pose at the close (continuous, no restart from the eyes)"),
			(AfterOneTick - Pose).Size() < 0.3 * DistanceToEyes);

		Rig.TickSteps(Rig.BlendSteps());
		TestFalse(TEXT("the camera is destroyed"), IsValid(Camera));
		TestEqual(TEXT("no camera left in the world"), CountCameras(World), 0);
		TestTrue(TEXT("the view target is the pawn again"), Rig.Controller->GetLastViewTarget() == Rig.Pawn);
		TestFalse(TEXT("bShouldPerformFullTickWhenPaused is still off"), Rig.Controller->GetFullTickWhenPaused());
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
	//           line (after one tick, since the location only moves at a tick) is red; the marker is not shown again -> red.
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
		// One tick later the camera must still be near where it was: the location only moves at the tick, so a restart from the eyes or from the
		// target is invisible until then. An ease moves at most ~2 / 12 of the remaining way in one step of a twelfth of the blend.
		const double RemainingToTarget = (Rig.ExpectedTargetLocation() - PoseBeforeReopen).Size();
		Rig.TickSteps(1);
		TestTrue(TEXT("harness: the camera is far enough from the target for the continuity check"), RemainingToTarget > 100.0);
		TestTrue(TEXT("one tick after the reopen the camera is still near its pose before the reopen (continuous glide)"),
			(Camera->GetActorLocation() - PoseBeforeReopen).Size() < 0.3 * RemainingToTarget);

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
		ExpectReachesBounds(*this, Rig, Camera);
	});

	// The spec asks for the world AABB of ZoneBox, not for the oriented half extents laid on the world axes. Zone yawed by 45 degrees with
	// non-square extents (1000 x 300): the AABB half size is (1000 + 300) * cos 45 = 919 on both axes, expected here from the four corners.
	// Mutation: the bounds use the local half extents (1000, 300) as if axis aligned (the rotation of ZoneBox ignored) -> the X limits are 81 uu
	//           off and the Y limits 619 uu off: the limit lines and the enter target are red; the bounds use the extents of the actor
	//           instead of the box component, or its location instead of the box center -> red.
	It("Free camera: with a zone rotated by 45 degrees the bounds are the world AABB of the oriented box plus the margin", [this]()
	{
		FRigOptions Options;
		Options.ZoneExtent = FVector(1000.0, 300.0, 100.0);
		Options.ZoneYaw = 45.0;
		Options.PawnYaw = 0.0;
		if (!Setup(Options)) { return; }
		const FBox2D Aabb = Rig.ZoneAabb();
		const double HalfSize = (1000.0 + 300.0) * FMath::Cos(UE_DOUBLE_PI / 4.0);
		ExpectNear(*this, TEXT("harness: the AABB half size on X is (ex + ey) cos 45"), (Aabb.Max.X - Aabb.Min.X) * 0.5, HalfSize, 1.0);
		ExpectNear(*this, TEXT("harness: the AABB half size on Y is (ex + ey) cos 45"), (Aabb.Max.Y - Aabb.Min.Y) * 0.5, HalfSize, 1.0);

		AManagementCamera* Camera = Rig.OpenAndFinish(*this);
		if (Camera == nullptr) { return; }
		// The eyes are outside on both axes: the target is the corner of the AABB plus margin.
		ExpectNearVec(*this, TEXT("enter target XY = eyes brought into the AABB + margin"), Camera->GetActorLocation(), Rig.ExpectedTargetLocation(), 1.0);
		ExpectNear(*this, TEXT("enter target X is the AABB max + margin"), Camera->GetActorLocation().X, Aabb.Max.X + Rig.V.BoundsMargin, 1.0);
		ExpectNear(*this, TEXT("enter target Y is the AABB max + margin"), Camera->GetActorLocation().Y, Aabb.Max.Y + Rig.V.BoundsMargin, 1.0);
		if (!TestTrue(TEXT("harness: yaw 0"), YawNear(Camera->GetActorRotation().Yaw, 0.0, 0.5))) { return; }
		ExpectReachesBounds(*this, Rig, Camera);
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

	// Spec: "plan, enfant de ZoneBox, sans collision, sans ombre, echelle = emprise de la boite", offset MarkerHeightOffset. The footprint is read
	// from the world bounds of the component (what is really drawn) and compared with the half extents of the zone, never with a scale formula.
	// Mutation: the plane is left at scale 1 (100 x 100 uu) or scaled by the half extents instead of the full extents -> the footprint lines
	//           are red; MarkerHeightOffset ignored -> the origin Z line is red (offset 50 in this test); the marker keeps its collision or
	//           its shadow, or is not attached to ZoneBox -> the matching line is red.
	It("Marker: the plane covers the footprint of the box and floats MarkerHeightOffset above the zone and has no collision and no shadow", [this]()
	{
		FRigOptions Options;
		Options.ZoneExtent = FVector(800.0, 300.0, 100.0);
		Options.MarkerHeightOffset = 50.0f;
		if (!Setup(Options)) { return; }
		UStaticMeshComponent* Marker = Rig.Zone->FindComponentByClass<UStaticMeshComponent>();
		if (!TestNotNull(TEXT("the zone has a static mesh component (the marker)"), Marker)) { return; }
		if (!TestNotNull(TEXT("harness: the marker has its plane mesh (ConstructorHelpers)"), Marker->GetStaticMesh().Get())) { return; }
		Marker->UpdateBounds();
		const FVector Extent = Rig.Zone->GetZoneExtent();
		const FVector BoxCenter = Rig.Zone->GetZoneBox()->GetComponentLocation();
		ExpectNear(*this, TEXT("footprint half size X = zone half extent X"), Marker->Bounds.BoxExtent.X, Extent.X, 1.0);
		ExpectNear(*this, TEXT("footprint half size Y = zone half extent Y"), Marker->Bounds.BoxExtent.Y, Extent.Y, 1.0);
		ExpectNear(*this, TEXT("centered on the zone X"), Marker->Bounds.Origin.X, BoxCenter.X, 1.0);
		ExpectNear(*this, TEXT("centered on the zone Y"), Marker->Bounds.Origin.Y, BoxCenter.Y, 1.0);
		ExpectNear(*this, TEXT("floats MarkerHeightOffset above the zone actor"), Marker->Bounds.Origin.Z, Rig.ZoneZ() + 50.0, 1.0);
		TestTrue(TEXT("child of ZoneBox"), Marker->GetAttachParent() == Rig.Zone->GetZoneBox());
		TestEqual(TEXT("no collision"), Marker->GetCollisionEnabled(), ECollisionEnabled::NoCollision);
		TestFalse(TEXT("no shadow"), Marker->CastShadow);
	});

	// =====================================================================================================================================
	// Input bindings
	// =====================================================================================================================================

	// Mutation: the move action is not bound on Completed (or on Canceled) -> the camera keeps drifting after the key is released, red;
	//           the open action is not bound -> the binding count line is red.
	It("Bindings: the open action opens the view and the release of the move action zeroes the held axis", [this]()
	{
		FRigOptions Options;
		Options.bBindInput = true;
		Options.PawnLocation = PawnInside;
		Options.PawnYaw = 0.0;
		if (!Setup(Options)) { return; }

		const int32 OpenFired = Fire(Rig.Input, Rig.OpenAction.Get(), [](ETriggerEvent Event) { return Event == ETriggerEvent::Started || Event == ETriggerEvent::Triggered; });
		TestEqual(*FString::Printf(TEXT("open: %d Started/Triggered binding(s) ran, expected exactly 1"), OpenFired), OpenFired, 1);
		TestTrue(TEXT("the open action opened the view"), Rig.Controller->IsUIOpen(ViewId));
		TestEqual(TEXT("exactly one camera"), CountCameras(World), 1);
		Rig.TickSteps(Rig.BlendSteps());
		AManagementCamera* Camera = FindCamera(World);
		if (!TestNotNull(TEXT("camera"), Camera)) { return; }
		if (!TestFalse(TEXT("harness: the enter glide is over"), Camera->IsBlending())) { return; }

		Camera->SetMoveAxis(FVector2D(1.0, 0.0));
		const int32 CompletedFired = Fire(Rig.Input, Rig.MoveAction.Get(), [](ETriggerEvent Event) { return Event == ETriggerEvent::Completed; });
		TestEqual(*FString::Printf(TEXT("move: %d Completed binding(s) ran, expected exactly 1"), CompletedFired), CompletedFired, 1);
		ExpectNearVec(*this, TEXT("after Completed a tick moves nothing"), Rig.TickDisplacement(Camera), FVector::ZeroVector, 0.01);

		Camera->SetMoveAxis(FVector2D(1.0, 0.0));
		const int32 CanceledFired = Fire(Rig.Input, Rig.MoveAction.Get(), [](ETriggerEvent Event) { return Event == ETriggerEvent::Canceled; });
		TestEqual(*FString::Printf(TEXT("move: %d Canceled binding(s) ran, expected exactly 1"), CanceledFired), CanceledFired, 1);
		ExpectNearVec(*this, TEXT("after Canceled a tick moves nothing"), Rig.TickDisplacement(Camera), FVector::ZeroVector, 0.01);
	});

	// One SetupInputComponent = exactly one binding per (action, event). Counted straight on the component, so a doubled binding (wiring cause)
	// is told apart from a handler that applies its input twice (the Triggered test below).
	// Mutation: the production code binds Look (or Zoom, Move, Open) a second time on the same event (a copy-pasted BindAction line) -> the count
	//           of that action is 2, red; an event bound that should not be (e.g. Move on Started) -> the total per action is red; an action not
	//           bound -> 0 instead of 1, red; the harness without its PlayerInput (the first tick re-runs SetupInputComponent) -> the counts
	//           "after the open glide ticks" are 2, red.
	It("Bindings: one SetupInputComponent binds each management action exactly once per event right after the setup and after the open glide ticks", [this]()
	{
		FRigOptions Options;
		Options.bBindInput = true;
		Options.PawnLocation = PawnInside;
		Options.PawnYaw = 0.0;
		if (!Setup(Options)) { return; }

		struct FExpected
		{
			const TCHAR* Name;
			const UInputAction* Action;
			ETriggerEvent Event;
			int32 Count;
		};
		const UInputAction* Open = Rig.OpenAction.Get();
		const UInputAction* Move = Rig.MoveAction.Get();
		const UInputAction* Look = Rig.LookAction.Get();
		const UInputAction* Zoom = Rig.ZoomAction.Get();
		const TArray<FExpected> Expected = {
			{ TEXT("open Started"), Open, ETriggerEvent::Started, 1 },
			{ TEXT("move Triggered"), Move, ETriggerEvent::Triggered, 1 },
			{ TEXT("move Completed"), Move, ETriggerEvent::Completed, 1 },
			{ TEXT("move Canceled"), Move, ETriggerEvent::Canceled, 1 },
			{ TEXT("look Triggered"), Look, ETriggerEvent::Triggered, 1 },
			{ TEXT("zoom Triggered"), Zoom, ETriggerEvent::Triggered, 1 },
		};
		auto ExpectCounts = [this, &Expected, Open, Move, Look, Zoom](UEnhancedInputComponent* Component, const TCHAR* When)
		{
			for (const FExpected& Row : Expected)
			{
				const int32 Observed = CountBindings(Component, Row.Action, Row.Event);
				TestEqual(*FString::Printf(TEXT("%s, %s: binding count is %d, expected %d"), When, Row.Name, Observed, Row.Count), Observed, Row.Count);
			}
			// Totals per action: no binding on an event outside the table (Ongoing, None...).
			const int32 OpenTotal = CountAllBindings(Component, Open);
			const int32 MoveTotal = CountAllBindings(Component, Move);
			const int32 LookTotal = CountAllBindings(Component, Look);
			const int32 ZoomTotal = CountAllBindings(Component, Zoom);
			TestEqual(*FString::Printf(TEXT("%s, open: %d binding(s) in total, expected 1"), When, OpenTotal), OpenTotal, 1);
			TestEqual(*FString::Printf(TEXT("%s, move: %d binding(s) in total, expected 3"), When, MoveTotal), MoveTotal, 3);
			TestEqual(*FString::Printf(TEXT("%s, look: %d binding(s) in total, expected 1"), When, LookTotal), LookTotal, 1);
			TestEqual(*FString::Printf(TEXT("%s, zoom: %d binding(s) in total, expected 1"), When, ZoomTotal), ZoomTotal, 1);
		};
		ExpectCounts(Rig.Input, TEXT("right after the setup"));

		// Harness guard: world ticks (OpenAndFinish) must not make the engine call SetupInputComponent again on the same component.
		// Mutation: remove the PlayerInput creation of FRig::Build -> the first tick runs InitInputSystem -> every count below is 2, red.
		if (!TestNotNull(TEXT("harness: the controller has a PlayerInput (otherwise the first tick re-runs SetupInputComponent)"), Rig.Controller->PlayerInput.Get())) { return; }
		if (Rig.OpenAndFinish(*this) == nullptr) { return; }
		ExpectCounts(Rig.Input, TEXT("after the open glide ticks"));
		TestTrue(TEXT("harness: the controller still uses the same input component"), Rig.Controller->InputComponent == Rig.Input);
	});

	// The Triggered bindings are executed with a real value (FValuedInstance). Limit: the value is injected the way the engine hands it to the
	// delegate; the modifiers / swizzle of the IMC assets are not exercised (human test).
	// Mutation: Look wired to the zoom handler (or the reverse) -> the yaw / pitch line or the height line is red (a 2D value read as a float
	//           gives X only); the Look binding missing or on another event -> the binding count is red; Look X and Y swapped -> red;
	//           the move action not bound on Triggered -> the count is red, or the held axis is not forwarded -> the displacement is red;
	//           a Look / Zoom binding duplicated -> the "binding count" line AND the final value (double) are red; a handler that applies its
	//           input twice with a single binding -> only the final value line is red (count 1), which is the point of the two messages.
	It("Bindings: Triggered Look turns the camera and Triggered Zoom changes the height and Triggered Move walks along the yaw", [this]()
	{
		FRigOptions Options;
		Options.bBindInput = true;
		Options.PawnLocation = PawnInside;
		Options.PawnYaw = 0.0;
		if (!Setup(Options)) { return; }
		AManagementCamera* Camera = Rig.OpenAndFinish(*this);
		if (Camera == nullptr) { return; }
		const double Speed = Rig.V.RotationSpeed;

		double Yaw = Camera->GetActorRotation().Yaw;
		double Pitch = Camera->GetActorRotation().Pitch;
		// Two distinct diagnostics: "N bindings ran" (wiring: a duplicated binding) versus "final value" (handler: applied twice, wrong factor...).
		const int32 LookFiredYaw = FireTriggered(Rig.Input, Rig.LookAction.Get(), FInputActionValue(FVector2D(100.0, 0.0)));
		TestEqual(*FString::Printf(TEXT("look: Triggered binding count is %d, expected 1"), LookFiredYaw), LookFiredYaw, 1);
		ExpectNear(*this, *FString::Printf(TEXT("Look (100,0) after %d fired binding(s): final yaw delta, expected 100*RotationSpeed"), LookFiredYaw),
			FMath::FindDeltaAngleDegrees(Yaw, Camera->GetActorRotation().Yaw), 100.0 * Speed, 0.01);
		ExpectNear(*this, TEXT("Look (100,0): pitch unchanged"), Camera->GetActorRotation().Pitch, Pitch, 0.01);
		Yaw = Camera->GetActorRotation().Yaw;
		const int32 LookFiredPitch = FireTriggered(Rig.Input, Rig.LookAction.Get(), FInputActionValue(FVector2D(0.0, 100.0)));
		TestEqual(*FString::Printf(TEXT("look (0,100): Triggered binding count is %d, expected 1"), LookFiredPitch), LookFiredPitch, 1);
		ExpectNear(*this, *FString::Printf(TEXT("Look (0,100) after %d fired binding(s): final pitch, expected Pitch + 100*RotationSpeed"), LookFiredPitch),
			Camera->GetActorRotation().Pitch, Pitch + 100.0 * Speed, 0.01);
		ExpectNear(*this, TEXT("Look (0,100): yaw unchanged"), FMath::FindDeltaAngleDegrees(Yaw, Camera->GetActorRotation().Yaw), 0.0, 0.01);
		TestTrue(TEXT("the look action did not touch the height"), Near(Camera->GetHeight(), Rig.V.StartHeight, 0.5));

		const double Height = Camera->GetHeight();
		Yaw = Camera->GetActorRotation().Yaw;
		const int32 ZoomFired = FireTriggered(Rig.Input, Rig.ZoomAction.Get(), FInputActionValue(1.0f));
		TestEqual(*FString::Printf(TEXT("zoom: Triggered binding count is %d, expected 1"), ZoomFired), ZoomFired, 1);
		ExpectNear(*this, *FString::Printf(TEXT("Zoom (1) after %d fired binding(s): final height, expected Height - ZoomSpeed"), ZoomFired),
			Camera->GetHeight(), Height - Rig.V.ZoomSpeed, 0.5);
		ExpectNear(*this, TEXT("Zoom: the yaw is untouched"), FMath::FindDeltaAngleDegrees(Yaw, Camera->GetActorRotation().Yaw), 0.0, 0.01);

		const int32 MoveFired = FireTriggered(Rig.Input, Rig.MoveAction.Get(), FInputActionValue(FVector2D(1.0, 0.0)));
		TestEqual(*FString::Printf(TEXT("move: Triggered binding count is %d, expected 1"), MoveFired), MoveFired, 1);
		const double Tolerance = Rig.V.MoveSpeed * StepSeconds * 0.02 + 0.05;
		ExpectNearVec(*this, TEXT("Move (1,0) forwarded: a tick walks MoveSpeed*dt along the yaw"), Rig.TickDisplacement(Camera),
			Rig.ExpectedMove(Camera->GetActorRotation().Yaw, FVector2D(1.0, 0.0)), Tolerance);
	});

	// =====================================================================================================================================
	// Cursor (pass 14b: replaces the old "hidden while the view is open")
	// =====================================================================================================================================

	// Spec: "LookHold Started appelle ApplyCursorCaptureHide(true), Completed / Canceled / fermeture false ; un clic gauche jamais ;
	// ApplyModalState ne masque plus a l'ouverture". The real ApplyModalState runs here (bCallRealModal), so what it asks of the seam is seen.
	// Mutation (critical): ApplyModalState (or the opening of the view) hides the cursor again through the seam -> the "opening" line is red;
	//           the hold is not bound on Started / Completed / Canceled (count) or the handlers are swapped -> the binding and the true / false lines
	//           are red; a left click, a right click, R or Delete hides the cursor (the old "hide during any capture") -> the "never" lines are red;
	//           the close of the view does not show the cursor again while the middle button is held -> the last line is red.
	// NOT detected: ApplyModalState building FInputModeGameAndUI with SetHideCursorDuringCapture(true) (the engine default) instead of false:
	//           it never goes through the seam; human test in PIE (left click must not hide the cursor).
	It("Cursor: opening the view and the build clicks never hide it, the held middle button hides it, release or cancel or closing the view shows it again", [this]()
	{
		FBuildActions Actions;
		if (!Setup(Actions.MakeOptions(*this, nullptr))) { return; }
		ATestBuildController* Controller = Cast<ATestBuildController>(Rig.Controller);
		if (!TestNotNull(TEXT("harness: the controller is an ATestBuildController"), Controller)) { return; }
		Controller->bCallRealModal = true;

		TestEqual(TEXT("LookHold: one Started binding"), CountBindings(Rig.Input, Actions.LookHold.Get(), ETriggerEvent::Started), 1);
		TestEqual(TEXT("LookHold: one Completed binding"), CountBindings(Rig.Input, Actions.LookHold.Get(), ETriggerEvent::Completed), 1);
		TestEqual(TEXT("LookHold: one Canceled binding"), CountBindings(Rig.Input, Actions.LookHold.Get(), ETriggerEvent::Canceled), 1);

		if (Rig.OpenAndFinish(*this) == nullptr) { return; }
		TestFalse(TEXT("opening the view (real ApplyModalState) never hides the cursor"), Controller->CursorHideCalls.Contains(true));

		const int32 CallsBeforeClicks = Controller->CursorHideCalls.Num();
		const UInputAction* ClickActions[] = { Actions.Confirm.Get(), Actions.Cancel.Get(), Actions.Rotate.Get(), Actions.Demolish.Get() };
		for (const UInputAction* Action : ClickActions)
		{
			const int32 Fired = Fire(Rig.Input, Action, [](ETriggerEvent Event) { return Event == ETriggerEvent::Started; });
			TestEqual(TEXT("harness: the build action has one Started binding"), Fired, 1);
		}
		TestEqual(TEXT("left click, right click, R and Delete never reach the cursor seam"), Controller->CursorHideCalls.Num(), CallsBeforeClicks);

		int32 Calls = Controller->CursorHideCalls.Num();
		TestEqual(TEXT("LookHold Started: one binding ran"), Fire(Rig.Input, Actions.LookHold.Get(), [](ETriggerEvent Event) { return Event == ETriggerEvent::Started; }), 1);
		if (!TestEqual(TEXT("Started: one call of the seam"), Controller->CursorHideCalls.Num(), Calls + 1)) { return; }
		TestTrue(TEXT("Started hides (true)"), Controller->CursorHideCalls.Last());

		Calls = Controller->CursorHideCalls.Num();
		TestEqual(TEXT("LookHold Completed: one binding ran"), Fire(Rig.Input, Actions.LookHold.Get(), [](ETriggerEvent Event) { return Event == ETriggerEvent::Completed; }), 1);
		if (!TestEqual(TEXT("Completed: one call of the seam"), Controller->CursorHideCalls.Num(), Calls + 1)) { return; }
		TestFalse(TEXT("Completed shows (false)"), Controller->CursorHideCalls.Last());

		Fire(Rig.Input, Actions.LookHold.Get(), [](ETriggerEvent Event) { return Event == ETriggerEvent::Started; });
		Calls = Controller->CursorHideCalls.Num();
		TestEqual(TEXT("LookHold Canceled: one binding ran"), Fire(Rig.Input, Actions.LookHold.Get(), [](ETriggerEvent Event) { return Event == ETriggerEvent::Canceled; }), 1);
		if (!TestEqual(TEXT("Canceled: one call of the seam"), Controller->CursorHideCalls.Num(), Calls + 1)) { return; }
		TestFalse(TEXT("Canceled shows (false)"), Controller->CursorHideCalls.Last());

		// The view closes while the middle button is held (the release may never come): the cursor must be shown again.
		Fire(Rig.Input, Actions.LookHold.Get(), [](ETriggerEvent Event) { return Event == ETriggerEvent::Started; });
		if (!TestTrue(TEXT("harness: hidden again"), Controller->CursorHideCalls.Last())) { return; }
		TestTrue(TEXT("CloseUI"), Controller->CloseUI(ViewId));
		TestFalse(TEXT("closing the view shows the cursor again"), Controller->CursorHideCalls.Last());
	});

	// Spec: "fermeture de la vue -> false", also when the middle button was never held (a robust restore, not only an undo of a hold).
	// Mutation: the close does not call the seam -> red.
	It("Cursor: closing the view always restores the cursor, even if the middle button was never pressed", [this]()
	{
		FBuildActions Actions;
		if (!Setup(Actions.MakeOptions(*this, nullptr))) { return; }
		ATestBuildController* Controller = Cast<ATestBuildController>(Rig.Controller);
		if (!TestNotNull(TEXT("harness: the controller is an ATestBuildController"), Controller)) { return; }
		if (Rig.OpenAndFinish(*this) == nullptr) { return; }
		TestFalse(TEXT("nothing hid the cursor so far"), Controller->CursorHideCalls.Contains(true));

		const int32 Calls = Controller->CursorHideCalls.Num();
		TestTrue(TEXT("CloseUI"), Controller->CloseUI(ViewId));
		if (!TestTrue(TEXT("the close called the seam"), Controller->CursorHideCalls.Num() > Calls)) { return; }
		TestFalse(TEXT("with false"), Controller->CursorHideCalls.Last());
	});

	// =====================================================================================================================================
	// Build inputs (pass 14b): the controller owns the placement component and forwards the inputs
	// =====================================================================================================================================

	// What can be observed at controller level: the four actions are bound once, on Started; the component is active only while the view is
	// open; right click (Cancel) reaches it; closing the view cancels the placement.
	// NOT covered: that Confirm, Rotate and Demolish reach the component. They need a cursor ray, and the controller's component is created by its
	// constructor (no way to give it a test ray without reading or changing production code): see the report, a seam is needed.
	// Mutation (critical): the component is never activated by the view (or always active) -> the SelectEntry lines are red; the close does
	//           not call Deactivate -> the Placing mode / ghost survives the close, red; Cancel is bound to another handler or on another
	//           event, or bound twice -> the binding counts or the Browsing line are red.
	It("Build inputs: bound once each on Started, the component is active only while the view is open, right click cancels, closing the view cancels", [this]()
	{
		TStrongObjectPtr<UTestBuildingCatalog> Catalog(BuildingTest::MakeCatalog());
		FBuildActions Actions;
		if (!Setup(Actions.MakeOptions(*this, Catalog.Get()))) { return; }
		UBaseInventorySubsystem* Inventory = World->GetSubsystem<UBaseInventorySubsystem>();
		if (!TestNotNull(TEXT("harness: the inventory subsystem"), Inventory)) { return; }
		Inventory->Configure(12, 64, TMap<EResourceType, int32>());
		UBuildPlacementComponent* Placement = Rig.Controller->GetBuildPlacement();
		if (!TestNotNull(TEXT("the controller owns a placement component"), Placement)) { return; }

		const UInputAction* BuildActions[] = { Actions.Confirm.Get(), Actions.Cancel.Get(), Actions.Rotate.Get(), Actions.Demolish.Get() };
		for (const UInputAction* Action : BuildActions)
		{
			TestEqual(TEXT("a build action has exactly one Started binding"), CountBindings(Rig.Input, Action, ETriggerEvent::Started), 1);
			TestEqual(TEXT("a build action has exactly one binding in total"), CountAllBindings(Rig.Input, Action), 1);
		}

		TestFalse(TEXT("view closed: the component is not active"), Placement->IsActive());
		TestFalse(TEXT("view closed: a selection is refused"), Placement->SelectEntry(BuildingTest::Wall()));

		if (!TestTrue(TEXT("TryOpenManagementView"), Rig.Controller->TryOpenManagementView())) { return; }
		TestTrue(TEXT("view open: the component is active"), Placement->IsActive());
		if (!TestTrue(TEXT("view open: a selection is accepted"), Placement->SelectEntry(BuildingTest::Wall()))) { return; }
		BuildingTest::ExpectMode(*this, TEXT("after the selection"), Placement->GetMode(), EBuildMode::Placing);

		TestEqual(TEXT("right click: one binding ran"), Fire(Rig.Input, Actions.Cancel.Get(), [](ETriggerEvent Event) { return Event == ETriggerEvent::Started; }), 1);
		BuildingTest::ExpectMode(*this, TEXT("right click reaches the component"), Placement->GetMode(), EBuildMode::Browsing);

		TestTrue(TEXT("harness: selection again"), Placement->SelectEntry(BuildingTest::Wall()));
		TestEqual(TEXT("harness: the ghost exists"), BuildingTest::CountGhosts(World), 1);
		TestTrue(TEXT("CloseUI"), Rig.Controller->CloseUI(ViewId));
		BuildingTest::ExpectMode(*this, TEXT("closing the view cancels the placement"), Placement->GetMode(), EBuildMode::Browsing);
		TestEqual(TEXT("closing the view removes the ghost"), BuildingTest::CountGhosts(World), 0);
		TestEqual(TEXT("nothing was built"), BuildingTest::CountReal(World), 0);
		TestFalse(TEXT("view closed: the component is inactive again"), Placement->IsActive());
		TestFalse(TEXT("view closed: a selection is refused again"), Placement->SelectEntry(BuildingTest::Wall()));

		// Reopened (during the exit glide: allowed): the component is activated again.
		TestTrue(TEXT("TryOpenManagementView again"), Rig.Controller->TryOpenManagementView());
		TestTrue(TEXT("reopened: a selection is accepted again"), Placement->SelectEntry(BuildingTest::Wall()));
	});

	// Pass 14c, "le controleur lui transmet les entrees": each of the four build actions reaches ITS OWN method of the placement component, once.
	// The controller's component is replaced by a counting one (ATestRoutingController, SetDefaultSubobjectClass in its constructor) that overrides
	// the four virtual Handle* without calling Super. The actions are fired through their real bindings (Started), so the chain
	// action -> controller handler -> component method is covered, not only the handler body.
	// Mutation (critical): two handlers are swapped (Confirm calls HandleCancel...), a handler forwards to the wrong method, forwards twice or does
	//           not forward -> the counts of that row are red (the row checks all four counters, so a cross-wiring is seen on both sides);
	//           an action is bound to another handler -> red.
	It("Build routing: each of the four build inputs calls its own method of the placement component exactly once", [this]()
	{
		TStrongObjectPtr<UTestBuildingCatalog> Catalog(BuildingTest::MakeCatalog());
		FBuildActions Actions;
		FRigOptions Options = Actions.MakeOptions(*this, Catalog.Get());
		Options.ControllerClass = ATestRoutingController::StaticClass();
		if (!Setup(Options)) { return; }
		UBaseInventorySubsystem* Inventory = World->GetSubsystem<UBaseInventorySubsystem>();
		if (!TestNotNull(TEXT("harness: the inventory subsystem"), Inventory)) { return; }
		Inventory->Configure(12, 64, TMap<EResourceType, int32>());
		UTestCountingPlacement* Counter = Cast<UTestCountingPlacement>(Rig.Controller->GetBuildPlacement());
		if (!TestNotNull(TEXT("harness: the controller's placement component is the counting one (component name BuildPlacement)"), Counter)) { return; }
		if (!TestTrue(TEXT("TryOpenManagementView"), Rig.Controller->TryOpenManagementView())) { return; }

		struct FRow
		{
			const TCHAR* Name;
			const UInputAction* Action;
			int32 Expected[4]; // Confirm, Cancel, Rotate, Demolish
		};
		const FRow Rows[] = {
			{ TEXT("left click (confirm)"), Actions.Confirm.Get(), { 1, 0, 0, 0 } },
			{ TEXT("right click (cancel)"), Actions.Cancel.Get(), { 0, 1, 0, 0 } },
			{ TEXT("R (rotate)"), Actions.Rotate.Get(), { 0, 0, 1, 0 } },
			{ TEXT("Delete (demolish)"), Actions.Demolish.Get(), { 0, 0, 0, 1 } },
		};
		for (const FRow& Row : Rows)
		{
			Counter->ResetCounts();
			TestEqual(*FString::Printf(TEXT("%s: one binding ran"), Row.Name), Fire(Rig.Input, Row.Action, [](ETriggerEvent Event) { return Event == ETriggerEvent::Started; }), 1);
			TestEqual(*FString::Printf(TEXT("%s: Confirm calls"), Row.Name), Counter->ConfirmCount, Row.Expected[0]);
			TestEqual(*FString::Printf(TEXT("%s: Cancel calls"), Row.Name), Counter->CancelCount, Row.Expected[1]);
			TestEqual(*FString::Printf(TEXT("%s: Rotate calls"), Row.Name), Counter->RotateCount, Row.Expected[2]);
			TestEqual(*FString::Printf(TEXT("%s: Demolish calls"), Row.Name), Counter->DemolishCount, Row.Expected[3]);
		}
	});

	// Not stated by the spec text (added after the code review): the controller must not leave the full tick on when it ends play with the view open.
	// Mutation: EndPlay does not reset bShouldPerformFullTickWhenPaused (the reset exists only on the close path) -> red.
	It("Controller EndPlay with the view open: bShouldPerformFullTickWhenPaused is reset", [this]()
	{
		if (!Setup()) { return; }
		TestTrue(TEXT("TryOpenManagementView"), Rig.Controller->TryOpenManagementView());
		if (!TestTrue(TEXT("harness: the full tick is on while the view is open"), Rig.Controller->GetFullTickWhenPaused())) { return; }
		// Destroy runs EndPlay. The object memory stays valid until the next garbage collection, so the flag can still be read.
		ATestUIPlayerController* Controller = Rig.Controller;
		Controller->Destroy();
		TestFalse(TEXT("bShouldPerformFullTickWhenPaused is off after EndPlay"), Controller->GetFullTickWhenPaused());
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
