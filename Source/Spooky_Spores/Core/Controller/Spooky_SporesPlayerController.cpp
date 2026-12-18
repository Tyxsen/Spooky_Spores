// Copyright Epic Games, Inc. All Rights Reserved.


#include "Spooky_SporesPlayerController.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "Engine/LocalPlayer.h"
#include "InputMappingContext.h"
#include "Core/Character/Spooky_SporesCameraManager.h"
#include "Base/BaseZone.h"
#include "Base/BaseZoneSubsystem.h"
#include "Base/ManagementCamera.h"
#include "Building/BuildPlacementComponent.h"
#include "Blueprint/UserWidget.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Enemies/WaveSpawnerSubsystem.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "GameSave/SaveSlotNames.h"
#include "GameFramework/Pawn.h"
#include "Heart/HeartSubsystem.h"
#include "Inventory/BaseInventorySubsystem.h"
#include "Inventory/HotbarSubsystem.h"
#include "Inventory/InventoryCursorSubsystem.h"
#include "InputActionValue.h"
#include "Input/InputContextDefinition.h"
#include "Input/InputContextStack.h"
#include "Engine/GameInstance.h"
#include "Items/TimedUseComponent.h"
#include "Spells/SpellWheelComponent.h"
#include "KeyBindings/KeyBindingCatalog.h"
#include "KeyBindings/KeyBindingsSubsystem.h"
#include "Save/SaveSubsystem.h"
#include "UI/InventoryScreenWidget.h"
#include "InputAction.h"
#include "UI/PlayerUIWidget.h"
#include "Spooky_Spores.h"
#include "Widgets/Input/SVirtualJoystick.h"

ASpooky_SporesPlayerController::ASpooky_SporesPlayerController(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// set the player camera manager class
	PlayerCameraManagerClass = ASpooky_SporesCameraManager::StaticClass();

	InputContextStack = CreateDefaultSubobject<UInputContextStack>(TEXT("InputContextStack"));

	BuildPlacement = CreateDefaultSubobject<UBuildPlacementComponent>(TEXT("BuildPlacement"));

	ManagementCameraClass = AManagementCamera::StaticClass();
}

void ASpooky_SporesPlayerController::PostInitializeComponents()
{
	Super::PostInitializeComponents();

	// Bound here (once per instance), not in the constructor: the stack must be the instance's own subobject
	if (InputContextStack)
	{
		InputContextStack->OnActiveMappingsChanged.AddUObject(this, &ASpooky_SporesPlayerController::HandleActiveMappingsChanged);
	}

	// The management camera follows the open state of its view: one path, whoever opens or closes it
	OnUIOpenChanged.AddUniqueDynamic(this, &ASpooky_SporesPlayerController::HandleUIOpenChanged);
}

void ASpooky_SporesPlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	// Every way out of the view (level reload included) gives the pause tick setting back
	bShouldPerformFullTickWhenPaused = false;

	if (HeartDestroyedHandle.IsValid())
	{
		if (UWorld* World = GetWorld())
		{
			if (UHeartSubsystem* HeartSubsystem = World->GetSubsystem<UHeartSubsystem>())
			{
				HeartSubsystem->OnHeartDestroyed.Remove(HeartDestroyedHandle);
			}
		}
		HeartDestroyedHandle.Reset();
	}

	Super::EndPlay(EndPlayReason);
}

void ASpooky_SporesPlayerController::BeginPlay()
{
	Super::BeginPlay();

	
	// only spawn touch controls on local player controllers
	if (IsLocalPlayerController() && ShouldUseTouchControls())
	{
		// spawn the mobile controls widget
		MobileControlsWidget = CreateWidget<UUserWidget>(this, MobileControlsWidgetClass);

		if (MobileControlsWidget)
		{
			// add the controls to the player screen
			MobileControlsWidget->AddToPlayerScreen(0);

		} else {

			UE_LOG(LogSpooky_Spores, Error, TEXT("Could not spawn mobile controls widget."));

		}

	}

	if (IsLocalPlayerController())
	{
		// The viewport input mode survives OpenLevel (main menu, defeat screen): reset it before the UI may reopen a modal state
		ApplyGameInputMode();

		CreateUIWidgets();

		// The defeat is announced once per world by the Heart subsystem (created with the world, so it exists here)
		if (UHeartSubsystem* HeartSubsystem = GetWorld()->GetSubsystem<UHeartSubsystem>())
		{
			HeartDestroyedHandle = HeartSubsystem->OnHeartDestroyed.AddUObject(this, &ASpooky_SporesPlayerController::HandleHeartDestroyed);
		}
	}
}

