// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "KeyBindingRowWidget.generated.h"

class UKeyBindingsSubsystem;

/**
 * One line of the Controls tab (parent of WBP_KeyBindingRow): the name of an action and its key button. The panel creates it,
 * gives it the subsystem and its row Id, and asks it to refresh at every change. The Blueprint child only does the layout: it reads the keys
 * and the conflicts from the subsystem (GetBindings) and starts the capture from the button OnClicked (BeginCapture).
 * The row buttons must not be focusable (a focused button swallows the key of the capture).
 */
UCLASS(Abstract)
class SPOOKY_SPORES_API UKeyBindingRowWidget : public UUserWidget
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:

	// Receives its dependencies: the subsystem and the Id of the row it displays. Then refreshes.
	UFUNCTION(BlueprintCallable, Category = "KeyBindings|UI")
	void Setup(UKeyBindingsSubsystem* InBindings, FName InRowId);

	// Fires OnRowRefreshed. Called by the panel whenever the pending keys, the capture or the conflicts change.
	void RefreshRow();

	UFUNCTION(BlueprintPure, Category = "KeyBindings|UI")
	FName GetRowId() const;

	// The subsystem given to Setup (nullptr before)
	UFUNCTION(BlueprintPure, Category = "KeyBindings|UI")
	UKeyBindingsSubsystem* GetBindings() const;

protected:

	// Show the keys, the modified state and the conflicts of the row
	UFUNCTION(BlueprintImplementableEvent, Category = "KeyBindings|UI")
	void OnRowRefreshed();

// -----------PROPERTIES-----------
private:

	UPROPERTY(VisibleInstanceOnly, Category = "KeyBindings|UI", meta = (AllowPrivateAccess = "true"))
	FName RowId = NAME_None;

	// Weak: the row must not keep the game instance alive
	TWeakObjectPtr<UKeyBindingsSubsystem> Bindings;
};
