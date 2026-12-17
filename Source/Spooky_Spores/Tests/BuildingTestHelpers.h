// Shared helpers of the construction Automation Specs (docs/specs/construction-bar.md, pass 14a, removed at merge).
// Written from the spec and the public headers only: no .cpp of Building/ or Base/BaseZone was read.
// UHT does not accept a UCLASS inside #if WITH_DEV_AUTOMATION_TESTS: the classes below are compiled in every configuration,
// NotBlueprintable, never used by the game (same approach as ItemUseTestHelpers.h).
//
// - UTestBuildingCatalog: UBuildingCatalog with public setters (the real tables are protected UPROPERTYs).
// - ATestBuildingPawn: a pawn with a Pawn-preset capsule (what "a servant or the player on the footprint" is for the overlap test).
// - ATestBuildingDecor: a static BlockAll box (a tree or a rock: the spec says decor does not block a placement).
// - BuildingTest::FRig: base zone + catalog + inventory + hotbar + building subsystem of a given world, and the stock helpers.
//
// Pass 14b (placement mode, bar, inputs; written from the spec and the public headers only, no .cpp of Building/, UI/BuildBarWidget or the
// player controller was read):
// - UTestBuildPlacementComponent: UBuildPlacementComponent with the cursor ray under the test's control (GetCursorRay is the spec's test seam)
//   and public setters of the protected settings (they must be set before BeginPlay, i.e. before RegisterComponent).
// - UTestBuildModeListener: records OnModeChanged (a dynamic delegate can only call a UFUNCTION).
// - ATestBuildController: ATestUIPlayerController that records ApplyCursorCaptureHide (the spec's cursor seam) and receives the input actions.
// - UTestBuildBarWidget: UBuildBarWidget is Abstract; this subclass intercepts the two BlueprintImplementableEvents by name (ProcessEvent).
//
// Pass 14c (repair mode; same rule, spec and public headers only):
// - UTestBuildPlacementComponent::SetHealthOverlay, UTestRepairHoverListener (records OnRepairHoverChanged), UTestBuildBarWidget intercepts
//   OnRepairHoverChanged too.
// - UTestCountingPlacement + ATestRoutingController: the controller's BuildPlacement component is swapped (FObjectInitializer constructor) for one
//   that counts the four forwarded inputs.
//
// Names of the BuildingTest namespace are prefixed by the domain on purpose: the unity build shares anonymous namespaces and statics.

#pragma once

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "Base/BaseZone.h"
#include "Base/BaseZoneSubsystem.h"
#include "Building/Building.h"
#include "Building/BuildGrid.h"
#include "Building/BuildingCatalog.h"
#include "Building/BuildingSubsystem.h"
#include "Building/BuildPlacementComponent.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "InputAction.h"
#include "Materials/MaterialInterface.h"
#include "Tests/PlayerUITestHelpers.h"
#include "UI/BuildBarWidget.h"
#include "UObject/UnrealType.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "GameFramework/DamageType.h"
#include "GameFramework/Pawn.h"
#include "Health/HealthComponent.h"
#include "Inventory/BaseInventorySubsystem.h"
#include "Inventory/HotbarSubsystem.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/OutputDevice.h"
#include "Misc/OutputDeviceRedirector.h"
#include "Resources/ResourceDrop.h"
#include "Resources/ResourceTypes.h"
#include "Tests/EnemyTestHelpers.h"
#include "Tests/HotbarTestHelpers.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"
#include "BuildingTestHelpers.generated.h"

UCLASS(NotBlueprintable, NotBlueprintType, HideDropdown)
class UTestBuildingCatalog : public UBuildingCatalog
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	void AddEntry(const FBuildingEntry& Entry) { Entries.Add(Entry); }

	void SetGrid(float InCellSize, float InPathLockHalfWidth, float InOverlapHalfHeight)
	{
		CellSize = InCellSize;
		PathLockHalfWidth = InPathLockHalfWidth;
		OverlapHalfHeight = InOverlapHalfHeight;
	}
};

UCLASS(NotBlueprintable, NotPlaceable, Transient, HideDropdown)
class ATestBuildingPawn : public APawn
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	ATestBuildingPawn()
	{
		Capsule = CreateDefaultSubobject<UCapsuleComponent>(TEXT("BuildingTestCapsule"));
		Capsule->InitCapsuleSize(34.0f, 88.0f);
		Capsule->SetCollisionProfileName(TEXT("Pawn"));
		SetRootComponent(Capsule);
	}

