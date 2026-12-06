// Test-only helpers for the save UI Automation Specs (docs/specs/save-ui.md, removed at merge): the Saves tab, the wave spawner registry and the
// wave autosave. UHT does not accept a UCLASS inside #if WITH_DEV_AUTOMATION_TESTS, so the classes below are compiled in every configuration;
// they are NotBlueprintable / HideDropdown and never used by the game (same approach as SettingsTestHelpers.h).
//
// - UTestSaveSlotsPanel is a concrete USaveSlotsPanelWidget. Its three Blueprint events (OnSlotsRefreshed, OnConfirmationRequested,
//   OnStatusChanged) are BlueprintImplementableEvents: a C++ subclass cannot override them, but their generated body is
//   ProcessEvent(FindFunctionChecked(Name), Parms) and ProcessEvent is a public virtual of UObject, so the subclass intercepts it by function
//   name (same technique as InventoryUITestHelpers.h) and records what the Blueprint would have received. It also overrides the two load seams:
//   no level is ever reloaded, the call is recorded together with the state of the Settings UI at that very moment.
// - UTestSaveTabMenu is a concrete USettingsMenuWidget with a real RowsContainer and the same interception for OnTabChanged.
// - SaveUITest::FSaveUIWorld owns a save environment (temporary folder, real USaveSubsystem), a test world and the attachment between them.
// - SaveUITest::SpawnWaveSpawner / FindSoldiers / DestroySoldiers drive the REAL AEnemyWaveSpawner with test soldiers.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Components/VerticalBox.h"
#include "Core/Controller/Spooky_SporesPlayerController.h"
#include "Enemies/EnemyWaveSpawner.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Settings/SaveSlotsPanelWidget.h"
#include "Settings/SettingsMenuWidget.h"
#include "Tests/AutomationCommon.h"
#include "Tests/EnemyTestActors.h"
#include "Tests/EnemyTestHelpers.h"
#include "Tests/PlayerUITestHelpers.h"
#include "Tests/SaveTestParticipants.h"
#include "Tests/SettingsTestHelpers.h"
#include "UI/UIWidgetEntry.h"
#include "UObject/Class.h"
#include "UObject/UnrealType.h"
#include "UObject/UObjectGlobals.h"
#include "SaveUITestHelpers.generated.h"

namespace SaveUITest
{
	// Id of the settings menu in the controller's UIEntries (what the panel closes before a load).
	inline const FName SettingsUIId(TEXT("Settings"));

	// Reads one parameter of an intercepted event by its name (the layout of the generated parameter block is not assumed).
	template <typename T>
	T ReadEventParam(const UFunction* Function, void* Parms, const TCHAR* ParamName)
	{
		const FProperty* Property = Function->FindPropertyByName(FName(ParamName));
		return Property != nullptr ? *Property->ContainerPtrToValuePtr<T>(Parms) : T();
	}
}

// One recorded call of the load seam.
struct FSaveUILoadCall
{
	FString Slot;
	FName Level = NAME_None;

	// Was the Settings UI still open when the panel asked for the load? (it must already be closed)
	bool bSettingsOpenAtCall = false;
};

