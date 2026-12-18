// Test-only actors of DynamicActorOffsetSpec.cpp.
// Written from the spec and the public headers only: no .cpp of Save/ or Building/ was read.
// UHT does not accept a UCLASS inside #if WITH_DEV_AUTOMATION_TESTS: the classes below are compiled in every configuration, NotBlueprintable,
// never used by the game (same approach as SaveTestParticipants.h).
//
// They reproduce the real case of BP_Building_Wall: the NATIVE root component carries an archetype offset, so the engine composes it with the
// transform given at spawn (Actor.cpp, PostSpawnInitialize).
// - ADynamicActorOffsetPlainActor: concrete dynamic save participant (no key, registers at BeginPlay, leaves at EndPlay), root without offset.
//   It records whether it had begun play when ReadSave reached it, and what its state was at BeginPlay (deferred spawn).
// - ADynamicActorOffsetActor: the same, but its root has the relative location (0, 0, 100) and the relative scale (1, 1, 2) of the wall.
// - ADynamicActorOffsetBuilding: an ABuilding (the real dynamic building) whose root has the same offset, for UBuildingSubsystem.
// - ADynamicActorOffsetBuildingSide: an ABuilding whose root offset is HORIZONTAL and rotated (30, 0, 100), yaw 90: unlike a vertical offset it
//   depends on the order of composition with the pose (RelativeTransform * Pose, what the engine does, not Pose * RelativeTransform).

#pragma once

#include "CoreMinimal.h"
#include "Building/Building.h"
#include "Components/SceneComponent.h"
#include "GameFramework/Actor.h"
#include "Save/SaveParticipant.h"
#include "Save/SaveSection.h"
#include "Save/SaveSubsystem.h"
#include "DynamicActorOffsetTestActors.generated.h"

UCLASS(NotBlueprintable, NotPlaceable, HideDropdown)
class ADynamicActorOffsetPlainActor : public AActor, public ISaveParticipant
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	ADynamicActorOffsetPlainActor()
	{
		PrimaryActorTick.bCanEverTick = false;
		SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("OffsetTestRoot")));
	}

	virtual FName GetSaveKey() const override { return NAME_None; }
	virtual int32 GetSaveVersion() const override { return 1; }
	virtual void WriteSave(FSaveSection& Section) const override { Section.SetInt(TEXT("Value"), Value); }

	virtual bool ReadSave(const FSaveSection& Section, int32 SavedVersion) override
	{
		++ReadCalls;
		bHadBegunPlayAtRead = HasActorBegunPlay();
		int32 NewValue = 0;
		if (!Section.TryGetInt(TEXT("Value"), NewValue, -1000000, 1000000))
		{
			return false;
		}
		Value = NewValue;
		return true;
	}

protected:
	virtual void BeginPlay() override
	{
		Super::BeginPlay();
		ValueAtBeginPlay = Value;
		if (USaveSubsystem* Save = USaveSubsystem::Get(this))
		{
			bRegistered = Save->RegisterDynamicActor(this);
		}
	}

	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override
	{
		if (USaveSubsystem* Save = USaveSubsystem::Get(this))
		{
			Save->UnregisterDynamicActor(this);
		}
		Super::EndPlay(EndPlayReason);
	}

// -----------PROPERTIES-----------
public:
	// Plain data owned by the test (not UPROPERTY on purpose).
	int32 Value = 0;
	int32 ValueAtBeginPlay = INDEX_NONE;
	int32 ReadCalls = 0;
	bool bHadBegunPlayAtRead = true;
	bool bRegistered = false;
};

// Root offset of the real wall (BP_Building_Wall): position (0, 0, 100), scale (1, 1, 2). Set in the C++ constructor, so it is the archetype value.
UCLASS(NotBlueprintable, NotPlaceable, HideDropdown)
class ADynamicActorOffsetActor : public ADynamicActorOffsetPlainActor
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	ADynamicActorOffsetActor()
	{
		if (USceneComponent* Root = GetRootComponent())
		{
			Root->SetRelativeLocation(FVector(0.0, 0.0, 100.0));
			Root->SetRelativeScale3D(FVector(1.0, 1.0, 2.0));
		}
	}
};

UCLASS(NotBlueprintable, NotPlaceable, HideDropdown)
class ADynamicActorOffsetBuilding : public ABuilding
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	ADynamicActorOffsetBuilding()
	{
		// The native root of ABuilding is its mesh component: its archetype transform is what the engine composes with the spawn transform.
		if (USceneComponent* Root = GetRootComponent())
		{
			Root->SetRelativeLocation(FVector(0.0, 0.0, 100.0));
			Root->SetRelativeScale3D(FVector(1.0, 1.0, 2.0));
		}
	}
};

// Offset (30, 0, 100), yaw 90, scale 1. 30 < half a cell (50) of the test grid, so that a pose at a cell centre keeps the building in its cell
// whatever the yaw (the occupied cells are deduced from the actor transform).
UCLASS(NotBlueprintable, NotPlaceable, HideDropdown)
class ADynamicActorOffsetBuildingSide : public ABuilding
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	ADynamicActorOffsetBuildingSide()
	{
		if (USceneComponent* Root = GetRootComponent())
		{
			Root->SetRelativeLocation(FVector(30.0, 0.0, 100.0));
			Root->SetRelativeRotation(FRotator(0.0, 90.0, 0.0));
		}
	}
};