// -----------PROPERTIES-----------
public:
	UPROPERTY()
	TObjectPtr<UCapsuleComponent> Capsule;
};

UCLASS(NotBlueprintable, NotPlaceable, Transient, HideDropdown)
class ATestBuildingDecor : public AActor
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	ATestBuildingDecor()
	{
		Box = CreateDefaultSubobject<UBoxComponent>(TEXT("BuildingTestDecorBox"));
		Box->SetBoxExtent(FVector(40.0, 40.0, 40.0));
		Box->SetCollisionProfileName(TEXT("BlockAll"));
		SetRootComponent(Box);
	}

// -----------PROPERTIES-----------
public:
	UPROPERTY()
	TObjectPtr<UBoxComponent> Box;
};

UCLASS(NotBlueprintable, NotBlueprintType, HideDropdown)
class UTestBuildPlacementComponent : public UBuildPlacementComponent
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	// Call before RegisterComponent (BeginPlay reads the catalog; bStayInPlacementAfterPlace is read at each placement).
	void SetUp(UBuildingCatalog* InCatalog, bool bInStayInPlacement, UMaterialInterface* InValidMaterial, UMaterialInterface* InInvalidMaterial)
	{
		BuildingCatalog = InCatalog;
		bStayInPlacementAfterPlace = bInStayInPlacement;
		GhostValidMaterial = InValidMaterial;
		GhostInvalidMaterial = InInvalidMaterial;
	}

	// Pass 14c. Call before RegisterComponent too (the overlay material of the repair mode, a protected setting).
	void SetHealthOverlay(UMaterialInterface* InHealthOverlay) { HealthOverlayMaterial = InHealthOverlay; }

	// The cursor is over the world point (X, Y): a ray straight down from 1000 uu above it. Whatever height the base plane has, it meets it there.
	void PointAt(double X, double Y)
	{
		bHasCursor = true;
		RayOrigin = FVector(X, Y, 1000.0);
	}

	// No cursor (the mouse is outside the viewport).
	void PointAway() { bHasCursor = false; }

protected:
	virtual bool GetCursorRay(FVector& OutOrigin, FVector& OutDirection) const override
	{
		if (!bHasCursor)
		{
			return false;
		}
		OutOrigin = RayOrigin;
		OutDirection = FVector(0.0, 0.0, -1.0);
		return true;
	}

// -----------PROPERTIES-----------
private:
	// Not UPROPERTY on purpose: plain test state.
	bool bHasCursor = false;
	FVector RayOrigin = FVector::ZeroVector;
};

UCLASS(NotBlueprintable, NotBlueprintType, HideDropdown)
class UTestBuildModeListener : public UObject
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	UFUNCTION()
	void HandleModeChanged(EBuildMode NewMode) { Modes.Add(NewMode); }

// -----------PROPERTIES-----------
public:
	TArray<EBuildMode> Modes;
};

// Pass 14c: records OnRepairHoverChanged (same reason as UTestBuildModeListener).
UCLASS(NotBlueprintable, NotBlueprintType, HideDropdown)
class UTestRepairHoverListener : public UObject
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	UFUNCTION()
	void HandleRepairHover(const FRepairView& View, bool bShown)
	{
		Views.Add(View);
		Shown.Add(bShown);
	}

// -----------PROPERTIES-----------
public:
	// Parallel arrays: the Nth event is (Views[N], Shown[N]).
	TArray<FRepairView> Views;
	TArray<bool> Shown;
};

// Pass 14c: a placement component that only counts the four forwarded inputs (it never calls Super: nothing is placed, built or spent).
UCLASS(NotBlueprintable, NotBlueprintType, HideDropdown)
class UTestCountingPlacement : public UBuildPlacementComponent
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	virtual void HandleConfirm() override { ++ConfirmCount; }
	virtual void HandleCancel() override { ++CancelCount; }
	virtual void HandleRotate() override { ++RotateCount; }
	virtual void HandleDemolish() override { ++DemolishCount; }

	void ResetCounts()
	{
		ConfirmCount = 0;
		CancelCount = 0;
		RotateCount = 0;
		DemolishCount = 0;
	}

// -----------PROPERTIES-----------
public:
	int32 ConfirmCount = 0;
	int32 CancelCount = 0;
	int32 RotateCount = 0;
	int32 DemolishCount = 0;
};

