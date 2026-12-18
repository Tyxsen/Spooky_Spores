// Automation Spec for the shared base inventory (item 7a): UBaseInventorySubsystem and the behaviour of its migrated consumers
// that the existing specs did not cover.
// Source of truth: docs/specs/inventory.md (removed at merge), acceptance criteria 1 to 10 and its edge cases. Written from the spec and the
// public header only (signatures), never from the implementation.
//
// World: FTestWorldWrapper Game world with BeginPlay done; time only advances through TickTestWorld. The inventory is the world's
// UWorldSubsystem. Most tests call UseInventory (Configure: small, readable inventories, and it EMPTIES the stock); the defaults
// are read on the untouched subsystem. Every change signal is recorded by UInventoryTestListener.
// Every test lists its mutation: the change of behaviour that must turn it red.
//
// Assumptions (not literally in the spec, taken from the public header comments):
//   - slots are filled in index order and an emptied slot keeps its index (no compaction): only "stable order" is asserted, never which
//     empty slot a new type lands in;
//   - Configure REPLACES the stack overrides (it does not merge them with the previous ones);
//   - OnResourceChanged is broadcast after the slots are fully updated (a listener reading the inventory sees the final state).
// Not covered here: DoPlaceServant (abstract character), the credit-time failure of the second servant (needs a trip, hence
// a NavMesh), the save/load of the slots (item 5b, not written yet).

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/InventoryTestListener.h"
#include "Tests/ServantFieldTestHelpers.h"
#include "Tests/FieldPlotTestHelpers.h"
#include "Tests/ServantWanderTestHelpers.h"
#include "Tests/HotbarTestHelpers.h"
#include "Inventory/BaseInventorySubsystem.h"
#include "Resources/Cauldron.h"
#include "Resources/FieldPlot.h"
#include "Resources/ResourceDrop.h"
#include "Resources/ResourceTypes.h"
#include "Interaction/Interactable.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/DefaultPawn.h"
#include "Kismet/GameplayStatics.h"
#include "Engine/World.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"
#include "UObject/WeakObjectPtrTemplates.h"
#include "Tests/AutomationCommon.h"

namespace SFT = ServantFieldTest;

namespace BaseInventorySpecPrivate
{
	TMap<EResourceType, int32> One(EResourceType Type, int32 Amount)
	{
		TMap<EResourceType, int32> Result;
		Result.Add(Type, Amount);
		return Result;
	}

	TMap<EResourceType, int32> Two(EResourceType TypeA, int32 AmountA, EResourceType TypeB, int32 AmountB)
	{
		TMap<EResourceType, int32> Result;
		Result.Add(TypeA, AmountA);
		Result.Add(TypeB, AmountB);
		return Result;
	}

	UStaticMeshComponent* ReadDropMesh(const AResourceDrop* Drop)
	{
		const FObjectProperty* Property = Drop != nullptr ? FindFProperty<FObjectProperty>(AResourceDrop::StaticClass(), TEXT("MeshComponent")) : nullptr;
		return Property != nullptr ? Cast<UStaticMeshComponent>(Property->GetObjectPropertyValue_InContainer(Drop)) : nullptr;
	}

	// Test setup only: the cauldron's private state, recipes and debug flag are written / read by reflection (names from the header).
	bool ReadCauldronState(const ACauldron* Cauldron, ECauldronState& OutState)
	{
		const FProperty* Property = Cauldron != nullptr ? FindFProperty<FProperty>(ACauldron::StaticClass(), TEXT("CurrentState")) : nullptr;
		if (Property == nullptr)
		{
			return false;
		}
		const void* ValuePtr = Property->ContainerPtrToValuePtr<void>(Cauldron);
		if (const FEnumProperty* EnumProperty = CastField<FEnumProperty>(Property))
		{
			OutState = static_cast<ECauldronState>(EnumProperty->GetUnderlyingProperty()->GetUnsignedIntPropertyValue(ValuePtr));
			return true;
		}
		if (const FByteProperty* ByteProperty = CastField<FByteProperty>(Property))
		{
			OutState = static_cast<ECauldronState>(ByteProperty->GetPropertyValue(ValuePtr));
			return true;
		}
		return false;
	}

	bool WriteCauldronSetup(ACauldron* Cauldron, const FCauldronRecipe& Recipe)
	{
		const FArrayProperty* Recipes = Cauldron != nullptr ? FindFProperty<FArrayProperty>(ACauldron::StaticClass(), TEXT("Recipes")) : nullptr;
		const FBoolProperty* Debug = Cauldron != nullptr ? FindFProperty<FBoolProperty>(ACauldron::StaticClass(), TEXT("bShowDebug")) : nullptr;
		if (Recipes == nullptr || Debug == nullptr)
		{
			return false;
		}
		*Recipes->ContainerPtrToValuePtr<TArray<FCauldronRecipe>>(Cauldron) = TArray<FCauldronRecipe>{ Recipe };
		Debug->SetPropertyValue_InContainer(Cauldron, false);
		return true;
	}
}

