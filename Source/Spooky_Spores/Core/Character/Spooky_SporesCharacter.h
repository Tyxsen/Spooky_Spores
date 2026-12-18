// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "Logging/LogMacros.h"
#include "Resources/ResourceTypes.h"
#include "Save/SaveParticipant.h"
#include "Spooky_SporesCharacter.generated.h"

class UInputComponent;
class USkeletalMeshComponent;
class UCameraComponent;
class UInputAction;
class AResourceDrop;
class AServant;
class UItemUseBehavior;
class UItemUseCatalog;
class USpellWheelComponent;
class UTimedUseComponent;
struct FInputActionValue;

DECLARE_LOG_CATEGORY_EXTERN(LogTemplateCharacter, Log, All);

/**
 *  A basic first person character
 *  Also a save participant (key "Player"): the pawn already exists after a reload, so it is found and restored, never recreated.
 */
UCLASS(abstract)
class ASpooky_SporesCharacter : public ACharacter, public ISaveParticipant
{
	GENERATED_BODY()

	/** Use in progress (drinking...): see UTimedUseComponent */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta = (AllowPrivateAccess = "true"))
	UTimedUseComponent* TimedUse = nullptr;

	/** Spell wheel of the staff: open while the right click is held with the staff in hand (see USpellWheelComponent) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta = (AllowPrivateAccess = "true"))
	USpellWheelComponent* SpellWheel = nullptr;

	/** Pawn mesh: first person view (arms; seen only by self) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta = (AllowPrivateAccess = "true"))
	USkeletalMeshComponent* FirstPersonMesh;

	/** First person camera */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta = (AllowPrivateAccess = "true"))
	UCameraComponent* FirstPersonCameraComponent;

protected:

	/** Jump Input Action */
	UPROPERTY(EditAnywhere, Category ="Input")
	UInputAction* JumpAction;

	/** Move Input Action */
	UPROPERTY(EditAnywhere, Category ="Input")
	UInputAction* MoveAction;

	/** Sprint Input Action */
	UPROPERTY(EditAnywhere, Category = "Input")
	UInputAction* SprintAction;

	/** Look Input Action */
	UPROPERTY(EditAnywhere, Category ="Input")
	UInputAction* LookAction;

	/** Mouse Look Input Action */
	UPROPERTY(EditAnywhere, Category ="Input")
	UInputAction* MouseLookAction;
	
	/** Interact Input Action */
	UPROPERTY(EditAnywhere, Category ="Input")
	UInputAction* InteractAction;
	
	/** Launch Objects Input Action */
	UPROPERTY(EditAnywhere, Category ="Input")
	UInputAction* LaunchObjectsAction;

	/** Cast a spell Input Action */
	UPROPERTY(EditAnywhere, Category ="Input")
	UInputAction* CastSpellAction;

	/** Place a servant (consumes a Necrospore) Input Action */
	UPROPERTY(EditAnywhere, Category ="Input")
	UInputAction* PlaceServantAction;

	/** Left click Input Action: contextual action (harvest the aimed field or node, otherwise attack) */
	UPROPERTY(EditAnywhere, Category ="Input")
	UInputAction* PrimaryAction = nullptr;

	/** Right click Input Action: uses the active hotbar item */
	UPROPERTY(EditAnywhere, Category ="Input")
	UInputAction* UseActiveItemAction = nullptr;

	/** Hotbar slot selection Input Action (Axis1D, mouse wheel; the direction is set by a modifier on the mapping) */
	UPROPERTY(EditAnywhere, Category ="Input")
	UInputAction* SelectHotbarAction = nullptr;

	/** Hotbar slot number Input Action, gameplay (Axis1D, keys 1 to 9: a Scalar modifier per key gives the number; Pressed trigger) */
	UPROPERTY(EditAnywhere, Category ="Input")
	UInputAction* HotbarSlotAction = nullptr;

	/** INVENTORY */
	/** Drop class spawned when the player throws an item out of the inventory (set to the Blueprint child in BP_FirstPersonCharacter) */
	UPROPERTY(EditAnywhere, Category = "Inventory|Throw")
	TSubclassOf<AResourceDrop> DropClass;

	/** Distance in front of the eye where a thrown drop appears (cm): in front of the player, not under his feet */
	UPROPERTY(EditAnywhere, Category = "Inventory|Throw", meta = (ClampMin = "0.0", Units = "cm"))
	float DropForwardDistance = 100.0f;

	/** Speed given to a thrown drop along the view direction (cm/s) */
	UPROPERTY(EditAnywhere, Category = "Inventory|Throw", meta = (ClampMin = "0.0"))
	float DropThrowStrength = 300.0f;

	/** ITEMS */
	/** What the right click does for each hotbar item */
	UPROPERTY(EditAnywhere, Category = "Items")
	UItemUseCatalog* ItemUseCatalog = nullptr;

	/** SERVANTS */
	/** Servant class spawned when a Necrospore is placed (set to the Blueprint child in BP_FirstPersonCharacter) */
	UPROPERTY(EditAnywhere, Category = "Servants")
	TSubclassOf<AServant> ServantClass;

	/** MOVEMENT */
	UPROPERTY(EditAnywhere, Category = "Movement")
	float WalkSpeed = 400.0f;

	UPROPERTY(EditAnywhere, Category = "Movement")
	float SprintSpeed = 650.0f;
	
public:
	ASpooky_SporesCharacter();