UCLASS(NotBlueprintable, NotPlaceable, Transient, HideDropdown)
class ATestBuildController : public ATestUIPlayerController
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	// Must be called before RunInputSetup (the actions are bound there).
	void SetBuildActions(UInputAction* InConfirm, UInputAction* InCancel, UInputAction* InRotate, UInputAction* InDemolish, UInputAction* InLookHold)
	{
		BuildConfirmAction = InConfirm;
		BuildCancelAction = InCancel;
		BuildRotateAction = InRotate;
		BuildDemolishAction = InDemolish;
		ManagementLookHoldAction = InLookHold;
	}

protected:
	// Recorded instead of applied: a test world has no game viewport.
	virtual void ApplyCursorCaptureHide(bool bHide) override { CursorHideCalls.Add(bHide); }

// -----------PROPERTIES-----------
public:
	// Every argument received by ApplyCursorCaptureHide, in order.
	TArray<bool> CursorHideCalls;
};

// Pass 14c: the controller whose BuildPlacement component is a UTestCountingPlacement (the constructor takes the FObjectInitializer for this).
UCLASS(NotBlueprintable, NotPlaceable, Transient, HideDropdown)
class ATestRoutingController : public ATestBuildController
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	ATestRoutingController(const FObjectInitializer& ObjectInitializer)
		: Super(ObjectInitializer.SetDefaultSubobjectClass<UTestCountingPlacement>(TEXT("BuildPlacement")))
	{
	}
};

UCLASS(NotBlueprintable, NotBlueprintType, HideDropdown)
class UTestBuildBarWidget : public UBuildBarWidget
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	// OnBarRefreshed and OnBuildModeChanged are BlueprintImplementableEvents: UHT generates no _Implementation, so they are intercepted here by name.
	// Each has exactly one parameter, at offset 0 of the parameter block.
	virtual void ProcessEvent(UFunction* Function, void* Parms) override
	{
		if (Function != nullptr && Parms != nullptr)
		{
			if (Function->GetFName() == FName(TEXT("OnBarRefreshed")))
			{
				++RefreshCount;
				LastViews = *static_cast<const TArray<FBuildingSlotView>*>(Parms);
				return;
			}
			if (Function->GetFName() == FName(TEXT("OnBuildModeChanged")))
			{
				Modes.Add(*static_cast<const EBuildMode*>(Parms));
				return;
			}
			if (Function->GetFName() == FName(TEXT("OnRepairHoverChanged")))
			{
				// Pass 14c. Same layout as the UHT parameter block: (const FRepairView& View, bool bShown).
				struct FHoverParms
				{
					FRepairView View;
					bool bShown;
				};
				const FHoverParms* Typed = static_cast<const FHoverParms*>(Parms);
				HoverViews.Add(Typed->View);
				HoverShown.Add(Typed->bShown);
				return;
			}
		}
		Super::ProcessEvent(Function, Parms);
	}

	// What the viewport does when the widget is added to the screen / removed from it (protected in UUserWidget).
	void CallNativeConstruct() { NativeConstruct(); }
	void CallNativeDestruct() { NativeDestruct(); }

// -----------PROPERTIES-----------
public:
	// Not UPROPERTY on purpose: owned by the test.
	int32 RefreshCount = 0;
	TArray<FBuildingSlotView> LastViews;
	TArray<EBuildMode> Modes;
	// Pass 14c: the events OnRepairHoverChanged received (parallel arrays).
	TArray<FRepairView> HoverViews;
	TArray<bool> HoverShown;
};

#if WITH_DEV_AUTOMATION_TESTS

namespace BuildingTest
{
	// Ids of the test catalog (one entry each, in this order).
	inline FName Wall() { return FName(TEXT("Wall")); }         // 1x1, 2 wood
	inline FName Wide() { return FName(TEXT("Wide")); }         // 2x1, 1 wood
	inline FName Lumber() { return FName(TEXT("Lumber")); }     // 1x1, 5 wood
	inline FName Mixed() { return FName(TEXT("Mixed")); }       // 1x1, 5 wood + 2 stone
	inline FName Round() { return FName(TEXT("Round")); }       // 1x1, 10 wood
	inline FName ZeroPart() { return FName(TEXT("ZeroPart")); } // 1x1, 4 wood + 0 stone (a type at 0 must never appear)
	inline FName NoClass() { return FName(TEXT("NoClass")); }   // no building class, 1 wood

	// Cell size 100 uu, so with the default zone (half-extent 500) the cells run 0..9 and the centre of cell (5,5) is (50,50).
	constexpr float CellSizeUU = 100.0f;
	constexpr float PathLockUU = 300.0f;
	constexpr float OverlapHalfHeightUU = 100.0f;