void ASpooky_SporesPlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();

	// only add IMCs for local player controllers
	if (IsLocalPlayerController())
	{
		// Key bindings before the gameplay context: the IMC copies are created when the context is pushed. SetupInputComponent can run again: no duplicate binding.
		if (UKeyBindingsSubsystem* KeyBindings = GetKeyBindings())
		{
			KeyBindings->SetCatalog(KeyBindingCatalog);
			KeyBindings->OnBindingsApplied.RemoveAll(this);
			KeyBindings->OnBindingsApplied.AddUObject(this, &ASpooky_SporesPlayerController::HandleBindingsApplied);
		}

		// Gameplay context first, through the stack (before BeginPlay creates the widgets). SetupInputComponent can run again: no duplicate push.
		if (GameplayContext && !InputContextStack->IsActive(GameplayContext))
		{
			InputContextStack->PushContext(GameplayContext);
		}

		// Add Input Mapping Context
		if (UEnhancedInputLocalPlayerSubsystem* Subsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(GetLocalPlayer()))
		{
			for (UInputMappingContext* CurrentContext : DefaultMappingContexts)
			{
				Subsystem->AddMappingContext(CurrentContext, 0);
			}

			// only add these IMCs if we're not using mobile touch input
			if (!ShouldUseTouchControls())
			{
				for (UInputMappingContext* CurrentContext : MobileExcludedMappingContexts)
				{
					Subsystem->AddMappingContext(CurrentContext, 0);
				}
			}
		}

		// UI toggles: Started on an entry's ToggleAction toggles that entry
		if (UEnhancedInputComponent* EnhancedInputComponent = Cast<UEnhancedInputComponent>(InputComponent))
		{
			if (EscapeAction)
			{
				EnhancedInputComponent->BindAction(EscapeAction, ETriggerEvent::Started, this, &ASpooky_SporesPlayerController::HandleEscapeInput);
			}

			if (OpenInventoryAction)
			{
				EnhancedInputComponent->BindAction(OpenInventoryAction, ETriggerEvent::Started, this, &ASpooky_SporesPlayerController::HandleOpenInventoryInput);
			}
			if (OpenManagementViewAction)
			{
				EnhancedInputComponent->BindAction(OpenManagementViewAction, ETriggerEvent::Started, this, &ASpooky_SporesPlayerController::HandleOpenManagementViewInput);
			}

			// Management camera: always bound, but the mappings are only active while the management context is on the stack.
			if (ManagementMoveAction)
			{
				EnhancedInputComponent->BindAction(ManagementMoveAction, ETriggerEvent::Triggered, this, &ASpooky_SporesPlayerController::HandleManagementMoveInput);
				EnhancedInputComponent->BindAction(ManagementMoveAction, ETriggerEvent::Completed, this, &ASpooky_SporesPlayerController::HandleManagementMoveReleased);
				EnhancedInputComponent->BindAction(ManagementMoveAction, ETriggerEvent::Canceled, this, &ASpooky_SporesPlayerController::HandleManagementMoveReleased);
			}
			if (ManagementLookAction)
			{
				EnhancedInputComponent->BindAction(ManagementLookAction, ETriggerEvent::Triggered, this, &ASpooky_SporesPlayerController::HandleManagementLookInput);
			}
			if (ManagementZoomAction)
			{
				EnhancedInputComponent->BindAction(ManagementZoomAction, ETriggerEvent::Triggered, this, &ASpooky_SporesPlayerController::HandleManagementZoomInput);
			}
			if (ManagementLookHoldAction)
			{
				EnhancedInputComponent->BindAction(ManagementLookHoldAction, ETriggerEvent::Started, this, &ASpooky_SporesPlayerController::HandleManagementLookHoldStarted);
				EnhancedInputComponent->BindAction(ManagementLookHoldAction, ETriggerEvent::Completed, this, &ASpooky_SporesPlayerController::HandleManagementLookHoldReleased);
				EnhancedInputComponent->BindAction(ManagementLookHoldAction, ETriggerEvent::Canceled, this, &ASpooky_SporesPlayerController::HandleManagementLookHoldReleased);
			}

			// Construction: Started = once per press (left and right click, R, Delete)
			if (BuildConfirmAction)
			{
				EnhancedInputComponent->BindAction(BuildConfirmAction, ETriggerEvent::Started, this, &ASpooky_SporesPlayerController::HandleBuildConfirmInput);
			}
			if (BuildCancelAction)
			{
				EnhancedInputComponent->BindAction(BuildCancelAction, ETriggerEvent::Started, this, &ASpooky_SporesPlayerController::HandleBuildCancelInput);
			}
			if (BuildRotateAction)
			{
				EnhancedInputComponent->BindAction(BuildRotateAction, ETriggerEvent::Started, this, &ASpooky_SporesPlayerController::HandleBuildRotateInput);
			}
			if (BuildDemolishAction)
			{
				EnhancedInputComponent->BindAction(BuildDemolishAction, ETriggerEvent::Started, this, &ASpooky_SporesPlayerController::HandleBuildDemolishInput);
			}

			if (OpenServantsAction)
			{
				EnhancedInputComponent->BindAction(OpenServantsAction, ETriggerEvent::Started, this, &ASpooky_SporesPlayerController::HandleOpenServantsInput);
			}

			// Inventory manipulation: always bound, but the mappings are only active while the inventory tab context is on the stack.
			// Triggered + Pressed trigger for the number (the value is read); Started for the drops (once per press, whatever the triggers).
			if (HotbarSwapAction)
			{
				EnhancedInputComponent->BindAction(HotbarSwapAction, ETriggerEvent::Triggered, this, &ASpooky_SporesPlayerController::HandleHotbarSwapInput);
			}
			if (DropOneAction)
			{
				EnhancedInputComponent->BindAction(DropOneAction, ETriggerEvent::Started, this, &ASpooky_SporesPlayerController::HandleDropOneInput);
			}
			if (DropStackAction)
			{
				EnhancedInputComponent->BindAction(DropStackAction, ETriggerEvent::Started, this, &ASpooky_SporesPlayerController::HandleDropStackInput);
			}

			TArray<const FUIWidgetEntry*> ValidEntries;
			GetValidEntries(ValidEntries, false);
			for (const FUIWidgetEntry* Entry : ValidEntries)
			{
				if (Entry->ToggleAction)
				{
					EnhancedInputComponent->BindAction(Entry->ToggleAction, ETriggerEvent::Started, this, &ASpooky_SporesPlayerController::HandleToggleInput, Entry->Id);
				}
			}
		}
	}
}

