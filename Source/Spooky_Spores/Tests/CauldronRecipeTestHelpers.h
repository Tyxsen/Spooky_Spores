// Shared helpers of the cauldron recipe Automation Specs (docs/specs/15a-cauldron-recipe-ui.md, removed at merge).
// Written from the spec and the public headers only (no .cpp of Source/ was read).
//
// FRig = a player controller (ATestUIPlayerController, which already substitutes CreateUIWidget and the modal state) holding the recipe menu
// entry (UCauldronRecipeMenuWidget, exclusive context, pauses the game) and one other exclusive screen, a pawn that the controller owns, and the
// world's hotbar and inventory. The world itself comes from SaveSpec::FFixture (temporary save folder, real Auto.json guarded): the caller owns it.
// The spec does not say how the cauldron finds the controller of the interacting actor: the rig makes every plausible route valid (the pawn knows
// its controller, the controller knows its pawn, the controller is the first player controller of the world).

#pragma once

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/PlayerUITestHelpers.h"
#include "Tests/InputContextTestHelpers.h"
#include "Tests/SaveSpecHelpers.h"
#include "Tests/HotbarTestHelpers.h"
#include "Inventory/BaseInventorySubsystem.h"
#include "Inventory/HotbarSubsystem.h"
#include "Resources/Cauldron.h"
#include "Resources/CauldronRecipeMenuWidget.h"
#include "Resources/ResourceTypes.h"
#include "GameFramework/DefaultPawn.h"
#include "Engine/World.h"

namespace CauldronRecipeTest
{
	inline FName MenuId() { return FName(TEXT("CauldronRecipes")); }
	inline FName OtherScreenId() { return FName(TEXT("CauldronOtherScreen")); }

	// The resource types the specs use: every snapshot covers all of them.
	inline const TArray<EResourceType>& TrackedTypes()
	{
		static const TArray<EResourceType> Types = { EResourceType::Seed, EResourceType::Wheat, EResourceType::Wood, EResourceType::Stone, EResourceType::Bone, EResourceType::Potion };
		return Types;
	}

	inline FCauldronRecipe MakeRecipe(const TMap<EResourceType, int32>& Ingredients, EResourceType Output, int32 OutputAmount, float Duration)
	{
		FCauldronRecipe Recipe;
		Recipe.Ingredients = Ingredients;
		Recipe.OutputType = Output;
		Recipe.OutputAmount = OutputAmount;
		Recipe.BrewDuration = Duration;
		return Recipe;
	}

	// Recipe 0: Wheat 2 -> Potion 1. Recipe 1: Seed 3 -> Bone 2 (no type in common: a spend or an output cannot be taken for the other recipe).
	inline TArray<FCauldronRecipe> MakeRecipesAB(float DurationA, float DurationB)
	{
		return {
			MakeRecipe({ { EResourceType::Wheat, 2 } }, EResourceType::Potion, 1, DurationA),
			MakeRecipe({ { EResourceType::Seed, 3 } }, EResourceType::Bone, 2, DurationB)
		};
	}

	struct FRig
	{
		InputContextTest::FKeeper Keep;
		UWorld* World = nullptr;
		ATestUIPlayerController* Controller = nullptr;
		ADefaultPawn* Pawn = nullptr;
		UBaseInventorySubsystem* Inventory = nullptr;
		UHotbarSubsystem* Hotbar = nullptr;

