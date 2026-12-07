// Shared helpers of the 5b-2 save Automation Specs (docs/specs/save-5b2.md, removed at merge): SavePlayerSpec, SaveServantsSpec, SaveWavesSpec,
// SaveFieldsCauldronSpec, SaveWorldObjectsSpec and SaveHeaderAutoSpec.
// Written from the spec and the public headers only (signatures), never from the implementation.
//
// - SaveSpec::FFixture: a save environment (real USaveSubsystem on a temporary folder, SaveTest::FSaveTestEnv) + a test world that can be
//   restarted inside one test (two worlds = a level reload: the GameInstance, so the save subsystem, outlives the world). The REAL Auto.json of the
//   developer is guarded (SaveIsolation::FRealSlotGuard): the wave autosave of a real spawner must never reach it.
//   The world creates its GameInstance after InitWorld: a world subsystem cannot register itself in Initialize in this harness, so the tests that
//   need one register it by hand (RegisterParticipant). Registration in Initialize is covered by the PIE test of Timeo.
// - JSON helpers to forge a file: a saved file is deep copied, edited, written back and loaded, so that every invalid variant differs from the
//   valid file by ONE thing.
// - Reflection helpers for the private tunables (Drops, Recipes) and a real wave spawner builder.

#pragma once

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/SaveTestParticipants.h"
#include "Tests/SaveIsolationHelpers.h"
#include "Tests/SaveUITestHelpers.h"
#include "Tests/EnemyTestHelpers.h"
#include "Tests/AutomationCommon.h"
#include "Enemies/EnemyPathSpline.h"
#include "Enemies/EnemyWaveSpawner.h"
#include "Resources/Cauldron.h"
#include "Resources/ResourceTypes.h"
#include "Save/SaveSubsystem.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Engine/World.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Templates/Function.h"
#include "UObject/UnrealType.h"
#include "UObject/UObjectGlobals.h"

namespace SaveSpec
{
	inline constexpr double TickStep = 0.05;

	inline TSharedPtr<FJsonObject> ParseJson(const FString& Text)
	{
		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
		{
			return nullptr;
		}
		return Root;
	}

	// A fully independent copy (SaveTest::ShallowCopy shares the sub-objects).
	inline TSharedPtr<FJsonObject> DeepCopy(const TSharedPtr<FJsonObject>& Root)
	{
		return Root.IsValid() ? ParseJson(SaveTest::SerializeJson(Root)) : nullptr;
	}

	// Overwrites one component (0 X, 1 Y, 2 Z) of a vector stored under Key of Object. The JSON shape of a vector is not in the spec: a list of
	// numbers and an object with X / Y / Z fields are both handled. False if Key holds neither.
	inline bool SetVectorComponent(const TSharedPtr<FJsonObject>& Object, const TCHAR* Key, int32 Axis, double Number)
	{
		const TArray<TSharedPtr<FJsonValue>>* List = nullptr;
		if (Object->TryGetArrayField(Key, List) && List->IsValidIndex(Axis))
		{
			TArray<TSharedPtr<FJsonValue>> Copy = *List;
			Copy[Axis] = SaveTest::JsonNumber(Number);
			Object->SetArrayField(Key, Copy);
			return true;
		}
		const TSharedPtr<FJsonObject>* Inner = nullptr;
		const TCHAR* Names[3] = { TEXT("X"), TEXT("Y"), TEXT("Z") };
		if (Axis >= 0 && Axis < 3 && Object->TryGetObjectField(Key, Inner) && (*Inner)->HasField(Names[Axis]))
		{
			const TSharedPtr<FJsonObject> Copy = SaveTest::ShallowCopy(*Inner);
			Copy->SetNumberField(Names[Axis], Number);
			Object->SetObjectField(Key, Copy);
			return true;
		}
		return false;
	}

	inline double Num(const TSharedPtr<FJsonObject>& Object, const TCHAR* Key, double Fallback = -12345.0)
	{
		double Value = Fallback;
		if (Object.IsValid())
		{
			Object->TryGetNumberField(Key, Value);
		}
		return Value;
	}

	inline FString Str(const TSharedPtr<FJsonObject>& Object, const TCHAR* Key)
	{
		FString Value;
		if (Object.IsValid())
		{
			Object->TryGetStringField(Key, Value);
		}
		return Value;
	}