void ASpooky_SporesPlayerController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);

	// GetPawn() rather than InPawn: the engine refuses some possessions (spectator)
	InitializeWidgetsForPawn(GetPawn());
}

void ASpooky_SporesPlayerController::OnUnPossess()
{
	Super::OnUnPossess();

	InitializeWidgetsForPawn(nullptr);
}

bool ASpooky_SporesPlayerController::ShouldUseTouchControls() const
{
	// are we on a mobile platform? Should we force touch?
	return SVirtualJoystick::ShouldDisplayTouchInterface() || bForceTouchControls;
}

bool ASpooky_SporesPlayerController::OpenUI(FName Id)
{
	return SetUIOpen(Id, true);
}

bool ASpooky_SporesPlayerController::CloseUI(FName Id)
{
	return SetUIOpen(Id, false);
}

bool ASpooky_SporesPlayerController::ToggleUI(FName Id)
{
	return SetUIOpen(Id, !OpenUIIds.Contains(Id));
}

bool ASpooky_SporesPlayerController::IsUIOpen(FName Id) const
{
	// Pure node: no log (an unknown Id simply reads as closed)
	return OpenUIIds.Contains(Id);
}

bool ASpooky_SporesPlayerController::IsUIHidden(FName Id) const
{
	const int32* Count = UIHideCounts.Find(Id);
	return Count && *Count > 0;
}

bool ASpooky_SporesPlayerController::OpenInventoryOnTab(EInventoryTab Tab)
{
	if (!OpenUI(InventoryScreenId)) return false;

	// After OpenUI: SelectTab on a visible screen swaps the tab input context
	if (UInventoryScreenWidget* Screen = Cast<UInventoryScreenWidget>(GetUIWidget(InventoryScreenId)))
	{
		Screen->SelectTab(Tab);
	}
	return true;
}

bool ASpooky_SporesPlayerController::TryOpenManagementView()
{
	const UWorld* World = GetWorld();
	const UWaveSpawnerSubsystem* Waves = World ? World->GetSubsystem<UWaveSpawnerSubsystem>() : nullptr;
	const UBaseZoneSubsystem* Zones = World ? World->GetSubsystem<UBaseZoneSubsystem>() : nullptr;

	// Silent refusal (Timeo's decision): the delegate only, no text and no sound
	if (Waves && Waves->IsWaveActive())
	{
		OnManagementViewRefused.Broadcast();
		return false;
	}

	if (!GetPawn())
	{
		OnManagementViewRefused.Broadcast();
		return false;
	}

	if (!Zones || !Zones->GetBaseZone())
	{
		UE_LOG(LogSpooky_Spores, Warning, TEXT("'%s' cannot open the management view: the world has no base zone"), *GetNameSafe(this));
		OnManagementViewRefused.Broadcast();
		return false;
	}

	return OpenUI(ManagementViewId);
}

