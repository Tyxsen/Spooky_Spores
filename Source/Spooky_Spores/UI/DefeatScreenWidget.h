// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "DefeatScreenWidget.generated.h"

/**
 * Defeat screen (parent of WBP_DefeatScreen). The Blueprint child provides the title and the two buttons, wired to Replay and
 * ReturnToMainMenu. Both only travel: the Auto slot is deleted by the player controller when the screen opens, not here.
 */
UCLASS(Abstract)
class SPOOKY_SPORES_API UDefeatScreenWidget : public UUserWidget
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	// Reloads the current level from its default values (a new run, no pending load).
	UFUNCTION(BlueprintCallable, Category = "Defeat")
	void Replay();

	// Opens MainMenuLevelName.
	UFUNCTION(BlueprintCallable, Category = "Defeat")
	void ReturnToMainMenu();

protected:
	// Travels to the level. Test seam.
	virtual void OpenLevelByName(FName LevelName);

// -----------PROPERTIES-----------
protected:
	UPROPERTY(EditAnywhere, Category = "Defeat")
	FName MainMenuLevelName = TEXT("Lvl_MainMenu");
};
