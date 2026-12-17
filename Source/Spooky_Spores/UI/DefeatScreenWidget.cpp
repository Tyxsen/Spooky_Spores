// Fill out your copyright notice in the Description page of Project Settings.


#include "UI/DefeatScreenWidget.h"

#include "Kismet/GameplayStatics.h"

void UDefeatScreenWidget::Replay()
{
	// The current level name without the PIE prefix: OpenLevel wants the plain name
	OpenLevelByName(FName(*UGameplayStatics::GetCurrentLevelName(this, true)));
}

void UDefeatScreenWidget::ReturnToMainMenu()
{
	OpenLevelByName(MainMenuLevelName);
}

void UDefeatScreenWidget::OpenLevelByName(FName LevelName)
{
	UGameplayStatics::OpenLevel(this, LevelName);
}
