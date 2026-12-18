// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "UI/UIWidgetEntry.h"
#include "UI/InventoryScreenWidget.h"
#include "Spooky_SporesPlayerController.generated.h"

class AManagementCamera;
class UBuildPlacementComponent;
class UBaseInventorySubsystem;
class UHotbarSubsystem;
class UInputAction;
class UInputContextDefinition;
class UInputContextStack;
class UInputMappingContext;
class UInventoryCursorSubsystem;
class UKeyBindingCatalog;
class UKeyBindingsSubsystem;
struct FActiveInputMapping;
struct FInputActionValue;
class UUserWidget;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnUIOpenChanged, FName, Id, bool, bIsOpen);

// The management view was refused (wave in progress, no pawn or no base zone). Silent by design: the HUD will grey the key later.
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnManagementViewRefused);

/**
 *  Simple first person Player Controller
 *  Manages the input mapping context.
 *  Overrides the Player Camera Manager class.
 *  Owns and drives the UI widgets declared in UIEntries (it survives pawn changes).
 */
UCLASS(abstract, config="Game")
class SPOOKY_SPORES_API ASpooky_SporesPlayerController : public APlayerController
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:

	/** Constructor. The FObjectInitializer lets a (test) subclass swap the BuildPlacement component class with SetDefaultSubobjectClass. */
	ASpooky_SporesPlayerController(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	// Opens the UI (Visible). True if the state changed; false if already open or unknown Id (warning).
	UFUNCTION(BlueprintCallable, Category = "UI")
	bool OpenUI(FName Id);

	// Closes the UI (Collapsed). True if the state changed; false if already closed or unknown Id (warning).
	UFUNCTION(BlueprintCallable, Category = "UI")
	bool CloseUI(FName Id);

	// True if the state changed (false only for an unknown Id).
	UFUNCTION(BlueprintCallable, Category = "UI")
	bool ToggleUI(FName Id);

	UFUNCTION(BlueprintPure, Category = "UI")
	bool IsUIOpen(FName Id) const;

	// True while an open entry lists Id in its HideWhileOpen: the widget is then Collapsed although IsUIOpen may be true.
	UFUNCTION(BlueprintPure, Category = "UI")
	bool IsUIHidden(FName Id) const;

	// Opens the inventory screen (InventoryScreenId) then selects Tab. False, nothing changed, if the screen refuses to open
	// (already open, or another exclusive screen is open).
	UFUNCTION(BlueprintCallable, Category = "UI")
	bool OpenInventoryOnTab(EInventoryTab Tab);

	// Opens the top-down management view (ManagementViewId). Refused (false + OnManagementViewRefused) during a wave, without pawn or without base zone.
	// Also false, without event, if the screen refuses to open (already open, another exclusive screen).
	UFUNCTION(BlueprintCallable, Category = "UI")
	bool TryOpenManagementView();

	// Nullptr for an unknown Id (warning).
	UFUNCTION(BlueprintPure, Category = "UI")
	UUserWidget* GetUIWidget(FName Id) const;

	// The base inventory subsystem of the current world, for widgets that display it (they receive it, they do not look it up). Nullptr outside a world.
	UFUNCTION(BlueprintPure, Category = "UI")
	UBaseInventorySubsystem* GetBaseInventory() const;

	// The hotbar subsystem of the current world, for widgets that display it (they receive it, they do not look it up). Nullptr outside a world.
	UFUNCTION(BlueprintPure, Category = "UI")
	UHotbarSubsystem* GetHotbar() const;

	// The input context stack owned by this controller (never null).
	UFUNCTION(BlueprintPure, Category = "UI")
	UInputContextStack* GetInputContextStack() const;

	// The inventory cursor subsystem of the current world (hovered slot, held stack), for the cells and the inventory screen (they receive it,
	// they do not look it up). Nullptr outside a world.
	UFUNCTION(BlueprintPure, Category = "UI")
	UInventoryCursorSubsystem* GetInventoryCursor() const;

	// The construction placement component (never null), for the construction bar (it receives it, it does not look it up).
	UFUNCTION(BlueprintPure, Category = "UI")
	UBuildPlacementComponent* GetBuildPlacement() const;

	// False where the save slots of the settings menu make no sense (main menu: there is no world to save, and loading would reload the menu).
	UFUNCTION(BlueprintPure, Category = "UI")
	virtual bool AreSaveSlotsAvailable() const;

protected:

	/** Subscribes to the input context stack */
	virtual void PostInitializeComponents() override;

	/** Gameplay initialization */
	virtual void BeginPlay() override;

	/** Input mapping context setup */
	virtual void SetupInputComponent() override;

	/** Gives back the pause tick setting of the management view */
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** Notifies the widgets of the new pawn */
	virtual void OnPossess(APawn* InPawn) override;

	/** Notifies the widgets that there is no pawn anymore */
	virtual void OnUnPossess() override;

	/** Returns true if the player should use UMG touch controls */
	bool ShouldUseTouchControls() const;

	// Creates the widget of an entry and adds it to the player screen. Test seam.
	virtual UUserWidget* CreateUIWidget(const FUIWidgetEntry& Entry);

	// Applies the engine side of the modal state (pause, cursor, input mode). Only called when the state changes. Test seam.
	virtual void ApplyModalState(bool bModal);

	// Hides the cursor and gives the viewport back to the game (FInputModeGameOnly). Test seam (SetInputMode needs a local player).
	virtual void ApplyGameInputMode();

	// Adds or removes one mapping context in the local player's Enhanced Input subsystem (no-op without a local player). Test seam.
	// The IMC added is the key-remapped copy of the key bindings subsystem (the same copy is removed later).
	virtual void ApplyMappingContext(const UInputMappingContext* IMC, int32 Priority, bool bAdd);

	// Hides or shows the cursor during a held mouse click (the management view hides it only while the middle button is held). Test seam.
	virtual void ApplyCursorCaptureHide(bool bHide);

	// Deletes the Auto save slot (the defeat ends the run: the player cannot reload the game from before). True on success. Test seam.
	virtual bool TryDeleteAutoSlot();

	// Makes Target the view target, without native blend (the management camera does its own). Test seam: no PlayerCameraManager is guaranteed in a test world.
	virtual void ApplyManagementViewTarget(AActor* Target);

	// Escape: closes EscapeMenuId if open, else the open exclusive screen if there is one, otherwise opens EscapeMenuId. One press = one action.
	// Ignored while a key capture of the Controls tab runs or has just ended (the same key press ends the capture).
	void HandleEscapeInput();

	// E: opens the inventory screen on the Inventory tab. Does nothing if the screen refuses to open (closing is the screen's toggle action).
	void HandleOpenInventoryInput();

	// Tab: opens the inventory screen on the Servants tab. Does nothing if the screen refuses to open.
	void HandleOpenServantsInput();

	// Keys 1 to 9 inside the inventory (the action value is the key number): swaps the hovered slot with that hotbar slot.
	void HandleHotbarSwapInput(const FInputActionValue& Value);

	// A: throws 1 of the hovered stack.
	void HandleDropOneInput();

	// Ctrl + A: throws the whole hovered stack.
	void HandleDropStackInput();

	// Management view, construction (each one is forwarded to the placement component, which knows what the state allows):
	// left click (place, or pick up the building under the cursor), right click (cancel), R (quarter turn), Delete (demolish).
	void HandleBuildConfirmInput();
	void HandleBuildCancelInput();
	void HandleBuildRotateInput();
	void HandleBuildDemolishInput();

	// Middle button held (the chord of the look action): the cursor is hidden while it is held, shown again on release or cancel.
	void HandleManagementLookHoldStarted();
	void HandleManagementLookHoldReleased();

private:

	// The Heart was destroyed (once per world): deletes the Auto slot first, then opens the defeat screen.
	void HandleHeartDestroyed();

	// B in the gameplay IMC: TryOpenManagementView.
	void HandleOpenManagementViewInput();

	// WASD (Triggered while held): value = Axis2D, X forward/backward, Y right/left.
	void HandleManagementMoveInput(const FInputActionValue& Value);

	// WASD released or cancelled.
	void HandleManagementMoveReleased();

	// Mouse delta while the middle button is held (chord).
	void HandleManagementLookInput(const FInputActionValue& Value);

	// Mouse wheel (value = Axis1D).
	void HandleManagementZoomInput(const FInputActionValue& Value);

	// Drives the management camera and the pause tick setting when the management view opens or closes
	UFUNCTION()
	void HandleUIOpenChanged(FName Id, bool bIsOpen);

	// The exit glide is over: view back to the pawn, camera destroyed
	void HandleManagementCameraExitFinished();

	// The key bindings subsystem of the game instance, nullptr outside a game
	UKeyBindingsSubsystem* GetKeyBindings() const;

	// The remapped keys were applied to the IMC copies: asks Enhanced Input to rebuild the control mappings
	void HandleBindingsApplied();

	// Applies the diff of the stack: removals first, then additions
	void HandleActiveMappingsChanged(const TArray<FActiveInputMapping>& Removed, const TArray<FActiveInputMapping>& Added);

	// The valid entry of this Id, nullptr if none
	const FUIWidgetEntry* FindUIEntry(FName Id) const;

	void CreateUIWidgets();

	// Calls IPlayerUIWidget::InitializeForPlayer on the widget if it implements the interface
	void InitializeWidgetForPlayer(UUserWidget* Widget, APawn* InPawn);

	void InitializeWidgetsForPawn(APawn* InPawn);

	// Single path of OpenUI / CloseUI / ToggleUI: visibility, modal state, event
	bool SetUIOpen(FName Id, bool bOpen);

	// Visible if the entry is open and not hidden, Collapsed otherwise. No effect while the widget does not exist yet (it is created Collapsed).
	void ApplyUIVisibility(FName Id);

	// The usable ids of Entry.HideWhileOpen (not empty, not Entry itself, a valid entry, no duplicate). Warning for each ignored one if asked.
	void GetHiddenIds(const FUIWidgetEntry& Entry, TArray<FName>& OutIds, bool bLogIgnored) const;

	// Adds (+1) or removes (-1) one hiding on each usable id of Entry.HideWhileOpen, then refreshes their visibility.
	void ChangeUIHiding(const FUIWidgetEntry& Entry, int32 Delta);

	bool HasOpenPausingUI() const;

	// Handler bound to ToggleAction (void: payload delegate signature)
	void HandleToggleInput(FName Id);

	// Entries that are usable (non empty Id, WidgetClass set, first of their Id). Logs the ignored ones if asked.
	void GetValidEntries(TArray<const FUIWidgetEntry*>& OutEntries, bool bLogIgnored) const;

// -----------PROPERTIES-----------
public:

	// Fired at every real open/close change
	UPROPERTY(BlueprintAssignable, Category = "UI")
	FOnUIOpenChanged OnUIOpenChanged;

	// Fired when TryOpenManagementView refuses (wave in progress, no pawn, no base zone)
	UPROPERTY(BlueprintAssignable, Category = "UI")
	FOnManagementViewRefused OnManagementViewRefused;

protected:

	/** Input Mapping Contexts */
	UPROPERTY(EditAnywhere, Category="Input|Input Mappings")
	TArray<UInputMappingContext*> DefaultMappingContexts;

	/** Input Mapping Contexts */
	UPROPERTY(EditAnywhere, Category="Input|Input Mappings")
	TArray<UInputMappingContext*> MobileExcludedMappingContexts;

	/** Mobile controls widget to spawn */
	UPROPERTY(EditAnywhere, Category="Input|Touch Controls")
	TSubclassOf<UUserWidget> MobileControlsWidgetClass;

	/** Pointer to the mobile controls widget */
	UPROPERTY()
	TObjectPtr<UUserWidget> MobileControlsWidget;

	/** If true, the player will use UMG touch controls even if not playing on mobile platforms */
	UPROPERTY(EditAnywhere, Config, Category = "Input|Touch Controls")
	bool bForceTouchControls = false;

	// Widgets created at BeginPlay (local controllers only). Filled in the child Blueprint.
	UPROPERTY(EditAnywhere, Category = "UI")
	TArray<FUIWidgetEntry> UIEntries;

	// The remappable rows of the Controls tab (DA_KeyBindingCatalog). Given to the key bindings subsystem before the gameplay context is pushed.
	UPROPERTY(EditAnywhere, Category = "Input|Key Bindings")
	TObjectPtr<UKeyBindingCatalog> KeyBindingCatalog = nullptr;

	// Context pushed when the local controller sets up its input, before the widgets are created.
	UPROPERTY(EditAnywhere, Category = "Input|Contexts")
	TObjectPtr<UInputContextDefinition> GameplayContext = nullptr;

	// Opens the UI entry EscapeMenuId (or closes the open exclusive screen). Put its IMC in DefaultMappingContexts (not stack managed).
	UPROPERTY(EditAnywhere, Category = "Input|Contexts")
	TObjectPtr<UInputAction> EscapeAction = nullptr;

	UPROPERTY(EditAnywhere, Category = "Input|Contexts")
	FName EscapeMenuId = TEXT("Settings");

	// Id of the UIEntries entry holding the inventory screen (a UInventoryScreenWidget)
	UPROPERTY(EditAnywhere, Category = "UI")
	FName InventoryScreenId = TEXT("Inventory");

	// Key E in the gameplay IMC: opens the inventory screen on the Inventory tab. Closing is the entry's ToggleAction (Trigger When Paused).
	UPROPERTY(EditAnywhere, Category = "Input|Inventory")
	TObjectPtr<UInputAction> OpenInventoryAction = nullptr;

	// Key Tab in the gameplay IMC: opens the inventory screen on the Servants tab.
	UPROPERTY(EditAnywhere, Category = "Input|Inventory")
	TObjectPtr<UInputAction> OpenServantsAction = nullptr;

	// Inventory actions: their mappings live in the IMC of the inventory tab (active only while the tab is open).
	// Axis1D, keys 1 to 9 (a Scalar modifier per key gives the number), Pressed trigger.
	UPROPERTY(EditAnywhere, Category = "Input|Inventory")
	TObjectPtr<UInputAction> HotbarSwapAction = nullptr;

	// Key A, Pressed trigger.
	UPROPERTY(EditAnywhere, Category = "Input|Inventory")
	TObjectPtr<UInputAction> DropOneAction = nullptr;

	// Key A with a Chorded Action trigger on the Ctrl action, so that A alone does not fire it (see DropOneAction: the engine blocks it while Ctrl is held).
	UPROPERTY(EditAnywhere, Category = "Input|Inventory")
	TObjectPtr<UInputAction> DropStackAction = nullptr;

	// Id of the UIEntries entry holding the defeat screen (a UDefeatScreenWidget, bPausesGame, exclusive context), opened when the Heart is destroyed
	UPROPERTY(EditAnywhere, Category = "UI")
	FName DefeatScreenId = TEXT("Defeat");

	// Id of the UIEntries entry of the management view (bPausesGame, its own exclusive context)
	UPROPERTY(EditAnywhere, Category = "UI|Management")
	FName ManagementViewId = TEXT("ManagementView");

	// Class of the camera spawned when the view opens (set to AManagementCamera in the constructor)
	UPROPERTY(EditAnywhere, Category = "UI|Management")
	TSubclassOf<AManagementCamera> ManagementCameraClass = nullptr;

	// Key B in the gameplay IMC: TryOpenManagementView. Closing is the entry's ToggleAction (Trigger When Paused).
	UPROPERTY(EditAnywhere, Category = "UI|Management")
	TObjectPtr<UInputAction> OpenManagementViewAction = nullptr;

	// Axis2D (WASD) in the management IMC, Trigger When Paused.
	UPROPERTY(EditAnywhere, Category = "UI|Management")
	TObjectPtr<UInputAction> ManagementMoveAction = nullptr;

	// Mouse2D with a chord on the middle button, in the management IMC, Trigger When Paused.
	UPROPERTY(EditAnywhere, Category = "UI|Management")
	TObjectPtr<UInputAction> ManagementLookAction = nullptr;

	// Mouse wheel Axis1D in the management IMC, Trigger When Paused.
	UPROPERTY(EditAnywhere, Category = "UI|Management")
	TObjectPtr<UInputAction> ManagementZoomAction = nullptr;

	// The middle button itself (also the chord of ManagementLookAction), in the management IMC, Trigger When Paused: hides the cursor while held.
	UPROPERTY(EditAnywhere, Category = "UI|Management")
	TObjectPtr<UInputAction> ManagementLookHoldAction = nullptr;

	// Construction actions, in the management IMC, Trigger When Paused (each one is a row of DA_KeyBindingCatalog). Left click.
	UPROPERTY(EditAnywhere, Category = "UI|Management|Construction")
	TObjectPtr<UInputAction> BuildConfirmAction = nullptr;

	// Right click.
	UPROPERTY(EditAnywhere, Category = "UI|Management|Construction")
	TObjectPtr<UInputAction> BuildCancelAction = nullptr;

	// Key R (never the mouse wheel: it is the camera zoom).
	UPROPERTY(EditAnywhere, Category = "UI|Management|Construction")
	TObjectPtr<UInputAction> BuildRotateAction = nullptr;

	// Key Delete.
	UPROPERTY(EditAnywhere, Category = "UI|Management|Construction")
	TObjectPtr<UInputAction> BuildDemolishAction = nullptr;

private:

	// Created in the constructor, owned by the controller (survives pawn changes)
	UPROPERTY()
	TObjectPtr<UInputContextStack> InputContextStack = nullptr;

	// Construction state machine, active while the management view is open. Its catalog and materials are set in the Blueprint.
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UI|Management|Construction", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UBuildPlacementComponent> BuildPlacement = nullptr;

	// Ids of the open entries whose PushContext succeeded: only those may pop (a refused duplicate push must not pop the owner's context)
	TSet<FName> PushedContextIds;

	// Created widgets by Id (kept alive here, created once)
	UPROPERTY()
	TMap<FName, TObjectPtr<UUserWidget>> UIWidgets;

	// Ids of the widgets currently open
	TSet<FName> OpenUIIds;

	// Per id, how many open entries hide it (HideWhileOpen). Independent of the widget: one created later is born Collapsed.
	TMap<FName, int32> UIHideCounts;

	// Ids of the created widgets whose entry has bPausesGame
	TSet<FName> PausingUIIds;

	// The camera of the management view, alive from the opening to the end of the exit glide
	UPROPERTY()
	TObjectPtr<AManagementCamera> ManagementCamera = nullptr;

	// Binding on UHeartSubsystem::OnHeartDestroyed (made at BeginPlay, removed at EndPlay)
	FDelegateHandle HeartDestroyedHandle;

	// The defeat screen was refused (another exclusive screen was open): retried when a screen closes. The Auto slot is already deleted.
	bool bDefeatOpenPending = false;
};
