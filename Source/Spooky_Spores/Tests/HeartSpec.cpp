// Automation Spec for the Heart (AHeart) and its world registry (UHeartSubsystem): damage and defeat announcement, second Heart ignored,
// IDestructible targeting by a soldier, placed save participant. Source of truth: docs/specs/heart-defeat.md (removed at merge), acceptance
// criteria 1 to 5 and the edge cases. Written from the spec and the public headers only: no .cpp of Source/ was read.
//
// World: SaveSpec::FFixture (real USaveSubsystem on a temporary folder, the developer's real Auto.json guarded). Hearts are real actors that
// register themselves at BeginPlay. Targeting uses a soldier on the test seam of EnemyTargetingWorldSpec (ATestSeamEnemySoldier: it never moves
// in Engage, its choice is read with GetCurrentTarget()). Health goes down through the real damage path (UGameplayStatics::ApplyDamage).
// Every test lists its mutation: the change of behaviour that must turn it red.
//
// Not covered here (reason):
// - IsAliveDestructible itself is private to the enemy controller: "the dead Heart is no longer a valid target" is observed through the choice
//   of the soldier (target dropped, never re-chosen), not by calling it.
// - Section absent = full health Heart: a live actor keeps its current health when the file has no section (ReadSave is not called); the
//   "fresh level" meaning of the sentence is the constructor default, covered by the ratio 1 precondition of the first tests.
// - Real mesh and BP_Heart (cube pivot, preset, nav): Blueprint configuration, human test.

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/HeartTestHelpers.h"
#include "Tests/SaveSpecHelpers.h"
#include "Tests/EnemyTestActors.h"
#include "Base/BaseZone.h"
#include "Components/BoxComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Enemies/EnemyAIController.h"
#include "Enemies/EnemySoldier.h"
#include "Save/SaveSection.h"
#include "Save/SaveSubsystem.h"

namespace HeartSpecPrivate
{
	const FString HeartSlot(TEXT("Manual1"));
	constexpr float HeartRatioTolerance = 0.001f;

	bool IsHiddenAndInert(const AHeart* Heart)
	{
		const UPrimitiveComponent* Mesh = Cast<UPrimitiveComponent>(Heart->GetRootComponent());
		if (Mesh == nullptr)
		{
			return false;
		}
		const bool bHidden = Heart->IsHidden() || !Mesh->IsVisible();
		const bool bNoCollision = !Heart->GetActorEnableCollision() || Mesh->GetCollisionEnabled() == ECollisionEnabled::NoCollision;
		return bHidden && bNoCollision;
	}

	bool IsVisibleAndSolid(const AHeart* Heart)
	{
		const UPrimitiveComponent* Mesh = Cast<UPrimitiveComponent>(Heart->GetRootComponent());
		if (Mesh == nullptr)
		{
			return false;
		}
		return !Heart->IsHidden() && Mesh->IsVisible() && Heart->GetActorEnableCollision()
			&& Mesh->GetCollisionEnabled() != ECollisionEnabled::NoCollision;
	}
}

