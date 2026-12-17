// Shared helpers of the Heart and defeat Automation Specs (docs/specs/heart-defeat.md, removed at merge): HeartSpec and HeartDefeatUISpec.
// Written from the spec and the public headers only (signatures), never from the implementation.
//
// - AHeartTestController: a local test controller (ATestUIPlayerController) whose protected seam TryDeleteAutoSlot counts its calls, records
//   whether the defeat screen was already open at that moment, can be forced to fail, and otherwise runs the REAL deletion (on the temporary
//   save folder of SaveSpec::FFixture, never on the developer's Saved/SaveGames).
// - UHeartTestDefeatScreen: a concrete UDefeatScreenWidget whose protected seam OpenLevelByName records instead of travelling.
// - UHeartTestListener: counts the OnDeath of a health component (a dynamic delegate can only call a UFUNCTION of a UObject).
// UHT does not accept a UCLASS inside #if WITH_DEV_AUTOMATION_TESTS: these classes are compiled in every configuration, NotPlaceable /
// NotBlueprintable, never used by the game (same approach as PlayerUITestHelpers.h).

#pragma once

#include "CoreMinimal.h"
#include "Spooky_Spores.h"
#include <atomic>
#include "Misc/AutomationTest.h"
#include "Misc/OutputDevice.h"
#include "Misc/OutputDeviceRedirector.h"
#include "Engine/World.h"
#include "GameFramework/DamageType.h"
#include "Kismet/GameplayStatics.h"
#include "Tests/PlayerUITestHelpers.h"
#include "Tests/EnemyTestHelpers.h"
#include "Enemies/Destructible.h"
#include "Health/HealthComponent.h"
#include "Heart/Heart.h"
#include "Heart/HeartSubsystem.h"
#include "UI/DefeatScreenWidget.h"
#include "HeartTestHelpers.generated.h"

UCLASS(NotBlueprintable, NotBlueprintType, HideDropdown)
class UHeartTestListener : public UObject
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	UFUNCTION()
	void HandleDeath()
	{
		++DeathCount;
	}

// -----------PROPERTIES-----------
public:
	int32 DeathCount = 0;
};

UCLASS(NotBlueprintable, NotPlaceable, Transient)
class AHeartTestController : public ATestUIPlayerController
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
protected:
	virtual bool TryDeleteAutoSlot() override
	{
		++DeleteCalls;
		// Order proof: the spec says the Auto slot is deleted BEFORE the defeat screen is opened.
		DefeatOpenAtDeleteCall.Add(IsUIOpen(DefeatScreenId));
		if (bForceDeleteFailure)
		{
			return false;
		}
		return Super::TryDeleteAutoSlot();
	}

// -----------PROPERTIES-----------
public:
	int32 DeleteCalls = 0;
	TArray<bool> DefeatOpenAtDeleteCall;
	bool bForceDeleteFailure = false;
};

UCLASS(NotBlueprintable, NotBlueprintType, HideDropdown)
class UHeartTestDefeatScreen : public UDefeatScreenWidget
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	void SetMainMenuLevel(FName LevelName)
	{
		MainMenuLevelName = LevelName;
	}

protected:
	virtual void OpenLevelByName(FName LevelName) override
	{
		Travels.Add(LevelName);
	}

// -----------PROPERTIES-----------
public:
	// Every level name received by the travel seam, in order.
	TArray<FName> Travels;
};

#if WITH_DEV_AUTOMATION_TESTS

namespace HeartTest
{
	// Deferred spawn so that MaxHealth (private tunable of the health component, spec: 100 by default) can be written by reflection before
	// BeginPlay, which sets the current health from it. MaxHealth <= 0 keeps the default. Null if the harness could not write it.
	inline AHeart* SpawnHeart(UWorld* World, const FVector& Location = FVector::ZeroVector, double MaxHealth = 0.0)
	{
		AHeart* Heart = World->SpawnActorDeferred<AHeart>(AHeart::StaticClass(), FTransform(Location), nullptr, nullptr,
			ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (Heart == nullptr)
		{
			return nullptr;
		}
		bool bOk = true;
		if (MaxHealth > 0.0)
		{
			UHealthComponent* Health = Heart->FindComponentByClass<UHealthComponent>();
			bOk = Health != nullptr && EnemyTest::WriteNumber(Health, TEXT("MaxHealth"), MaxHealth);
		}
		Heart->FinishSpawning(FTransform(Location));
		return bOk ? Heart : nullptr;
	}

	// Regular damage path (OnTakeAnyDamage -> health -> OnDeath), like an enemy would do.
	inline void Damage(AActor* Actor, float Amount)
	{
		UGameplayStatics::ApplyDamage(Actor, Amount, nullptr, nullptr, UDamageType::StaticClass());
	}

	inline float Ratio(const AHeart* Heart)
	{
		const UHealthComponent* Health = IDestructible::Execute_GetHealthComponent(Heart);
		return Health != nullptr ? Health->GetHealthPercent() : -1.0f;
	}

	inline bool IsDead(const AHeart* Heart)
	{
		const UHealthComponent* Health = IDestructible::Execute_GetHealthComponent(Heart);
		return Health != nullptr && Health->IsDead();
	}

	// Counts the broadcasts of OnHeartDestroyed (removed in the destructor: the subsystem could outlive the counter).
	struct FDefeatCounter
	{
		UHeartSubsystem* Subsystem = nullptr;
		FDelegateHandle Handle;
		int32 Count = 0;

		explicit FDefeatCounter(UHeartSubsystem* InSubsystem) : Subsystem(InSubsystem)
		{
			if (Subsystem != nullptr)
			{
				Handle = Subsystem->OnHeartDestroyed.AddLambda([this]() { ++Count; });
			}
		}

		~FDefeatCounter()
		{
			if (Subsystem != nullptr)
			{
				Subsystem->OnHeartDestroyed.Remove(Handle);
			}
		}

		FDefeatCounter(const FDefeatCounter&) = delete;
		FDefeatCounter& operator=(const FDefeatCounter&) = delete;
	};

	// Counts, thread-safely, the Warning (or worse) lines of the LogSpooky_Spores category written while it lives and whose text contains
	// Fragment (empty = any). Foreign categories (asset registry, engine) never count. The spec requires a Warning, never an Error, for every
	// refusal of the Heart / defeat code; an Error would fail the test by itself (unexpected Error).
	class FWarningCapture : public FOutputDevice
	{
	public:
		explicit FWarningCapture(const TCHAR* InFragment = TEXT("")) : Fragment(InFragment) { GLog->AddOutputDevice(this); }
		virtual ~FWarningCapture() override { GLog->RemoveOutputDevice(this); }

		virtual void Serialize(const TCHAR* Message, ELogVerbosity::Type Verbosity, const FName& Category) override
		{
			if (Category == LogSpooky_Spores.GetCategoryName()
				&& (Verbosity & ELogVerbosity::VerbosityMask) <= ELogVerbosity::Warning
				&& (Fragment.IsEmpty() || FCString::Stristr(Message, *Fragment) != nullptr))
			{
				Count.fetch_add(1);
			}
		}

		int32 Num() const
		{
			GLog->FlushThreadedLogs();
			return Count.load();
		}

	private:
		FString Fragment;
		std::atomic<int32> Count{ 0 };
	};
}

#endif // WITH_DEV_AUTOMATION_TESTS
