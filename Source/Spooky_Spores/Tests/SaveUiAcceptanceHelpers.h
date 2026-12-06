// Test-only panel for the save UI acceptance Spec (docs/specs/save-ui.md, criteria C2 C3 C5 C7).
// UHT does not accept a UCLASS inside #if WITH_DEV_AUTOMATION_TESTS, so the class below is compiled in every configuration;
// it is NotBlueprintable / HideDropdown and never used by the game (same approach as SettingsTestHelpers.h).
//
// Written from the spec and the public header of USaveSlotsPanelWidget only (names of the events, the two protected test seams).
//
// USaveAcceptancePanel is a concrete USaveSlotsPanelWidget that
// - records every OnStatusChanged and OnConfirmationRequested (BlueprintImplementableEvents cannot be overridden in C++, but every call
//   goes through ProcessEvent: same trick as ATestStoryTrigger in SaveTestParticipants.h; parameters are read by reflection and by name),
// - replaces ExecuteLoad (the seam that would travel to another level) by a recorder. At the moment of the call it snapshots the
//   controller: is the "Settings" entry still open, what was the last modal state. That is how "closed BEFORE RequestLoad" is observable.
// - returns a fixed level name from GetCurrentLevelNameForLoad.

#pragma once

#include "CoreMinimal.h"
#include "Tests/PlayerUITestHelpers.h"
#include "Settings/SaveSlotsPanelWidget.h"
#include "UObject/UnrealType.h"
#include "SaveUiAcceptanceHelpers.generated.h"

namespace SaveUiAcceptance
{
	enum class EPanelEventKind : uint8
	{
		Status,       // OnStatusChanged: Code = ESaveStatus
		Confirmation  // OnConfirmationRequested: Code = ESaveSlotAction
	};

	struct FPanelEvent
	{
		EPanelEventKind Kind = EPanelEventKind::Status;
		uint8 Code = 0;
		FName Slot = NAME_None;
	};

	// One call of the ExecuteLoad seam, with the state of the controller at that very moment.
	struct FPanelLoadCall
	{
		FString Slot;
		FName Level = NAME_None;
		bool bSettingsOpen = true;
		// Last argument received by ApplyModalState: 1 = modal on, 0 = modal off, -1 = never called.
		int32 LastModal = -1;
	};
}

UCLASS(NotBlueprintable, NotBlueprintType, HideDropdown)
class USaveAcceptancePanel : public USaveSlotsPanelWidget
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	// The controller whose entry WatchedId hosts this panel (read at ExecuteLoad time).
	void Watch(ATestUIPlayerController* InController, FName InId)
	{
		WatchedController = InController;
		WatchedId = InId;
	}

	virtual void ProcessEvent(UFunction* Function, void* Parms) override
	{
		if (Function != nullptr && Parms != nullptr)
		{
			const FName FunctionName = Function->GetFName();
			if (FunctionName == FName(TEXT("OnStatusChanged")))
			{
				Record(SaveUiAcceptance::EPanelEventKind::Status, Function, Parms, TEXT("Status"));
			}
			else if (FunctionName == FName(TEXT("OnConfirmationRequested")))
			{
				Record(SaveUiAcceptance::EPanelEventKind::Confirmation, Function, Parms, TEXT("Action"));
			}
		}
		Super::ProcessEvent(Function, Parms);
	}

	int32 CountEvents(SaveUiAcceptance::EPanelEventKind Kind, uint8 Code, FName SlotName) const
	{
		int32 Count = 0;
		for (const SaveUiAcceptance::FPanelEvent& Event : Events)
		{
			Count += (Event.Kind == Kind && Event.Code == Code && Event.Slot == SlotName) ? 1 : 0;
		}
		return Count;
	}

	int32 CountKind(SaveUiAcceptance::EPanelEventKind Kind) const
	{
		int32 Count = 0;
		for (const SaveUiAcceptance::FPanelEvent& Event : Events)
		{
			Count += (Event.Kind == Kind) ? 1 : 0;
		}
		return Count;
	}

	bool HasStatus(ESaveStatus Status, FName SlotName) const
	{
		return CountEvents(SaveUiAcceptance::EPanelEventKind::Status, static_cast<uint8>(Status), SlotName) > 0;
	}

	bool HasAnyStatus(ESaveStatus Status) const
	{
		for (const SaveUiAcceptance::FPanelEvent& Event : Events)
		{
			if (Event.Kind == SaveUiAcceptance::EPanelEventKind::Status && Event.Code == static_cast<uint8>(Status))
			{
				return true;
			}
		}
		return false;
	}

	bool HasConfirmation(ESaveSlotAction Action, FName SlotName) const
	{
		return CountEvents(SaveUiAcceptance::EPanelEventKind::Confirmation, static_cast<uint8>(Action), SlotName) > 0;
	}

	void ClearRecords()
	{
		Events.Reset();
		LoadCalls.Reset();
	}

protected:
	virtual void ExecuteLoad(const FString& SlotFileName, FName LevelName) override
	{
		SaveUiAcceptance::FPanelLoadCall Call;
		Call.Slot = SlotFileName;
		Call.Level = LevelName;
		if (const ATestUIPlayerController* Watched = WatchedController.Get())
		{
			Call.bSettingsOpen = Watched->IsUIOpen(WatchedId);
			Call.LastModal = Watched->ModalCalls.Num() > 0 ? (Watched->ModalCalls.Last() ? 1 : 0) : -1;
		}
		LoadCalls.Add(Call);
		// No Super: the real one would travel to another level.
	}

	virtual FName GetCurrentLevelNameForLoad() const override { return LevelNameForLoad; }

private:
	void Record(SaveUiAcceptance::EPanelEventKind Kind, UFunction* Function, void* Parms, const TCHAR* CodeParamName)
	{
		SaveUiAcceptance::FPanelEvent Event;
		Event.Kind = Kind;
		const FProperty* CodeProperty = Function->FindPropertyByName(FName(CodeParamName));
		if (const FEnumProperty* EnumProperty = CastField<FEnumProperty>(CodeProperty))
		{
			Event.Code = static_cast<uint8>(EnumProperty->GetUnderlyingProperty()->GetUnsignedIntPropertyValue(EnumProperty->ContainerPtrToValuePtr<void>(Parms)));
		}
		else if (const FByteProperty* ByteProperty = CastField<FByteProperty>(CodeProperty))
		{
			Event.Code = ByteProperty->GetPropertyValue(ByteProperty->ContainerPtrToValuePtr<void>(Parms));
		}
		if (const FNameProperty* SlotProperty = CastField<FNameProperty>(Function->FindPropertyByName(FName(TEXT("SlotName")))))
		{
			Event.Slot = SlotProperty->GetPropertyValue(SlotProperty->ContainerPtrToValuePtr<void>(Parms));
		}
		Events.Add(Event);
	}

// -----------PROPERTIES-----------
public:
	// Not UPROPERTY on purpose: owned by the test, plain data.
	TArray<SaveUiAcceptance::FPanelEvent> Events;
	TArray<SaveUiAcceptance::FPanelLoadCall> LoadCalls;
	FName LevelNameForLoad = FName(TEXT("AcceptanceTestLevel"));

private:
	TWeakObjectPtr<ATestUIPlayerController> WatchedController;
	FName WatchedId = NAME_None;
};