	inline FTransform At(double X, double Y, double YawDegrees = 0.0, double Z = 0.0)
	{
		return FTransform(FRotator(0.0, YawDegrees, 0.0), FVector(X, Y, Z));
	}

	// Counts the Warning lines of every category (the spec says "Warning" without fixing the category).
	class FWarningCounter : public FOutputDevice
	{
	public:
		FWarningCounter() { GLog->AddOutputDevice(this); }
		virtual ~FWarningCounter() override { GLog->RemoveOutputDevice(this); }

		virtual void Serialize(const TCHAR* Message, ELogVerbosity::Type Verbosity, const FName& Category) override
		{
			if ((Verbosity & ELogVerbosity::VerbosityMask) == ELogVerbosity::Warning)
			{
				++Warnings;
			}
		}

		void Flush() { GLog->FlushThreadedLogs(); }

		int32 Warnings = 0;
	};

	inline const FCostLine* FindLine(const TArray<FCostLine>& Lines, EResourceType Type)
	{
		for (const FCostLine& Line : Lines)
		{
			if (Line.Type == Type)
			{
				return &Line;
			}
		}
		return nullptr;
	}

	inline TMap<EResourceType, int32> Cost(std::initializer_list<TPair<EResourceType, int32>> Lines)
	{
		TMap<EResourceType, int32> Result;
		for (const TPair<EResourceType, int32>& Line : Lines)
		{
			Result.Add(Line.Key, Line.Value);
		}
		return Result;
	}

	inline FBuildingEntry MakeEntry(FName Id, TSubclassOf<ABuilding> Class, const TMap<EResourceType, int32>& InCost, FIntPoint Footprint = FIntPoint(1, 1))
	{
		FBuildingEntry Entry;
		Entry.Id = Id;
		Entry.DisplayName = FText::FromString(Id.ToString());
		Entry.BuildingClass = Class;
		Entry.Cost = InCost;
		Entry.FootprintCells = Footprint;
		return Entry;
	}

	inline UTestBuildingCatalog* MakeCatalog()
	{
		UTestBuildingCatalog* Catalog = NewObject<UTestBuildingCatalog>(GetTransientPackage());
		Catalog->SetGrid(CellSizeUU, PathLockUU, OverlapHalfHeightUU);
		const TSubclassOf<ABuilding> Class = ABuilding::StaticClass();
		Catalog->AddEntry(MakeEntry(Wall(), Class, Cost({ { EResourceType::Wood, 2 } })));
		Catalog->AddEntry(MakeEntry(Wide(), Class, Cost({ { EResourceType::Wood, 1 } }), FIntPoint(2, 1)));
		Catalog->AddEntry(MakeEntry(Lumber(), Class, Cost({ { EResourceType::Wood, 5 } })));
		Catalog->AddEntry(MakeEntry(Mixed(), Class, Cost({ { EResourceType::Wood, 5 }, { EResourceType::Stone, 2 } })));
		Catalog->AddEntry(MakeEntry(Round(), Class, Cost({ { EResourceType::Wood, 10 } })));
		Catalog->AddEntry(MakeEntry(ZeroPart(), Class, Cost({ { EResourceType::Wood, 4 }, { EResourceType::Stone, 0 } })));
		Catalog->AddEntry(MakeEntry(NoClass(), nullptr, Cost({ { EResourceType::Wood, 1 } })));
		return Catalog;
	}

	// The world-side set-up of a construction test: a base zone (default half-extent 500 x 500, at the origin unless told otherwise),
	// the test catalog configured on the building subsystem, and an inventory of 12 slots (stack max 64) with the default hotbar.
	struct FRig
	{
		UWorld* World = nullptr;
		ABaseZone* Zone = nullptr;
		UBuildingSubsystem* Buildings = nullptr;
		UHotbarSubsystem* Hotbar = nullptr;
		UBaseInventorySubsystem* Inventory = nullptr;
		TStrongObjectPtr<UTestBuildingCatalog> Catalog;

