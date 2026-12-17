// Copyright Epic Games, Inc. All Rights Reserved.

#include "MainMenu/MainMenuWidget.h"

#include "Components/Button.h"
#include "GameFramework/PlayerController.h"
#include "MainMenu/MainMenuPlayerController.h"

void UMainMenuWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	// Bound once: NativeOnInitialized runs once per widget instance
	if (StartButton)
	{
		StartButton->OnClicked.AddDynamic(this, &UMainMenuWidget::HandleStartClicked);
	}
	if (SettingsButton)
	{
		SettingsButton->OnClicked.AddDynamic(this, &UMainMenuWidget::HandleSettingsClicked);
	}
	if (QuitButton)
	{
		QuitButton->OnClicked.AddDynamic(this, &UMainMenuWidget::HandleQuitClicked);
	}
}

void UMainMenuWidget::InitializeForPlayer_Implementation(APlayerController* Controller, APawn*)
{
	OwnerController = Cast<AMainMenuPlayerController>(Controller);
}

void UMainMenuWidget::StartGame()
{
	if (AMainMenuPlayerController* MenuController = OwnerController.Get())
	{
		MenuController->StartGame();
	}
}

void UMainMenuWidget::OpenSettings()
{
	if (AMainMenuPlayerController* MenuController = OwnerController.Get())
	{
		MenuController->OpenSettings();
	}
}

void UMainMenuWidget::QuitGame()
{
	if (AMainMenuPlayerController* MenuController = OwnerController.Get())
	{
		MenuController->QuitGame();
	}
}

void UMainMenuWidget::HandleStartClicked()
{
	StartGame();
}

void UMainMenuWidget::HandleSettingsClicked()
{
	OpenSettings();
}

void UMainMenuWidget::HandleQuitClicked()
{
	QuitGame();
}
