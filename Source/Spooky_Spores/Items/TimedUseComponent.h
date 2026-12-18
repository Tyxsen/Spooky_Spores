// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "TimerManager.h"
#include "TimedUseComponent.generated.h"

class UHotbarSubsystem;

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnTimedUseStarted);

// bCompleted: true if the duration elapsed, false if the use was cancelled.
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnTimedUseFinished, bool, bCompleted);

/**
 * The "in the middle of a use" state of a pawn (drinking a potion...): one use at a time, finished by a timer.
 * Cancelled when the active hotbar slot changes, at EndPlay, or by whoever calls Cancel (attack, pausing screen).
 * Whether movement is forbidden is derived from this state, so it is given back by itself at the end or on a cancel.
 */
UCLASS(ClassGroup=(Custom), meta=(BlueprintSpawnableComponent))
class SPOOKY_SPORES_API UTimedUseComponent : public UActorComponent
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	// Starts a use of Duration seconds (> 0). OnComplete runs when it elapses (not on a cancel). False if already busy or Duration <= 0.
	bool Begin(float Duration, FSimpleDelegate OnComplete, bool bInBlocksMovement = false);

	// Stops the use without running OnComplete. Does nothing if not busy.
	UFUNCTION(BlueprintCallable, Category = "Items")
	void Cancel();

	UFUNCTION(BlueprintPure, Category = "Items")
	bool IsBusy() const { return bIsBusy; }

	UFUNCTION(BlueprintPure, Category = "Items")
	bool IsMovementBlocked() const { return bIsBusy && bBlocksMovement; }

protected:
	// A use in progress is cancelled
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	void HandleTimerElapsed();

	// Common end of Cancel and HandleTimerElapsed: back to idle, unsubscribed, timer cleared. Returns the completion callback.
	FSimpleDelegate ClearState();

	UFUNCTION()
	void HandleActiveSlotChanged(int32 NewIndex);

// -----------PROPERTIES-----------
public:
	// For the animation (Blueprint): a use starts / ends
	UPROPERTY(BlueprintAssignable, Category = "Items")
	FOnTimedUseStarted OnTimedUseStarted;

	UPROPERTY(BlueprintAssignable, Category = "Items")
	FOnTimedUseFinished OnTimedUseFinished;

private:
	bool bIsBusy = false;
	bool bBlocksMovement = false;
	FSimpleDelegate PendingOnComplete;
	FTimerHandle TimerHandle;

	// Subscribed to for the duration of a use only
	TWeakObjectPtr<UHotbarSubsystem> ListenedHotbar;
};
