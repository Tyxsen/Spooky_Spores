// Test-only helpers that keep a test world away from the REAL save folder (Saved/SaveGames) of the developer.
// Why: the world created by FTestWorldWrapper owns a UGameInstance with a real USaveSubsystem pointed at the default folder. Anything that
// writes a slot in such a world (the wave autosave, the save panel) would overwrite the developer's own Auto.json. Redirect the folder in
// BeforeEach, Cleanup in AfterEach, and let the guard prove that the real slot was left alone.
// Written from docs/specs/save.md (file = <folder>/<Slot>.json, default folder Saved/SaveGames) and the public header of USaveSubsystem.

#pragma once

#include "CoreMinimal.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/DateTime.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Save/SaveSubsystem.h"

namespace SaveIsolation
{
	// Full path of a slot file in the DEFAULT save folder (the developer's real one).
	inline FString RealSlotPath(const FString& Slot)
	{
		return FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("SaveGames"), Slot + TEXT(".json")));
	}

	// Remembers existence, date and size of a real slot file; never creates, changes or deletes it.
	struct FRealSlotGuard
	{
		FString Path;
		bool bExisted = false;
		FDateTime Stamp = FDateTime::MinValue();
		int64 Size = INDEX_NONE;

		void Capture(const FString& Slot)
		{
			Path = RealSlotPath(Slot);
			bExisted = IFileManager::Get().FileExists(*Path);
			Stamp = IFileManager::Get().GetTimeStamp(*Path);
			Size = IFileManager::Get().FileSize(*Path);
		}

		// Reports an error if the file appeared, disappeared or was rewritten since Capture.
		void Verify(FAutomationTestBase& Test) const
		{
			if (Path.IsEmpty())
			{
				return;
			}
			const bool bExistsNow = IFileManager::Get().FileExists(*Path);
			const bool bSame = (bExistsNow == bExisted)
				&& IFileManager::Get().GetTimeStamp(*Path) == Stamp
				&& IFileManager::Get().FileSize(*Path) == Size;
			if (!bSame)
			{
				Test.AddError(FString::Printf(TEXT("The test touched the real save slot of the developer (created, rewritten or deleted): %s"), *Path));
			}
		}
	};

	// A temporary save folder (deleted by Cleanup) the USaveSubsystem of a test world is redirected to.
	struct FTempSaveFolder
	{
		FString Root;
		FString Dir;

		// False if there is no subsystem to redirect (then nothing is written anywhere).
		bool Redirect(USaveSubsystem* Save)
		{
			if (Save == nullptr)
			{
				return false;
			}
			Root = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Automation"),
				FString::Printf(TEXT("SpookySaveIsolation_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits))));
			Dir = FPaths::Combine(Root, TEXT("Slots"));
			IFileManager::Get().MakeDirectory(*Dir, true);
			Save->SetSaveDirectory(Dir);
			return true;
		}

		void Cleanup()
		{
			if (!Root.IsEmpty())
			{
				IFileManager::Get().DeleteDirectory(*Root, false, true);
			}
			Root.Reset();
			Dir.Reset();
		}

		FString SlotPath(const FString& Slot) const { return FPaths::Combine(Dir, Slot + TEXT(".json")); }

		bool SlotExists(const FString& Slot) const { return !Dir.IsEmpty() && IFileManager::Get().FileExists(*SlotPath(Slot)); }
	};
}
