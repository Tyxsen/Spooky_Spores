// Fill out your copyright notice in the Description page of Project Settings.


#include "Building/BuildingCatalog.h"

const FBuildingEntry* UBuildingCatalog::FindEntry(FName Id) const
{
	return Entries.FindByPredicate([Id](const FBuildingEntry& Entry) { return Entry.Id == Id; });
}