	// Entries of the "Dynamic" list of a file (empty if the list is absent).
	inline TArray<TSharedPtr<FJsonObject>> DynamicEntries(const TSharedPtr<FJsonObject>& Root)
	{
		TArray<TSharedPtr<FJsonObject>> Result;
		const TArray<TSharedPtr<FJsonValue>>* List = nullptr;
		if (Root.IsValid() && Root->TryGetArrayField(TEXT("Dynamic"), List))
		{
			for (const TSharedPtr<FJsonValue>& Value : *List)
			{
				if (Value.IsValid() && Value->AsObject().IsValid())
				{
					Result.Add(Value->AsObject());
				}
			}
		}
		return Result;
	}

	// Names of the keyed sections of a file.
	inline TArray<FString> SectionKeys(const TSharedPtr<FJsonObject>& Root)
	{
		TArray<FString> Keys;
		const TSharedPtr<FJsonObject>* Sections = nullptr;
		if (Root.IsValid() && Root->TryGetObjectField(TEXT("Sections"), Sections))
		{
			for (const auto& Pair : (*Sections)->Values)
			{
				Keys.Add(FString(*Pair.Key));
			}
		}
		return Keys;
	}

	// Entries (objects) of a list stored in a section Data object.
	inline TArray<TSharedPtr<FJsonObject>> DataList(const TSharedPtr<FJsonObject>& Data, const TCHAR* Key)
	{
		TArray<TSharedPtr<FJsonObject>> Result;
		const TArray<TSharedPtr<FJsonValue>>* List = nullptr;
		if (Data.IsValid() && Data->TryGetArrayField(Key, List))
		{
			for (const TSharedPtr<FJsonValue>& Value : *List)
			{
				if (Value.IsValid() && Value->AsObject().IsValid())
				{
					Result.Add(Value->AsObject());
				}
			}
		}
		return Result;
	}

	inline void ExpectNear(FAutomationTestBase& Test, const FString& What, double Actual, double Expected, double Tolerance)
	{
		Test.TestTrue(FString::Printf(TEXT("%s (got %f, expected %f, tolerance %f)"), *What, Actual, Expected, Tolerance), FMath::Abs(Actual - Expected) <= Tolerance);
	}

	// Worst-case latency, in ticks, between the due time of a timer armed by a load (ReadSave called between two Fx.Tick) and its firing.
	// Mechanism in this harness (Engine/Private):
	//  (1) FTestWorldWrapper::TickTestWorld (Tests/AutomationCommon.cpp:220-236) increments GFrameCounter AFTER TestWorld->Tick, and
	//      FTimerManager::Tick sets LastTickedFrame = GFrameCounter at its end (TimerManager.cpp:1374): between two ticks HasBeenTickedThisFrame() is false.
	//  (2) SetTimer called between two ticks therefore takes the "pending" branch (TimerManager.cpp:719-725: ExpireTime = FirstDelay, PendingTimerSet);
	//      the timer is activated at the end of the NEXT tick by ExpireTime += InternalTime (l.1384), and InternalTime already includes that tick's
	//      delta: one tick is lost.
	//  (3) The firing test is strict, InternalTime > ExpireTime (l.1212): up to one more tick when the due time falls on a tick boundary.
	// This is a property of the harness, not of the production code (the delegate is broadcast as soon as the timer expires).
	inline constexpr int32 TimerArmLatencyTicks = 2;

	// A timer armed with ArmedRemaining seconds right before the measure started must fire after Elapsed seconds in
	// [ArmedRemaining - 0.01, ArmedRemaining + TimerArmLatencyTicks * TickStep + 0.01]. The LOW bound is the point: an earlier start than the
	// remaining time (or a re-arm with a shorter duration) must fail.
	inline void ExpectTimerFired(FAutomationTestBase& Test, const FString& What, double Elapsed, double ArmedRemaining)
	{
		constexpr double Margin = 0.01;
		const double Low = ArmedRemaining - Margin;
		const double High = ArmedRemaining + TimerArmLatencyTicks * TickStep + Margin;
		Test.TestTrue(FString::Printf(TEXT("%s (elapsed %f, expected window [%f, %f])"), *What, Elapsed, Low, High), Elapsed >= Low && Elapsed <= High);
	}

	// The private "Drops" table of a harvestable node (test setup only).
	inline bool SetDropEntries(UObject* Object, const TArray<FResourceDropEntry>& Entries)
	{
		const FArrayProperty* Property = Object != nullptr ? FindFProperty<FArrayProperty>(Object->GetClass(), TEXT("Drops")) : nullptr;
		if (Property == nullptr)
		{
			return false;
		}
		*Property->ContainerPtrToValuePtr<TArray<FResourceDropEntry>>(Object) = Entries;
		return true;
	}

