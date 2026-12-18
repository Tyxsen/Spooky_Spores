// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "UI/PlayerUIWidget.h"
#include "MainMenuWidget.generated.h"

class AMainMenuPlayerController;
class UButton;

/**
 * Main menu (parent of WBP_MainMenu): three buttons forwarding to the main menu controller. The Blueprint child only provides the layout
 * and the three buttons (Is Focusable unchecked: a focused button would swallow Escape).
 */
UCLASS(Abstract)
class SPOOKY_SPORES_API UMainMenuWidget : public UUserWidget, public IPlayerUIWidget
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:

	// IPlayerUIWidget: keeps the controller (idempotent). Pawn is always null here.
	virtual void InitializeForPlayer_Implementation(APlayerController* Controller, APawn* Pawn) override;

	UFUNCTION(BlueprintCallable, Category = "MainMenu")
	void StartGame();

	UFUNCTION(BlueprintCallable, Category = "MainMenu")
	void OpenSettings();

	UFUNCTION(BlueprintCallable, Category = "MainMenu")
	void QuitGame();

protected:

	virtual void NativeOnInitialized() override;

private:

	UFUNCTION()
	void HandleStartClicked();

	UFUNCTION()
	void HandleSettingsClicked();

	UFUNCTION()
	void HandleQuitClicked();

// -----------PROPERTIES-----------
private:

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> StartButton = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> SettingsButton = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> QuitButton = nullptr;

	TWeakObjectPtr<AMainMenuPlayerController> OwnerController;
};
