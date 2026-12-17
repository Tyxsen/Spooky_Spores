// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Resources/Cauldron.h"
#include "UI/PlayerUIWidget.h"
#include "CauldronRecipeMenuWidget.generated.h"

class APlayerController;

/**
 * Logic of the cauldron recipe menu (parent of WBP_CauldronRecipeMenu). The cauldron gives itself with SetCauldron just before
 * the screen opens; the Blueprint draws one row per recipe view (greyed when not affordable, WBP_CostLine per ingredient) and a
 * click on a row (non focusable Button) calls ChooseRecipe. The Blueprint child only does the layout.
 */
UCLASS(Abstract)
class SPOOKY_SPORES_API UCauldronRecipeMenuWidget : public UUserWidget, public IPlayerUIWidget
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	// IPlayerUIWidget: keeps the controller, needed to close the screen. Idempotent.
	virtual void InitializeForPlayer_Implementation(APlayerController* Controller, APawn* Pawn) override;

	// Sets the cauldron the menu works on (replaces the previous one) and redraws the list.
	UFUNCTION(BlueprintCallable, Category = "Cauldron|Menu")
	void SetCauldron(ACauldron* InCauldron);

	// A row was clicked: starts this recipe. On success the screen closes. False if the cauldron is gone or refuses
	// (not affordable...): the menu stays open.
	UFUNCTION(BlueprintCallable, Category = "Cauldron|Menu")
	bool ChooseRecipe(int32 RecipeIndex);

	UFUNCTION(BlueprintPure, Category = "Cauldron|Menu")
	ACauldron* GetCauldron() const;

protected:
	// Redraw the rows from these views (one per valid recipe). It must not create widgets while the world is being torn down.
	UFUNCTION(BlueprintImplementableEvent, Category = "Cauldron|Menu")
	void OnRecipesRefreshed(const TArray<FCauldronRecipeView>& Views);

// -----------PROPERTIES-----------
protected:
	// Must match the Id of this widget's entry in UIEntries (and ACauldron::RecipeMenuId).
	UPROPERTY(EditDefaultsOnly, Category = "Cauldron|Menu")
	FName MenuEntryId = TEXT("CauldronRecipes");

private:
	// Weak: the widget must not keep them alive
	TWeakObjectPtr<ACauldron> Cauldron;
	TWeakObjectPtr<APlayerController> OwningController;
};