UCLASS(NotBlueprintable, NotBlueprintType, HideDropdown)
class UTestSaveSlotsPanel : public USaveSlotsPanelWidget
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	virtual void ProcessEvent(UFunction* Function, void* Parms) override
	{
		if (Function != nullptr && Parms != nullptr)
		{
			const FName EventName = Function->GetFName();
			if (EventName == FName(TEXT("OnSlotsRefreshed")))
			{
				++RefreshCount;
				return;
			}
			if (EventName == FName(TEXT("OnConfirmationRequested")))
			{
				Confirmations.Add(TPair<ESaveSlotAction, FName>(
					SaveUITest::ReadEventParam<ESaveSlotAction>(Function, Parms, TEXT("Action")),
					SaveUITest::ReadEventParam<FName>(Function, Parms, TEXT("SlotName"))));
				return;
			}
			if (EventName == FName(TEXT("OnStatusChanged")))
			{
				Statuses.Add(TPair<ESaveStatus, FName>(
					SaveUITest::ReadEventParam<ESaveStatus>(Function, Parms, TEXT("Status")),
					SaveUITest::ReadEventParam<FName>(Function, Parms, TEXT("SlotName"))));
				return;
			}
		}
		Super::ProcessEvent(Function, Parms);
	}

	// Never reloads a level: records the request and whether the Settings UI was already closed.
	virtual void ExecuteLoad(const FString& SlotFileName, FName LevelName) override
	{
		FSaveUILoadCall Call;
		Call.Slot = SlotFileName;
		Call.Level = LevelName;
		Call.bSettingsOpenAtCall = ProbeController.IsValid() && ProbeController->IsUIOpen(SaveUITest::SettingsUIId);
		LoadCalls.Add(Call);
	}

	virtual FName GetCurrentLevelNameForLoad() const override
	{
		return TestLevelName;
	}

	void ClearRecords()
	{
		RefreshCount = 0;
		Confirmations.Reset();
		Statuses.Reset();
		LoadCalls.Reset();
	}

	// Last status received (the panel always announces the outcome of an action last). False if none.
	bool GetLastStatus(ESaveStatus& OutStatus, FName& OutSlot) const
	{
		if (Statuses.IsEmpty())
		{
			return false;
		}
		OutStatus = Statuses.Last().Key;
		OutSlot = Statuses.Last().Value;
		return true;
	}

// -----------PROPERTIES-----------
public:
	// Plain (not UPROPERTY) on purpose: owned by the test, only compared.
	int32 RefreshCount = 0;
	TArray<TPair<ESaveSlotAction, FName>> Confirmations;
	TArray<TPair<ESaveStatus, FName>> Statuses;
	TArray<FSaveUILoadCall> LoadCalls;

	// The controller whose Settings UI state is sampled when the load is requested.
	TWeakObjectPtr<ASpooky_SporesPlayerController> ProbeController;

	FName TestLevelName = FName(TEXT("SaveUITestLevel"));
};

UCLASS(NotBlueprintable, NotBlueprintType, HideDropdown)
class UTestSaveTabMenu : public USettingsMenuWidget
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	// RowsContainer is a mandatory BindWidget: created at Initialize (not as a default subobject), same reasoning as UTestSettingsMenu.
	virtual bool Initialize() override
	{
		if (!HasAnyFlags(RF_ClassDefaultObject) && TestRows == nullptr)
		{
			TestRows = NewObject<UVerticalBox>(this, TEXT("TestRows"));
			bBindingsOk = SettingsTestReflection::SetObjectProperty(this, TEXT("RowsContainer"), TestRows);
		}
		return Super::Initialize();
	}

	virtual void ProcessEvent(UFunction* Function, void* Parms) override
	{
		if (Function != nullptr && Parms != nullptr && Function->GetFName() == FName(TEXT("OnTabChanged")))
		{
			TabChanges.Add(SaveUITest::ReadEventParam<ESettingsTab>(Function, Parms, TEXT("NewTab")));
			return;
		}
		Super::ProcessEvent(Function, Parms);
	}

// -----------PROPERTIES-----------
public:
	UPROPERTY()
	TObjectPtr<UVerticalBox> TestRows = nullptr;

	bool bBindingsOk = false;

	// Parameter of every OnTabChanged event, in order.
	TArray<ESettingsTab> TabChanges;
};

#if WITH_DEV_AUTOMATION_TESTS

namespace SaveUITest
{
	// A save environment (real USaveSubsystem on a temporary folder) attached to a test world. Start in BeforeEach, Stop in AfterEach.
	struct FSaveUIWorld
	{
		SaveTest::FSaveTestEnv Env;
		TUniquePtr<FTestWorldWrapper> Wrapper;
		UWorld* World = nullptr;

		bool Start(FAutomationTestBase& Test)
		{
			if (!Env.Setup())
			{
				Test.AddError(TEXT("Harness problem: the save environment could not be created."));
				return false;
			}
			Wrapper = MakeUnique<FTestWorldWrapper>();
			if (!Wrapper->CreateTestWorld(EWorldType::Game) || !Wrapper->BeginPlayInTestWorld())
			{
				TArray<FString> Messages;
				Wrapper->AppendErrorMessages(Messages);
				for (const FString& Message : Messages)
				{
					Test.AddError(FString::Printf(TEXT("FTestWorldWrapper: %s"), *Message));
				}
				Wrapper.Reset();
				return false;
			}
			World = Wrapper->GetTestWorld();
			Env.Attach(World);
			return true;
		}

