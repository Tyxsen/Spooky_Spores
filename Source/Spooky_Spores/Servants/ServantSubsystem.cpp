// Fill out your copyright notice in the Description page of Project Settings.


#include "Servants/ServantSubsystem.h"

#include "Save/SaveSubsystem.h"
#include "Servants/Servant.h"
#include "Spooky_Spores.h"

namespace
{
	const FName ServantsSaveKey(TEXT("Servants"));

	// Bound of the numbers read from a file (the game never gets near it)
	constexpr int32 MaxSavedServantNumber = 1000000;
}

void UServantSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	if (USaveSubsystem* SaveSubsystem = USaveSubsystem::Get(this))
	{
		SaveSubsystem->RegisterParticipant(this);
	}
}

void UServantSubsystem::Deinitialize()
{
	if (USaveSubsystem* SaveSubsystem = USaveSubsystem::Get(this))
	{
		SaveSubsystem->UnregisterParticipant(this);
	}

	Super::Deinitialize();
}

FName UServantSubsystem::GetSaveKey() const
{
	return ServantsSaveKey;
}

int32 UServantSubsystem::GetSaveVersion() const
{
	return 1;
}

void UServantSubsystem::WriteSave(FSaveSection& Section) const
{
	Section.SetInt(TEXT("LastServantNumber"), LastServantNumber);
}

bool UServantSubsystem::ReadSave(const FSaveSection& Section, int32 SavedVersion)
{
	int32 ReadLastNumber = 0;
	if (!Section.TryGetInt(TEXT("LastServantNumber"), ReadLastNumber, 0, MaxSavedServantNumber))
	{
		return false;
	}

	LastServantNumber = ReadLastNumber;
	return true;
}

void UServantSubsystem::CollectSaveMetadata(TMap<FName, FString>& OutMetadata) const
{
	OutMetadata.Add(TEXT("Servants"), FString::FromInt(GetServantCount()));
}

bool UServantSubsystem::AssignTask(AServant* Servant, EServantTask NewTask)
{
	const int32 Index = FindEntryIndex(Servant);
	if (Index == INDEX_NONE) return false;

	FServantTaskEntry& Entry = Entries[Index];
	if (Entry.Task == NewTask) return false;

	// The AI controller is deliberately not touched: in 2.1 every servant keeps wandering whatever its task
	Entry.Task = NewTask;
	OnAssignmentsChanged.Broadcast();
	return true;
}

EServantTask UServantSubsystem::GetServantTask(const AServant* Servant) const
{
	const int32 Index = FindEntryIndex(Servant);
	return Index == INDEX_NONE ? EServantTask::Unassigned : Entries[Index].Task;
}

TArray<AServant*> UServantSubsystem::GetServantsWithTask(EServantTask Task) const
{
	TArray<AServant*> Result;
	for (const FServantTaskEntry& Entry : Entries)
	{
		AServant* EntryServant = Entry.Servant.Get();
		if (EntryServant && Entry.Task == Task)
		{
			Result.Add(EntryServant);
		}
	}
	return Result;
}

int32 UServantSubsystem::GetServantNumber(const AServant* Servant) const
{
	const int32 Index = FindEntryIndex(Servant);
	return Index == INDEX_NONE ? 0 : Entries[Index].Number;
}

int32 UServantSubsystem::GetServantCount() const
{
	return Entries.Num();
}

bool UServantSubsystem::IsServantRegistered(const AServant* Servant) const
{
	return FindEntryIndex(Servant) != INDEX_NONE;
}

void UServantSubsystem::RegisterServant(AServant* Servant)
{
	if (!Servant || FindEntryIndex(Servant) != INDEX_NONE) return;

	FServantTaskEntry& Entry = Entries.AddDefaulted_GetRef();
	Entry.Servant = Servant;
	Entry.Task = EServantTask::Unassigned;
	Entry.Number = ++LastServantNumber;

	OnAssignmentsChanged.Broadcast();
}

void UServantSubsystem::RegisterRestoredServant(AServant* Servant, EServantTask Task, int32 Number)
{
	if (!Servant || FindEntryIndex(Servant) != INDEX_NONE) return;

	int32 AssignedNumber = Number;
	const bool bNumberTaken = Entries.ContainsByPredicate([Number](const FServantTaskEntry& Entry)
	{
		return Entry.Servant.IsValid() && Entry.Number == Number;
	});
	if (bNumberTaken)
	{
		AssignedNumber = ++LastServantNumber;
		UE_LOG(LogSpooky_Spores, Warning, TEXT("Restored servant '%s': number %d is already taken, it becomes number %d"),
			*GetNameSafe(Servant), Number, AssignedNumber);
	}
	else
	{
		LastServantNumber = FMath::Max(LastServantNumber, Number);
	}

	FServantTaskEntry& Entry = Entries.AddDefaulted_GetRef();
	Entry.Servant = Servant;
	Entry.Task = Task;
	Entry.Number = AssignedNumber;

	OnAssignmentsChanged.Broadcast();
}

void UServantSubsystem::UnregisterServant(AServant* Servant)
{
	const int32 Index = FindEntryIndex(Servant);
	if (Index == INDEX_NONE) return;

	// RemoveAt (not RemoveAtSwap) keeps the registration order. The entry is gone before the broadcast,
	// so listeners already see the servant as unregistered.
	Entries.RemoveAt(Index);
	OnAssignmentsChanged.Broadcast();
}

int32 UServantSubsystem::FindEntryIndex(const AServant* Servant) const
{
	if (!Servant) return INDEX_NONE;

	return Entries.IndexOfByPredicate([Servant](const FServantTaskEntry& Entry)
	{
		return Entry.Servant.Get() == Servant;
	});
}
