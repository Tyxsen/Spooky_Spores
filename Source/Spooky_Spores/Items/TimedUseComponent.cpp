// Copyright Epic Games, Inc. All Rights Reserved.

#include "Items/TimedUseComponent.h"
#include "Engine/World.h"
#include "Inventory/HotbarSubsystem.h"
#include "TimerManager.h"

bool UTimedUseComponent::Begin(float Duration, FSimpleDelegate OnComplete, bool bInBlocksMovement)
{
	UWorld* World = GetWorld();
	if (bIsBusy || Duration <= 0.0f || !World) return false;

	bIsBusy = true;
	bBlocksMovement = bInBlocksMovement;
	PendingOnComplete = MoveTemp(OnComplete);
	World->GetTimerManager().SetTimer(TimerHandle, this, &UTimedUseComponent::HandleTimerElapsed, Duration, false);

	// Changing the held item stops the use, as if the player did something else
	if (UHotbarSubsystem* Hotbar = World->GetSubsystem<UHotbarSubsystem>())
	{
		ListenedHotbar = Hotbar;
		Hotbar->OnActiveSlotChanged.AddDynamic(this, &UTimedUseComponent::HandleActiveSlotChanged);
	}

	OnTimedUseStarted.Broadcast();
	return true;
}

void UTimedUseComponent::Cancel()
{
	if (!bIsBusy) return;

	ClearState();
	OnTimedUseFinished.Broadcast(false);
}

void UTimedUseComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	Cancel();
	Super::EndPlay(EndPlayReason);
}

void UTimedUseComponent::HandleTimerElapsed()
{
	// Idle before the callback: it may start another use
	FSimpleDelegate OnComplete = ClearState();
	OnComplete.ExecuteIfBound();
	OnTimedUseFinished.Broadcast(true);
}

FSimpleDelegate UTimedUseComponent::ClearState()
{
	bIsBusy = false;
	bBlocksMovement = false;

	if (const UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(TimerHandle);
	}
	if (UHotbarSubsystem* Hotbar = ListenedHotbar.Get())
	{
		Hotbar->OnActiveSlotChanged.RemoveDynamic(this, &UTimedUseComponent::HandleActiveSlotChanged);
	}
	ListenedHotbar.Reset();

	FSimpleDelegate OnComplete = MoveTemp(PendingOnComplete);
	PendingOnComplete.Unbind();
	return OnComplete;
}

void UTimedUseComponent::HandleActiveSlotChanged(int32 NewIndex)
{
	Cancel();
}