BEGIN_DEFINE_SPEC(FHeartSpec, "SpookySpores.Heart",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

	static constexpr float TickStep = 0.05f;
	static constexpr double MaxApproachTime = 60.0;

	SaveSpec::FFixture Fx;

	bool Open();
	UHeartSubsystem* Registry() const;
	// Standard zone of the targeting specs (X in [2000, 6000], Y in [-1000, 1000]).
	ABaseZone* SpawnLayoutZone();
	ATestDestructible* SpawnTarget(const FVector& Location);
	ATestEnemySoldier* SpawnSeamSoldier(const FVector& Location);
	bool TickUntil(TFunctionRef<bool()> Condition, double MaxSeconds);

END_DEFINE_SPEC(FHeartSpec)

bool FHeartSpec::Open()
{
	return Fx.StartWorld(*this) && TestNotNull(TEXT("harness: heart subsystem exists in the world"), Registry());
}

UHeartSubsystem* FHeartSpec::Registry() const
{
	return Fx.World != nullptr ? Fx.World->GetSubsystem<UHeartSubsystem>() : nullptr;
}

ABaseZone* FHeartSpec::SpawnLayoutZone()
{
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ABaseZone* Zone = Fx.World->SpawnActor<ABaseZone>(ABaseZone::StaticClass(), FTransform(FVector(4000.0, 0.0, 0.0)), Params);
	if (Zone != nullptr)
	{
		Zone->GetZoneBox()->SetWorldScale3D(FVector(4.0, 2.0, 1.0));
	}
	return Zone;
}

ATestDestructible* FHeartSpec::SpawnTarget(const FVector& Location)
{
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	return Fx.World->SpawnActor<ATestDestructible>(ATestDestructible::StaticClass(), FTransform(Location), Params);
}

ATestEnemySoldier* FHeartSpec::SpawnSeamSoldier(const FVector& Location)
{
	AEnemyPathSpline* Spline = EnemyTest::SpawnSpline(Fx.World, Location, FVector(1.0, 0.0, 0.0), 60.0);
	if (!TestNotNull(TEXT("harness: spline spawned"), Spline)) { return nullptr; }
	ATestEnemySoldier* Soldier = Fx.World->SpawnActorDeferred<ATestEnemySoldier>(ATestSeamEnemySoldier::StaticClass(), FTransform(Location),
		nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!TestNotNull(TEXT("harness: soldier spawned"), Soldier)) { return nullptr; }
	Soldier->SetPathSplineActor(Spline);
	Soldier->FinishSpawning(FTransform(Location));
	return Soldier;
}

bool FHeartSpec::TickUntil(TFunctionRef<bool()> Condition, double MaxSeconds)
{
	const int32 MaxSteps = FMath::Max(1, FMath::CeilToInt32(MaxSeconds / TickStep));
	for (int32 Index = 0; Index < MaxSteps; ++Index)
	{
		if (Condition()) { return true; }
		Fx.Wrapper->TickTestWorld(TickStep);
	}
	return Condition();
}

void FHeartSpec::Define()
{
	using namespace HeartSpecPrivate;

	BeforeEach([this]()
	{
		Fx.Begin();
	});

	AfterEach([this]()
	{
		Fx.End(*this);
	});

	Describe("Damage and defeat (criterion 1)", [this]()
	{
		It("a non lethal hit lowers the ratio and announces nothing", [this]()
		{
			// Mutation: NotifyHeartDestroyed is called on any damage (OnHealthChanged instead of OnDeath), or HandleDeath hides the mesh early
			// -> count 1 / IsDefeated true / mesh hidden, red. Health not wired to the damage path -> the ratio stays 1, red.
			if (!Open()) { return; }
			AHeart* Heart = HeartTest::SpawnHeart(Fx.World);
			if (!TestNotNull(TEXT("harness: heart spawned"), Heart)) { return; }
			HeartTest::FDefeatCounter Defeats(Registry());
			TestEqual(TEXT("precondition: full health"), HeartTest::Ratio(Heart), 1.0f);
			TestTrue(TEXT("precondition: the Heart is visible and solid"), IsVisibleAndSolid(Heart));
			TestFalse(TEXT("precondition: not defeated"), Registry()->IsDefeated());

			HeartTest::Damage(Heart, 30.0f);
			TestEqual(TEXT("30 of 100 health lost: ratio 0.7"), HeartTest::Ratio(Heart), 0.7f, HeartRatioTolerance);
			TestEqual(TEXT("no defeat announced"), Defeats.Count, 0);
			TestFalse(TEXT("IsDefeated stays false"), Registry()->IsDefeated());
			TestFalse(TEXT("the health component is not dead"), HeartTest::IsDead(Heart));
			TestTrue(TEXT("a wounded Heart stays visible and solid"), IsVisibleAndSolid(Heart));
		});

		It("a lethal hit announces exactly once and hides the Heart with no collision and later hits announce nothing", [this]()
		{
			// Mutation: HandleDeath never calls NotifyHeartDestroyed (count 0), the verrou bDefeated is removed (the direct second notification
			// gives 2), the mesh is not hidden or the collision not cut (IsHiddenAndInert false), HandleDeath calls Destroy (Heart pointer
			// becomes invalid: caught by the weak pointer check).
			if (!Open()) { return; }
			AHeart* Heart = HeartTest::SpawnHeart(Fx.World);
			if (!TestNotNull(TEXT("harness: heart spawned"), Heart)) { return; }
			const TWeakObjectPtr<AHeart> WeakHeart(Heart);
			HeartTest::FDefeatCounter Defeats(Registry());

			HeartTest::Damage(Heart, 30.0f);
			HeartTest::Damage(Heart, 1000.0f);
			TestEqual(TEXT("exactly one announcement"), Defeats.Count, 1);
			TestTrue(TEXT("IsDefeated"), Registry()->IsDefeated());
			TestTrue(TEXT("the Heart is not destroyed (the level reloads, nothing is Destroy-ed)"), WeakHeart.IsValid());
			if (!WeakHeart.IsValid()) { return; }
			TestTrue(TEXT("the health component is dead"), HeartTest::IsDead(Heart));
			TestTrue(TEXT("hidden and without collision"), IsHiddenAndInert(Heart));

			HeartTest::Damage(Heart, 50.0f);
			TestEqual(TEXT("a hit on the dead Heart announces nothing more"), Defeats.Count, 1);
			Registry()->NotifyHeartDestroyed(Heart);
			TestEqual(TEXT("the defeat lock holds against a direct second notification"), Defeats.Count, 1);
			TestTrue(TEXT("still defeated"), Registry()->IsDefeated());
		});

		It("a new world starts not defeated and can announce again", [this]()
		{
			// Mutation: the defeat flag is kept outside the world (static or on the game instance): after the reload IsDefeated is true and the
			// second defeat is silent, red.
			if (!Open()) { return; }
			AHeart* Heart = HeartTest::SpawnHeart(Fx.World);
			if (!TestNotNull(TEXT("harness: heart spawned"), Heart)) { return; }
			HeartTest::Damage(Heart, 1000.0f);
			TestTrue(TEXT("precondition: defeated in the first world"), Registry()->IsDefeated());

			Fx.EndWorld();
			if (!Open()) { return; }
			TestFalse(TEXT("the new world is not defeated"), Registry()->IsDefeated());
			TestNull(TEXT("and has no Heart yet"), Registry()->GetHeart());
			AHeart* Second = HeartTest::SpawnHeart(Fx.World);
			if (!TestNotNull(TEXT("harness: second heart spawned"), Second)) { return; }
			HeartTest::FDefeatCounter Defeats(Registry());
			HeartTest::Damage(Second, 1000.0f);
			TestEqual(TEXT("the second world announces its own defeat"), Defeats.Count, 1);
		});
	});

	Describe("Second Heart (criterion 2)", [this]()
	{
		It("a second registered Heart is ignored with a warning and only the first one announces its death", [this]()
		{
			// Mutation: the registry keeps the last Heart (GetHeart returns Second, killing First announces nothing), or accepts both (killing
			// Second announces), or the refusal is silent (no Warning line) or an Error (fails the test by itself).
			if (!Open()) { return; }
			AHeart* First = HeartTest::SpawnHeart(Fx.World);
			if (!TestNotNull(TEXT("harness: first heart"), First)) { return; }
			AHeart* Second = nullptr;
			int32 Warnings = 0;
			{
				HeartTest::FWarningCapture Capture(TEXT("Several Hearts"));
				Second = HeartTest::SpawnHeart(Fx.World, FVector(0.0, 500.0, 0.0));
				Warnings = Capture.Num();
			}
			if (!TestNotNull(TEXT("harness: second heart"), Second)) { return; }
			TestTrue(TEXT("registering the second Heart logged a Warning"), Warnings >= 1);
			TestTrue(TEXT("the first Heart is the registered one"), Registry()->GetHeart() == First);

			HeartTest::FDefeatCounter Defeats(Registry());
			HeartTest::Damage(Second, 1000.0f);
			TestEqual(TEXT("the ignored Heart's death announces nothing"), Defeats.Count, 0);
			TestFalse(TEXT("and the world is not defeated"), Registry()->IsDefeated());
			HeartTest::Damage(First, 1000.0f);
			TestEqual(TEXT("the registered Heart's death announces once"), Defeats.Count, 1);
			TestTrue(TEXT("defeated"), Registry()->IsDefeated());
		});
	});

	Describe("Targeting (criterion 3)", [this]()
	{
		It("the Heart is a destructible chosen by a soldier as the only living target and once dead it is dropped for good", [this]()
		{
			// Mutation: AHeart does not implement IDestructible or returns a null health component (Implements / non null checks red, the
			// soldier never targets it), the death does not mark the health dead (the soldier keeps the corpse as target: the last two
			// assertions red), the soldier no longer logs the no-target Error once the Heart is dead (the declared expected Error is then missing, red).
			if (!Open()) { return; }
			ABaseZone* Zone = SpawnLayoutZone();
			if (!TestNotNull(TEXT("harness: zone"), Zone)) { return; }
			int32 WarningsAtSpawn = 0;
			AHeart* Heart = nullptr;
			{
				HeartTest::FWarningCapture Capture(TEXT("outside the base zone"));
				Heart = HeartTest::SpawnHeart(Fx.World, FVector(2500.0, 0.0, 0.0));
				WarningsAtSpawn = Capture.Num();
			}
			if (!TestNotNull(TEXT("harness: heart spawned"), Heart)) { return; }
			TestTrue(TEXT("precondition: the Heart is inside the zone"), Zone->IsPointInZone(Heart->GetActorLocation()));
			TestEqual(TEXT("an in-zone Heart logs no warning at BeginPlay"), WarningsAtSpawn, 0);
			TestTrue(TEXT("the Heart implements IDestructible"), Heart->Implements<UDestructible>());
			TestNotNull(TEXT("and gives a health component"), IDestructible::Execute_GetHealthComponent(Heart));

			ATestEnemySoldier* Soldier = SpawnSeamSoldier(FVector::ZeroVector);
			const AEnemyAIController* Controller = (Soldier != nullptr) ? Cast<AEnemyAIController>(Soldier->GetController()) : nullptr;
			if (!TestNotNull(TEXT("harness: soldier and its controller"), Controller)) { return; }
			const bool bChose = TickUntil([Controller, Heart]() { return Controller->GetCurrentTarget() == Heart; }, MaxApproachTime);
			TestTrue(TEXT("the soldier in Engage targets the Heart (the only living destructible of the zone)"), bChose);
			if (!bChose) { return; }

			// The Heart was the only destructible of the zone: the controller logs this configuration Error once per soldier (exactly once here).
			AddExpectedErrorPlain(EnemyTest::ErrorNoTarget, EAutomationExpectedErrorFlags::Contains, 1);
			HeartTest::Damage(Heart, 1000.0f);
			const bool bDropped = TickUntil([Controller]() { return Controller->GetCurrentTarget() == nullptr; }, MaxApproachTime);
			TestTrue(TEXT("once dead the Heart is dropped as a target"), bDropped);
			for (int32 Step = 0; Step < 100; ++Step) { Fx.Wrapper->TickTestWorld(TickStep); } // 5 s: it must not be chosen again
			TestTrue(TEXT("and it is not chosen again"), Controller->GetCurrentTarget() == nullptr);
		});

		It("a Heart outside the base zone logs a warning at BeginPlay and is never targeted", [this]()
		{
			// Mutation: the zone check at BeginPlay is dropped (no Warning), or the targeting ignores the zone for the Heart (the soldier picks
			// the nearer outside Heart instead of the in-zone dummy).
			if (!Open()) { return; }
			ABaseZone* Zone = SpawnLayoutZone();
			if (!TestNotNull(TEXT("harness: zone"), Zone)) { return; }
			AHeart* Heart = nullptr;
			int32 Warnings = 0;
			{
				HeartTest::FWarningCapture Capture(TEXT("outside the base zone"));
				Heart = HeartTest::SpawnHeart(Fx.World, FVector(800.0, 300.0, 0.0));
				Warnings = Capture.Num();
			}
			if (!TestNotNull(TEXT("harness: heart spawned"), Heart)) { return; }
			TestFalse(TEXT("precondition: the Heart is outside the zone"), Zone->IsPointInZone(Heart->GetActorLocation()));
			TestTrue(TEXT("a Warning was logged (never an Error: it would fail the test)"), Warnings >= 1);
			ATestDestructible* Dummy = SpawnTarget(FVector(2500.0, 0.0, 0.0)); // control: an in-zone target farther than the Heart
			if (!TestNotNull(TEXT("harness: dummy"), Dummy)) { return; }

			ATestEnemySoldier* Soldier = SpawnSeamSoldier(FVector::ZeroVector);
			const AEnemyAIController* Controller = (Soldier != nullptr) ? Cast<AEnemyAIController>(Soldier->GetController()) : nullptr;
			if (!TestNotNull(TEXT("harness: soldier and its controller"), Controller)) { return; }
			TestTrue(TEXT("control: the soldier chose the in-zone dummy"),
				TickUntil([Controller]() { return Controller->GetCurrentTarget() != nullptr; }, MaxApproachTime));
			TestTrue(TEXT("the target is the dummy, not the outside Heart"), Controller->GetCurrentTarget() == Dummy);
		});
	});

	Describe("Save (criteria 4 and 5)", [this]()
	{
		It("SaveGame then LoadGame restores the saved ratio without OnDeath or defeat and a lethal hit still defeats once", [this]()
		{
			// Mutation: ReadSave calls TakeDamage / kills at ratio 0 or SetHealthPercent diffuses OnDeath (death count 1, defeat 1 after the
			// load), the ratio is not restored (stays 0.3), the file holds absolute health (MaxHealth is 200: 120 instead of 0.6, red on the
			// file check and on the restored value), the restore leaves the Heart unable to die (the last block).
			if (!Open()) { return; }
			AHeart* Heart = HeartTest::SpawnHeart(Fx.World, FVector::ZeroVector, 200.0);
			if (!TestNotNull(TEXT("harness: heart spawned"), Heart)) { return; }
			TStrongObjectPtr<UHeartTestListener> Deaths(NewObject<UHeartTestListener>());
			UHealthComponent* Health = IDestructible::Execute_GetHealthComponent(Heart);
			if (!TestNotNull(TEXT("harness: health component"), Health)) { return; }
			Health->OnDeath.AddDynamic(Deaths.Get(), &UHeartTestListener::HandleDeath);
			HeartTest::FDefeatCounter Defeats(Registry());

			HeartTest::Damage(Heart, 80.0f);
			TestEqual(TEXT("precondition: ratio 0.6"), HeartTest::Ratio(Heart), 0.6f, HeartRatioTolerance);
			if (!TestTrue(TEXT("SaveGame succeeds"), Fx.Env.Save->SaveGame(HeartSlot))) { return; }

			const FString Key = SaveKeys::ForPlacedActor(TEXT("Heart"), Heart).ToString();
			const TSharedPtr<FJsonObject> Data = SaveTest::SectionData(Fx.Env.ReadJson(HeartSlot), Key);
			if (TestTrue(*FString::Printf(TEXT("the file has the section %s"), *Key), Data.IsValid()))
			{
				SaveSpec::ExpectNear(*this, TEXT("the file stores the RATIO, not the absolute health"), SaveSpec::Num(Data, TEXT("Health")), 0.6, 0.001);
			}

			HeartTest::Damage(Heart, 60.0f);
			TestEqual(TEXT("intermediate damage: ratio 0.3"), HeartTest::Ratio(Heart), 0.3f, HeartRatioTolerance);
			TestTrue(TEXT("LoadGame succeeds"), Fx.Env.Save->LoadGame(HeartSlot));
			TestEqual(TEXT("the saved ratio is restored"), HeartTest::Ratio(Heart), 0.6f, HeartRatioTolerance);
			TestEqual(TEXT("no OnDeath on the component"), Deaths->DeathCount, 0);
			TestEqual(TEXT("no defeat announced"), Defeats.Count, 0);
			TestFalse(TEXT("not defeated"), Registry()->IsDefeated());
			TestFalse(TEXT("not dead"), HeartTest::IsDead(Heart));

			HeartTest::Damage(Heart, 100000.0f);
			TestEqual(TEXT("a lethal hit after the load defeats exactly once"), Defeats.Count, 1);
			TestEqual(TEXT("and kills once"), Deaths->DeathCount, 1);
			TestTrue(TEXT("defeated"), Registry()->IsDefeated());
		});

		It("ReadSave refuses an invalid Health or a foreign Class without touching the health and accepts the valid bounds", [this]()
		{
			// Mutation: the lower bound becomes >= 0 (the 0 variant is accepted: a dead Heart restored), a value is clamped instead of refused
			// (1.5 or -0.25 accepted and the ratio changes), Health is applied before Class is checked (the foreign Class variant changes
			// the ratio), a missing Health reads as 0 or 1 (accepted), or everything is refused (the three positive controls go red).
			if (!Open()) { return; }
			AHeart* Heart = HeartTest::SpawnHeart(Fx.World);
			if (!TestNotNull(TEXT("harness: heart spawned"), Heart)) { return; }
			HeartTest::FDefeatCounter Defeats(Registry());
			HeartTest::Damage(Heart, 25.0f);
			const float Before = HeartTest::Ratio(Heart);
			TestEqual(TEXT("precondition: ratio 0.75"), Before, 0.75f, HeartRatioTolerance);

			FSaveSection Written;
			Heart->WriteSave(Written);
			FString ClassValue;
			if (!TestTrue(TEXT("harness: WriteSave writes a string Class (spec: {Class, Health})"), Written.TryGetString(TEXT("Class"), ClassValue))) { return; }
			const int32 Version = Heart->GetSaveVersion();
			TestEqual(TEXT("save version is 1"), Version, 1);

			auto MakeSection = [&ClassValue](const TCHAR* ClassOverride, const float* Health)
			{
				FSaveSection Section;
				Section.SetString(TEXT("Class"), ClassOverride != nullptr ? FString(ClassOverride) : ClassValue);
				if (Health != nullptr)
				{
					Section.SetFloat(TEXT("Health"), *Health);
				}
				return Section;
			};
			auto ExpectRefused = [this, Heart, Before, Version](const TCHAR* What, const FSaveSection& Section)
			{
				TestFalse(*FString::Printf(TEXT("%s: refused"), What), Heart->ReadSave(Section, Version));
				TestEqual(*FString::Printf(TEXT("%s: health unchanged"), What), HeartTest::Ratio(Heart), Before, HeartRatioTolerance);
			};

			const float Zero = 0.0f;
			const float Negative = -0.25f;
			const float Above = 1.5f;
			const float Half = 0.5f;
			ExpectRefused(TEXT("Health 0"), MakeSection(nullptr, &Zero));
			ExpectRefused(TEXT("Health negative"), MakeSection(nullptr, &Negative));
			ExpectRefused(TEXT("Health above 1"), MakeSection(nullptr, &Above));
			ExpectRefused(TEXT("Health absent"), MakeSection(nullptr, nullptr));
			ExpectRefused(TEXT("foreign Class"), MakeSection(TEXT("SomeOtherActorClass"), &Half));
			TestEqual(TEXT("no defeat from any refused section"), Defeats.Count, 0);

			// Positive controls: the refusals above must come from the validation, not from a ReadSave that refuses everything.
			const float Full = 1.0f;
			const float Tiny = UE_SMALL_NUMBER;
			const float Quarter = 0.25f;
			TestTrue(TEXT("Health 0.25 accepted"), Heart->ReadSave(MakeSection(nullptr, &Quarter), Version));
			TestEqual(TEXT("0.25 applied"), HeartTest::Ratio(Heart), 0.25f, HeartRatioTolerance);
			TestTrue(TEXT("Health 1 (upper bound) accepted"), Heart->ReadSave(MakeSection(nullptr, &Full), Version));
			TestEqual(TEXT("1 applied"), HeartTest::Ratio(Heart), 1.0f, HeartRatioTolerance);
			TestTrue(TEXT("Health UE_SMALL_NUMBER (lower bound) accepted"), Heart->ReadSave(MakeSection(nullptr, &Tiny), Version));
			TestEqual(TEXT("no defeat and no death from the restores"), Defeats.Count, 0);
			TestFalse(TEXT("the Heart is not dead after restoring the lower bound"), HeartTest::IsDead(Heart));
		});

		It("is a placed save participant keyed by its actor name from BeginPlay until EndPlay", [this]()
		{
			// Mutation: the key is not ForPlacedActor (another family or no name: two Hearts would collide), the Heart does not register at
			// BeginPlay (no section), or does not unregister at EndPlay (the section survives the Destroy: stale participant).
			if (!Open()) { return; }
			AHeart* Heart = HeartTest::SpawnHeart(Fx.World);
			if (!TestNotNull(TEXT("harness: heart spawned"), Heart)) { return; }
			const FName Key = SaveKeys::ForPlacedActor(TEXT("Heart"), Heart);
			TestTrue(TEXT("GetSaveKey is Heart.<actor name>"), Heart->GetSaveKey() == Key);

			if (!TestTrue(TEXT("SaveGame succeeds"), Fx.Env.Save->SaveGame(HeartSlot))) { return; }
			TestTrue(TEXT("the section is in the file while the Heart lives"),
				SaveSpec::SectionKeys(Fx.Env.ReadJson(HeartSlot)).Contains(Key.ToString()));

			Heart->Destroy();
			if (!TestTrue(TEXT("SaveGame succeeds again"), Fx.Env.Save->SaveGame(HeartSlot))) { return; }
			TestFalse(TEXT("the section is gone once the Heart is destroyed"),
				SaveSpec::SectionKeys(Fx.Env.ReadJson(HeartSlot)).Contains(Key.ToString()));
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