		// bMenuEntry false: the controller has no recipe menu entry (only the other exclusive screen).
		bool Build(FAutomationTestBase& Test, UWorld* InWorld, int32 InventorySlots = 8, bool bMenuEntry = true)
		{
			World = InWorld;
			Inventory = World != nullptr ? World->GetSubsystem<UBaseInventorySubsystem>() : nullptr;
			Hotbar = World != nullptr ? World->GetSubsystem<UHotbarSubsystem>() : nullptr;
			if (!Test.TestTrue(TEXT("harness: the world has an inventory and a hotbar"), Inventory != nullptr && Hotbar != nullptr))
			{
				return false;
			}
			Inventory->Configure(InventorySlots, 64, TMap<EResourceType, int32>());

			FActorSpawnParameters PawnParams;
			PawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			Pawn = World->SpawnActor<ADefaultPawn>(ADefaultPawn::StaticClass(), FTransform(FVector(0.0, 0.0, 5000.0)), PawnParams);

			ATestUIPlayerController* Spawned = World->SpawnActorDeferred<ATestUIPlayerController>(
				ATestUIPlayerController::StaticClass(), FTransform::Identity, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
			if (!Test.TestTrue(TEXT("harness: pawn and controller spawned"), Pawn != nullptr && Spawned != nullptr))
			{
				return false;
			}
			TArray<FUIWidgetEntry> Entries;
			if (bMenuEntry)
			{
				FUIWidgetEntry Menu;
				Menu.Id = MenuId();
				Menu.WidgetClass = UCauldronRecipeMenuWidget::StaticClass();
				Menu.bPausesGame = true;
				Menu.Context = Keep.MakeDef(13, true, true, 0);
				Entries.Add(Menu);
			}
			FUIWidgetEntry Other;
			Other.Id = OtherScreenId();
			Other.WidgetClass = UTestPlayerUIWidget::StaticClass();
			Other.bPausesGame = true;
			Other.Context = Keep.MakeDef(10, true, true, 0);
			Entries.Add(Other);
			Spawned->SetEntries(Entries);
			Spawned->SetPawn(Pawn);
			Spawned->FinishSpawning(FTransform::Identity);
			Controller = Spawned;
			Pawn->Controller = Controller;

			if (bMenuEntry)
			{
				// What the controller does at OnPossess in the real game (the SetPawn shortcut does not run that chain). Idempotent by contract.
				UUserWidget* Widget = Controller->GetUIWidget(MenuId());
				if (!Test.TestTrue(TEXT("harness: the menu widget is a UCauldronRecipeMenuWidget"), Cast<UCauldronRecipeMenuWidget>(Widget) != nullptr))
				{
					return false;
				}
				IPlayerUIWidget::Execute_InitializeForPlayer(Widget, Controller, Pawn);
			}
			return true;
		}

		UCauldronRecipeMenuWidget* Menu() const
		{
			return Controller != nullptr ? Cast<UCauldronRecipeMenuWidget>(Controller->GetUIWidget(MenuId())) : nullptr;
		}

		ACauldron* SpawnCauldron(FAutomationTestBase& Test, const TCHAR* Name, const TArray<FCauldronRecipe>& Recipes) const
		{
			FActorSpawnParameters Params;
			Params.Name = FName(Name);
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			ACauldron* Cauldron = World->SpawnActor<ACauldron>(ACauldron::StaticClass(), FTransform(FVector(0.0, 500.0, 0.0)), Params);
			if (Cauldron == nullptr || !EnemyTest::WriteBool(Cauldron, TEXT("bShowDebug"), false) || !SaveSpec::SetRecipes(Cauldron, Recipes))
			{
				Test.AddError(TEXT("Harness problem: the cauldron could not be built."));
				return nullptr;
			}
			return Cauldron;
		}

		// Put the bar stacks BEFORE the inventory ones (PutInHotbar needs a free scratch inventory slot).
		bool PutBar(FAutomationTestBase& Test, EResourceType Type, int32 Amount, int32 BarIndex) const
		{
			return HotbarTest::PutInHotbar(Test, World, Type, Amount, BarIndex);
		}

		bool PutInv(FAutomationTestBase& Test, EResourceType Type, int32 Amount, int32 InventoryIndex) const
		{
			return HotbarTest::PutInInventory(Test, World, Type, Amount, InventoryIndex);
		}

		// Bar + inventory.
		int32 Total(EResourceType Type) const
		{
			return Hotbar->GetPlayerResourceCount(Type);
		}

		// Per tracked type: the total (bar + inventory), then the inventory part alone (so a spend moved from one container to the other shows up).
		TArray<int32> Snapshot() const
		{
			TArray<int32> Values;
			for (const EResourceType Type : TrackedTypes())
			{
				Values.Add(Total(Type));
			}
			for (const EResourceType Type : TrackedTypes())
			{
				Values.Add(Inventory->GetResourceCount(Type));
			}
			return Values;
		}

		void ExpectStock(FAutomationTestBase& Test, const FString& What, const TArray<int32>& Expected) const
		{
			const TArray<int32> Actual = Snapshot();
			auto ToText = [](const TArray<int32>& Values)
			{
				FString Text;
				for (const int32 Value : Values)
				{
					Text += FString::Printf(TEXT("%d "), Value);
				}
				return Text;
			};
			Test.TestTrue(FString::Printf(TEXT("%s: stock [totals then inventory parts of Seed Wheat Wood Stone Bone Potion] expected [%s] got [%s]"), *What, *ToText(Expected), *ToText(Actual)),
				Actual == Expected);
		}
	};
}

#endif // WITH_DEV_AUTOMATION_TESTS
