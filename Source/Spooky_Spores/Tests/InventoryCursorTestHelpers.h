// Shared helpers of the inventory manipulation Automation Specs (see documentation-technique.md, sections 4 "UInventoryCursorSubsystem" and 15).
// UHT does not accept a UCLASS inside #if WITH_DEV_AUTOMATION_TESTS: the classes below are compiled in every configuration,
// NotBlueprintable, never used by the game (same approach as HotbarUITestHelpers.h).
//
// - UCursorThrowListener: records OnItemThrown (a dynamic delegate can only call a UFUNCTION). Also what makes a throw "listened to".
// - ATestCursorController: opens the protected input handlers of the controller (what the Input Actions of the inventory tab trigger).
// - UTestCursorScreenWidget: UInventoryScreenWidget with the protected NativeTick / NativeOnMouseButtonDown opened, and the
//   CreateCursorVisual test seam (CreateWidget returns nullptr without LocalPlayer) providing a recording UTestItemDragVisualWidget.
// - ATestThrowCharacter (DropClass set) and ATestNoDropCharacter (DropClass left empty): concrete Characters (the real one is abstract).
// - CursorTest::FFixture: a test world with BeginPlay done, the three subsystems found, a small empty inventory and the default bar
//   (Staff at index 7, Remote at index 8). The throw listener is NOT bound by default: binding it is what makes a throw acceptable (Listen()).

#pragma once

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "Core/Character/Spooky_SporesCharacter.h"
#include "Inventory/BaseInventorySubsystem.h"
#include "Inventory/HotbarSubsystem.h"
#include "Inventory/InventoryCursorSubsystem.h"
#include "Resources/ResourceDrop.h"
#include "Resources/ResourceTypes.h"
#include "Tests/PlayerUITestHelpers.h"
#include "Tests/InventoryUITestHelpers.h"
#include "Tests/HotbarUITestHelpers.h"
#include "Tests/HotbarTestHelpers.h"
#include "UI/InventoryScreenWidget.h"
#include "UI/ItemDragVisualWidget.h"
#include "InputActionValue.h"
#include "Input/Events.h"
#include "Layout/Geometry.h"
#include "Engine/World.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Tests/AutomationCommon.h"
#endif
#include "InventoryCursorTestHelpers.generated.h"

UCLASS(NotBlueprintable, NotBlueprintType, HideDropdown)
class UCursorThrowListener : public UObject
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	UFUNCTION()
	void HandleThrown(EResourceType Type, int32 Amount)
	{
		Types.Add(Type);
		Amounts.Add(Amount);
	}

	int32 Num() const { return Types.Num(); }

	int32 TotalOf(EResourceType Type) const
	{
		int32 Total = 0;
		for (int32 Index = 0; Index < Types.Num(); ++Index)
		{
			Total += (Types[Index] == Type) ? Amounts[Index] : 0;
		}
		return Total;
	}

// -----------PROPERTIES-----------
public:
	// One entry per OnItemThrown, in order. Not UPROPERTY on purpose: owned by the test.
	TArray<EResourceType> Types;
	TArray<int32> Amounts;
};

UCLASS(NotBlueprintable, NotPlaceable, Transient, HideDropdown)
class ATestCursorController : public ATestUIPlayerController
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	// Keys 1 to 9 of the inventory tab: the action value is the key number.
	void PressHotbarSwap(float KeyNumber) { HandleHotbarSwapInput(FInputActionValue(KeyNumber)); }
	void PressDropOne() { HandleDropOneInput(); }
	void PressDropStack() { HandleDropStackInput(); }
};

UCLASS(NotBlueprintable, NotBlueprintType, HideDropdown)
class UTestCursorScreenWidget : public UTestInventoryScreenWidget
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	// A test world has no LocalPlayer: the screen reports the controller given by the test as its owner.
	virtual APlayerController* GetOwningPlayer() const override
	{
		return TestOwner.Get();
	}

	void CallNativeTick()
	{
		NativeTick(FGeometry(), 0.016f);
	}

	FReply CallNativeMouseButtonDown(const FKey& Button)
	{
		TSet<FKey> Pressed;
		Pressed.Add(Button);
		const FPointerEvent Event(0u, FVector2D::ZeroVector, FVector2D::ZeroVector, Pressed, Button, 0.0f, FModifierKeysState());
		return NativeOnMouseButtonDown(FGeometry(), Event);
	}

	// The visual the screen created through the seam (null before the first tick that needs it).
	UTestItemDragVisualWidget* GetTestVisual() const
	{
		return Cast<UTestItemDragVisualWidget>(MadeVisual.Get());
	}