UUserWidget* ASpooky_SporesPlayerController::GetUIWidget(FName Id) const
{
	const TObjectPtr<UUserWidget>* Widget = UIWidgets.Find(Id);
	if (!Widget)
	{
		UE_LOG(LogSpooky_Spores, Warning, TEXT("'%s' has no UI widget with Id '%s'"), *GetNameSafe(this), *Id.ToString());
		return nullptr;
	}
	return *Widget;
}

UBaseInventorySubsystem* ASpooky_SporesPlayerController::GetBaseInventory() const
{
	const UWorld* World = GetWorld();
	return World ? World->GetSubsystem<UBaseInventorySubsystem>() : nullptr;
}

UHotbarSubsystem* ASpooky_SporesPlayerController::GetHotbar() const
{
	const UWorld* World = GetWorld();
	return World ? World->GetSubsystem<UHotbarSubsystem>() : nullptr;
}

UInputContextStack* ASpooky_SporesPlayerController::GetInputContextStack() const
{
	return InputContextStack;
}

UInventoryCursorSubsystem* ASpooky_SporesPlayerController::GetInventoryCursor() const
{
	const UWorld* World = GetWorld();
	return World ? World->GetSubsystem<UInventoryCursorSubsystem>() : nullptr;
}

UBuildPlacementComponent* ASpooky_SporesPlayerController::GetBuildPlacement() const
{
	return BuildPlacement;
}

UUserWidget* ASpooky_SporesPlayerController::CreateUIWidget(const FUIWidgetEntry& Entry)
{
	UUserWidget* Widget = CreateWidget<UUserWidget>(this, Entry.WidgetClass);
	if (Widget)
	{
		Widget->AddToPlayerScreen(Entry.ZOrder);
	}
	return Widget;
}

bool ASpooky_SporesPlayerController::AreSaveSlotsAvailable() const
{
	return true;
}

void ASpooky_SporesPlayerController::ApplyModalState(bool bModal)
{
	// While paused, only Input Actions with bTriggerWhenPaused and UMG clicks stay active.
	SetPause(bModal);

	if (bModal)
	{
		SetShowMouseCursor(true);

		// Not UIOnly: it ignores game input, so the toggle key could not close the UI
		FInputModeGameAndUI InputMode;
		// Never hidden here (the engine default is true): a left or right click must keep the cursor, the construction reads it.
		// The management view hides it only while the middle button is held (ApplyCursorCaptureHide).
		InputMode.SetHideCursorDuringCapture(false);
		SetInputMode(InputMode);
	}
	else
	{
		ApplyGameInputMode();
	}
}

void ASpooky_SporesPlayerController::ApplyGameInputMode()
{
	SetShowMouseCursor(false);
	SetInputMode(FInputModeGameOnly());
}

void ASpooky_SporesPlayerController::CreateUIWidgets()
{
	TArray<const FUIWidgetEntry*> ValidEntries;
	GetValidEntries(ValidEntries, true);

	for (const FUIWidgetEntry* Entry : ValidEntries)
	{
		UUserWidget* Widget = CreateUIWidget(*Entry);
		if (!Widget)
		{
			UE_LOG(LogSpooky_Spores, Error, TEXT("'%s' could not create the UI widget '%s'"), *GetNameSafe(this), *Entry->Id.ToString());
			continue;
		}

		Widget->SetVisibility(ESlateVisibility::Collapsed);
		UIWidgets.Add(Entry->Id, Widget);
		if (Entry->bPausesGame)
		{
			PausingUIIds.Add(Entry->Id);
		}

		InitializeWidgetForPlayer(Widget, GetPawn());

		if (Entry->bOpenAtStart)
		{
			SetUIOpen(Entry->Id, true);
		}
	}
}

void ASpooky_SporesPlayerController::InitializeWidgetForPlayer(UUserWidget* Widget, APawn* InPawn)
{
	if (Widget && Widget->Implements<UPlayerUIWidget>())
	{
		IPlayerUIWidget::Execute_InitializeForPlayer(Widget, this, InPawn);
	}
}

