// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "Logging/LogMacros.h"
#include "Save/SaveParticipant.h"
#include "Spooky_SporesCharacter.generated.h"

class UInputComponent;
class USkeletalMeshComponent;
class UCameraComponent;
class UInputAction;
class AServant;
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

	/** Hotbar slot selection Input Action (Axis1D, mouse wheel; the direction is set by a modifier on the mapping) */
	UPROPERTY(EditAnywhere, Category ="Input")
	UInputAction* SelectHotbarAction = nullptr;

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

	/** Places a servant at the aimed ground point if the player has a Necrospore */
	UFUNCTION(BlueprintCallable, Category = "Input")
	virtual void DoPlaceServant();

	/** Called from the hotbar Input Action: forwards the axis value to DoSelectHotbarSlot */
	void SelectHotbarInput(const FInputActionValue& Value);

	/** Moves the active hotbar slot one step by the sign of the axis value (0 does nothing, several notches in a frame = one step) */
	UFUNCTION(BlueprintCallable, Category = "Input")
	virtual void DoSelectHotbarSlot(float AxisValue);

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

	/** Play time of the loaded save (0 for a new game). GetTimeSeconds restarts at 0 with every level reload, hence the two members */
	double PlayTimeAtRestore = 0.0;

	/** World time at the moment the save was restored (0 for a new game) */
	double WorldTimeAtRestore = 0.0;
};

