// Fill out your copyright notice in the Description page of Project Settings.


#include "Resources/HarvestedNodesSubsystem.h"

#include "GameSave/SaveValidation.h"
#include "Resources/HarvestableResource.h"
#include "Save/SaveSubsystem.h"
#include "Spooky_Spores.h"

namespace
{
	const FName HarvestedNodesSaveKey(TEXT("HarvestedNodes"));

	// Bounded list: a hostile file cannot make us loop for long
	constexpr int32 MaxSavedNodes = 4096;
}

void UHarvestedNodesSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	if (USaveSubsystem* SaveSubsystem = USaveSubsystem::Get(this))
	{
		SaveSubsystem->RegisterParticipant(this);
	}
}

void UHarvestedNodesSubsystem::Deinitialize()
{
	if (USaveSubsystem* SaveSubsystem = USaveSubsystem::Get(this))
	{
		SaveSubsystem->UnregisterParticipant(this);
	}

	Super::Deinitialize();
}

void UHarvestedNodesSubsystem::RegisterNode(AHarvestableResource* Node)
{
	if (Node)
	{
		LiveNodes.Add(Node->GetFName(), Node);
	}
}

void UHarvestedNodesSubsystem::UnregisterNode(AHarvestableResource* Node)
{
	if (Node)
	{
		LiveNodes.Remove(Node->GetFName());
	}
}

void UHarvestedNodesSubsystem::NotifyHarvested(const AHarvestableResource* Node)
{
	if (Node)
	{
		RemovedIds.Add(Node->GetFName());
	}
}

int32 UHarvestedNodesSubsystem::GetRemovedCount() const
{
	return RemovedIds.Num();
}

FName UHarvestedNodesSubsystem::GetSaveKey() const
{
	return HarvestedNodesSaveKey;
}

int32 UHarvestedNodesSubsystem::GetSaveVersion() const
{
	return 1;
}

void UHarvestedNodesSubsystem::WriteSave(FSaveSection& Section) const
{
	// Sorted: two saves of the same state give the same bytes
	TArray<FName> Ids = RemovedIds.Array();
	Ids.Sort([](const FName& A, const FName& B) { return A.LexicalLess(B); });

	for (const FName Id : Ids)
	{
		FSaveSection Entry = Section.AddArrayEntry(TEXT("Removed"));
		Entry.SetString(TEXT("Id"), Id.ToString());
	}
}

bool UHarvestedNodesSubsystem::ReadSave(const FSaveSection& Section, int32 SavedVersion)
{
	// Everything is validated before anything is changed. An absent list is an empty one (nothing was harvested).
	TArray<FSaveSection> Entries;
	if (Section.HasField(TEXT("Removed")) && !Section.TryGetArray(TEXT("Removed"), Entries, MaxSavedNodes))
	{
		return false;
	}

	TSet<FString> ReadIds;
	for (const FSaveSection& Entry : Entries)
	{
		FString Id;
		if (!Entry.TryGetString(TEXT("Id"), Id) || Id.IsEmpty() || Id.Len() > SaveValidation::MaxSavedStringLength)
		{
			return false;
		}
		ReadIds.Add(Id);
	}

	RemovedIds.Reset();
	for (const FString& Id : ReadIds)
	{
		// FNAME_Find: a name nobody has ever created cannot be a live node, and is not added to the name table
		const FName NodeName(*Id, FNAME_Find);
		AHarvestableResource* Node = NodeName.IsNone() ? nullptr : LiveNodes.FindRef(NodeName).Get();
		if (!Node)
		{
			UE_LOG(LogSpooky_Spores, Warning, TEXT("Harvested node '%s' has no live node in this world: ignored"), *Id);
			continue;
		}

		// Straight Destroy, not the harvest path: no drop, and no NotifyHarvested (the set is filled here)
		RemovedIds.Add(NodeName);
		Node->Destroy();
	}
	return true;
}