void ASpooky_SporesPlayerController::InitializeWidgetsForPawn(APawn* InPawn)
{
	// Level reload: destroying the pawn calls OnUnPossess while the outgoing world is tearing down.
	// Re-initializing the widgets there makes the inventory grid recreate its cells, which trips an
	// engine ensure (UserWidget creation in a tearing-down world) and is useless: the widgets die with the world.
	const UWorld* World = GetWorld();
	if (World && World->bIsTearingDown)
	{
		return;
	}

	for (const TPair<FName, TObjectPtr<UUserWidget>>& Pair : UIWidgets)
	{
		InitializeWidgetForPlayer(Pair.Value, InPawn);
	}
}

bool ASpooky_SporesPlayerController::SetUIOpen(FName Id, bool bOpen)
{
	UUserWidget* Widget = GetUIWidget(Id);
	if (!Widget) return false;

	if (OpenUIIds.Contains(Id) == bOpen) return false;

	// A widget created through GetUIWidget always has a valid entry
	const FUIWidgetEntry* Entry = FindUIEntry(Id);
	UInputContextDefinition* Context = Entry ? Entry->Context.Get() : nullptr;

	// One exclusive screen at a time. Only the stack is consulted: a grabbed object does not count.
	if (bOpen && Context && Context->bExclusiveScreen && InputContextStack->HasExclusiveScreen())
	{
		return false;
	}

	const bool bWasModal = HasOpenPausingUI();

	if (bOpen)
	{
		OpenUIIds.Add(Id);
		if (Context)
		{
			// Before the visibility: the widget may push its own (higher) contexts when it becomes visible
			if (InputContextStack->PushContext(Context))
			{
				PushedContextIds.Add(Id);
			}
			else
			{
				UE_LOG(LogSpooky_Spores, Warning, TEXT("'%s': UI '%s' did not push its input context '%s' (already on the stack); it will not pop it"), *GetNameSafe(this), *Id.ToString(), *GetNameSafe(Context));
			}
		}
		// Visible unless another open entry hides it
		ApplyUIVisibility(Id);
		if (Entry)
		{
			ChangeUIHiding(*Entry, 1);
		}
	}
	else
	{
		OpenUIIds.Remove(Id);
		ApplyUIVisibility(Id);
		if (Entry)
		{
			ChangeUIHiding(*Entry, -1);
		}
		// Only the entry whose push succeeded owns the context
		if (Context && PushedContextIds.Remove(Id) > 0)
		{
			// Another open entry sharing this context (its own push was refused): hand the ownership over, keep the context
			bool bOwnershipHandedOver = false;
			for (const FName& OpenId : OpenUIIds)
			{
				const FUIWidgetEntry* OpenEntry = FindUIEntry(OpenId);
				if (OpenEntry && OpenEntry->Context == Context)
				{
					PushedContextIds.Add(OpenId);
					bOwnershipHandedOver = true;
					break;
				}
			}

			if (!bOwnershipHandedOver)
			{
				// After the visibility: the widget pops its own contexts when it is hidden
				InputContextStack->PopContext(Context);
			}
		}
	}

	// Only on a modal state change: a second pausing UI must not reapply pause and input mode
	const bool bIsModal = HasOpenPausingUI();
	if (bIsModal != bWasModal)
	{
		// The pause freezes timers: a use in progress (drinking) would resume on closing, so opening the screen cancels it
		if (bIsModal && GetPawn())
		{
			if (UTimedUseComponent* TimedUse = GetPawn()->FindComponentByClass<UTimedUseComponent>())
			{
				TimedUse->Cancel();
			}

			// Same for the spell wheel: it closes without validating, and the world gets its speed back before the pause
			if (USpellWheelComponent* SpellWheel = GetPawn()->FindComponentByClass<USpellWheelComponent>())
			{
				SpellWheel->Close(false);
			}
		}

		ApplyModalState(bIsModal);
	}

	OnUIOpenChanged.Broadcast(Id, bOpen);
	return true;
}