BEGIN_DEFINE_SPEC(FBaseInventorySpec, "SpookySpores.Inventory.Base",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

	static constexpr double NeverGrownDuration = 100000.0;

	TUniquePtr<FTestWorldWrapper> Wrapper;
	UWorld* World = nullptr;
	bool bWorldReady = false;
	UBaseInventorySubsystem* Inventory = nullptr;
	TStrongObjectPtr<UInventoryTestListener> Listener;

	bool RequireWorld();
	// Configure (EMPTIES the inventory) then listen. UseDefaultInventory listens to the untouched subsystem.
	bool UseInventory(int32 SlotCount, int32 DefaultStackMax, const TMap<EResourceType, int32>& Overrides = TMap<EResourceType, int32>());
	bool UseDefaultInventory();
	bool Listen();
	void ClearHeard();
	int32 CountOccupiedSlots() const;
	TArray<FInventorySlot> Snapshot() const;
	void ExpectSameSlots(const FString& What, const TArray<FInventorySlot>& Before);
	void ExpectSlot(const FString& What, int32 Index, EResourceType Type, int32 Amount);
	void ExpectNoSignal(const FString& What);

	// Servant scenario: one Grown field (yield Wheat 7, Seed 2, replanted fields never grow back), one servant on FieldHarvest, no player.
	struct FServantScenario
	{
		AFieldPlot* Field = nullptr;
		AServantAIController* Controller = nullptr;
		double InitialDecisionDelay = 0.0;
		double RetryDelay = 0.0;
		double MaxWakeDelay = 0.0;
	};
	bool BuildServantScenario(FServantScenario& Out);
	bool RestServant(const FServantScenario& Scenario);
	bool IsFieldInState(const AFieldPlot* Field, EFieldState State) const;

	// Drops and cauldron helpers.
	AResourceDrop* SpawnTestDrop(EResourceType Type, int32 Amount);
	void SimulateOverlap(AResourceDrop* Drop, AActor* Other);
	ACauldron* SpawnCauldron(const FCauldronRecipe& Recipe);
	bool IsCauldronIn(const ACauldron* Cauldron, ECauldronState State) const;

END_DEFINE_SPEC(FBaseInventorySpec)

bool FBaseInventorySpec::RequireWorld()
{
	if (!bWorldReady)
	{
		AddError(TEXT("Test world unavailable: harness problem, the assertions of this test did not run."));
	}
	return bWorldReady;
}

bool FBaseInventorySpec::Listen()
{
	Inventory = World != nullptr ? World->GetSubsystem<UBaseInventorySubsystem>() : nullptr;
	if (!TestNotNull(TEXT("harness: the world has a UBaseInventorySubsystem"), Inventory)) { return false; }
	Inventory->OnResourceChanged.RemoveAll(Listener.Get());
	Listener->Watched = Inventory;
	Listener->Changes.Reset();
	Inventory->OnResourceChanged.AddDynamic(Listener.Get(), &UInventoryTestListener::HandleChanged);
	return true;
}

bool FBaseInventorySpec::UseInventory(int32 SlotCount, int32 DefaultStackMax, const TMap<EResourceType, int32>& Overrides)
{
	if (!Listen()) { return false; }
	Inventory->Configure(SlotCount, DefaultStackMax, Overrides);
	ClearHeard();
	return true;
}

bool FBaseInventorySpec::UseDefaultInventory()
{
	return Listen();
}

void FBaseInventorySpec::ClearHeard()
{
	Listener->Changes.Reset();
}

int32 FBaseInventorySpec::CountOccupiedSlots() const
{
	int32 Count = 0;
	for (const FInventorySlot& Slot : Inventory->GetSlots())
	{
		Count += (Slot.Amount > 0) ? 1 : 0;
	}
	return Count;
}

TArray<FInventorySlot> FBaseInventorySpec::Snapshot() const
{
	return Inventory->GetSlots();
}

void FBaseInventorySpec::ExpectSameSlots(const FString& What, const TArray<FInventorySlot>& Before)
{
	const TArray<FInventorySlot>& Now = Inventory->GetSlots();
	if (!TestEqual(FString::Printf(TEXT("%s: slot count"), *What), Now.Num(), Before.Num())) { return; }
	for (int32 Index = 0; Index < Now.Num(); ++Index)
	{
		const bool bSame = Now[Index].Amount == Before[Index].Amount && (Now[Index].Amount == 0 || Now[Index].Type == Before[Index].Type);
		TestTrue(FString::Printf(TEXT("%s: slot %d unchanged"), *What, Index), bSame);
	}
}

void FBaseInventorySpec::ExpectSlot(const FString& What, int32 Index, EResourceType Type, int32 Amount)
{
	const TArray<FInventorySlot>& Slots = Inventory->GetSlots();
	if (!TestTrue(FString::Printf(TEXT("%s: slot %d exists"), *What, Index), Slots.IsValidIndex(Index))) { return; }
	TestEqual(FString::Printf(TEXT("%s: slot %d amount"), *What, Index), Slots[Index].Amount, Amount);
	if (Amount > 0)
	{
		TestTrue(FString::Printf(TEXT("%s: slot %d type"), *What, Index), Slots[Index].Type == Type);
	}
}

void FBaseInventorySpec::ExpectNoSignal(const FString& What)
{
	TestEqual(FString::Printf(TEXT("%s: OnResourceChanged was not broadcast"), *What), Listener->Changes.Num(), 0);
}

bool FBaseInventorySpec::BuildServantScenario(FServantScenario& Out)
{
	SFT::SpawnZone(World, TEXT("InventoryZone"));
	Out.Field = FieldPlotTest::SpawnField(World, TEXT("InventoryField"), FVector(60.0, 0.0, 0.0), EFieldState::Grown);
	if (!TestNotNull(TEXT("harness: field spawned"), Out.Field)) { return false; }
	FieldPlotTest::SetDrops(Out.Field, FieldPlotTest::MakeYieldTable()); // Wheat 7, Seed 2
	if (!TestTrue(TEXT("harness: GrowthDuration writable"), FieldPlotTest::SetGrowthDuration(Out.Field, NeverGrownDuration))) { return false; }
	TestEqual(TEXT("harness: SeedCost is the default 1"), Out.Field->GetSeedCost(), 1);

	AServant* Servant = SFT::SpawnServant(World, TEXT("InventoryServant"), FVector(0.0, 0.0, 100.0));
	if (!TestNotNull(TEXT("harness: servant spawned"), Servant)) { return false; }
	Out.Controller = Cast<AServantAIController>(Servant->GetController());
	if (!TestNotNull(TEXT("harness: servant possessed by an AServantAIController"), Out.Controller)) { return false; }
	const bool bRead = ServantWanderTest::ReadNumber(Out.Controller, TEXT("InitialDecisionDelay"), Out.InitialDecisionDelay)
		&& ServantWanderTest::ReadNumber(Out.Controller, TEXT("RetryDelay"), Out.RetryDelay)
		&& ServantWanderTest::ReadNumber(Out.Controller, TEXT("MaxWakeDelay"), Out.MaxWakeDelay);
	if (!TestTrue(TEXT("harness: servant tunables readable by reflection"), bRead)) { return false; }
	// A wake-up must be clearly faster than the retry timer, or the tests cannot tell a wake-up from the polling.
	if (!TestTrue(TEXT("harness: the wake window stays well below RetryDelay (tunables changed?)"),
	              Out.MaxWakeDelay + SFT::TimerSlack + 4.0 * SFT::TickStep < Out.RetryDelay)) { return false; }
	return TestTrue(TEXT("harness: servant assigned to FieldHarvest"), SFT::Assign(World, Servant, EServantTask::FieldHarvest));
}

bool FBaseInventorySpec::RestServant(const FServantScenario& Scenario)
{
	// First decision: nothing can be harvested, so the servant wanders, then waits for its next decision (RetryDelay, no NavMesh).
	SFT::TickFor(*Wrapper, Scenario.InitialDecisionDelay + 2.0 * SFT::TickStep);
	return TestTrue(TEXT("precondition: the first decision was Wander (the yield does not fit): the servant rests"),
	                Scenario.Controller->GetLastAction() == EServantWanderAction::Wander);
}

bool FBaseInventorySpec::IsFieldInState(const AFieldPlot* Field, EFieldState State) const
{
	EFieldState Actual = EFieldState::Empty;
	return FieldPlotTest::GetState(Field, Actual) && Actual == State;
}

AResourceDrop* FBaseInventorySpec::SpawnTestDrop(EResourceType Type, int32 Amount)
{
	AResourceDrop* Drop = World->SpawnActorDeferred<AResourceDrop>(AResourceDrop::StaticClass(), FTransform::Identity, nullptr, nullptr,
	                                                               ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (Drop != nullptr)
	{
		Drop->InitializeDrop(Type, Amount);
		Drop->FinishSpawning(FTransform::Identity);
	}
	return Drop;
}

void FBaseInventorySpec::SimulateOverlap(AResourceDrop* Drop, AActor* Other)
{
	// What a real contact broadcasts (same approach as ResourceDropLifetimeSpec).
	UStaticMeshComponent* Mesh = BaseInventorySpecPrivate::ReadDropMesh(Drop);
	if (!TestNotNull(TEXT("harness: the drop's MeshComponent is readable"), Mesh) || Other == nullptr)
	{
		return;
	}
	Mesh->OnComponentBeginOverlap.Broadcast(Mesh, Other, Cast<UPrimitiveComponent>(Other->GetRootComponent()), 0, false, FHitResult());
}

ACauldron* FBaseInventorySpec::SpawnCauldron(const FCauldronRecipe& Recipe)
{
	FActorSpawnParameters Params;
	Params.Name = FName(TEXT("InventoryCauldron"));
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ACauldron* Cauldron = World->SpawnActor<ACauldron>(ACauldron::StaticClass(), FTransform::Identity, Params);
	if (!TestNotNull(TEXT("harness: cauldron spawned"), Cauldron)) { return nullptr; }
	if (!TestTrue(TEXT("harness: cauldron setup written by reflection"), BaseInventorySpecPrivate::WriteCauldronSetup(Cauldron, Recipe))) { return nullptr; }
	return Cauldron;
}

bool FBaseInventorySpec::IsCauldronIn(const ACauldron* Cauldron, ECauldronState State) const
{
	ECauldronState Actual = ECauldronState::Idle;
	return BaseInventorySpecPrivate::ReadCauldronState(Cauldron, Actual) && Actual == State;
}

void FBaseInventorySpec::Define()
{
	using namespace BaseInventorySpecPrivate;

	BeforeEach([this]()
	{
		Wrapper = MakeUnique<FTestWorldWrapper>();
		bWorldReady = Wrapper->CreateTestWorld(EWorldType::Game) && Wrapper->BeginPlayInTestWorld();
		World = Wrapper->GetTestWorld();
		Listener.Reset(NewObject<UInventoryTestListener>(GetTransientPackage()));
		Inventory = nullptr;
		if (!bWorldReady)
		{
			TArray<FString> Messages;
			Wrapper->AppendErrorMessages(Messages);
			for (const FString& Message : Messages)
			{
				AddError(FString::Printf(TEXT("FTestWorldWrapper: %s"), *Message));
			}
		}
	});

	AfterEach([this]()
	{
		Listener.Reset();
		Inventory = nullptr;
		Wrapper.Reset();
		World = nullptr;
		bWorldReady = false;
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	Describe("Defaults and capacity (criteria 1 and 2)", [this]()
	{
		// Mutation: SlotCount default changes (e.g. 36), DefaultStackMax is not 64, or the Potion / Necrospore overrides are missing or
		//           swapped (Potion 5, Necrospore 16) -> the matching line turns red.
		It("Criterion 1: defaults are 27 slots 64 per stack Potion 16 and Necrospore 5", [this]()
		{
			if (!RequireWorld() || !UseDefaultInventory()) { return; }
			TestEqual(TEXT("GetSlotCount"), Inventory->GetSlotCount(), 27);
			TestEqual(TEXT("GetSlots has one entry per slot"), Inventory->GetSlots().Num(), 27);
			TestEqual(TEXT("a fresh inventory is empty"), CountOccupiedSlots(), 0);
			for (const EResourceType Type : { EResourceType::Seed, EResourceType::Wheat, EResourceType::Wood, EResourceType::Stone, EResourceType::Bone })
			{
				TestEqual(FString::Printf(TEXT("stack max of type %d"), static_cast<int32>(Type)), Inventory->GetStackMax(Type), 64);
				TestEqual(FString::Printf(TEXT("fresh count of type %d"), static_cast<int32>(Type)), Inventory->GetResourceCount(Type), 0);
			}
			TestEqual(TEXT("stack max Potion"), Inventory->GetStackMax(EResourceType::Potion), 16);
			TestEqual(TEXT("stack max Necrospore"), Inventory->GetStackMax(EResourceType::Necrospore), 5);
		});

		// Mutation: the stack size is ignored (70 Wheat in one slot) or the overflow is dropped (count 64) -> slot / count lines red;
		//           the stack max is applied per inventory instead of per type (Necrospore in a 64 stack -> one slot) -> the Necrospore lines red.
		It("Criterion 2: 70 Wheat fill two slots (64 plus 6) and 6 Necrospore fill two slots (5 plus 1)", [this]()
		{
			if (!RequireWorld() || !UseDefaultInventory()) { return; }
			TestTrue(TEXT("70 Wheat fit"), Inventory->TryAddResource(EResourceType::Wheat, 70));
			TestEqual(TEXT("Wheat count"), Inventory->GetResourceCount(EResourceType::Wheat), 70);
			TestEqual(TEXT("two slots used"), CountOccupiedSlots(), 2);
			ExpectSlot(TEXT("70 Wheat"), 0, EResourceType::Wheat, 64);
			ExpectSlot(TEXT("70 Wheat"), 1, EResourceType::Wheat, 6);
			ExpectSlot(TEXT("70 Wheat"), 2, EResourceType::Wheat, 0);

			TestTrue(TEXT("6 Necrospore fit"), Inventory->TryAddResource(EResourceType::Necrospore, 6));
			TestEqual(TEXT("Necrospore count"), Inventory->GetResourceCount(EResourceType::Necrospore), 6);
			TestEqual(TEXT("two more slots used (default stack 5)"), CountOccupiedSlots(), 4);
			ExpectSlot(TEXT("6 Necrospore"), 2, EResourceType::Necrospore, 5);
			ExpectSlot(TEXT("6 Necrospore"), 3, EResourceType::Necrospore, 1);
		});

		// Mutation: the add ignores the free slots (always accepted, or always refused after the first stack) -> one of the two halves red;
		//           the refused add still broadcasts -> the signal-count line red.
		It("Criterion 2: the 6th Necrospore is refused with no free slot and accepted in an empty one", [this]()
		{
			if (!RequireWorld() || !UseInventory(1, 64, One(EResourceType::Necrospore, 5))) { return; }
			TestTrue(TEXT("5 Necrospore fill the only slot"), Inventory->TryAddResource(EResourceType::Necrospore, 5));
			TestFalse(TEXT("the 6th is refused: no slot left"), Inventory->TryAddResource(EResourceType::Necrospore, 1));
			TestEqual(TEXT("count stays 5"), Inventory->GetResourceCount(EResourceType::Necrospore), 5);
			TestEqual(TEXT("one signal only (the successful add)"), Listener->Changes.Num(), 1);

			if (!UseInventory(2, 64, One(EResourceType::Necrospore, 5))) { return; }
			TestTrue(TEXT("5 Necrospore"), Inventory->TryAddResource(EResourceType::Necrospore, 5));
			TestTrue(TEXT("the 6th goes to the empty slot"), Inventory->TryAddResource(EResourceType::Necrospore, 1));
			TestEqual(TEXT("count 6"), Inventory->GetResourceCount(EResourceType::Necrospore), 6);
			ExpectSlot(TEXT("6 Necrospore"), 0, EResourceType::Necrospore, 5);
			ExpectSlot(TEXT("6 Necrospore"), 1, EResourceType::Necrospore, 1);
		});
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	Describe("Atomic adds (criteria 3 4 and 6)", [this]()
	{
		// Mutation (the critical one): the add keeps the part that fits (3 of 5) before returning false -> count 10 instead of 7: red;
		//           the failure still broadcasts -> signal line red; a non-positive amount is accepted -> count / signal lines red.
		It("Criterion 3: an add with room for 3 out of 5 returns false changes nothing and emits nothing", [this]()
		{
			if (!RequireWorld() || !UseInventory(1, 10)) { return; }
			TestTrue(TEXT("harness: 7 Wheat"), Inventory->TryAddResource(EResourceType::Wheat, 7));
			ClearHeard();
			const TArray<FInventorySlot> Before = Snapshot();

			TestFalse(TEXT("5 Wheat with room for 3 are refused"), Inventory->TryAddResource(EResourceType::Wheat, 5));
			TestEqual(TEXT("count unchanged"), Inventory->GetResourceCount(EResourceType::Wheat), 7);
			ExpectSameSlots(TEXT("after the refused add"), Before);
			ExpectNoSignal(TEXT("refused add"));

			TestTrue(TEXT("control: exactly the room left (3) is accepted"), Inventory->TryAddResource(EResourceType::Wheat, 3));
			TestEqual(TEXT("count 10"), Inventory->GetResourceCount(EResourceType::Wheat), 10);

			ClearHeard();
			TestFalse(TEXT("an add of 0 is refused"), Inventory->TryAddResource(EResourceType::Wheat, 0));
			TestFalse(TEXT("an add of -2 is refused (it must not act as a spend)"), Inventory->TryAddResource(EResourceType::Wheat, -2));
			TestEqual(TEXT("count unchanged by non-positive adds"), Inventory->GetResourceCount(EResourceType::Wheat), 10);
			ExpectNoSignal(TEXT("non-positive adds"));
		});

		// Mutation: a missing type is accepted by evicting / overwriting a slot, or the room check is skipped when no slot is empty -> red;
		//           a same-type add above the room is partly accepted (Seed 10 instead of 4) -> red.
		It("Criterion 4: with every slot used a new type is refused and a same-type add fits only up to the room left", [this]()
		{
			if (!RequireWorld() || !UseInventory(3, 10)) { return; }
			TestTrue(TEXT("harness: Wheat 10"), Inventory->TryAddResource(EResourceType::Wheat, 10));
			TestTrue(TEXT("harness: Seed 4"), Inventory->TryAddResource(EResourceType::Seed, 4));
			TestTrue(TEXT("harness: Stone 10"), Inventory->TryAddResource(EResourceType::Stone, 10));
			TestEqual(TEXT("harness: 3 slots used"), CountOccupiedSlots(), 3);
			ClearHeard();

			TestFalse(TEXT("a type absent from the inventory is refused"), Inventory->TryAddResource(EResourceType::Wood, 1));
			TestEqual(TEXT("no Wood"), Inventory->GetResourceCount(EResourceType::Wood), 0);
			TestFalse(TEXT("Seed above the room of its stack (7 > 6) is refused"), Inventory->TryAddResource(EResourceType::Seed, 7));
			TestEqual(TEXT("Seed untouched, nothing added"), Inventory->GetResourceCount(EResourceType::Seed), 4);
			ExpectNoSignal(TEXT("refusals"));

			TestTrue(TEXT("Seed up to the room left (6) is accepted"), Inventory->TryAddResource(EResourceType::Seed, 6));
			TestEqual(TEXT("Seed 10"), Inventory->GetResourceCount(EResourceType::Seed), 10);
			TestFalse(TEXT("then the stack is full"), Inventory->TryAddResource(EResourceType::Seed, 1));
		});

		// Mutation (the critical one for TryAddResources): the entries are added one by one without rolling back -> on one empty slot
		//           Wheat 64 (or Seed 1, the TMap order is not defined) stays in: a count line turns red.
		It("Criterion 6: TryAddResources Wheat 64 and Seed 1 fails with one empty slot and succeeds with two", [this]()
		{
			if (!RequireWorld() || !UseInventory(1, 64)) { return; }
			TestFalse(TEXT("one empty slot: refused"), Inventory->TryAddResources(Two(EResourceType::Wheat, 64, EResourceType::Seed, 1)));
			TestEqual(TEXT("no Wheat added"), Inventory->GetResourceCount(EResourceType::Wheat), 0);
			TestEqual(TEXT("no Seed added"), Inventory->GetResourceCount(EResourceType::Seed), 0);
			TestEqual(TEXT("no slot used"), CountOccupiedSlots(), 0);
			ExpectNoSignal(TEXT("refused batch"));

			if (!UseInventory(2, 64)) { return; }
			TestTrue(TEXT("two empty slots: accepted"), Inventory->TryAddResources(Two(EResourceType::Wheat, 64, EResourceType::Seed, 1)));
			TestEqual(TEXT("Wheat 64"), Inventory->GetResourceCount(EResourceType::Wheat), 64);
			TestEqual(TEXT("Seed 1"), Inventory->GetResourceCount(EResourceType::Seed), 1);
		});

		// Mutation: the room is computed per entry against the same free slots (each type "fits" in the one free slot) -> the batch
		//           is accepted with 2 slots needed and 1 free: red. A top-up of the partial Wheat stack must be counted as well.
		It("Criterion 6: two types contest the last empty slot once a partial stack is topped up", [this]()
		{
			if (!RequireWorld() || !UseInventory(2, 64)) { return; }
			TestTrue(TEXT("harness: Wheat 60 (room 4 in slot 0)"), Inventory->TryAddResource(EResourceType::Wheat, 60));
			ClearHeard();
			const TArray<FInventorySlot> Before = Snapshot();
			// Wheat 8 = 4 in the partial stack + 4 in a new slot; Seed 1 needs a new slot too: 2 new slots needed, 1 free.
			TestFalse(TEXT("{Wheat 8, Seed 1} needs two new slots: refused"), Inventory->TryAddResources(Two(EResourceType::Wheat, 8, EResourceType::Seed, 1)));
			TestEqual(TEXT("Wheat unchanged"), Inventory->GetResourceCount(EResourceType::Wheat), 60);
			TestEqual(TEXT("no Seed"), Inventory->GetResourceCount(EResourceType::Seed), 0);
			ExpectSameSlots(TEXT("after the refused batch"), Before);
			ExpectNoSignal(TEXT("refused batch"));

			if (!UseInventory(3, 64)) { return; }
			TestTrue(TEXT("harness: Wheat 60"), Inventory->TryAddResource(EResourceType::Wheat, 60));
			TestTrue(TEXT("with a third slot the same batch is accepted"), Inventory->TryAddResources(Two(EResourceType::Wheat, 8, EResourceType::Seed, 1)));
			TestEqual(TEXT("Wheat 68"), Inventory->GetResourceCount(EResourceType::Wheat), 68);
			TestEqual(TEXT("Seed 1"), Inventory->GetResourceCount(EResourceType::Seed), 1);
		});

		// Mutation: CanFit mutates the inventory (adds instead of checking) -> the occupied-slot / signal lines red;
		//           CanFit disagrees with TryAddResources (ignores slots, or stack room) -> the answers differ: red.
		It("CanFit agrees with TryAddResources and changes nothing", [this]()
		{
			if (!RequireWorld() || !UseInventory(1, 64)) { return; }
			TestFalse(TEXT("one slot: {Wheat 64, Seed 1} does not fit"), Inventory->CanFit(Two(EResourceType::Wheat, 64, EResourceType::Seed, 1)));
			TestTrue(TEXT("one slot: {Wheat 64} fits"), Inventory->CanFit(One(EResourceType::Wheat, 64)));
			TestFalse(TEXT("one slot: {Wheat 65} does not fit"), Inventory->CanFit(One(EResourceType::Wheat, 65)));
			TestEqual(TEXT("nothing was added by asking"), CountOccupiedSlots(), 0);
			ExpectNoSignal(TEXT("CanFit"));

			if (!UseInventory(2, 64)) { return; }
			const TMap<EResourceType, int32> Batch = Two(EResourceType::Wheat, 64, EResourceType::Seed, 1);
			TestTrue(TEXT("two slots: CanFit says yes"), Inventory->CanFit(Batch));
			TestEqual(TEXT("still nothing added"), CountOccupiedSlots(), 0);
			TestTrue(TEXT("and TryAddResources agrees"), Inventory->TryAddResources(Batch));
		});
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	Describe("Spends and slot release (criterion 5)", [this]()
	{
		// Mutation: the spend takes what exists and returns false (partial) -> count 0 instead of 15: red; a signal on refusal -> red.
		It("Criterion 5: a spend above the stock is refused in full", [this]()
		{
			if (!RequireWorld() || !UseInventory(2, 10)) { return; }
			TestTrue(TEXT("harness: Wheat 15 over two slots"), Inventory->TryAddResource(EResourceType::Wheat, 15));
			ClearHeard();
			const TArray<FInventorySlot> Before = Snapshot();

			TestFalse(TEXT("16 > 15: refused"), Inventory->TrySpendResource(EResourceType::Wheat, 16));
			TestEqual(TEXT("nothing removed"), Inventory->GetResourceCount(EResourceType::Wheat), 15);
			ExpectSameSlots(TEXT("after the refused spend"), Before);
			TestFalse(TEXT("a type never held is refused"), Inventory->TrySpendResource(EResourceType::Stone, 1));
			ExpectNoSignal(TEXT("refused spends"));
			TestTrue(TEXT("control: exactly the stock (15) is accepted"), Inventory->TrySpendResource(EResourceType::Wheat, 15));
			TestEqual(TEXT("empty afterwards"), Inventory->GetResourceCount(EResourceType::Wheat), 0);
		});

		// Mutation: a slot reaching 0 is not released (still counted as used) -> the Wood add fails: red;
		//           the spend only looks at the first slot (12 > 10 refused) or removes too much / too little across slots -> count red;
		//           one signal per slot touched instead of one per type -> the signal-count line red.
		It("Criterion 5: a spend over several slots is exact frees the emptied slot and a new type then fits", [this]()
		{
			if (!RequireWorld() || !UseInventory(2, 10)) { return; }
			TestTrue(TEXT("harness: Wheat 15 -> slots 10 + 5"), Inventory->TryAddResource(EResourceType::Wheat, 15));
			TestFalse(TEXT("precondition: no slot free for Wood"), Inventory->TryAddResource(EResourceType::Wood, 1));
			ClearHeard();

			TestTrue(TEXT("spend 12 across both slots"), Inventory->TrySpendResource(EResourceType::Wheat, 12));
			TestEqual(TEXT("exactly 3 left"), Inventory->GetResourceCount(EResourceType::Wheat), 3);
			TestEqual(TEXT("the 3 left share a single slot: the other one was freed"), CountOccupiedSlots(), 1);
			TestEqual(TEXT("one signal for the type, not one per slot"), Listener->Changes.Num(), 1);
			TestEqual(TEXT("the signal carries the new total"), Listener->LastCountOf(EResourceType::Wheat), 3);

			TestTrue(TEXT("a new type now fits in the freed slot"), Inventory->TryAddResource(EResourceType::Wood, 1));
			TestEqual(TEXT("Wood 1"), Inventory->GetResourceCount(EResourceType::Wood), 1);
			TestEqual(TEXT("Wheat untouched by the Wood add"), Inventory->GetResourceCount(EResourceType::Wheat), 3);
		});

		// Mutation: the stock check is missing (count goes to -1 or the second spend is accepted) -> the false line / count line red.
		It("Criterion 5: two successive spends of 1 Seed with 1 in stock give true then false", [this]()
		{
			if (!RequireWorld() || !UseInventory(27, 64)) { return; }
			TestTrue(TEXT("harness: Seed 1"), Inventory->TryAddResource(EResourceType::Seed, 1));
			ClearHeard();
			TestTrue(TEXT("first spend wins"), Inventory->TrySpendResource(EResourceType::Seed, 1));
			TestFalse(TEXT("second spend fails"), Inventory->TrySpendResource(EResourceType::Seed, 1));
			TestEqual(TEXT("count 0, never negative"), Inventory->GetResourceCount(EResourceType::Seed), 0);
			TestEqual(TEXT("one signal: the winning spend only"), Listener->Changes.Num(), 1);
			TestEqual(TEXT("it announced 0"), Listener->LastCountOf(EResourceType::Seed), 0);
		});
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	Describe("OnResourceChanged (criterion 7)", [this]()
	{
		// Mutation: one broadcast per slot touched (70 Wheat -> 2 signals) or per entry instead of per type -> the count lines red;
		//           the delta is announced instead of the new total (3 instead of 73) -> the NewCount lines red;
		//           the broadcast of the first type happens before the second one is stored -> the "when heard" lines red.
		It("Criterion 7: one signal per touched type with the new total sent after the slots are fully updated", [this]()
		{
			if (!RequireWorld() || !UseInventory(4, 64)) { return; }
			TestTrue(TEXT("add over two slots"), Inventory->TryAddResource(EResourceType::Wheat, 70));
			TestEqual(TEXT("one signal for 70 Wheat over two slots"), Listener->Changes.Num(), 1);
			TestEqual(TEXT("it announces the total"), Listener->LastCountOf(EResourceType::Wheat), 70);

			ClearHeard();
			TestTrue(TEXT("second add"), Inventory->TryAddResource(EResourceType::Wheat, 3));
			TestEqual(TEXT("one signal"), Listener->Changes.Num(), 1);
			TestEqual(TEXT("the new total (73), not the delta (3)"), Listener->LastCountOf(EResourceType::Wheat), 73);

			ClearHeard();
			TestTrue(TEXT("batch of two types"), Inventory->TryAddResources(Two(EResourceType::Wheat, 2, EResourceType::Seed, 5)));
			TestEqual(TEXT("two signals"), Listener->Changes.Num(), 2);
			TestEqual(TEXT("exactly one for Wheat"), Listener->CountOf(EResourceType::Wheat), 1);
			TestEqual(TEXT("exactly one for Seed"), Listener->CountOf(EResourceType::Seed), 1);
			TestEqual(TEXT("Wheat announced 75"), Listener->LastCountOf(EResourceType::Wheat), 75);
			TestEqual(TEXT("Seed announced 5"), Listener->LastCountOf(EResourceType::Seed), 5);
			for (const InventoryTest::FChange& Change : Listener->Changes)
			{
				TestEqual(TEXT("listener saw the final Wheat count"), Change.WheatWhenHeard, 75);
				TestEqual(TEXT("listener saw the final Seed count"), Change.SeedWhenHeard, 5);
			}

			ClearHeard();
			TestTrue(TEXT("spend across slots"), Inventory->TrySpendResource(EResourceType::Wheat, 70));
			TestEqual(TEXT("one signal"), Listener->Changes.Num(), 1);
			TestEqual(TEXT("new total 5"), Listener->LastCountOf(EResourceType::Wheat), 5);
		});

		// Mutation: any of the failure paths broadcasts (a "changed" signal with an unchanged total) -> the final count line red.
		It("Criterion 7: no signal on any failed operation", [this]()
		{
			if (!RequireWorld() || !UseInventory(2, 10)) { return; }
			TestTrue(TEXT("harness: Wheat 10"), Inventory->TryAddResource(EResourceType::Wheat, 10));
			TestTrue(TEXT("harness: Seed 5"), Inventory->TryAddResource(EResourceType::Seed, 5));
			ClearHeard();
			FInventorySlot Out;

			TestFalse(TEXT("add into a full stack"), Inventory->TryAddResource(EResourceType::Wheat, 1));
			TestFalse(TEXT("add of a new type with no slot"), Inventory->TryAddResource(EResourceType::Stone, 1));
			TestFalse(TEXT("add of 0"), Inventory->TryAddResource(EResourceType::Seed, 0));
			TestFalse(TEXT("batch that does not fit (Seed 6 > room 5)"), Inventory->TryAddResources(One(EResourceType::Seed, 6)));
			TestFalse(TEXT("batch with one entry that does not fit"), Inventory->TryAddResources(Two(EResourceType::Wheat, 1, EResourceType::Seed, 1)));
			TestFalse(TEXT("spend above the stock"), Inventory->TrySpendResource(EResourceType::Wheat, 11));
			TestFalse(TEXT("spend of a type never held"), Inventory->TrySpendResource(EResourceType::Stone, 1));
			TestFalse(TEXT("remove from an invalid index"), Inventory->TryRemoveFromSlot(2, 1, Out));
			TestFalse(TEXT("remove from a negative index"), Inventory->TryRemoveFromSlot(-1, 1, Out));
			ExpectNoSignal(TEXT("every failed operation"));
			TestEqual(TEXT("Wheat unchanged"), Inventory->GetResourceCount(EResourceType::Wheat), 10);
			TestEqual(TEXT("Seed unchanged"), Inventory->GetResourceCount(EResourceType::Seed), 5);
		});
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	Describe("TryRemoveFromSlot (criterion 8)", [this]()
	{
		// Mutation: OutRemoved is not written, or its Type is left at the default (Seed instead of Stone) -> the Out lines red;
		//           the removal takes the amount from another slot, or the total is not updated -> the slot / count lines red;
		//           no signal after the removal -> the signal line red.
		It("Criterion 8: TryRemoveFromSlot takes the amount from that slot and reports type and quantity", [this]()
		{
			if (!RequireWorld() || !UseInventory(3, 10)) { return; }
			TestTrue(TEXT("harness: Wheat 15 -> slots 10 + 5"), Inventory->TryAddResource(EResourceType::Wheat, 15));
			TestTrue(TEXT("harness: Stone 4 -> slot 2"), Inventory->TryAddResource(EResourceType::Stone, 4));
			ClearHeard();

			FInventorySlot Out;
			Out.Type = EResourceType::Bone; // sentinel: neither Seed (the default) nor a type of this inventory
			Out.Amount = 999;
			TestTrue(TEXT("remove 3 from slot 1"), Inventory->TryRemoveFromSlot(1, 3, Out));
			TestTrue(TEXT("reported type is Wheat"), Out.Type == EResourceType::Wheat);
			TestEqual(TEXT("reported quantity is 3"), Out.Amount, 3);
			ExpectSlot(TEXT("after the removal"), 0, EResourceType::Wheat, 10);
			ExpectSlot(TEXT("after the removal"), 1, EResourceType::Wheat, 2);
			TestEqual(TEXT("Wheat total 12"), Inventory->GetResourceCount(EResourceType::Wheat), 12);
			TestEqual(TEXT("one signal"), Listener->Changes.Num(), 1);
			TestEqual(TEXT("it announces the new total"), Listener->LastCountOf(EResourceType::Wheat), 12);

			Out.Type = EResourceType::Bone;
			Out.Amount = 999;
			TestTrue(TEXT("remove 3 from the Stone slot"), Inventory->TryRemoveFromSlot(2, 3, Out));
			TestTrue(TEXT("reported type is Stone (read from the slot)"), Out.Type == EResourceType::Stone);
			TestEqual(TEXT("reported quantity is 3"), Out.Amount, 3);
			ExpectSlot(TEXT("after the second removal"), 2, EResourceType::Stone, 1);
		});

		// Mutation: asking for more than the slot holds is refused (instead of "at most"), or removes the full request (50) from the
		//           total / from the next slot -> the Out / count lines red; the emptied slot is not released -> the Wood add fails: red.
		It("Criterion 8: asking for more than the slot holds takes the slot only and frees it", [this]()
		{
			if (!RequireWorld() || !UseInventory(3, 10)) { return; }
			TestTrue(TEXT("harness: Wheat 15 -> slots 10 + 5"), Inventory->TryAddResource(EResourceType::Wheat, 15));
			TestTrue(TEXT("harness: Stone 4 -> slot 2"), Inventory->TryAddResource(EResourceType::Stone, 4));
			TestFalse(TEXT("precondition: the inventory is full (3 slots)"), Inventory->TryAddResource(EResourceType::Wood, 1));
			ClearHeard();

			FInventorySlot Out;
			TestTrue(TEXT("ask 50 from a slot of 10"), Inventory->TryRemoveFromSlot(0, 50, Out));
			TestEqual(TEXT("only the 10 of the slot are reported"), Out.Amount, 10);
			TestTrue(TEXT("reported type is Wheat"), Out.Type == EResourceType::Wheat);
			ExpectSlot(TEXT("after the removal"), 0, EResourceType::Wheat, 0);
			ExpectSlot(TEXT("the neighbour is untouched"), 1, EResourceType::Wheat, 5);
			TestEqual(TEXT("Wheat total is 5: nothing taken from other slots"), Inventory->GetResourceCount(EResourceType::Wheat), 5);
			TestEqual(TEXT("one signal"), Listener->Changes.Num(), 1);
			TestEqual(TEXT("announcing 5"), Listener->LastCountOf(EResourceType::Wheat), 5);
			TestTrue(TEXT("the emptied slot is free: a new type fits"), Inventory->TryAddResource(EResourceType::Wood, 1));
		});

		// Mutation: an index at SlotCount (off by one) or a negative one reads out of range / succeeds; an empty slot "succeeds" with
		//           Amount 0 -> the false lines red; any of them broadcasts -> the signal line red.
		It("Criterion 8: TryRemoveFromSlot refuses an invalid index and an empty slot changing nothing", [this]()
		{
			if (!RequireWorld() || !UseInventory(3, 10)) { return; }
			TestTrue(TEXT("harness: Wheat 5 -> slot 0 only"), Inventory->TryAddResource(EResourceType::Wheat, 5));
			ClearHeard();
			const TArray<FInventorySlot> Before = Snapshot();
			FInventorySlot Out;

			TestFalse(TEXT("index -1"), Inventory->TryRemoveFromSlot(-1, 1, Out));
			TestFalse(TEXT("index == SlotCount"), Inventory->TryRemoveFromSlot(3, 1, Out));
			TestFalse(TEXT("index far out of range"), Inventory->TryRemoveFromSlot(100, 1, Out));
			TestFalse(TEXT("empty slot"), Inventory->TryRemoveFromSlot(1, 1, Out));
			ExpectSameSlots(TEXT("after the refusals"), Before);
			TestEqual(TEXT("Wheat unchanged"), Inventory->GetResourceCount(EResourceType::Wheat), 5);
			ExpectNoSignal(TEXT("refusals"));
		});
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	Describe("Slot layout and Configure", [this]()
	{
		// Mutation: a new empty slot is used before the non-full stack of the same type is topped up (Wheat 3 would land in slot 1) -> red;
		//           the slots are compacted / re-sorted after a release (slot 2 moves to slot 1) -> the layout lines red.
		It("Adds top up the non-full stack of the same type first and the slot order stays stable", [this]()
		{
			if (!RequireWorld() || !UseInventory(3, 10)) { return; }
			TestTrue(TEXT("Wheat 4"), Inventory->TryAddResource(EResourceType::Wheat, 4));
			TestTrue(TEXT("Seed 5"), Inventory->TryAddResource(EResourceType::Seed, 5));
			TestTrue(TEXT("Wheat 8: tops up slot 0 (6) then uses an empty slot (2)"), Inventory->TryAddResource(EResourceType::Wheat, 8));
			ExpectSlot(TEXT("layout"), 0, EResourceType::Wheat, 10);
			ExpectSlot(TEXT("layout"), 1, EResourceType::Seed, 5);
			ExpectSlot(TEXT("layout"), 2, EResourceType::Wheat, 2);

			TestTrue(TEXT("spend all Seed: slot 1 is released"), Inventory->TrySpendResource(EResourceType::Seed, 5));
			ExpectSlot(TEXT("after the release (no compaction)"), 0, EResourceType::Wheat, 10);
			ExpectSlot(TEXT("after the release (no compaction)"), 1, EResourceType::Seed, 0);
			ExpectSlot(TEXT("after the release (no compaction)"), 2, EResourceType::Wheat, 2);

			TestTrue(TEXT("Wheat 3: tops up the partial stack of slot 2 although slot 1 is empty and earlier"), Inventory->TryAddResource(EResourceType::Wheat, 3));
			ExpectSlot(TEXT("partial stack first"), 1, EResourceType::Seed, 0);
			ExpectSlot(TEXT("partial stack first"), 2, EResourceType::Wheat, 5);
			TestTrue(TEXT("a new type still finds the free slot"), Inventory->TryAddResource(EResourceType::Wood, 1));
			ExpectSlot(TEXT("the other slots did not move"), 0, EResourceType::Wheat, 10);
			ExpectSlot(TEXT("the other slots did not move"), 2, EResourceType::Wheat, 5);
		});

		// Mutation: Configure keeps the old stock (count 5 survives) or the old slot array size -> red;
		//           the overrides are ignored (Potion 7) or merged with the previous ones (Potion keeps the default override) -> red;
		//           an override smaller than the default is the only one applied (Stone 7 instead of 100) -> red.
		It("Configure replaces the slot count the stack sizes and the overrides and empties the inventory", [this]()
		{
			if (!RequireWorld() || !UseInventory(2, 5, Two(EResourceType::Potion, 3, EResourceType::Stone, 100))) { return; }
			TestEqual(TEXT("slot count"), Inventory->GetSlotCount(), 2);
			TestEqual(TEXT("slots array"), Inventory->GetSlots().Num(), 2);
			TestEqual(TEXT("default stack max"), Inventory->GetStackMax(EResourceType::Wheat), 5);
			TestEqual(TEXT("override below the default"), Inventory->GetStackMax(EResourceType::Potion), 3);
			TestEqual(TEXT("override above the default"), Inventory->GetStackMax(EResourceType::Stone), 100);
			TestTrue(TEXT("harness: Wheat 5"), Inventory->TryAddResource(EResourceType::Wheat, 5));

			if (!UseInventory(3, 7)) { return; }
			TestEqual(TEXT("slot count replaced"), Inventory->GetSlotCount(), 3);
			TestEqual(TEXT("slots array resized"), Inventory->GetSlots().Num(), 3);
			TestEqual(TEXT("the inventory was emptied"), Inventory->GetResourceCount(EResourceType::Wheat), 0);
			TestEqual(TEXT("no slot used"), CountOccupiedSlots(), 0);
			TestEqual(TEXT("default stack max replaced"), Inventory->GetStackMax(EResourceType::Wheat), 7);
			TestEqual(TEXT("the previous Potion override is gone"), Inventory->GetStackMax(EResourceType::Potion), 7);
			TestEqual(TEXT("the previous Stone override is gone"), Inventory->GetStackMax(EResourceType::Stone), 7);
		});
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	Describe("Field: yield read and player harvest (criteria 8 and 10)", [this]()
	{
		// Mutation: GetHarvestYield skips the entry without DropClass (Seed missing), counts Amount only, or empties the field / spawns
		//           drops (a "read" that harvests) -> the Seed / Wheat / state / drop-count lines red.
		It("GetHarvestYield reports Amount * SpawnCount per type entries without DropClass included and harvests nothing", [this]()
		{
			if (!RequireWorld()) { return; }
			AFieldPlot* Field = FieldPlotTest::SpawnField(World, TEXT("YieldReadField"), FVector::ZeroVector, EFieldState::Grown);
			if (!TestNotNull(TEXT("harness: field spawned"), Field)) { return; }
			const TArray<FResourceDropEntry> Table = FieldPlotTest::MakeYieldTable();
			FieldPlotTest::SetDrops(Field, Table);
			const TMap<EResourceType, int32> Expected = FieldPlotTest::ExpectedYield(Table); // Wheat 7, Seed 2

			const TMap<EResourceType, int32> Yield = Field->GetHarvestYield();
			TestEqual(TEXT("two types"), Yield.Num(), 2);
			TestEqual(TEXT("Wheat 2*3 + 1*1"), Yield.FindRef(EResourceType::Wheat), Expected.FindRef(EResourceType::Wheat));
			TestEqual(TEXT("Seed 1*2 (the entry has no DropClass)"), Yield.FindRef(EResourceType::Seed), Expected.FindRef(EResourceType::Seed));
			FieldPlotTest::ExpectState(*this, TEXT("a read does not harvest"), Field, EFieldState::Grown);
			TestTrue(TEXT("still ready to harvest"), Field->IsReadyToHarvest());
			TestEqual(TEXT("no drop spawned"), FieldPlotTest::CountDrops(World), 0);

			TMap<EResourceType, int32> Harvested;
			TestTrue(TEXT("the real harvest succeeds"), Field->TryHarvestYield(Harvested));
			TestEqual(TEXT("it matches what was announced: Wheat"), Harvested.FindRef(EResourceType::Wheat), Yield.FindRef(EResourceType::Wheat));
			TestEqual(TEXT("it matches what was announced: Seed"), Harvested.FindRef(EResourceType::Seed), Yield.FindRef(EResourceType::Seed));
		});

		// Mutation: the player path spawns a drop for the entry without DropClass (or loses it) instead of crediting it -> Seed 0: red;
		//           the entries with a DropClass are credited directly instead of spawned -> the drop count / Wheat lines red.
		It("Player harvest credits the entry without DropClass directly and spawns drops for the others", [this]()
		{
			if (!RequireWorld() || !UseDefaultInventory()) { return; }
			AFieldPlot* Field = FieldPlotTest::SpawnField(World, TEXT("PlayerYieldField"), FVector::ZeroVector, EFieldState::Grown);
			AActor* Player = FieldPlotTest::SpawnPlainActor(World, TEXT("YieldInteractor"));
			if (!TestTrue(TEXT("harness: field and interactor"), Field != nullptr && Player != nullptr)) { return; }
			TArray<FResourceDropEntry> Table;
			Table.Add(FieldPlotTest::MakeEntry(AResourceDrop::StaticClass(), EResourceType::Wheat, 2, 3));
			Table.Add(FieldPlotTest::MakeEntry(nullptr, EResourceType::Seed, 1, 2));
			FieldPlotTest::SetDrops(Field, Table);

			IInteractable::Execute_OnInteract(Field, Player);
			TestEqual(TEXT("one drop per SpawnCount of the entry with a DropClass"), FieldPlotTest::CountDrops(World), 3);
			TestEqual(TEXT("the entry without DropClass is credited directly"), Inventory->GetResourceCount(EResourceType::Seed), 2);
			TestEqual(TEXT("the dropped Wheat is not credited (it is on the ground)"), Inventory->GetResourceCount(EResourceType::Wheat), 0);
			FieldPlotTest::ExpectState(*this, TEXT("after the player harvest"), Field, EFieldState::Empty);
		});

		// Mutation: the class entries are spawned (or the field emptied) before the room check of the direct entry -> drop count / state red;
		//           the direct credit keeps what fits (Seed 10 instead of 9) -> red; a signal on the refusal -> red;
		//           the harvest stays refused once room exists (no positive path) -> the final lines red.
		It("Player harvest is refused whole when a direct entry does not fit and passes once there is room", [this]()
		{
			if (!RequireWorld() || !UseInventory(1, 10)) { return; }
			TestTrue(TEXT("harness: Seed 9 in the only slot (room 1)"), Inventory->TryAddResource(EResourceType::Seed, 9));
			ClearHeard();
			AFieldPlot* Field = FieldPlotTest::SpawnField(World, TEXT("PlayerNoRoomField"), FVector::ZeroVector, EFieldState::Grown);
			AActor* Player = FieldPlotTest::SpawnPlainActor(World, TEXT("NoRoomInteractor"));
			if (!TestTrue(TEXT("harness: field and interactor"), Field != nullptr && Player != nullptr)) { return; }
			TArray<FResourceDropEntry> Table;
			Table.Add(FieldPlotTest::MakeEntry(AResourceDrop::StaticClass(), EResourceType::Wheat, 2, 3));
			Table.Add(FieldPlotTest::MakeEntry(nullptr, EResourceType::Seed, 1, 2));
			FieldPlotTest::SetDrops(Field, Table);

			IInteractable::Execute_OnInteract(Field, Player);
			FieldPlotTest::ExpectState(*this, TEXT("refused: the field stays ripe"), Field, EFieldState::Grown);
			TestTrue(TEXT("still harvestable"), Field->IsReadyToHarvest());
			TestEqual(TEXT("no drop created"), FieldPlotTest::CountDrops(World), 0);
			TestEqual(TEXT("Seed unchanged (a credit of 2 with room for 1 is all or nothing)"), Inventory->GetResourceCount(EResourceType::Seed), 9);
			ExpectNoSignal(TEXT("refused harvest"));

			TestTrue(TEXT("make room: spend 1 Seed"), Inventory->TrySpendResource(EResourceType::Seed, 1));
			IInteractable::Execute_OnInteract(Field, Player);
			FieldPlotTest::ExpectState(*this, TEXT("with room the harvest passes"), Field, EFieldState::Empty);
			TestEqual(TEXT("Seed 8 + 2"), Inventory->GetResourceCount(EResourceType::Seed), 10);
			TestEqual(TEXT("the class entry dropped its 3 drops"), FieldPlotTest::CountDrops(World), 3);
		});
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	Describe("Servant harvest needs room for the whole yield (criterion 9)", [this]()
	{
		// Mutation (the critical one for the servant): the servant harvests once Seed fits (partial credit, Seed 7) or ignores the room
		//           check -> the "still Grown / Seed 5" lines red; it is not woken by a Wheat change (the old "Seed > 0" filter) -> the
		//           final TickUntil never sees the harvest: red; it spawns drops instead of crediting -> the drop count red.
		It("Criterion 9: no harvest while the yield does not fit then the whole yield once room is freed woken without a drop", [this]()
		{
			if (!RequireWorld() || !UseInventory(2, 10)) { return; }
			TestTrue(TEXT("harness: Wheat 10 (slot 0 full)"), Inventory->TryAddResource(EResourceType::Wheat, 10));
			TestTrue(TEXT("harness: Seed 5 (slot 1)"), Inventory->TryAddResource(EResourceType::Seed, 5));
			FServantScenario Scenario;
			if (!BuildServantScenario(Scenario) || !RestServant(Scenario)) { return; }
			const double Window = Scenario.MaxWakeDelay + SFT::TimerSlack;

			TestTrue(TEXT("the field is still Grown (still harvestable)"), IsFieldInState(Scenario.Field, EFieldState::Grown));
			TestEqual(TEXT("Wheat unchanged"), Inventory->GetResourceCount(EResourceType::Wheat), 10);
			TestEqual(TEXT("Seed unchanged: no partial credit"), Inventory->GetResourceCount(EResourceType::Seed), 5);
			TestEqual(TEXT("no drop"), FieldPlotTest::CountDrops(World), 0);

			// Room for 3 Wheat only (yield needs 7): the servant is woken but must still refuse, and must not credit the Seed part.
			TestTrue(TEXT("free 3 Wheat"), Inventory->TrySpendResource(EResourceType::Wheat, 3));
			SFT::TickFor(*Wrapper, Window);
			TestTrue(TEXT("room for 3 of 7 Wheat: the field is still Grown"), IsFieldInState(Scenario.Field, EFieldState::Grown));
			TestEqual(TEXT("Wheat still 7"), Inventory->GetResourceCount(EResourceType::Wheat), 7);
			TestEqual(TEXT("Seed still 5 (the part that would fit was not credited)"), Inventory->GetResourceCount(EResourceType::Seed), 5);

			// Room for 7: the freeing wakes the idle servant, which harvests the whole yield and replants (SeedCost 1).
			TestTrue(TEXT("free 4 more Wheat"), Inventory->TrySpendResource(EResourceType::Wheat, 4));
			const bool bHarvested = SFT::TickUntil(*Wrapper, [this, &Scenario]() { return IsFieldInState(Scenario.Field, EFieldState::Growing); }, Window);
			TestTrue(TEXT("woken by the freeing: harvested and replanted within MaxWakeDelay + slack (the retry timer is much longer)"), bHarvested);
			TestEqual(TEXT("Wheat: 3 + the whole yield 7"), Inventory->GetResourceCount(EResourceType::Wheat), 10);
			TestEqual(TEXT("Seed: 5 + 2 - 1 replanted"), Inventory->GetResourceCount(EResourceType::Seed), 6);
			TestEqual(TEXT("no drop on the ground"), FieldPlotTest::CountDrops(World), 0);
		});

		// Mutation: the room check is made per entry against the same free slots (each yield type "fits" in the one free slot) -> the
		//           servant harvests after the first release: Wheat 7 appears: red. The slot release not waking the servant -> final red.
		It("Criterion 9: slots contested between yield types: harvested only when two slots are free", [this]()
		{
			if (!RequireWorld() || !UseInventory(2, 10)) { return; }
			TestTrue(TEXT("harness: Stone 3 (slot 0)"), Inventory->TryAddResource(EResourceType::Stone, 3));
			TestTrue(TEXT("harness: Wood 3 (slot 1)"), Inventory->TryAddResource(EResourceType::Wood, 3));
			FServantScenario Scenario;
			if (!BuildServantScenario(Scenario) || !RestServant(Scenario)) { return; }
			const double Window = Scenario.MaxWakeDelay + SFT::TimerSlack;
			TestTrue(TEXT("no slot free: the field is still Grown"), IsFieldInState(Scenario.Field, EFieldState::Grown));

			// One slot freed: Wheat alone or Seed alone would fit, not both (they need a slot each).
			TestTrue(TEXT("free the Stone slot"), Inventory->TrySpendResource(EResourceType::Stone, 3));
			SFT::TickFor(*Wrapper, Window);
			TestTrue(TEXT("one free slot for a two-slot yield: still Grown"), IsFieldInState(Scenario.Field, EFieldState::Grown));
			TestEqual(TEXT("no Wheat credited"), Inventory->GetResourceCount(EResourceType::Wheat), 0);
			TestEqual(TEXT("no Seed credited"), Inventory->GetResourceCount(EResourceType::Seed), 0);

			TestTrue(TEXT("free the Wood slot"), Inventory->TrySpendResource(EResourceType::Wood, 3));
			const bool bHarvested = SFT::TickUntil(*Wrapper, [this, &Scenario]() { return IsFieldInState(Scenario.Field, EFieldState::Growing); }, Window);
			TestTrue(TEXT("two free slots: harvested and replanted within MaxWakeDelay + slack"), bHarvested);
			TestEqual(TEXT("Wheat 7"), Inventory->GetResourceCount(EResourceType::Wheat), 7);
			TestEqual(TEXT("Seed 2 - 1 replanted"), Inventory->GetResourceCount(EResourceType::Seed), 1);
			TestEqual(TEXT("no drop on the ground"), FieldPlotTest::CountDrops(World), 0);
		});
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	Describe("Drops on the ground (criterion 10)", [this]()
	{
		// Mutation: the pickup credits what fits (Wheat 10) or destroys the drop whatever the inventory says -> the valid / count lines red;
		//           a signal is sent on the refusal -> the signal line red.
		It("Criterion 10: a drop that does not fit stays on the ground uncredited", [this]()
		{
			if (!RequireWorld() || !UseInventory(1, 10)) { return; }
			TestTrue(TEXT("harness: Wheat 8 (room 2)"), Inventory->TryAddResource(EResourceType::Wheat, 8));
			// Item 8a: a player pickup tries the hotbar before the inventory. A full bar restores "the player has no room besides the inventory".
			if (!HotbarTest::FillBar(*this, World)) { return; }
			SFT::SpawnPlayer(World, false, 0, 0);
			AActor* Pawn = UGameplayStatics::GetPlayerPawn(World, 0);
			if (!TestNotNull(TEXT("harness: player pawn"), Pawn)) { return; }
			ClearHeard();
			AResourceDrop* Drop = SpawnTestDrop(EResourceType::Wheat, 5);
			if (!TestNotNull(TEXT("drop spawned"), Drop)) { return; }
			const TWeakObjectPtr<AResourceDrop> Weak(Drop);

			SFT::TickFor(*Wrapper, 0.8); // PickupDelay (0.5 s) elapsed
			SimulateOverlap(Drop, Pawn);
			TestTrue(TEXT("the drop is still on the ground"), Weak.IsValid());
			TestEqual(TEXT("nothing credited (no partial credit)"), Inventory->GetResourceCount(EResourceType::Wheat), 8);
			ExpectNoSignal(TEXT("refused pickup"));
		});

		// Mutation: the fit test is off by one (a drop that fits exactly is refused) -> the valid line red; the credit is made twice -> count red.
		It("Criterion 10: a drop that fits exactly is credited once and destroyed", [this]()
		{
			if (!RequireWorld() || !UseInventory(1, 10)) { return; }
			TestTrue(TEXT("harness: Wheat 8 (room 2)"), Inventory->TryAddResource(EResourceType::Wheat, 8));
			// Item 8a: the full bar keeps the inventory as the only place that can take the drop, so the "fits exactly" boundary stays the tested one.
			if (!HotbarTest::FillBar(*this, World)) { return; }
			SFT::SpawnPlayer(World, false, 0, 0);
			AActor* Pawn = UGameplayStatics::GetPlayerPawn(World, 0);
			if (!TestNotNull(TEXT("harness: player pawn"), Pawn)) { return; }
			ClearHeard();
			AResourceDrop* Drop = SpawnTestDrop(EResourceType::Wheat, 2);
			if (!TestNotNull(TEXT("drop spawned"), Drop)) { return; }
			const TWeakObjectPtr<AResourceDrop> Weak(Drop);

			SFT::TickFor(*Wrapper, 0.8);
			SimulateOverlap(Drop, Pawn);
			TestFalse(TEXT("the drop was picked up"), Weak.IsValid());
			TestEqual(TEXT("credited: Wheat 10"), Inventory->GetResourceCount(EResourceType::Wheat), 10);
			TestEqual(TEXT("one signal"), Listener->Changes.Num(), 1);
		});

		// Mutation (the critical one for the pickup): the pickup accepts any pawn (the former "has a counter" test is gone) -> the enemy
		//           stand-in or the servant takes the loot: the valid / count lines red. The final control proves the drop WAS pickable.
		It("Criterion 10: a pawn that is not player controlled (enemy stand-in servant) does not pick a drop up the player does", [this]()
		{
			if (!RequireWorld() || !UseInventory(3, 10)) { return; }
			// Item 8a: with a full bar the player's pickup of the control line lands in the inventory (the asserted place), and a wrongly
			// accepted drop of the enemy would land there too.
			if (!HotbarTest::FillBar(*this, World)) { return; }
			SFT::SpawnPlayer(World, false, 0, 0);
			AActor* PlayerPawn = UGameplayStatics::GetPlayerPawn(World, 0);
			FActorSpawnParameters Params;
			Params.Name = FName(TEXT("EnemyStandIn"));
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			ADefaultPawn* Enemy = World->SpawnActor<ADefaultPawn>(ADefaultPawn::StaticClass(), FTransform(FVector(0.0, 0.0, 5000.0)), Params);
			AServant* Servant = SFT::SpawnServant(World, TEXT("PickupServant"), FVector(0.0, 0.0, 100.0));
			if (!TestTrue(TEXT("harness: player pawn, enemy stand-in and servant"), PlayerPawn != nullptr && Enemy != nullptr && Servant != nullptr)) { return; }
			TestFalse(TEXT("harness: the stand-in is not player controlled"), Enemy->IsPlayerControlled());
			ClearHeard();
			AResourceDrop* Drop = SpawnTestDrop(EResourceType::Wheat, 4);
			if (!TestNotNull(TEXT("drop spawned"), Drop)) { return; }
			const TWeakObjectPtr<AResourceDrop> Weak(Drop);

			SFT::TickFor(*Wrapper, 0.8);
			SimulateOverlap(Drop, Enemy);
			SimulateOverlap(Drop, Servant);
			TestTrue(TEXT("the drop survived the non-player contacts"), Weak.IsValid());
			TestEqual(TEXT("nothing credited"), Inventory->GetResourceCount(EResourceType::Wheat), 0);
			ExpectNoSignal(TEXT("non-player contacts"));

			SimulateOverlap(Drop, PlayerPawn);
			TestFalse(TEXT("control: the player picks it up"), Weak.IsValid());
			TestEqual(TEXT("control: credited 4"), Inventory->GetResourceCount(EResourceType::Wheat), 4);
		});
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// Decision of the designer: a refused drop stays under the player's feet and is picked up as soon as room is made, WITHOUT a new overlap.
	// Overlaps are simulated by broadcasting the mesh delegates (the test drops have no mesh asset, hence no real contact): a drop that
	// tracks the player through GetOverlappingActors instead of the overlap events would not see the simulated overlap (a real contact would need a mesh asset with collision, which a test world lacks).
	Describe("Refused drops are retried while the player stands on them (criterion 10 bis)", [this]()
	{
		// Full inventory (one slot, Wheat 10), a player pawn, listener cleared. Returns the player pawn.
		auto SetupFull = [this]() -> AActor*
		{
			if (!UseInventory(1, 10)) { return nullptr; }
			TestTrue(TEXT("harness: Wheat 10 (inventory full)"), Inventory->TryAddResource(EResourceType::Wheat, 10));
			// Item 8a: the bar is full too ("everything full"): the retries below are about the inventory room only.
			if (!HotbarTest::FillBar(*this, World)) { return nullptr; }
			SFT::SpawnPlayer(World, false, 0, 0);
			AActor* Pawn = UGameplayStatics::GetPlayerPawn(World, 0);
			TestNotNull(TEXT("harness: player pawn"), Pawn);
			ClearHeard();
			return Pawn;
		};
		auto EndOverlap = [this](AResourceDrop* Drop, AActor* Other)
		{
			UStaticMeshComponent* Mesh = BaseInventorySpecPrivate::ReadDropMesh(Drop);
			if (TestNotNull(TEXT("harness: mesh readable"), Mesh) && Other != nullptr)
			{
				Mesh->OnComponentEndOverlap.Broadcast(Mesh, Other, Cast<UPrimitiveComponent>(Other->GetRootComponent()), 0);
			}
		};

		// Mutation: no retry on inventory changes (the drop waits for a new overlap) -> still on the ground after the spend: red;
		//           the retry credits what fits (Wheat 8 after a spend of 2) or credits before the whole drop fits -> red;
		//           the drop is credited twice (retry plus a later one) or not destroyed -> the later counts / valid lines red.
		It("A refused drop under a standing player is picked up whole once room is spent and only once", [this, SetupFull]()
		{
			if (!RequireWorld()) { return; }
			AActor* Pawn = SetupFull();
			if (Pawn == nullptr) { return; }
			AResourceDrop* Drop = SpawnTestDrop(EResourceType::Wheat, 4);
			if (!TestNotNull(TEXT("drop spawned"), Drop)) { return; }
			const TWeakObjectPtr<AResourceDrop> Weak(Drop);
			SFT::TickFor(*Wrapper, 0.8); // PickupDelay elapsed
			SimulateOverlap(Drop, Pawn);
			SFT::TickFor(*Wrapper, 0.3);
			TestTrue(TEXT("refused: the drop stays"), Weak.IsValid());
			TestEqual(TEXT("nothing credited"), Inventory->GetResourceCount(EResourceType::Wheat), 10);
			ExpectNoSignal(TEXT("refused pickup"));

			TestTrue(TEXT("spend 2: room 2 < 4"), Inventory->TrySpendResource(EResourceType::Wheat, 2));
			SFT::TickFor(*Wrapper, 0.3);
			TestTrue(TEXT("not enough room: the drop stays"), Weak.IsValid());
			TestEqual(TEXT("Wheat 8: no partial credit"), Inventory->GetResourceCount(EResourceType::Wheat), 8);

			TestTrue(TEXT("spend 2 more: room 4"), Inventory->TrySpendResource(EResourceType::Wheat, 2));
			SFT::TickFor(*Wrapper, 0.3); // no new overlap is simulated
			TestFalse(TEXT("room made: the drop was picked up without a new overlap"), Weak.IsValid());
			TestEqual(TEXT("credited in full: 6 + 4"), Inventory->GetResourceCount(EResourceType::Wheat), 10);

			TestTrue(TEXT("spend 4 again"), Inventory->TrySpendResource(EResourceType::Wheat, 4));
			SFT::TickFor(*Wrapper, 0.5);
			TestEqual(TEXT("picked up once only: no second credit"), Inventory->GetResourceCount(EResourceType::Wheat), 6);
		});

		// Mutation: the retry only listens to spends, not to slot removals (hotbar extraction) -> still on the ground: red.
		It("A refused drop is also picked up when room comes from TryRemoveFromSlot", [this, SetupFull]()
		{
			if (!RequireWorld()) { return; }
			AActor* Pawn = SetupFull();
			if (Pawn == nullptr) { return; }
			AResourceDrop* Drop = SpawnTestDrop(EResourceType::Wheat, 4);
			if (!TestNotNull(TEXT("drop spawned"), Drop)) { return; }
			const TWeakObjectPtr<AResourceDrop> Weak(Drop);
			SFT::TickFor(*Wrapper, 0.8);
			SimulateOverlap(Drop, Pawn);
			TestTrue(TEXT("refused: the drop stays"), Weak.IsValid());

			FInventorySlot Out;
			TestTrue(TEXT("remove 4 from slot 0"), Inventory->TryRemoveFromSlot(0, 4, Out));
			SFT::TickFor(*Wrapper, 0.3);
			TestFalse(TEXT("picked up after the removal"), Weak.IsValid());
			TestEqual(TEXT("credited in full"), Inventory->GetResourceCount(EResourceType::Wheat), 10);
		});

		// Mutation: the retry hands the drop to any overlapping pawn (the pickup rule is not re-applied) -> the enemy takes it: red.
		It("A non-player pawn standing on a refused drop never picks it up even when room is made", [this, SetupFull]()
		{
			if (!RequireWorld()) { return; }
			if (SetupFull() == nullptr) { return; }
			FActorSpawnParameters Params;
			Params.Name = FName(TEXT("StandingEnemyStandIn"));
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			ADefaultPawn* Enemy = World->SpawnActor<ADefaultPawn>(ADefaultPawn::StaticClass(), FTransform(FVector(0.0, 0.0, 5000.0)), Params);
			if (!TestNotNull(TEXT("harness: enemy stand-in"), Enemy)) { return; }
			AResourceDrop* Drop = SpawnTestDrop(EResourceType::Wheat, 4);
			if (!TestNotNull(TEXT("drop spawned"), Drop)) { return; }
			const TWeakObjectPtr<AResourceDrop> Weak(Drop);
			SFT::TickFor(*Wrapper, 0.8);
			SimulateOverlap(Drop, Enemy);
			TestTrue(TEXT("harness: it is not credited while full"), Weak.IsValid());

			TestTrue(TEXT("make room"), Inventory->TrySpendResource(EResourceType::Wheat, 10));
			SFT::TickFor(*Wrapper, 0.5);
			TestTrue(TEXT("the enemy did not pick the drop up"), Weak.IsValid());
			TestEqual(TEXT("nothing credited: the inventory is empty"), Inventory->GetResourceCount(EResourceType::Wheat), 0);
		});

		// Mutation: the pawn that left is still remembered (no EndOverlap handling) -> the drop is picked up from afar: red;
		//           a new contact no longer works after leaving -> the control line red.
		It("A player who left the drop does not pick it up when room is made but can on a new contact", [this, SetupFull, EndOverlap]()
		{
			if (!RequireWorld()) { return; }
			AActor* Pawn = SetupFull();
			if (Pawn == nullptr) { return; }
			AResourceDrop* Drop = SpawnTestDrop(EResourceType::Wheat, 4);
			if (!TestNotNull(TEXT("drop spawned"), Drop)) { return; }
			const TWeakObjectPtr<AResourceDrop> Weak(Drop);
			SFT::TickFor(*Wrapper, 0.8);
			SimulateOverlap(Drop, Pawn);
			EndOverlap(Drop, Pawn);

			TestTrue(TEXT("make room"), Inventory->TrySpendResource(EResourceType::Wheat, 4));
			SFT::TickFor(*Wrapper, 0.5);
			TestTrue(TEXT("the player left: the drop stays"), Weak.IsValid());
			TestEqual(TEXT("nothing credited"), Inventory->GetResourceCount(EResourceType::Wheat), 6);

			SimulateOverlap(Drop, Pawn);
			TestFalse(TEXT("control: a new contact picks it up"), Weak.IsValid());
			TestEqual(TEXT("credited 6 + 4"), Inventory->GetResourceCount(EResourceType::Wheat), 10);
		});

		// Mutation: the destroyed pawn is dereferenced or still served -> crash / the drop is credited: red.
		It("A destroyed player pawn does not pick up a refused drop", [this, SetupFull]()
		{
			if (!RequireWorld()) { return; }
			AActor* Pawn = SetupFull();
			if (Pawn == nullptr) { return; }
			AResourceDrop* Drop = SpawnTestDrop(EResourceType::Wheat, 4);
			if (!TestNotNull(TEXT("drop spawned"), Drop)) { return; }
			const TWeakObjectPtr<AResourceDrop> Weak(Drop);
			SFT::TickFor(*Wrapper, 0.8);
			SimulateOverlap(Drop, Pawn);
			Pawn->Destroy();
			SFT::TickFor(*Wrapper, 0.1);

			TestTrue(TEXT("make room"), Inventory->TrySpendResource(EResourceType::Wheat, 4));
			SFT::TickFor(*Wrapper, 0.5);
			TestTrue(TEXT("no pawn left: the drop stays"), Weak.IsValid());
			TestEqual(TEXT("nothing credited"), Inventory->GetResourceCount(EResourceType::Wheat), 6);
		});

		// Mutation: each waiting drop checks the room against the stock BEFORE the others are credited (all three served: Wheat 22) -> the
		//           capacity line red; a drop is lost or credited partially -> the counts / remaining-drop lines red.
		It("Several waiting drops are served without ever exceeding the capacity", [this, SetupFull]()
		{
			if (!RequireWorld()) { return; }
			AActor* Pawn = SetupFull();
			if (Pawn == nullptr) { return; }
			TArray<TWeakObjectPtr<AResourceDrop>> Drops;
			for (int32 Index = 0; Index < 3; ++Index)
			{
				AResourceDrop* Drop = SpawnTestDrop(EResourceType::Wheat, 4);
				if (!TestNotNull(TEXT("drop spawned"), Drop)) { return; }
				Drops.Add(Drop);
			}
			SFT::TickFor(*Wrapper, 0.8);
			for (const TWeakObjectPtr<AResourceDrop>& Drop : Drops) { SimulateOverlap(Drop.Get(), Pawn); }
			TestEqual(TEXT("all three refused: nothing credited"), Inventory->GetResourceCount(EResourceType::Wheat), 10);

			TestTrue(TEXT("empty the inventory (room 10)"), Inventory->TrySpendResource(EResourceType::Wheat, 10));
			SFT::TickFor(*Wrapper, 0.5);
			int32 Remaining = 0;
			for (const TWeakObjectPtr<AResourceDrop>& Drop : Drops) { Remaining += Drop.IsValid() ? 1 : 0; }
			TestEqual(TEXT("two drops fit (4 + 4) and one stays"), Remaining, 1);
			TestEqual(TEXT("credited 8 and never above the capacity 10"), Inventory->GetResourceCount(EResourceType::Wheat), 8);

			TestTrue(TEXT("spend 8"), Inventory->TrySpendResource(EResourceType::Wheat, 8));
			SFT::TickFor(*Wrapper, 0.5);
			Remaining = 0;
			for (const TWeakObjectPtr<AResourceDrop>& Drop : Drops) { Remaining += Drop.IsValid() ? 1 : 0; }
			TestEqual(TEXT("the last one is served"), Remaining, 0);
			TestEqual(TEXT("credited 4"), Inventory->GetResourceCount(EResourceType::Wheat), 4);
		});
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	Describe("Cauldron on the shared inventory (criterion 10)", [this]()
	{
		// Mutation: the cauldron reads a counter somewhere other than the shared inventory -> nothing is spent / brewed: red;
		//           the ingredients are spent without the stock check, or partly (Wheat 2 -> 0 while Idle) -> the Idle / Wheat lines red;
		//           the output is delivered at the end of the brew instead of on collection -> the "Potion still 0" line red.
		It("Criterion 10: the cauldron spends its ingredients from the shared inventory only when it can afford them", [this]()
		{
			if (!RequireWorld() || !UseInventory(2, 10)) { return; }
			FCauldronRecipe Recipe;
			Recipe.Ingredients.Add(EResourceType::Wheat, 3);
			Recipe.OutputType = EResourceType::Potion;
			Recipe.OutputAmount = 1;
			Recipe.BrewDuration = 0.5f;
			ACauldron* Cauldron = SpawnCauldron(Recipe);
			AActor* Player = FieldPlotTest::SpawnPlainActor(World, TEXT("CauldronInteractor"));
			if (Cauldron == nullptr || !TestNotNull(TEXT("harness: interactor"), Player)) { return; }
			TestTrue(TEXT("harness: Wheat 2 (recipe needs 3)"), Inventory->TryAddResource(EResourceType::Wheat, 2));
			ClearHeard();

			// The brew is started by TryStartRecipe (the recipe menu's choice); OnInteract only collects a Ready cauldron.
			TestFalse(TEXT("cannot afford: refused"), Cauldron->TryStartRecipe(0));
			TestTrue(TEXT("cannot afford: the cauldron stays Idle"), IsCauldronIn(Cauldron, ECauldronState::Idle));
			TestEqual(TEXT("nothing was spent"), Inventory->GetResourceCount(EResourceType::Wheat), 2);
			ExpectNoSignal(TEXT("unaffordable recipe"));

			TestTrue(TEXT("harness: Wheat 3"), Inventory->TryAddResource(EResourceType::Wheat, 1));
			TestTrue(TEXT("affordable: accepted"), Cauldron->TryStartRecipe(0));
			TestTrue(TEXT("affordable: Brewing"), IsCauldronIn(Cauldron, ECauldronState::Brewing));
			TestEqual(TEXT("the ingredients left the shared inventory"), Inventory->GetResourceCount(EResourceType::Wheat), 0);

			SFT::TickFor(*Wrapper, 0.5 + SFT::TimerSlack);
			TestTrue(TEXT("brew finished: Ready"), IsCauldronIn(Cauldron, ECauldronState::Ready));
			TestEqual(TEXT("the output is delivered on collection, not before"), Inventory->GetResourceCount(EResourceType::Potion), 0);

			IInteractable::Execute_OnInteract(Cauldron, Player);
			TestEqual(TEXT("collected: Potion 1 in the shared inventory"), Inventory->GetResourceCount(EResourceType::Potion), 1);
			TestFalse(TEXT("the cauldron is not Ready any more"), IsCauldronIn(Cauldron, ECauldronState::Ready));
		});

		// Mutation (the critical one for the cauldron): the result of the credit is ignored (the cauldron returns to Idle and the Potion
		//           is lost) -> the Ready line or the final Potion line red; the output is credited partially -> the count lines red.
		It("Criterion 10: an output that does not fit leaves the cauldron Ready and nothing is lost", [this]()
		{
			if (!RequireWorld() || !UseInventory(1, 10)) { return; }
			FCauldronRecipe Recipe;
			Recipe.Ingredients.Add(EResourceType::Wheat, 3);
			Recipe.OutputType = EResourceType::Potion;
			Recipe.OutputAmount = 1;
			Recipe.BrewDuration = 0.5f;
			ACauldron* Cauldron = SpawnCauldron(Recipe);
			AActor* Player = FieldPlotTest::SpawnPlainActor(World, TEXT("CauldronInteractor2"));
			if (Cauldron == nullptr || !TestNotNull(TEXT("harness: interactor"), Player)) { return; }
			TestTrue(TEXT("harness: Wheat 3 in the only slot"), Inventory->TryAddResource(EResourceType::Wheat, 3));

			TestTrue(TEXT("harness: the brew is accepted"), Cauldron->TryStartRecipe(0));
			TestTrue(TEXT("harness: Brewing (the slot is free again)"), IsCauldronIn(Cauldron, ECauldronState::Brewing));
			TestTrue(TEXT("Stone takes the only slot while it brews"), Inventory->TryAddResource(EResourceType::Stone, 1));
			SFT::TickFor(*Wrapper, 0.5 + SFT::TimerSlack);
			TestTrue(TEXT("harness: Ready"), IsCauldronIn(Cauldron, ECauldronState::Ready));
			ClearHeard();

			IInteractable::Execute_OnInteract(Cauldron, Player);
			TestTrue(TEXT("no room for the Potion: still Ready"), IsCauldronIn(Cauldron, ECauldronState::Ready));
			TestEqual(TEXT("no Potion credited"), Inventory->GetResourceCount(EResourceType::Potion), 0);
			TestEqual(TEXT("Stone untouched"), Inventory->GetResourceCount(EResourceType::Stone), 1);
			ExpectNoSignal(TEXT("refused collection"));

			TestTrue(TEXT("free the slot"), Inventory->TrySpendResource(EResourceType::Stone, 1));
			IInteractable::Execute_OnInteract(Cauldron, Player);
			TestEqual(TEXT("the Potion was kept and is collected now"), Inventory->GetResourceCount(EResourceType::Potion), 1);
			TestFalse(TEXT("the cauldron is not Ready any more"), IsCauldronIn(Cauldron, ECauldronState::Ready));
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