		bool Init(FAutomationTestBase& Test, UWorld* InWorld, const FTransform& ZoneTransform = FTransform::Identity,
			bool bWithZone = true, TSubclassOf<AResourceDrop> RefundClass = nullptr)
		{
			World = InWorld;
			Buildings = World != nullptr ? World->GetSubsystem<UBuildingSubsystem>() : nullptr;
			Hotbar = World != nullptr ? World->GetSubsystem<UHotbarSubsystem>() : nullptr;
			Inventory = World != nullptr ? World->GetSubsystem<UBaseInventorySubsystem>() : nullptr;
			if (!Test.TestTrue(TEXT("harness: the world has the building subsystem, the hotbar and the inventory"),
				Buildings != nullptr && Hotbar != nullptr && Inventory != nullptr))
			{
				return false;
			}
			Inventory->Configure(12, 64, TMap<EResourceType, int32>());
			Catalog.Reset(MakeCatalog());
			Buildings->Configure(Catalog.Get(), RefundClass);
			Zone = nullptr;
			if (bWithZone)
			{
				FActorSpawnParameters Params;
				Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
				Zone = World->SpawnActor<ABaseZone>(ABaseZone::StaticClass(), FTransform::Identity, Params);
				if (!Test.TestNotNull(TEXT("harness: the base zone spawned"), Zone))
				{
					return false;
				}
				// Applied after the spawn so that rotation is certainly part of the component transform (same as BaseZoneWorldSpec).
				Zone->SetActorTransform(ZoneTransform);
			}
			return true;
		}

		void Reset()
		{
			Catalog.Reset();
			Zone = nullptr;
			Buildings = nullptr;
			Hotbar = nullptr;
			Inventory = nullptr;
			World = nullptr;
		}

		// Player stock, anywhere (bar first, then inventory). All or nothing.
		bool Give(FAutomationTestBase& Test, EResourceType Type, int32 Amount) const
		{
			return Test.TestTrue(*FString::Printf(TEXT("harness: %d of resource %d added to the player stock"), Amount, static_cast<int32>(Type)),
				Hotbar->TryAddPlayerResource(Type, Amount));
		}

		int32 Owned(EResourceType Type) const { return Hotbar->GetPlayerResourceCount(Type); }

		// What the inventory alone holds (the rest of the player stock is on the bar).
		int32 InInventory(EResourceType Type) const { return Inventory->GetResourceCount(Type); }
		int32 OnBar(EResourceType Type) const { return Owned(Type) - InInventory(Type); }
	};