protected:
	// Same contract as the real one (nullptr without class or without owner), made with NewObject and collapsed like the real one.
	virtual UItemDragVisualWidget* CreateCursorVisual() override
	{
		APlayerController* VisualOwner = GetOwningPlayer();
		if (*CursorVisualClass == nullptr || VisualOwner == nullptr)
		{
			return nullptr;
		}
		++CreateCalls;
		MadeVisual = NewObject<UItemDragVisualWidget>(VisualOwner, *CursorVisualClass, NAME_None, RF_Transient);
		if (MadeVisual != nullptr)
		{
			MadeVisual->SetVisibility(ESlateVisibility::Collapsed);
		}
		return MadeVisual;
	}

// -----------PROPERTIES-----------
public:
	TWeakObjectPtr<APlayerController> TestOwner;

	int32 CreateCalls = 0;

private:
	UPROPERTY(Transient)
	TObjectPtr<UItemDragVisualWidget> MadeVisual = nullptr;
};

UCLASS(NotBlueprintable, NotPlaceable, Transient, HideDropdown)
class ATestThrowCharacter : public ASpooky_SporesCharacter
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	// DropClass is read at BeginPlay: it must be set before (here, in the constructor), hence a class of its own.
	ATestThrowCharacter()
	{
		DropClass = AResourceDrop::StaticClass();
	}
};

UCLASS(NotBlueprintable, NotPlaceable, Transient, HideDropdown)
class ATestNoDropCharacter : public ASpooky_SporesCharacter
{
	GENERATED_BODY()
};

#if WITH_DEV_AUTOMATION_TESTS

namespace CursorTest
{
	inline FString Text(const FHotbarSlot& Slot)
	{
		switch (Slot.Kind)
		{
		case EHotbarItemKind::Resource:
			return FString::Printf(TEXT("%s x%d"), *StaticEnum<EResourceType>()->GetNameStringByValue(static_cast<int64>(Slot.Type)), Slot.Amount);
		case EHotbarItemKind::Remote: return FString(TEXT("Remote"));
		case EHotbarItemKind::Staff: return FString(TEXT("Staff"));
		default: return FString(TEXT("empty"));
		}
	}

	inline bool SameSlot(const FHotbarSlot& A, const FHotbarSlot& B)
	{
		return A.Kind == B.Kind && (A.Kind != EHotbarItemKind::Resource || (A.Type == B.Type && A.Amount == B.Amount));
	}

	// Amount <= 0 means "expected empty".
	inline bool IsResource(const FHotbarSlot& Slot, EResourceType Type, int32 Amount)
	{
		if (Amount <= 0)
		{
			return Slot.Kind == EHotbarItemKind::Empty;
		}
		return Slot.Kind == EHotbarItemKind::Resource && Slot.Type == Type && Slot.Amount == Amount;
	}

	inline void ExpectSlot(FAutomationTestBase& Test, const FString& What, const FHotbarSlot& Actual, EResourceType Type, int32 Amount)
	{
		FHotbarSlot Wanted;
		if (Amount > 0)
		{
			Wanted.Kind = EHotbarItemKind::Resource;
			Wanted.Type = Type;
			Wanted.Amount = Amount;
		}
		Test.TestTrue(FString::Printf(TEXT("%s: expected %s, found %s"), *What, *Text(Wanted), *Text(Actual)), IsResource(Actual, Type, Amount));
	}

	// Both containers and the held stack, to check that a refused operation changed nothing at all.
	struct FSnapshot
	{
		TArray<FHotbarSlot> Inv;
		TArray<FHotbarSlot> Bar;
		FHotbarSlot Cursor;
	};

	struct FFixture
	{
		TUniquePtr<FTestWorldWrapper> Wrapper;
		UWorld* World = nullptr;
		UBaseInventorySubsystem* Inventory = nullptr;
		UHotbarSubsystem* Hotbar = nullptr;
		UInventoryCursorSubsystem* Cursor = nullptr;
		TStrongObjectPtr<UCursorThrowListener> Thrown;
		bool bListening = false;
		// Everything a test creates (widgets...) lives until End.
		TArray<TStrongObjectPtr<UObject>> Keep;

		bool Begin(FAutomationTestBase& Test, int32 SlotCount, int32 StackMax)
		{
			Wrapper = MakeUnique<FTestWorldWrapper>();
			if (!Wrapper->CreateTestWorld(EWorldType::Game) || !Wrapper->BeginPlayInTestWorld())
			{
				Test.AddError(TEXT("Test world unavailable: harness problem, the assertions of this test did not run."));
				return false;
			}
			World = Wrapper->GetTestWorld();
			Inventory = World->GetSubsystem<UBaseInventorySubsystem>();
			Hotbar = World->GetSubsystem<UHotbarSubsystem>();
			Cursor = World->GetSubsystem<UInventoryCursorSubsystem>();
			if (!Test.TestTrue(TEXT("harness: the world has the inventory, the hotbar and the inventory cursor"),
			                   Inventory != nullptr && Hotbar != nullptr && Cursor != nullptr))
			{
				return false;
			}
			Inventory->Configure(SlotCount, StackMax, TMap<EResourceType, int32>());
			Thrown.Reset(NewObject<UCursorThrowListener>(GetTransientPackage()));
			return true;
		}

