// Fill out your copyright notice in the Description page of Project Settings.


#include "Resources/Cauldron.h"
#include "Core/Controller/Spooky_SporesPlayerController.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "Resources/CauldronRecipeMenuWidget.h"
#include "TimerManager.h"
#include "GameSave/SaveValidation.h"
#include "Inventory/BaseInventorySubsystem.h"
#include "Inventory/HotbarSubsystem.h"
#include "Save/SaveSubsystem.h"
#include "DrawDebugHelpers.h"
#include "UObject/Class.h"

namespace
{
	// Lower bound of a saved brew remaining (the file is untrusted); a written remaining is never below it
	constexpr float MinSavedBrewRemaining = 0.01f;
}

// Sets default values
ACauldron::ACauldron()
{
	// Tick is only used to draw the debug state.
	PrimaryActorTick.bCanEverTick = true;

	MeshComponent = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("MeshComponent"));
	SetRootComponent(MeshComponent);
	MeshComponent->SetCollisionProfileName(TEXT("PhysicsInteractable"));
}

void ACauldron::BeginPlay()
{
	Super::BeginPlay();

	// Registered at BeginPlay: a load is applied after every actor has begun play, so this cauldron is there to receive it
	if (USaveSubsystem* SaveSubsystem = USaveSubsystem::Get(this))
	{
		SaveSubsystem->RegisterParticipant(this);
	}
}

void ACauldron::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (USaveSubsystem* SaveSubsystem = USaveSubsystem::Get(this))
	{
		SaveSubsystem->UnregisterParticipant(this);
	}

	Super::EndPlay(EndPlayReason);
}

void ACauldron::OnInteract_Implementation(AActor* InteractingActor)
{
	if (CurrentState == ECauldronState::Ready)
	{
		CollectOutput();
	}
}

bool ACauldron::OnSecondaryInteract_Implementation(AActor* InteractingActor)
{
	switch (CurrentState)
	{
		case ECauldronState::Idle:
			break;
		case ECauldronState::Brewing:
			return false;
		case ECauldronState::Ready:
			return CollectOutput();
	}

	const APawn* InteractingPawn = Cast<APawn>(InteractingActor);
	ASpooky_SporesPlayerController* Controller = InteractingPawn ? Cast<ASpooky_SporesPlayerController>(InteractingPawn->GetController()) : nullptr;
	UCauldronRecipeMenuWidget* Menu = Controller ? Cast<UCauldronRecipeMenuWidget>(Controller->GetUIWidget(RecipeMenuId)) : nullptr;
	if (!Menu) return false;

	// The target is given before the screen opens: the list is rebuilt at every opening
	Menu->SetCauldron(this);
	return Controller->OpenUI(RecipeMenuId);
}

void ACauldron::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	if (bShowDebug)
	{
		DrawDebugState();
	}
}

void ACauldron::DrawDebugState() const
{
	FColor DebugColor = FColor(128, 128, 128); // Idle by default
	switch (CurrentState)
	{
		case ECauldronState::Idle:
			break;
		case ECauldronState::Brewing:
			DebugColor = FColor::Red;
			break;
		case ECauldronState::Ready:
			DebugColor = FColor::Green;
			break;
	}

	const FVector SphereLocation = GetActorLocation() + FVector(0.f, 0.f, 100.f);
	DrawDebugSphere(GetWorld(), SphereLocation, 20.f, 12, DebugColor, false, -1.f, 0, 2.f);

	if (!Recipes.IsValidIndex(ActiveRecipeIndex)) return;

	const FString Label = FString::Printf(TEXT("%s %d%%"),
		*UEnum::GetDisplayValueAsText(Recipes[ActiveRecipeIndex].OutputType).ToString(),
		FMath::RoundToInt(GetBrewProgress() * 100.f));

	// Duration 0 = drawn for a single frame. -1 would make the text permanent and stack up every tick.
	DrawDebugString(GetWorld(), SphereLocation + FVector(0.f, 0.f, 40.f), Label, nullptr, DebugColor, 0.f, true);
}

void ACauldron::OnBrewComplete()
{
	CurrentState = ECauldronState::Ready;
}

bool ACauldron::CanAfford(const FCauldronRecipe& Recipe, const UHotbarSubsystem& Hotbar) const
{
	for (const TPair<EResourceType, int32>& Ingredient : Recipe.Ingredients)
	{
		if (Hotbar.GetPlayerResourceCount(Ingredient.Key) < Ingredient.Value) return false;
	}
	return true;
}

TArray<FCauldronRecipeView> ACauldron::MakeRecipeViews() const
{
	TArray<FCauldronRecipeView> Views;
	const UWorld* World = GetWorld();
	const UHotbarSubsystem* Hotbar = World ? World->GetSubsystem<UHotbarSubsystem>() : nullptr;

	for (int32 Index = 0; Index < Recipes.Num(); ++Index)
	{
		const FCauldronRecipe& Recipe = Recipes[Index];
		// An empty recipe would be free: a configuration mistake, never listed
		if (Recipe.Ingredients.Num() == 0) continue;

		FCauldronRecipeView& View = Views.AddDefaulted_GetRef();
		View.RecipeIndex = Index;
		View.OutputType = Recipe.OutputType;
		View.OutputAmount = Recipe.OutputAmount;
		View.BrewDuration = Recipe.BrewDuration;
		View.bAffordable = true;
		for (const TPair<EResourceType, int32>& Ingredient : Recipe.Ingredients)
		{
			FCostLine& Line = View.Ingredients.AddDefaulted_GetRef();
			Line.Type = Ingredient.Key;
			Line.Required = Ingredient.Value;
			Line.Owned = Hotbar ? Hotbar->GetPlayerResourceCount(Ingredient.Key) : 0;
			View.bAffordable &= Line.Owned >= Line.Required;
		}
	}
	return Views;
}

