// Fill out your copyright notice in the Description page of Project Settings.


#include "Resources/CauldronRecipeMenuWidget.h"

#include "Core/Controller/Spooky_SporesPlayerController.h"

void UCauldronRecipeMenuWidget::InitializeForPlayer_Implementation(APlayerController* Controller, APawn*)
{
	OwningController = Controller;
}

void UCauldronRecipeMenuWidget::SetCauldron(ACauldron* InCauldron)
{
	Cauldron = InCauldron;
	OnRecipesRefreshed(InCauldron ? InCauldron->MakeRecipeViews() : TArray<FCauldronRecipeView>());
}

bool UCauldronRecipeMenuWidget::ChooseRecipe(int32 RecipeIndex)
{
	ACauldron* CurrentCauldron = Cauldron.Get();
	if (!CurrentCauldron || !CurrentCauldron->TryStartRecipe(RecipeIndex)) return false;

	if (ASpooky_SporesPlayerController* Controller = Cast<ASpooky_SporesPlayerController>(OwningController.Get()))
	{
		Controller->CloseUI(MenuEntryId);
	}
	return true;
}

ACauldron* UCauldronRecipeMenuWidget::GetCauldron() const
{
	return Cauldron.Get();
}