void ASpooky_SporesPlayerController::ApplyUIVisibility(FName Id)
{
	const TObjectPtr<UUserWidget>* Widget = UIWidgets.Find(Id);
	if (!Widget || !*Widget) return;

	(*Widget)->SetVisibility(OpenUIIds.Contains(Id) && !IsUIHidden(Id) ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
}

void ASpooky_SporesPlayerController::GetHiddenIds(const FUIWidgetEntry& Entry, TArray<FName>& OutIds, bool bLogIgnored) const
{
	for (const FName& HiddenId : Entry.HideWhileOpen)
	{
		if (HiddenId.IsNone() || HiddenId == Entry.Id || !FindUIEntry(HiddenId))
		{
			UE_CLOG(bLogIgnored, LogSpooky_Spores, Warning, TEXT("'%s': UI '%s' ignores '%s' in HideWhileOpen (empty, itself, or not a valid entry)"), *GetNameSafe(this), *Entry.Id.ToString(), *HiddenId.ToString());
			continue;
		}
		OutIds.AddUnique(HiddenId);
	}
}

void ASpooky_SporesPlayerController::ChangeUIHiding(const FUIWidgetEntry& Entry, int32 Delta)
{
	// Logged on opening only: closing runs the same filter on the same entry
	TArray<FName> HiddenIds;
	GetHiddenIds(Entry, HiddenIds, Delta > 0);

	for (const FName& HiddenId : HiddenIds)
	{
		int32& Count = UIHideCounts.FindOrAdd(HiddenId);
		Count = FMath::Max(0, Count + Delta);
		ApplyUIVisibility(HiddenId);
	}
}

bool ASpooky_SporesPlayerController::HasOpenPausingUI() const
{
	for (const FName& OpenId : OpenUIIds)
	{
		if (PausingUIIds.Contains(OpenId)) return true;
	}
	return false;
}

void ASpooky_SporesPlayerController::HandleToggleInput(FName Id)
{
	ToggleUI(Id);
}

void ASpooky_SporesPlayerController::ApplyCursorCaptureHide(bool bHide)
{
	// The viewport setting only (the input mode is not rebuilt): a capture already running is not interrupted
	const UWorld* World = GetWorld();
	if (UGameViewportClient* Viewport = World ? World->GetGameViewport() : nullptr)
	{
		Viewport->SetHideCursorDuringCapture(bHide);
	}
}

void ASpooky_SporesPlayerController::ApplyManagementViewTarget(AActor* Target)
{
	// Default FViewTargetTransitionParams: no blend, the camera glides by itself
	SetViewTarget(Target);
}

void ASpooky_SporesPlayerController::HandleUIOpenChanged(FName Id, bool bIsOpen)
{
	// A refused defeat screen opens as soon as a screen closes (it does not go through HandleHeartDestroyed again: Auto is already deleted)
	if (!bIsOpen && bDefeatOpenPending)
	{
		bDefeatOpenPending = !OpenUI(DefeatScreenId);
	}

	if (Id != ManagementViewId) return;

	if (!bIsOpen)
	{
		// Cancels a placement in progress, and gives the cursor back even if the middle button was still held
		BuildPlacement->Deactivate();
		ApplyCursorCaptureHide(false);

		// From the start of the exit: the world is unpaused already, the camera ticks by itself
		bShouldPerformFullTickWhenPaused = false;
		if (ManagementCamera)
		{
			ManagementCamera->BeginExit();
		}
		return;
	}

	// A world that is being torn down (level reload) creates nothing
	UWorld* World = GetWorld();
	if (!World || World->bIsTearingDown) return;

	BuildPlacement->Activate();

	// Lets PlayerTick run while paused (modelled on ADebugCameraController)
	bShouldPerformFullTickWhenPaused = true;

	APawn* ControlledPawn = GetPawn();
	if (!ControlledPawn) return;

	FVector EyeLocation;
	FRotator EyeRotation;
	ControlledPawn->GetActorEyesViewPoint(EyeLocation, EyeRotation);

	// Reopening during the exit glide: the same camera restarts from where it is
	if (!ManagementCamera)
	{
		FActorSpawnParameters SpawnParameters;
		SpawnParameters.Owner = this;
		SpawnParameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		UClass* CameraClass = ManagementCameraClass ? ManagementCameraClass.Get() : AManagementCamera::StaticClass();
		ManagementCamera = World->SpawnActor<AManagementCamera>(CameraClass, EyeLocation, EyeRotation, SpawnParameters);
		if (!ManagementCamera) return;

		// Starts exactly where the player sees from, with the same field of view
		if (PlayerCameraManager)
		{
			ManagementCamera->GetCameraComponent()->SetFieldOfView(PlayerCameraManager->GetFOVAngle());
		}
		ManagementCamera->OnExitFinished.AddUObject(this, &ASpooky_SporesPlayerController::HandleManagementCameraExitFinished);
		ApplyManagementViewTarget(ManagementCamera);
	}

	ManagementCamera->BeginEnter(ManagementCamera->ComputeEnterTransform(EyeLocation, EyeRotation));
}

void ASpooky_SporesPlayerController::HandleManagementCameraExitFinished()
{
	ApplyManagementViewTarget(GetPawn());

	// Destroyed from inside its own tick: it does nothing after the broadcast
	ManagementCamera->Destroy();
	ManagementCamera = nullptr;
}

void ASpooky_SporesPlayerController::HandleOpenManagementViewInput()
{
	TryOpenManagementView();
}

void ASpooky_SporesPlayerController::HandleManagementMoveInput(const FInputActionValue& Value)
{
	if (ManagementCamera)
	{
		ManagementCamera->SetMoveAxis(Value.Get<FVector2D>());
	}
}

void ASpooky_SporesPlayerController::HandleManagementMoveReleased()
{
	if (ManagementCamera)
	{
		ManagementCamera->SetMoveAxis(FVector2D::ZeroVector);
	}
}

void ASpooky_SporesPlayerController::HandleManagementLookInput(const FInputActionValue& Value)
{
	if (ManagementCamera)
	{
		ManagementCamera->LookInput(Value.Get<FVector2D>());
	}
}

void ASpooky_SporesPlayerController::HandleManagementZoomInput(const FInputActionValue& Value)
{
	if (ManagementCamera)
	{
		ManagementCamera->ZoomInput(Value.Get<float>());
	}
}

void ASpooky_SporesPlayerController::HandleManagementLookHoldStarted()
{
	ApplyCursorCaptureHide(true);
}

void ASpooky_SporesPlayerController::HandleManagementLookHoldReleased()
{
	ApplyCursorCaptureHide(false);
}

void ASpooky_SporesPlayerController::HandleBuildConfirmInput()
{
	BuildPlacement->HandleConfirm();
}

void ASpooky_SporesPlayerController::HandleBuildCancelInput()
{
	BuildPlacement->HandleCancel();
}

void ASpooky_SporesPlayerController::HandleBuildRotateInput()
{
	BuildPlacement->HandleRotate();
}

void ASpooky_SporesPlayerController::HandleBuildDemolishInput()
{
	BuildPlacement->HandleDemolish();
}

bool ASpooky_SporesPlayerController::TryDeleteAutoSlot()
{
	USaveSubsystem* SaveSubsystem = USaveSubsystem::Get(this);
	return SaveSubsystem && SaveSubsystem->DeleteSlot(SaveSlotNames::Auto.ToString());
}

void ASpooky_SporesPlayerController::HandleHeartDestroyed()
{
	// First, before any button: the player must not be able to reload the game from before the defeat. Only Auto, never the manual slots.
	const USaveSubsystem* SaveSubsystem = USaveSubsystem::Get(this);
	if (!SaveSubsystem)
	{
		UE_LOG(LogSpooky_Spores, Warning, TEXT("'%s': defeat without save subsystem, the Auto slot was not deleted"), *GetNameSafe(this));
	}
	else if (SaveSubsystem->DoesSlotExist(SaveSlotNames::Auto.ToString()) && !TryDeleteAutoSlot())
	{
		UE_LOG(LogSpooky_Spores, Warning, TEXT("'%s': the Auto slot could not be deleted after the defeat"), *GetNameSafe(this));
	}

	// Refused (another exclusive screen is open): retried when a screen closes
	if (!OpenUI(DefeatScreenId))
	{
		bDefeatOpenPending = true;
		UE_LOG(LogSpooky_Spores, Warning, TEXT("'%s': the defeat screen '%s' was refused, it will open when a screen closes"), *GetNameSafe(this), *DefeatScreenId.ToString());
	}
}

void ASpooky_SporesPlayerController::HandleEscapeInput()
{
	// A capture of the Controls tab ends on Escape: Slate and Enhanced Input may handle that same press in either order
	const UKeyBindingsSubsystem* KeyBindings = GetKeyBindings();
	if (KeyBindings && KeyBindings->IsEscapeGuardActive())
	{
		return;
	}

	// The defeat screen is exclusive but final: closing it would unpause a world without a Heart
	if (IsUIOpen(DefeatScreenId))
	{
		return;
	}

	// The Escape menu itself first, whatever its context (non exclusive or none): Escape closes it. One press = one action.
	if (OpenUIIds.Contains(EscapeMenuId))
	{
		CloseUI(EscapeMenuId);
		return;
	}

	TArray<const FUIWidgetEntry*> ValidEntries;
	GetValidEntries(ValidEntries, false);
	for (const FUIWidgetEntry* Entry : ValidEntries)
	{
		if (Entry->Context && Entry->Context->bExclusiveScreen && OpenUIIds.Contains(Entry->Id))
		{
			CloseUI(Entry->Id);
			return;
		}
	}

	OpenUI(EscapeMenuId);
}

void ASpooky_SporesPlayerController::HandleOpenInventoryInput()
{
	OpenInventoryOnTab(EInventoryTab::Inventory);
}

void ASpooky_SporesPlayerController::HandleOpenServantsInput()
{
	OpenInventoryOnTab(EInventoryTab::Servants);
}

void ASpooky_SporesPlayerController::HandleHotbarSwapInput(const FInputActionValue& Value)
{
	if (UInventoryCursorSubsystem* InventoryCursor = GetInventoryCursor())
	{
		// The value is the key number (1 to 9), the hotbar index is 0-based
		InventoryCursor->SwapHoveredWithHotbar(FMath::RoundToInt(Value.Get<float>()) - 1);
	}
}

void ASpooky_SporesPlayerController::HandleDropOneInput()
{
	if (UInventoryCursorSubsystem* InventoryCursor = GetInventoryCursor())
	{
		InventoryCursor->DropHovered(false);
	}
}

void ASpooky_SporesPlayerController::HandleDropStackInput()
{
	if (UInventoryCursorSubsystem* InventoryCursor = GetInventoryCursor())
	{
		InventoryCursor->DropHovered(true);
	}
}

void ASpooky_SporesPlayerController::HandleActiveMappingsChanged(const TArray<FActiveInputMapping>& Removed, const TArray<FActiveInputMapping>& Added)
{
	// Removals first: an IMC kept with another priority must leave before it comes back
	for (const FActiveInputMapping& Mapping : Removed)
	{
		ApplyMappingContext(Mapping.IMC, Mapping.Priority, false);
	}
	for (const FActiveInputMapping& Mapping : Added)
	{
		ApplyMappingContext(Mapping.IMC, Mapping.Priority, true);
	}
}

void ASpooky_SporesPlayerController::ApplyMappingContext(const UInputMappingContext* IMC, int32 Priority, bool bAdd)
{
	// The copy follows the committed keys of the player. Add and remove get the same pointer (one copy per IMC).
	if (UKeyBindingsSubsystem* KeyBindings = GetKeyBindings())
	{
		IMC = KeyBindings->ResolveIMC(IMC);
	}

	// Default FModifyContextOptions: bIgnoreAllPressedKeysUntilRelease is true, so the key that triggers the change does not act twice.
	if (UEnhancedInputLocalPlayerSubsystem* Subsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(GetLocalPlayer()))
	{
		if (bAdd)
		{
			Subsystem->AddMappingContext(IMC, Priority);
		}
		else
		{
			Subsystem->RemoveMappingContext(IMC);
		}
	}
}

UKeyBindingsSubsystem* ASpooky_SporesPlayerController::GetKeyBindings() const
{
	const UGameInstance* GameInstance = GetGameInstance();
	return GameInstance ? GameInstance->GetSubsystem<UKeyBindingsSubsystem>() : nullptr;
}

void ASpooky_SporesPlayerController::HandleBindingsApplied()
{
	if (UEnhancedInputLocalPlayerSubsystem* Subsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(GetLocalPlayer()))
	{
		Subsystem->RequestRebuildControlMappings();
	}
}

const FUIWidgetEntry* ASpooky_SporesPlayerController::FindUIEntry(FName Id) const
{
	TArray<const FUIWidgetEntry*> ValidEntries;
	GetValidEntries(ValidEntries, false);
	for (const FUIWidgetEntry* Entry : ValidEntries)
	{
		if (Entry->Id == Id) return Entry;
	}
	return nullptr;
}

void ASpooky_SporesPlayerController::GetValidEntries(TArray<const FUIWidgetEntry*>& OutEntries, bool bLogIgnored) const
{
	TSet<FName> SeenIds;
	for (const FUIWidgetEntry& Entry : UIEntries)
	{
		if (Entry.Id.IsNone() || !Entry.WidgetClass)
		{
			UE_CLOG(bLogIgnored, LogSpooky_Spores, Error, TEXT("'%s' ignores a UI entry '%s': empty Id or no WidgetClass"), *GetNameSafe(this), *Entry.Id.ToString());
			continue;
		}

		if (SeenIds.Contains(Entry.Id))
		{
			UE_CLOG(bLogIgnored, LogSpooky_Spores, Error, TEXT("'%s' ignores a UI entry: duplicate Id '%s'"), *GetNameSafe(this), *Entry.Id.ToString());
			continue;
		}

		SeenIds.Add(Entry.Id);
		OutEntries.Add(&Entry);
	}
}