		void End()
		{
			if (Cursor != nullptr && Thrown.IsValid())
			{
				Cursor->OnItemThrown.RemoveAll(Thrown.Get());
			}
			Thrown.Reset();
			Keep.Reset();
			Cursor = nullptr;
			Hotbar = nullptr;
			Inventory = nullptr;
			Wrapper.Reset();
			World = nullptr;
			bListening = false;
		}

		// Somebody listens to OnItemThrown: a throw becomes acceptable.
		void Listen()
		{
			if (!bListening)
			{
				Cursor->OnItemThrown.AddDynamic(Thrown.Get(), &UCursorThrowListener::HandleThrown);
				bListening = true;
			}
		}

		// The bar slots are filled first (they need a free scratch inventory slot), then the inventory.
		bool PutInv(FAutomationTestBase& Test, EResourceType Type, int32 Amount, int32 Index) const
		{
			return HotbarTest::PutInInventory(Test, World, Type, Amount, Index);
		}

		bool PutBar(FAutomationTestBase& Test, EResourceType Type, int32 Amount, int32 Index) const
		{
			return HotbarTest::PutInHotbar(Test, World, Type, Amount, Index);
		}

		FHotbarSlot Read(EItemContainer Container, int32 Index) const
		{
			FHotbarSlot Slot;
			Hotbar->ReadContainerSlot(Container, Index, Slot);
			return Slot;
		}

		// Inventory + bar + held stack + what was thrown: what must never change by itself.
		int32 TotalOf(EResourceType Type) const
		{
			const FHotbarSlot Held = Cursor->GetCursorStack();
			return Hotbar->GetPlayerResourceCount(Type) + ((Held.Kind == EHotbarItemKind::Resource && Held.Type == Type) ? Held.Amount : 0)
				+ Thrown->TotalOf(Type);
		}

		FSnapshot Capture() const
		{
			FSnapshot Snapshot;
			for (int32 Index = 0; Index < Inventory->GetSlots().Num(); ++Index)
			{
				Snapshot.Inv.Add(Read(EItemContainer::Inventory, Index));
			}
			for (int32 Index = 0; Index < Hotbar->GetSlotCount(); ++Index)
			{
				Snapshot.Bar.Add(Read(EItemContainer::Hotbar, Index));
			}
			Snapshot.Cursor = Cursor->GetCursorStack();
			return Snapshot;
		}

		void ExpectSame(FAutomationTestBase& Test, const FString& What, const FSnapshot& Before) const
		{
			const FSnapshot Now = Capture();
			if (!Test.TestTrue(*FString::Printf(TEXT("%s: the containers keep their size"), *What), Now.Inv.Num() == Before.Inv.Num() && Now.Bar.Num() == Before.Bar.Num()))
			{
				return;
			}
			for (int32 Index = 0; Index < Now.Inv.Num(); ++Index)
			{
				Test.TestTrue(*FString::Printf(TEXT("%s: inventory slot %d unchanged (was %s, now %s)"), *What, Index, *Text(Before.Inv[Index]), *Text(Now.Inv[Index])),
				              SameSlot(Before.Inv[Index], Now.Inv[Index]));
			}
			for (int32 Index = 0; Index < Now.Bar.Num(); ++Index)
			{
				Test.TestTrue(*FString::Printf(TEXT("%s: bar slot %d unchanged (was %s, now %s)"), *What, Index, *Text(Before.Bar[Index]), *Text(Now.Bar[Index])),
				              SameSlot(Before.Bar[Index], Now.Bar[Index]));
			}
			Test.TestTrue(*FString::Printf(TEXT("%s: held stack unchanged (was %s, now %s)"), *What, *Text(Before.Cursor), *Text(Now.Cursor)),
			              SameSlot(Before.Cursor, Now.Cursor));
		}
	};

	// Forces UWorld::bIsTearingDown for the lifetime of the guard and restores it on every exit path (a failing test cannot leave it set).
	struct FCursorTearingDownGuard
	{
		explicit FCursorTearingDownGuard(UWorld* InWorld)
			: TestWorld(InWorld)
			, bPrevious(InWorld->bIsTearingDown != 0)
		{
			TestWorld->bIsTearingDown = true;
		}

		~FCursorTearingDownGuard()
		{
			TestWorld->bIsTearingDown = bPrevious;
		}

		FCursorTearingDownGuard(const FCursorTearingDownGuard&) = delete;
		FCursorTearingDownGuard& operator=(const FCursorTearingDownGuard&) = delete;

	private:
		UWorld* TestWorld = nullptr;
		bool bPrevious = false;
	};
}

#endif // WITH_DEV_AUTOMATION_TESTS
