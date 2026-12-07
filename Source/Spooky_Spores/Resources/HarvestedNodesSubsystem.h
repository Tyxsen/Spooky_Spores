// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Save/SaveParticipant.h"
#include "HarvestedNodesSubsystem.generated.h"

class AHarvestableResource;

/**
 * Remembers which resource nodes placed in the level (trees, rocks...) have been harvested, so that a load can remove them again.
 * A node is identified by its actor name, which is stored in the level file and so stable between sessions.
 * Live nodes register at BeginPlay and leave at EndPlay; a harvest is announced explicitly (NotifyHarvested), so a node that
 * ends play with the world is never taken for a harvested one.
 * Also a save participant (key "HarvestedNodes"): it registers itself in Initialize and leaves in Deinitialize.
 */
UCLASS(BlueprintType)
class SPOOKY_SPORES_API UHarvestedNodesSubsystem : public UWorldSubsystem, public ISaveParticipant
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	// Called by AHarvestableResource::BeginPlay / EndPlay only.
	void RegisterNode(AHarvestableResource* Node);
	void UnregisterNode(AHarvestableResource* Node);

	// Called by AHarvestableResource just before it destroys itself after a harvest.
	void NotifyHarvested(const AHarvestableResource* Node);

	int32 GetRemovedCount() const;

	// ISaveParticipant: { Removed: [ { Id } ] }. Reading destroys the live nodes of the list (without any drop) and replaces the
	// current set by the list; an Id with no live node is logged and not kept.
	virtual FName GetSaveKey() const override;
	virtual int32 GetSaveVersion() const override;
	virtual void WriteSave(FSaveSection& Section) const override;
	virtual bool ReadSave(const FSaveSection& Section, int32 SavedVersion) override;

// -----------PROPERTIES-----------
private:
	// Live nodes by actor name. Weak: the registry never keeps a node alive.
	TMap<FName, TWeakObjectPtr<AHarvestableResource>> LiveNodes;

	// Names of the nodes harvested (or removed by a load) in this world.
	TSet<FName> RemovedIds;
};