	// The private "Recipes" table of a cauldron (test setup only).
	inline bool SetRecipes(ACauldron* Cauldron, const TArray<FCauldronRecipe>& Recipes)
	{
		const FArrayProperty* Property = Cauldron != nullptr ? FindFProperty<FArrayProperty>(ACauldron::StaticClass(), TEXT("Recipes")) : nullptr;
		if (Property == nullptr)
		{
			return false;
		}
		*Property->ContainerPtrToValuePtr<TArray<FCauldronRecipe>>(Cauldron) = Recipes;
		return true;
	}

	// A real AEnemyWaveSpawner (registers itself in the world registry and in the save subsystem at BeginPlay) with WaveCount waves of one
	// soldier. Not started unless bAutoStart. Null if the harness could not write the tunables by reflection.
	inline AEnemyWaveSpawner* SpawnSpawner(UWorld* World, int32 WaveCount, double Interval, bool bAutoStart = false, double FirstDelay = 180.0)
	{
		TArray<FEnemyWaveEntry> Waves;
		for (int32 Index = 0; Index < WaveCount; ++Index)
		{
			Waves.Add(SaveUITest::MakeWaveEntry(1));
		}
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
		// Deferred spawn: the tunables are written before BeginPlay, where the auto-start timer is armed.
		const bool bWritten = EnemyTest::WriteWaves(Spawner, Waves)
			&& EnemyTest::WriteNumber(Spawner, TEXT("WaveInterval"), Interval)
			&& EnemyTest::WriteNumber(Spawner, TEXT("SpawnStagger"), 1.0)
			&& EnemyTest::WriteBool(Spawner, TEXT("bAutoStart"), bAutoStart)
			&& EnemyTest::WriteNumber(Spawner, TEXT("FirstWaveDelay"), FirstDelay)
			&& EnemyTest::WriteObject(Spawner, TEXT("PathSplineActor"), Spline);
		Spawner->FinishSpawning(FTransform::Identity);
		return bWritten ? Spawner : nullptr;
	}

	// Env + a restartable test world. BeforeEach: Begin. AfterEach: End.
	struct FFixture
	{
		SaveTest::FSaveTestEnv Env;
		SaveIsolation::FRealSlotGuard RealAutoGuard;
		TUniquePtr<FTestWorldWrapper> Wrapper;
		UWorld* World = nullptr;
		bool bEnvReady = false;

		void Begin()
		{
			RealAutoGuard.Capture(TEXT("Auto"));
			bEnvReady = Env.Setup();
			Wrapper.Reset();
			World = nullptr;
		}

		bool StartWorld(FAutomationTestBase& Test)
		{
			if (!bEnvReady)
			{
				Test.AddError(TEXT("Harness problem (save environment unavailable): the assertions of this test did not run."));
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
				World = nullptr;
				return false;
			}
			World = Wrapper->GetTestWorld();
			Env.Attach(World);
			return true;
		}

		// Destroys the world (a level reload): the GameInstance and its save subsystem stay.
		void EndWorld()
		{
			if (!Wrapper.IsValid())
			{
				return;
			}
			Env.Detach(World);
			World = nullptr;
			Wrapper.Reset();
			CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		}

		void End(FAutomationTestBase& Test)
		{
			EndWorld();
			Env.Teardown();
			bEnvReady = false;
			RealAutoGuard.Verify(Test);
		}

		void Tick(double Seconds) const
		{
			const int32 Steps = FMath::Max(1, FMath::CeilToInt32(Seconds / TickStep - 0.001));
			for (int32 Index = 0; Index < Steps; ++Index)
			{
				Wrapper->TickTestWorld(static_cast<float>(TickStep));
			}
		}

		// Registers a world subsystem as a save participant (what its Initialize does in the real game).
		bool RegisterByHand(ISaveParticipant* Participant) const
		{
			return Env.Save != nullptr && Env.Save->RegisterParticipant(Participant);
		}

		// Writes Pristine (deep copied, then changed by Edit) into the slot file and loads it. The slot file must already exist (SaveGame it first).
		bool LoadForged(FAutomationTestBase& Test, const FString& Slot, const TSharedPtr<FJsonObject>& Pristine,
			TFunctionRef<void(const TSharedPtr<FJsonObject>& Root)> Edit, FSaveLoadReport& OutReport) const
		{
			const TSharedPtr<FJsonObject> Copy = DeepCopy(Pristine);
			if (!Copy.IsValid())
			{
				Test.AddError(TEXT("Harness problem: the pristine file could not be copied."));
				return false;
			}
			Edit(Copy);
			if (!Env.WriteJson(Slot, Copy))
			{
				Test.AddError(TEXT("Harness problem: the forged file could not be written."));
				return false;
			}
			return Env.Save->LoadGameWithReport(Slot, OutReport);
		}
	};
}

#endif // WITH_DEV_AUTOMATION_TESTS
