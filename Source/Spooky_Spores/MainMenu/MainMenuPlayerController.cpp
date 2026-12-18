// Copyright Epic Games, Inc. All Rights Reserved.

#include "MainMenu/MainMenuPlayerController.h"

#include "Engine/GameInstance.h"
#include "GameFramework/PlayerController.h"
#include "GameSave/SaveSlotNames.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Save/SaveSubsystem.h"
#include "Spooky_Spores.h"

void AMainMenuPlayerController::BeginPlay()
{
	Super::BeginPlay();

	// MainMenu opens at start without being modal: the cursor and the input mode are set here
	ApplyModalState(true);
}

void AMainMenuPlayerController::ApplyModalState(bool bModal)
{
	// Same state whatever the parameter: closing Settings must not hide the cursor nor give the game input back
	SetShowMouseCursor(true);

	// Not UIOnly: it ignores game input, so Escape could not close Settings
	FInputModeGameAndUI InputMode;
	InputMode.SetHideCursorDuringCapture(false);
	SetInputMode(InputMode);
}

void AMainMenuPlayerController::ApplyGameInputMode()
{
	// Intentionally empty: see the header
}

void AMainMenuPlayerController::StartGame()
{
	FString Slot;
	if (FindMostRecentSlot(Slot))
	{
		if (USaveSubsystem* SaveSubsystem = GetGameInstance() ? GetGameInstance()->GetSubsystem<USaveSubsystem>() : nullptr)
		{
			// Applied after the BeginPlay of the game level (ApplyPendingLoad); the level is opened below
			SaveSubsystem->RequestLoad(Slot, NAME_None);
		}
	}

	TravelToLevel(GameLevelName);
}

bool AMainMenuPlayerController::FindMostRecentSlot(FString& OutSlot) const
{
	const UGameInstance* GameInstance = GetGameInstance();
	const USaveSubsystem* SaveSubsystem = GameInstance ? GameInstance->GetSubsystem<USaveSubsystem>() : nullptr;
	if (!SaveSubsystem) return false;

	bool bFound = false;
	FDateTime Latest(0);
	for (const FName& SlotName : SaveSlotNames::GetAllInOrder())
	{
		const FString Slot = SlotName.ToString();
		FSaveSlotHeader Header;
		if (!SaveSubsystem->ReadSlotHeader(Slot, Header))
		{
			// Missing slots are the normal case; a file that exists but is refused (corrupted, newer format) is worth a warning
			if (SaveSubsystem->DoesSlotExist(Slot))
			{
				UE_LOG(LogSpooky_Spores, Warning, TEXT("'%s': save slot '%s' ignored, its header can not be read"), *GetNameSafe(this), *Slot);
			}
			continue;
		}

		// Strictly greater: a tie keeps the first slot of GetAllInOrder()
		if (!bFound || Header.SavedAtUtc > Latest)
		{
			bFound = true;
			Latest = Header.SavedAtUtc;
			OutSlot = Slot;
		}
	}
	return bFound;
}

bool AMainMenuPlayerController::OpenSettings()
{
	return OpenUI(SettingsId);
}

void AMainMenuPlayerController::QuitGame()
{
	ExecuteQuit();
}

bool AMainMenuPlayerController::AreSaveSlotsAvailable() const
{
	return false;
}

void AMainMenuPlayerController::TravelToLevel(FName LevelName)
{
	UGameplayStatics::OpenLevel(this, LevelName);
}

void AMainMenuPlayerController::ExecuteQuit()
{
	UKismetSystemLibrary::QuitGame(this, this, EQuitPreference::Quit, false);
}