		// Detaches the GameInstance before the wrapper destroys the world (it would shut it down), then deletes the temporary folder.
		void Stop()
		{
			if (Wrapper.IsValid())
			{
				Env.Detach(World);
				World = nullptr;
				Wrapper.Reset();
				CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
			}
			Env.Teardown();
		}

		void Tick(int32 Steps, float StepSeconds = 0.05f) const
		{
			for (int32 Index = 0; Index < Steps; ++Index)
			{
				Wrapper->TickTestWorld(StepSeconds);
			}
		}
	};

	// A controller whose only UI is the Settings entry (a pausing one, like the real menu). The pause itself is recorded, not applied.
	inline ATestUIPlayerController* SpawnSettingsController(UWorld* World)
	{
		ATestUIPlayerController* Controller = World->SpawnActorDeferred<ATestUIPlayerController>(
			ATestUIPlayerController::StaticClass(), FTransform::Identity, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (Controller == nullptr)
		{
			return nullptr;
		}
		FUIWidgetEntry Entry;
		Entry.Id = SettingsUIId;
		Entry.WidgetClass = UTestPlayerUIWidget::StaticClass();
		Entry.bPausesGame = true;
		Controller->SetEntries({ Entry });
		Controller->FinishSpawning(FTransform::Identity);
		return Controller;
	}

	inline FEnemyWaveEntry MakeWaveEntry(int32 SoldierCount)
	{
		FEnemyWaveEntry Entry;
		Entry.EnemyClass = ATestEnemySoldier::StaticClass();
		Entry.Count = SoldierCount;
		return Entry;
	}

	// A real AEnemyWaveSpawner (so it registers itself in the world's UWaveSpawnerSubsystem at BeginPlay) with the given waves. Not started.
	// Null if the harness could not write the properties by reflection.
	inline AEnemyWaveSpawner* SpawnWaveSpawner(UWorld* World, const TArray<FEnemyWaveEntry>& Waves, double IntervalSeconds)
	{
		AEnemyPathSpline* Spline = EnemyTest::SpawnSpline(World, FVector(1000.0, 2000.0, 300.0), FVector(0.0, 1.0, 0.0), 100000.0);
		if (Spline == nullptr)
		{
			return nullptr;
		}
		AEnemyWaveSpawner* Spawner = World->SpawnActorDeferred<AEnemyWaveSpawner>(
			AEnemyWaveSpawner::StaticClass(), FTransform::Identity, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (Spawner == nullptr)
		{
			return nullptr;
		}
		const bool bWritten = EnemyTest::WriteWaves(Spawner, Waves)
			&& EnemyTest::WriteNumber(Spawner, TEXT("WaveInterval"), IntervalSeconds)
			&& EnemyTest::WriteNumber(Spawner, TEXT("SpawnStagger"), 1.0)
			&& EnemyTest::WriteObject(Spawner, TEXT("PathSplineActor"), Spline);
		Spawner->FinishSpawning(FTransform::Identity);
		return bWritten ? Spawner : nullptr;
	}

	inline TArray<AEnemySoldier*> FindSoldiers(UWorld* World)
	{
		TArray<AEnemySoldier*> Result;
		for (TActorIterator<AEnemySoldier> It(World); It; ++It)
		{
			Result.Add(*It);
		}
		return Result;
	}

	// A plain Destroy counts as a dead soldier for the spawner (collected first: never destroy while iterating).
	inline int32 DestroySoldiers(UWorld* World)
	{
		const TArray<AEnemySoldier*> Soldiers = FindSoldiers(World);
		for (AEnemySoldier* Soldier : Soldiers)
		{
			Soldier->Destroy();
		}
		return Soldiers.Num();
	}
}

#endif // WITH_DEV_AUTOMATION_TESTS