	// A real building spawned with the deferred path the subsystem uses (id set before BeginPlay), without paying anything.
	inline ABuilding* SpawnBuilding(UWorld* World, FName Id, const FVector& Location, const FRotator& Rotation = FRotator::ZeroRotator)
	{
		const FTransform Pose(Rotation, Location);
		ABuilding* Building = World->SpawnActorDeferred<ABuilding>(ABuilding::StaticClass(), Pose, nullptr, nullptr,
			ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (Building == nullptr)
		{
			return nullptr;
		}
		Building->InitializeBuilding(Id);
		Building->FinishSpawning(Pose);
		return Building;
	}

	inline ABuilding* SpawnPreview(UWorld* World, FName Id, UMaterialInterface* ValidMaterial, UMaterialInterface* InvalidMaterial, const FVector& Location)
	{
		const FTransform Pose(Location);
		ABuilding* Building = World->SpawnActorDeferred<ABuilding>(ABuilding::StaticClass(), Pose, nullptr, nullptr,
			ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (Building == nullptr)
		{
			return nullptr;
		}
		Building->InitializePreview(Id, ValidMaterial, InvalidMaterial);
		Building->FinishSpawning(Pose);
		return Building;
	}

	inline TArray<ABuilding*> FindBuildings(UWorld* World)
	{
		TArray<ABuilding*> Result;
		for (TActorIterator<ABuilding> Iter(World); Iter; ++Iter)
		{
			if (IsValid(*Iter))
			{
				Result.Add(*Iter);
			}
		}
		return Result;
	}

	inline int32 CountBuildings(UWorld* World) { return FindBuildings(World).Num(); }

	// Health ratio through the REAL damage path (what an enemy does): damages the building so that this ratio of its maximum remains.
	// The maximum is read by reflection (private UPROPERTY of UHealthComponent).
	inline void DamageDownTo(ABuilding* Building, float Ratio)
	{
		UHealthComponent* Health = Building->GetHealthComponent_Implementation();
		double Max = 100.0;
		EnemyTest::ReadNumber(Health, TEXT("MaxHealth"), Max);
		UGameplayStatics::ApplyDamage(Building, static_cast<float>(Max * (1.0 - Ratio)), nullptr, nullptr, UDamageType::StaticClass());
	}

	inline float HealthRatio(const ABuilding* Building)
	{
		const UHealthComponent* Health = Building->GetHealthComponent_Implementation();
		return Health != nullptr ? Health->GetHealthPercent() : -1.0f;
	}

	// Sum of the amounts of the loose drops of a type (what a demolition dropped at the player's feet).
	inline int32 DroppedAmount(UWorld* World, EResourceType Type)
	{
		int32 Total = 0;
		for (TActorIterator<AResourceDrop> Iter(World); Iter; ++Iter)
		{
			if (IsValid(*Iter) && Iter->GetDropType() == Type)
			{
				Total += Iter->GetAmount();
			}
		}
		return Total;
	}

	// Pass 14b. Real buildings only (FindBuildings also returns the placement ghost, which is an ABuilding in preview mode).
	inline TArray<ABuilding*> FindRealBuildings(UWorld* World)
	{
		TArray<ABuilding*> Result;
		for (ABuilding* Building : FindBuildings(World))
		{
			if (!Building->IsPreview())
			{
				Result.Add(Building);
			}
		}
		return Result;
	}

	inline int32 CountReal(UWorld* World) { return FindRealBuildings(World).Num(); }

	inline ABuilding* FindGhost(UWorld* World)
	{
		for (ABuilding* Building : FindBuildings(World))
		{
			if (Building->IsPreview())
			{
				return Building;
			}
		}
		return nullptr;
	}

	inline int32 CountGhosts(UWorld* World) { return FindBuildings(World).Num() - CountReal(World); }

	// The real building whose origin is within 1 uu of (X, Y) on the ground plane, nullptr if none.
	inline ABuilding* FindRealAt(UWorld* World, double X, double Y)
	{
		for (ABuilding* Building : FindRealBuildings(World))
		{
			const FVector Location = Building->GetActorLocation();
			if (FMath::Abs(Location.X - X) < 1.0 && FMath::Abs(Location.Y - Y) < 1.0)
			{
				return Building;
			}
		}
		return nullptr;
	}

	// A bare ABuilding has no mesh (the Blueprint sets it), hence nothing for a Visibility trace to hit: gives it the engine cube (100 uu, the size of
	// a cell), then checks with a straight-down trace that the body is really found (physics scene ready). False, reported, if not.
	inline bool GiveBuildingBody(FAutomationTestBase& Test, ABuilding* Building)
	{
		UStaticMeshComponent* Mesh = Building != nullptr ? Building->FindComponentByClass<UStaticMeshComponent>() : nullptr;
		UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
		if (!Test.TestTrue(TEXT("harness: the building has a static mesh component and the engine cube loads"), Mesh != nullptr && Cube != nullptr))
		{
			return false;
		}
		Mesh->SetStaticMesh(Cube);
		FHitResult Hit;
		const FVector Top = Building->GetActorLocation() + FVector(0.0, 0.0, 1000.0);
		const bool bHit = Building->GetWorld()->LineTraceSingleByChannel(Hit, Top, Top - FVector(0.0, 0.0, 2000.0), ECC_Visibility);
		return Test.TestTrue(TEXT("harness: a Visibility trace straight down meets the building body"), bHit && Hit.GetActor() == Building);
	}

	// BuildingCatalog is a protected UPROPERTY of the component: set by reflection on a component that is not yet in BeginPlay
	// (the controller's own component exists from its constructor, so this runs before FinishSpawning).
	inline bool SetPlacementCatalog(FAutomationTestBase& Test, UBuildPlacementComponent* Component, UBuildingCatalog* Catalog)
	{
		const FObjectProperty* Property = FindFProperty<FObjectProperty>(UBuildPlacementComponent::StaticClass(), TEXT("BuildingCatalog"));
		if (!Test.TestTrue(TEXT("harness: the placement component exists and BuildingCatalog is readable by reflection"), Component != nullptr && Property != nullptr))
		{
			return false;
		}
		Property->SetObjectPropertyValue_InContainer(Component, Catalog);
		return true;
	}

	inline const TCHAR* ModeName(EBuildMode Mode)
	{
		switch (Mode)
		{
		case EBuildMode::Browsing: return TEXT("Browsing");
		case EBuildMode::Placing: return TEXT("Placing");
		case EBuildMode::Repairing: return TEXT("Repairing");
		}
		return TEXT("?");
	}

	inline void ExpectMode(FAutomationTestBase& Test, const FString& What, EBuildMode Actual, EBuildMode Expected)
	{
		Test.TestTrue(FString::Printf(TEXT("%s: expected mode %s, got %s"), *What, ModeName(Expected), ModeName(Actual)), Actual == Expected);
	}
}

#endif // WITH_DEV_AUTOMATION_TESTS