bool ACauldron::TryStartRecipe(int32 RecipeIndex)
{
	if (CurrentState != ECauldronState::Idle || !Recipes.IsValidIndex(RecipeIndex)) return false;

	const FCauldronRecipe& Recipe = Recipes[RecipeIndex];
	if (Recipe.Ingredients.Num() == 0) return false;

	UHotbarSubsystem* Hotbar = GetWorld()->GetSubsystem<UHotbarSubsystem>();
	if (!Hotbar || !CanAfford(Recipe, *Hotbar)) return false;

	// Every type was checked above: no partial spending
	for (const TPair<EResourceType, int32>& Ingredient : Recipe.Ingredients)
	{
		Hotbar->TrySpendPlayerResource(Ingredient.Key, Ingredient.Value);
	}

	ActiveRecipeIndex = RecipeIndex;
	CurrentState = ECauldronState::Brewing;
	BrewStartTime = GetWorld()->GetTimeSeconds();

	// A zero-duration timer never fires: complete immediately instead of staying stuck in Brewing.
	if (Recipe.BrewDuration <= 0.0f)
	{
		OnBrewComplete();
		return true;
	}
	GetWorldTimerManager().SetTimer(BrewTimerHandle, this, &ACauldron::OnBrewComplete, Recipe.BrewDuration, false);
	return true;
}

bool ACauldron::CollectOutput()
{
	UBaseInventorySubsystem* Inventory = GetWorld()->GetSubsystem<UBaseInventorySubsystem>();
	if (!Inventory) return false;

	if (Recipes.IsValidIndex(ActiveRecipeIndex))
	{
		const FCauldronRecipe& Recipe = Recipes[ActiveRecipeIndex];
		// Does not fit: stay Ready, the player can come back once there is room (nothing is lost)
		if (!Inventory->TryAddResource(Recipe.OutputType, Recipe.OutputAmount)) return false;
	}

	ActiveRecipeIndex = INDEX_NONE;
	CurrentState = ECauldronState::Idle;
	return true;
}

float ACauldron::GetBrewProgress() const
{
	switch (CurrentState)
	{
		case ECauldronState::Idle: return 0.0f; // By default, empty
		case ECauldronState::Ready: return 1.0f; // Ready to collect the output
		default: break; // Brewing
	}

	if (!Recipes.IsValidIndex(ActiveRecipeIndex)) return 0.0f;

	const float Duration = Recipes[ActiveRecipeIndex].BrewDuration;
	if (Duration <= 0.0f) return 1.0f;

	const float Elapsed = GetWorld()->GetTimeSeconds() - BrewStartTime;
	return FMath::Clamp(Elapsed / Duration, 0.0f, 1.0f);
}

FName ACauldron::GetSaveKey() const
{
	return SaveKeys::ForPlacedActor(TEXT("Cauldron"), this);
}

int32 ACauldron::GetSaveVersion() const
{
	return 1;
}

void ACauldron::WriteSave(FSaveSection& Section) const
{
	Section.SetString(TEXT("Class"), GetClass()->GetPathName());
	Section.SetString(TEXT("State"), SaveValidation::EnumToString(CurrentState));

	if (CurrentState != ECauldronState::Idle)
	{
		Section.SetInt(TEXT("RecipeIndex"), ActiveRecipeIndex);
	}
	if (CurrentState == ECauldronState::Brewing)
	{
		// The remaining time of the brew timer (never below the minimum a reader accepts)
		Section.SetFloat(TEXT("BrewRemaining"), FMath::Max(GetWorldTimerManager().GetTimerRemaining(BrewTimerHandle), MinSavedBrewRemaining));
	}
}

bool ACauldron::ReadSave(const FSaveSection& Section, int32 SavedVersion)
{
	// Everything is validated before anything is changed. The class is checked: a replaced actor never receives another one's state.
	FString SavedClass;
	FString StateName;
	ECauldronState ReadState = ECauldronState::Idle;
	if (!Section.TryGetString(TEXT("Class"), SavedClass) || SavedClass != GetClass()->GetPathName()
		|| !Section.TryGetString(TEXT("State"), StateName) || !SaveValidation::TryParseEnum(StateName, ReadState))
	{
		return false;
	}

	// The recipe and the duration are checked against the current configuration: it may have changed since the save
	int32 ReadRecipeIndex = INDEX_NONE;
	float ReadRemaining = 0.0f;
	if (ReadState != ECauldronState::Idle)
	{
		if (!Section.TryGetInt(TEXT("RecipeIndex"), ReadRecipeIndex, 0, Recipes.Num() - 1))
		{
			return false;
		}
		if (ReadState == ECauldronState::Brewing
			&& !Section.TryGetFloat(TEXT("BrewRemaining"), ReadRemaining, MinSavedBrewRemaining, Recipes[ReadRecipeIndex].BrewDuration))
		{
			return false;
		}
	}

	// No ingredient is spent or refunded: they were paid when the brew started in the saved game
	GetWorldTimerManager().ClearTimer(BrewTimerHandle);
	CurrentState = ReadState;
	ActiveRecipeIndex = ReadRecipeIndex;
	if (ReadState == ECauldronState::Brewing)
	{
		// Start time rebuilt so that GetBrewProgress stays right
		BrewStartTime = GetWorld()->GetTimeSeconds() - (Recipes[ReadRecipeIndex].BrewDuration - ReadRemaining);
		GetWorldTimerManager().SetTimer(BrewTimerHandle, this, &ACauldron::OnBrewComplete, ReadRemaining, false);
	}
	return true;
}
