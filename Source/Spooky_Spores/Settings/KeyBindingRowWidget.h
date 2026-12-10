// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "KeyBindingRowWidget.generated.h"

class UKeyBindingsSubsystem;

/**
 * One line of the Controls tab (parent of WBP_KeyBindingRow): the name of an action and its key button. The panel creates it,
 * gives it its row Id and asks it to refresh at every change. The Blueprint child only does the layout: it reads the keys
 * and the conflicts from the subsystem (GetKeyBindings) and starts the capture from the button OnClicked (BeginCapture).
 * The row buttons must not be focusable (a focused button swallows the key of the capture).
 */
UCLASS(Abstract)
class SPOOKY_SPORES_API UKeyBindingRowWidget : public UUserWidget
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:

	// Stores the Id of the row it displays, then refreshes
	UFUNCTION(BlueprintCallable, Category = "KeyBindings|UI")
	void Setup(FName InRowId);

	// Fires OnRowRefreshed. Called by the panel whenever the pending keys, the capture or the conflicts change.
	void RefreshRow();

	UFUNCTION(BlueprintPure, Category = "KeyBindings|UI")
	FName GetRowId() const;

	// The key bindings subsystem of the owning player's game instance, nullptr outside a game
	UFUNCTION(BlueprintPure, Category = "KeyBindings|UI")
	UKeyBindingsSubsystem* GetKeyBindings() const;

protected:

	// Show the keys, the modified state and the conflicts of the row
	UFUNCTION(BlueprintImplementableEvent, Category = "KeyBindings|UI")
	void OnRowRefreshed();

// -----------PROPERTIES-----------
private:

	UPROPERTY(VisibleInstanceOnly, Category = "KeyBindings|UI", meta = (AllowPrivateAccess = "true"))
	FName RowId = NAME_None;
};