protected:

	virtual void BeginPlay() override;

	/** Stops listening to the settings */
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** Called from Input Actions for movement input */
	void MoveInput(const FInputActionValue& Value);

	/** Called from Input Actions for looking input */
	void LookInput(const FInputActionValue& Value);

	/** Handles aim inputs from either controls or UI interfaces */
	UFUNCTION(BlueprintCallable, Category="Input")
	virtual void DoAim(float Yaw, float Pitch);

	/** Handles move inputs from either controls or UI interfaces */
	UFUNCTION(BlueprintCallable, Category="Input")
	virtual void DoMove(float Right, float Forward);

	/** Handles jump start inputs from either controls or UI interfaces */
	UFUNCTION(BlueprintCallable, Category="Input")
	virtual void DoJumpStart();

	/** Handles jump end inputs from either controls or UI interfaces */
	UFUNCTION(BlueprintCallable, Category="Input")
	virtual void DoJumpEnd();
	
	/** Handles interaction with things such as environment or grabbable objects */
	UFUNCTION(BlueprintCallable, Category="Input")
	virtual void DoInteractAction();

	/** Handles launch while holding a grabbable object */
	UFUNCTION(BlueprintCallable, Category="Input")
	virtual void DoLaunchObjects();

	/** Handles sprint if stamina is above zero */
	UFUNCTION(BlueprintCallable, Category = "Input")
	virtual void DoSprintStart();

	/** Handles sprint end */
	UFUNCTION(BlueprintCallable, Category = "Input")
	virtual void DoSprintStop();

	UFUNCTION(BlueprintCallable, Category = "Input")
	virtual void DoCastSpell();

	/** Left click: the aimed interactable reacts (harvest), otherwise the basic attack. A real action (harvest, attack that starts) cancels a drink. */
	UFUNCTION(BlueprintCallable, Category = "Input")
	virtual void DoPrimaryAction();

	/** Right click: uses the active hotbar item (behavior of UItemUseCatalog); if it does not apply, the aimed interactable gets OnSecondaryInteract. Ignored while drinking. */
	UFUNCTION(BlueprintCallable, Category = "Input")
	virtual void DoUseActiveItem();

	/** Right click released (or input cancelled): tells the behavior whose use started, not the one of the slot that is active now. Does nothing if no use is held. */
	UFUNCTION(BlueprintCallable, Category = "Input")
	virtual void DoUseActiveItemReleased();

	/** Places a servant at the aimed ground point if the player has a Necrospore (taken from the active slot) */
	UFUNCTION(BlueprintCallable, Category = "Input")
	virtual void DoPlaceServant();

	/** Called from the hotbar Input Action: forwards the axis value to DoSelectHotbarSlot */
	void SelectHotbarInput(const FInputActionValue& Value);

	/** Moves the active hotbar slot one step by the sign of the axis value (0 does nothing, several notches in a frame = one step) */
	UFUNCTION(BlueprintCallable, Category = "Input")
	virtual void DoSelectHotbarSlot(float AxisValue);

	/** Called from the hotbar slot Input Action: forwards the axis value (the key number) to DoSelectHotbarSlotNumber */
	void HotbarSlotInput(const FInputActionValue& Value);

	/** Selects the hotbar slot by its number (1 to 9, like the keys). Another number does nothing. */
	UFUNCTION(BlueprintCallable, Category = "Input")
	virtual void DoSelectHotbarSlotNumber(int32 SlotNumber);

	UFUNCTION()
	void HandleSprintStateChanged(bool bNewIsSprinting);

	/** Set up input action bindings */
	virtual void SetupPlayerInputComponent(UInputComponent* InputComponent) override;

public:

	/** Returns the first person mesh **/
	USkeletalMeshComponent* GetFirstPersonMesh() const { return FirstPersonMesh; }

	/** Returns first person camera component **/
	UCameraComponent* GetFirstPersonCameraComponent() const { return FirstPersonCameraComponent; }
	
	virtual void GetActorEyesViewPoint(FVector& OutLocation, FRotator& OutRotation) const override;

	/** Where a thrown drop appears and the speed it is given: ForwardDistance in front of the eye, Strength along the view direction */
	static void ComputeThrow(const FVector& EyeLocation, const FRotator& EyeRotation, float ForwardDistance, float Strength,
		FVector& OutLocation, FVector& OutImpulse);

	// ISaveParticipant: { Location, ControlRotation, Health, Stamina, Mana (ratios, only if the component exists), PlayTime }.
	// Reading teleports the pawn (physics included) and stops it; the sprint is not restored and the restored stamina recharges at once.
	// A health ratio of 0 is restored as is, without OnDeath. Metadata: PlayTime = "H:MM:SS".
	virtual FName GetSaveKey() const override;
	virtual int32 GetSaveVersion() const override;
	virtual void PrepareForSave() override;
	virtual void WriteSave(FSaveSection& Section) const override;
	virtual bool ReadSave(const FSaveSection& Section, int32 SavedVersion) override;
	virtual void CollectSaveMetadata(TMap<FName, FString>& OutMetadata) const override;

private:
	/** Total play time in seconds: what the loaded save had, plus the world time elapsed since it was restored */
	double GetTotalPlayTime() const;


	/** Applies the FOV setting to the camera (the only place that writes the camera FOV) */
	UFUNCTION()
	void HandleSettingChanged(FName Id, float Value);

	/** Spawns the drop of an item thrown out of the inventory (UInventoryCursorSubsystem::OnItemThrown), immediately, in front of the player */
	UFUNCTION()
	void HandleItemThrown(EResourceType Type, int32 Amount);

	/** Play time of the loaded save (0 for a new game). GetTimeSeconds restarts at 0 with every level reload, hence the two members */
	double PlayTimeAtRestore = 0.0;

	/** World time at the moment the save was restored (0 for a new game) */
	double WorldTimeAtRestore = 0.0;

	/** Behavior whose TryUse succeeded on the last right click, until the release. Weak: it is a class default object of the catalog. */
	TWeakObjectPtr<const UItemUseBehavior> HeldUseBehavior;
};

