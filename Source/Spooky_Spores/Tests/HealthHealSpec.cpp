// Automation Spec for UHealthComponent::Heal (item 9b, docs/specs/equippable-items-1-use.md, criterion 7, removed at merge):
// Heal(float) -> float returns the value really applied (capped by the maximum), 0 if the health is full or the owner is dead, and
// OnHealthChanged is broadcast only when the health changes. Contract of Amount <= 0: signature comment of the public header.
// The host is ATestDestructible (Tests/EnemyTestActors.h: a box and a UHealthComponent, default maximum 100). The state is prepared through the
// public API only (SetHealthPercent, damage through UGameplayStatics::ApplyDamage).
// Every test lists its mutation: the change of behaviour that must turn it red.

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/EnemyTestActors.h"
#include "Tests/SaveSpecTestActors.h"
#include "Health/HealthComponent.h"
#include "Engine/World.h"
#include "GameFramework/DamageType.h"
#include "Kismet/GameplayStatics.h"
#include "UObject/StrongObjectPtr.h"
#include "Tests/AutomationCommon.h"

BEGIN_DEFINE_SPEC(FHealthHealSpec, "SpookySpores.Health.Heal",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

	TUniquePtr<FTestWorldWrapper> Wrapper;
	UWorld* World = nullptr;
	bool bWorldReady = false;
	TStrongObjectPtr<USaveHealthListener> Listener;
	ATestDestructible* Host = nullptr;
	UHealthComponent* Health = nullptr;

	// Spawns the host, sets its health ratio and starts listening to OnHealthChanged (after the preparation, so only the Heal is counted).
	bool Prepare(float Ratio);

END_DEFINE_SPEC(FHealthHealSpec)

bool FHealthHealSpec::Prepare(float Ratio)
{
	if (!bWorldReady)
	{
		AddError(TEXT("Test world unavailable: harness problem, the assertions of this test did not run."));
		return false;
	}
	Host = World->SpawnActor<ATestDestructible>(ATestDestructible::StaticClass(), FTransform::Identity);
	Health = Host != nullptr ? Host->FindComponentByClass<UHealthComponent>() : nullptr;
	if (!TestNotNull(TEXT("harness: host and health component"), Health))
	{
		return false;
	}
	Health->SetHealthPercent(Ratio);
	Listener.Reset(NewObject<USaveHealthListener>(GetTransientPackage()));
	Health->OnHealthChanged.AddDynamic(Listener.Get(), &USaveHealthListener::HandleHealthChanged);
	return true;
}

void FHealthHealSpec::Define()
{
	BeforeEach([this]()
	{
		Wrapper = MakeUnique<FTestWorldWrapper>();
		bWorldReady = Wrapper->CreateTestWorld(EWorldType::Game) && Wrapper->BeginPlayInTestWorld();
		World = Wrapper->GetTestWorld();
		Host = nullptr;
		Health = nullptr;
	});

	AfterEach([this]()
	{
		Listener.Reset();
		Host = nullptr;
		Health = nullptr;
		Wrapper.Reset();
		World = nullptr;
		bWorldReady = false;
	});

	// Spec: "renvoie la valeur appliquee". Mutation: Heal returns the requested amount or nothing (0) -> the return line turns red;
	//           the health is not raised -> the ratio line turns red; the event is not sent or carries the old value -> the event lines red.
	It("Criterion 7: a partial heal returns the amount applied and announces the new health", [this]()
	{
		if (!Prepare(0.5f)) { return; }
		TestEqual(TEXT("returned value"), Health->Heal(20.0f), 20.0f, 0.001f);
		TestEqual(TEXT("health ratio"), Health->GetHealthPercent(), 0.7f, 0.001f);
		if (TestEqual(TEXT("OnHealthChanged once"), Listener->ChangedCount, 1))
		{
			TestEqual(TEXT("event: new health"), Listener->LastNewHealth, 70.0f, 0.01f);
			TestEqual(TEXT("event: maximum"), Listener->LastMaxHealth, 100.0f, 0.01f);
		}
	});

	// Spec: "(plafond)". Mutation (critical): the heal is not capped (returns 30 and the ratio goes above 1) -> both lines turn red.
	It("Criterion 7: a heal beyond the maximum returns only what fitted", [this]()
	{
		if (!Prepare(0.9f)) { return; }
		TestEqual(TEXT("returned value is the room left, not the requested 30"), Health->Heal(30.0f), 10.0f, 0.001f);
		TestEqual(TEXT("health ratio is capped"), Health->GetHealthPercent(), 1.0f, 0.001f);
		TestEqual(TEXT("OnHealthChanged once"), Listener->ChangedCount, 1);
	});

	// Spec: "0 si plein ... diffuse OnHealthChanged seulement si la sante change". Mutation: the event is sent anyway -> the count line red;
	//           the return is the requested amount -> the return line red.
	It("Criterion 7: at full health Heal returns 0 and announces nothing", [this]()
	{
		if (!Prepare(1.0f)) { return; }
		TestEqual(TEXT("returned value"), Health->Heal(30.0f), 0.0f, 0.0001f);
		TestEqual(TEXT("health ratio"), Health->GetHealthPercent(), 1.0f, 0.001f);
		TestEqual(TEXT("no OnHealthChanged"), Listener->ChangedCount, 0);
	});

	// Spec: "0 si ... mort". Mutation (critical): a dead owner is healed (revived) -> the return / dead / ratio lines turn red.
	It("Criterion 7: a dead owner is not healed and not revived", [this]()
	{
		if (!Prepare(1.0f)) { return; }
		UGameplayStatics::ApplyDamage(Host, 500.0f, nullptr, nullptr, UDamageType::StaticClass());
		if (!TestTrue(TEXT("harness: the damage killed the owner"), Health->IsDead())) { return; }
		const int32 EventsBefore = Listener->ChangedCount;

		TestEqual(TEXT("returned value"), Health->Heal(30.0f), 0.0f, 0.0001f);
		TestTrue(TEXT("still dead"), Health->IsDead());
		TestEqual(TEXT("health ratio stays at 0"), Health->GetHealthPercent(), 0.0f, 0.0001f);
		TestEqual(TEXT("no OnHealthChanged for the heal"), Listener->ChangedCount, EventsBefore);
	});

	// Header contract: "0 if ... Amount <= 0". Mutation: a negative amount is applied (it would hurt) -> the ratio line turns red.
	It("Edge case: a zero or negative heal changes nothing", [this]()
	{
		if (!Prepare(0.5f)) { return; }
		TestEqual(TEXT("zero"), Health->Heal(0.0f), 0.0f, 0.0001f);
		TestEqual(TEXT("negative"), Health->Heal(-10.0f), 0.0f, 0.0001f);
		TestEqual(TEXT("health ratio unchanged"), Health->GetHealthPercent(), 0.5f, 0.001f);
		TestEqual(TEXT("no OnHealthChanged"), Listener->ChangedCount, 0);
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
