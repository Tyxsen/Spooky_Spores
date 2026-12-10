// Test-only helpers for the key remapping Automation Specs (docs/specs/key-remapping.md, removed at merge).
// UHT does not accept a UCLASS inside #if WITH_DEV_AUTOMATION_TESTS, so the classes below are compiled in every configuration;
// they are NotBlueprintable / HideDropdown and never used by the game (same approach as SettingsTestHelpers.h).
//
// Written from the spec only. Nothing here reads the implementation.
//
// - KeyBindingsTestPrivate::FFixture builds a catalog and its mapping contexts out of transient objects. It mirrors the shape of the real
//   catalog: Exploration rows (mouse allowed) on one IMC, Inventory rows (mouse refused) split over two IMCs of the same conflict group,
//   Targets that follow the chosen key (drop one + drop stack with a Ctrl chord, open inventory + close screen), LinkedTargets for the
//   AZERTY key of a digit only, modifiers on the mappings.
// - The saved file of a fixture is the unique slot SlotName (Saved/Settings/<SlotName>.txt, same model as USettingsSubsystem): the real
//   "KeyBindings" file is never touched (FRealFileGuard checks it).
// - UTestKeyBindingsListener records OnBindingsChanged (a dynamic delegate can only call a UFUNCTION of a UObject).
// - UTestKeyBindingRow / UTestControlsPanel are concrete subclasses of the abstract widgets: rows are created by the CreateRowWidget seam
//   (CreateWidget returns null without a LocalPlayer) and the events that the Blueprint would receive are intercepted in ProcessEvent.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "CoreGlobals.h"
#include "EnhancedActionKeyMapping.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "HAL/FileManager.h"
#include "InputAction.h"
#include "InputCoreTypes.h"
#include "InputMappingContext.h"
#include "InputModifiers.h"
#include "InputTriggers.h"
#include "KeyBindings/KeyBindingCatalog.h"
#include "KeyBindings/KeyBindingsSubsystem.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Settings/ControlsPanelWidget.h"
#include "Settings/KeyBindingRowWidget.h"
#include "Settings/SettingsSubsystem.h"
#include "UObject/Object.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"
#include "KeyBindingsTestHelpers.generated.h"

namespace KeyBindingsTestPrivate
{
	// ---- Row ids (the four movement ids are the ones the spec fixes for the QWERTY layout) ----
	inline const FName IdMoveForward = FName(KeyBindingRowIds::MoveForward);
	inline const FName IdMoveBackward = FName(KeyBindingRowIds::MoveBackward);
	inline const FName IdMoveLeft = FName(KeyBindingRowIds::MoveLeft);
	inline const FName IdMoveRight = FName(KeyBindingRowIds::MoveRight);
	inline const FName IdJump(TEXT("Jump"));
	inline const FName IdSprint(TEXT("Sprint"));
	inline const FName IdPrimary(TEXT("PrimaryAction"));
	inline const FName IdUseItem(TEXT("UseActiveItem"));
	inline const FName IdOpenInventory(TEXT("OpenInventory"));
	inline const FName IdOpenServants(TEXT("OpenServants"));
	inline const FName IdHotbar1(TEXT("Hotbar1"));
	inline const FName IdHotbar2(TEXT("Hotbar2"));
	inline const FName IdDropOne(TEXT("DropOne"));
	inline const FName IdSwap1(TEXT("HotbarSwap1"));
	inline const FName IdGhost(TEXT("Ghost"));

	inline const FName GroupExploration(TEXT("TestExploration"));
	inline const FName GroupInventory(TEXT("TestInventory"));

	// Slot of the Settings UI entry in the controller's UIEntries (same id as the existing settings specs).
	inline const FName SettingsUIId(TEXT("Settings"));

	// The spec's EscapeGuardFrames reposes on GFrameCounter: the tests move it by hand.
	inline void AdvanceFrames(uint64 Count)
	{
		GFrameCounter += Count;
	}

	inline FString KeyLabel(const FKey& Key)
	{
		return Key.IsValid() ? Key.ToString() : FString(TEXT("Invalid"));
	}

	// FKey has no printer for TestEqual: compare with TestTrue and say what was expected.
	inline void ExpectKey(FAutomationTestBase& Test, const FString& What, const FKey& Actual, const FKey& Expected)
	{
		Test.TestTrue(FString::Printf(TEXT("%s: expected %s, got %s"), *What, *KeyLabel(Expected), *KeyLabel(Actual)), Actual == Expected);
	}

	// ---- Mapping context inspection ----

	inline TArray<FKey> KeysOf(const UInputMappingContext* Imc, const UInputAction* Action)
	{
		TArray<FKey> Keys;
		for (const FEnhancedActionKeyMapping& Mapping : Imc->GetMappings())
		{
			if (Mapping.Action.Get() == Action)
			{
				Keys.Add(Mapping.Key);
			}
		}
		return Keys;
	}

	inline const FEnhancedActionKeyMapping* FindMapping(const UInputMappingContext* Imc, const UInputAction* Action, const FKey& Key)
	{
		for (const FEnhancedActionKeyMapping& Mapping : Imc->GetMappings())
		{
			if (Mapping.Action.Get() == Action && Mapping.Key == Key)
			{
				return &Mapping;
			}
		}
		return nullptr;
	}

	inline FString DescribeKeys(const TArray<FKey>& Keys)
	{
		FString Result = TEXT("[");
		for (const FKey& Key : Keys)
		{
			Result += FString::Printf(TEXT(" %s"), *KeyLabel(Key));
		}
		return Result + TEXT(" ]");
	}

	// Order-free multiset comparison: the keys the action is mapped on in the IMC must be exactly Expected.
	inline void ExpectKeys(FAutomationTestBase& Test, const FString& What, const UInputMappingContext* Imc, const UInputAction* Action, const TArray<FKey>& Expected)
	{
		const TArray<FKey> Actual = KeysOf(Imc, Action);
		TArray<FKey> Remaining = Actual;
		bool bSame = Actual.Num() == Expected.Num();
		for (const FKey& Key : Expected)
		{
			bSame &= Remaining.RemoveSingle(Key) > 0;
		}
		Test.TestTrue(FString::Printf(TEXT("%s: expected %s, got %s"), *What, *DescribeKeys(Expected), *DescribeKeys(Actual)), bSame);
	}

	// Same mappings in the same order with the same keys (what a copy that was never remapped, or restored to the defaults, must look like).
	inline bool SameMappingKeys(const UInputMappingContext* A, const UInputMappingContext* B)
	{
		const TArray<FEnhancedActionKeyMapping>& MappingsA = A->GetMappings();
		const TArray<FEnhancedActionKeyMapping>& MappingsB = B->GetMappings();
		if (MappingsA.Num() != MappingsB.Num())
		{
			return false;
		}
		for (int32 Index = 0; Index < MappingsA.Num(); ++Index)
		{
			if (MappingsA[Index].Action.Get() != MappingsB[Index].Action.Get() || !(MappingsA[Index].Key == MappingsB[Index].Key))
			{
				return false;
			}
		}
		return true;
	}

	inline bool HasConflict(const TArray<FKeyBindingConflict>& Conflicts, FName OtherRow, EKeyConflictKind Kind)
	{
		for (const FKeyBindingConflict& Conflict : Conflicts)
		{
			if (Conflict.OtherRowId == OtherRow && Conflict.Kind == Kind)
			{
				return true;
			}
		}
		return false;
	}

	// ---- Saved file of a slot (Saved/Settings/<SlotName>.txt) ----

	inline FString SlotFile(const FString& SlotName) { return USettingsSubsystem::GetSettingsFilePath(SlotName); }

	inline bool SlotExists(const FString& SlotName) { return IFileManager::Get().FileExists(*SlotFile(SlotName)); }

	inline void DeleteSlot(const FString& SlotName) { IFileManager::Get().Delete(*SlotFile(SlotName), false, true, true); }

	inline FString MakeUniqueSlotName(const TCHAR* Prefix)
	{
		return FString::Printf(TEXT("SpookyTest_%s_%s"), Prefix, *FGuid::NewGuid().ToString(EGuidFormats::Digits));
	}

	// Writes raw bytes as the file of the slot (hand-edited or corrupted file).
	inline bool ForgeBytes(const FString& SlotName, const TArray<uint8>& Bytes)
	{
		const FString Path = SlotFile(SlotName);
		IFileManager::Get().MakeDirectory(*FPaths::GetPath(Path), true);
		return FFileHelper::SaveArrayToFile(Bytes, *Path);
	}

	// Writes text byte for byte (no BOM), one line per element, each ended by a newline.
	inline bool ForgeLines(const FString& SlotName, const TArray<FString>& Lines)
	{
		const FString Text = FString::Join(Lines, TEXT("\n")) + TEXT("\n");
		FTCHARToUTF8 Utf8(*Text);
		TArray<uint8> Bytes;
		Bytes.Append(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());
		return ForgeBytes(SlotName, Bytes);
	}

	// Non empty lines of the file, trimmed. False if the file does not exist.
	inline bool ReadFileLines(const FString& SlotName, TArray<FString>& OutLines)
	{
		OutLines.Reset();
		FString Text;
		if (!FFileHelper::LoadFileToString(Text, *SlotFile(SlotName)))
		{
			return false;
		}
		TArray<FString> Raw;
		Text.ParseIntoArrayLines(Raw);
		for (FString& Line : Raw)
		{
			Line.TrimStartAndEndInline();
			if (!Line.IsEmpty())
			{
				OutLines.Add(Line);
			}
		}
		return true;
	}

	// The file must hold exactly these lines (order free). An empty Expected is satisfied by a missing file or an empty one.
	inline void ExpectFileLines(FAutomationTestBase& Test, const FString& What, const FString& SlotName, TArray<FString> Expected)
	{
		TArray<FString> Actual;
		const bool bExists = ReadFileLines(SlotName, Actual);
		if (Expected.IsEmpty())
		{
			Test.TestTrue(FString::Printf(TEXT("%s: no line expected, the file is missing or empty (got %d lines)"), *What, Actual.Num()), !bExists || Actual.IsEmpty());
			return;
		}
		if (!Test.TestTrue(FString::Printf(TEXT("%s: the file exists"), *What), bExists))
		{
			return;
		}
		Actual.Sort();
		Expected.Sort();
		Test.TestTrue(FString::Printf(TEXT("%s: expected [%s] got [%s]"), *What, *FString::Join(Expected, TEXT(" | ")), *FString::Join(Actual, TEXT(" | "))), Actual == Expected);
	}

	// Non-regression guard: no test may create, change or delete the player's real "KeyBindings" file.
	struct FRealFileGuard
	{
		bool bExisted = false;
		FString Content;

		void Capture()
		{
			bExisted = SlotExists(TEXT("KeyBindings"));
			Content.Reset();
			if (bExisted)
			{
				FFileHelper::LoadFileToString(Content, *SlotFile(TEXT("KeyBindings")));
			}
		}

		void Verify(FAutomationTestBase& Test) const
		{
			FString NowContent;
			const bool bExistsNow = SlotExists(TEXT("KeyBindings"));
			if (bExistsNow)
			{
				FFileHelper::LoadFileToString(NowContent, *SlotFile(TEXT("KeyBindings")));
			}
			if (bExistsNow != bExisted || NowContent != Content)
			{
				Test.AddError(TEXT("The test touched the real 'KeyBindings' file of the player (created, changed or deleted)."));
			}
		}
	};

	// ---- Catalog fixture ----

	struct FFixture
	{
		TArray<TStrongObjectPtr<UObject>> Keep;
		TStrongObjectPtr<UGameInstance> BareGameInstance; // Outer of test subsystems (ClassWithin = UGameInstance), never Init()-ed
		TStrongObjectPtr<UKeyBindingsSubsystem> Subsystem;

		UKeyBindingCatalog* Catalog = nullptr;
		UInputMappingContext* ImcGameplay = nullptr;
		UInputMappingContext* ImcInvTab = nullptr;
		UInputMappingContext* ImcInvScreen = nullptr;
		UInputMappingContext* ImcCommon = nullptr; // no catalog row targets it
		UInputAction* Move = nullptr;
		UInputAction* Jump = nullptr;
		UInputAction* Sprint = nullptr;
		UInputAction* Primary = nullptr;
		UInputAction* UseItem = nullptr;
		UInputAction* OpenInv = nullptr;
		UInputAction* OpenServ = nullptr;
		UInputAction* Hotbar = nullptr;
		UInputAction* DropOne = nullptr;
		UInputAction* DropStack = nullptr;
		UInputAction* ModCtrl = nullptr;
		UInputAction* ToggleInv = nullptr;
		UInputAction* HotbarSwap = nullptr;
		UInputAction* Look = nullptr;

		FString SlotName;
		TArray<FName> RowIds;

		// Scalar carried by the mappings of a hotbar slot: never the default (1, 1, 1), so a mapping rebuilt without its modifiers is caught.
		static FVector HotbarScalar(int32 Slot) { return FVector(static_cast<double>(Slot), Slot * 10.0, 0.0); }

		template <typename T>
		T* Own(T* Object)
		{
			Keep.Add(TStrongObjectPtr<UObject>(Object));
			return Object;
		}

		UInputAction* NewAction() { return Own(NewObject<UInputAction>(GetTransientPackage(), NAME_None, RF_Transient)); }
		UInputMappingContext* NewImc() { return Own(NewObject<UInputMappingContext>(GetTransientPackage(), NAME_None, RF_Transient)); }

		static FKeyBindingTarget MakeTarget(UInputMappingContext* Imc, UInputAction* Action, const FKey& DefaultKey, FName Group)
		{
			FKeyBindingTarget Target;
			Target.IMC = Imc;
			Target.Action = Action;
			Target.DefaultKey = DefaultKey;
			Target.ConflictGroup = Group;
			return Target;
		}

		void AddRow(FName Id, bool bAllowMouse, const FText& Section, const TArray<FKeyBindingTarget>& Targets, const TArray<FKeyBindingTarget>& Linked = {})
		{
			FKeyBindingRow Row;
			Row.Id = Id;
			Row.DisplayName = FText::FromString(FString::Printf(TEXT("Row %s"), *Id.ToString()));
			Row.Section = Section;
			Row.bAllowMouse = bAllowMouse;
			Row.Targets = Targets;
			Row.LinkedTargets = Linked;
			Catalog->Rows.Add(Row);
			RowIds.Add(Id);
		}

		void AddMovementMappings()
		{
			// IA_Move shape: Z carries a Swizzle, S a Swizzle and a Negate, Q a Negate, D nothing.
			auto AddSwizzle = [this](FEnhancedActionKeyMapping& Mapping)
			{
				UInputModifierSwizzleAxis* Swizzle = NewObject<UInputModifierSwizzleAxis>(ImcGameplay);
				Swizzle->Order = EInputAxisSwizzle::YXZ;
				Mapping.Modifiers.Add(Swizzle);
			};
			auto AddNegate = [this](FEnhancedActionKeyMapping& Mapping)
			{
				Mapping.Modifiers.Add(NewObject<UInputModifierNegate>(ImcGameplay));
			};
			AddSwizzle(ImcGameplay->MapKey(Move, EKeys::Z));
			FEnhancedActionKeyMapping& Back = ImcGameplay->MapKey(Move, EKeys::S);
			AddSwizzle(Back);
			AddNegate(Back);
			AddNegate(ImcGameplay->MapKey(Move, EKeys::Q));
			ImcGameplay->MapKey(Move, EKeys::D);
		}

		void AddHotbarMapping(UInputMappingContext* Imc, UInputAction* Action, const FKey& Key, int32 Slot)
		{
			FEnhancedActionKeyMapping& Mapping = Imc->MapKey(Action, Key);
			UInputModifierScalar* Scalar = NewObject<UInputModifierScalar>(Imc);
			Scalar->Scalar = HotbarScalar(Slot);
			Mapping.Modifiers.Add(Scalar);
		}

		// Builds the objects, the catalog and a unique slot. Call once per test, then MakeSubsystem().
		void Build()
		{
			Keep.Reset();
			RowIds.Reset();
			SlotName = MakeUniqueSlotName(TEXT("KeyBindings"));
			BareGameInstance.Reset(NewObject<UGameInstance>(GEngine));

			ImcGameplay = NewImc();
			ImcInvTab = NewImc();
			ImcInvScreen = NewImc();
			ImcCommon = NewImc();
			Move = NewAction();
			Jump = NewAction();
			Sprint = NewAction();
			Primary = NewAction();
			UseItem = NewAction();
			OpenInv = NewAction();
			OpenServ = NewAction();
			Hotbar = NewAction();
			DropOne = NewAction();
			DropStack = NewAction();
			ModCtrl = NewAction();
			ToggleInv = NewAction();
			HotbarSwap = NewAction();
			Look = NewAction();
			Catalog = Own(NewObject<UKeyBindingCatalog>(GetTransientPackage(), NAME_None, RF_Transient));

			// Exploration IMC.
			AddMovementMappings();
			ImcGameplay->MapKey(Jump, EKeys::SpaceBar);
			ImcGameplay->MapKey(Jump, EKeys::Gamepad_FaceButton_Bottom); // never targeted by a row: must stay intact
			ImcGameplay->MapKey(Sprint, EKeys::LeftShift);
			ImcGameplay->MapKey(Primary, EKeys::LeftMouseButton);
			ImcGameplay->MapKey(UseItem, EKeys::RightMouseButton);
			ImcGameplay->MapKey(OpenInv, EKeys::E);
			ImcGameplay->MapKey(OpenServ, EKeys::Tab);
			AddHotbarMapping(ImcGameplay, Hotbar, EKeys::One, 1);
			AddHotbarMapping(ImcGameplay, Hotbar, EKeys::Ampersand, 1);
			AddHotbarMapping(ImcGameplay, Hotbar, EKeys::Two, 2);
			AddHotbarMapping(ImcGameplay, Hotbar, EKeys::E_AccentAigu, 2);

			// Inventory IMCs: drop one / drop the stack (Ctrl chord) in the tab context, close and swap in the screen context.
			ImcInvTab->MapKey(DropOne, EKeys::A);
			FEnhancedActionKeyMapping& Stack = ImcInvTab->MapKey(DropStack, EKeys::A);
			UInputTriggerChordAction* Chord = NewObject<UInputTriggerChordAction>(ImcInvTab);
			Chord->ChordAction = ModCtrl;
			Stack.Triggers.Add(Chord);
			ImcInvTab->MapKey(ModCtrl, EKeys::LeftControl);
			ImcInvScreen->MapKey(ToggleInv, EKeys::E);
			ImcInvScreen->MapKey(ToggleInv, EKeys::Tab);
			ImcInvScreen->MapKey(HotbarSwap, EKeys::One);

			// A context without any row (IMC_Common, IMC_MouseLook).
			ImcCommon->MapKey(Look, EKeys::MouseX);

			const FText Exploration = FText::FromString(TEXT("Exploration"));
			const FText Inventory = FText::FromString(TEXT("Inventory"));
			AddRow(IdMoveForward, true, Exploration, { MakeTarget(ImcGameplay, Move, EKeys::Z, GroupExploration) });
			AddRow(IdMoveBackward, true, Exploration, { MakeTarget(ImcGameplay, Move, EKeys::S, GroupExploration) });
			AddRow(IdMoveLeft, true, Exploration, { MakeTarget(ImcGameplay, Move, EKeys::Q, GroupExploration) });
			AddRow(IdMoveRight, true, Exploration, { MakeTarget(ImcGameplay, Move, EKeys::D, GroupExploration) });
			AddRow(IdJump, true, Exploration, { MakeTarget(ImcGameplay, Jump, EKeys::SpaceBar, GroupExploration) });
			AddRow(IdSprint, true, Exploration, { MakeTarget(ImcGameplay, Sprint, EKeys::LeftShift, GroupExploration) });
			AddRow(IdPrimary, true, Exploration, { MakeTarget(ImcGameplay, Primary, EKeys::LeftMouseButton, GroupExploration) });
			AddRow(IdUseItem, true, Exploration, { MakeTarget(ImcGameplay, UseItem, EKeys::RightMouseButton, GroupExploration) });
			// Close screen follows the open key: a Target (it takes the chosen key). Only a digit's AZERTY key is a LinkedTarget.
			AddRow(IdOpenInventory, true, Exploration, { MakeTarget(ImcGameplay, OpenInv, EKeys::E, GroupExploration),
			                                          MakeTarget(ImcInvScreen, ToggleInv, EKeys::E, GroupInventory) });
			AddRow(IdOpenServants, true, Exploration, { MakeTarget(ImcGameplay, OpenServ, EKeys::Tab, GroupExploration),
			                                          MakeTarget(ImcInvScreen, ToggleInv, EKeys::Tab, GroupInventory) });
			AddRow(IdHotbar1, true, Exploration, { MakeTarget(ImcGameplay, Hotbar, EKeys::One, GroupExploration) },
			       { MakeTarget(ImcGameplay, Hotbar, EKeys::Ampersand, GroupExploration) });
			AddRow(IdHotbar2, true, Exploration, { MakeTarget(ImcGameplay, Hotbar, EKeys::Two, GroupExploration) },
			       { MakeTarget(ImcGameplay, Hotbar, EKeys::E_AccentAigu, GroupExploration) });
			AddRow(IdDropOne, false, Inventory, { MakeTarget(ImcInvTab, DropOne, EKeys::A, GroupInventory),
			                                    MakeTarget(ImcInvTab, DropStack, EKeys::A, GroupInventory) });
			AddRow(IdSwap1, false, Inventory, { MakeTarget(ImcInvScreen, HotbarSwap, EKeys::One, GroupInventory) });
		}

		// A row whose target mapping (action + default key) does not exist in its IMC: it must be ignored. Call before MakeSubsystem.
		void AddGhostRow()
		{
			AddRow(IdGhost, true, FText::FromString(TEXT("Exploration")), { MakeTarget(ImcGameplay, Jump, EKeys::J, GroupExploration) });
		}

		// A new subsystem initialized from the catalog and the unique slot (it reads the file if there is one). Replaces the previous one.
		UKeyBindingsSubsystem* MakeSubsystem()
		{
			Subsystem.Reset(NewObject<UKeyBindingsSubsystem>(BareGameInstance.Get()));
			Subsystem->InitializeFromCatalog(Catalog, SlotName);
			return Subsystem.Get();
		}

		void Cleanup()
		{
			Subsystem.Reset();
			BareGameInstance.Reset();
			Keep.Reset();
			Catalog = nullptr;
			DeleteSlot(SlotName);
		}
	};
}

UCLASS(NotBlueprintable, NotBlueprintType, HideDropdown)
class UTestKeyBindingsListener : public UObject
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	UFUNCTION()
	void HandleChanged()
	{
		++Count;
	}

// -----------PROPERTIES-----------
public:
	int32 Count = 0;
};

UCLASS(NotBlueprintable, NotBlueprintType, HideDropdown)
class UTestKeyBindingRow : public UKeyBindingRowWidget
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	// OnRowRefreshed is a Blueprint event: its native body is ProcessEvent(FindFunctionChecked(Name), Parms). Intercepted by name,
	// it records what the Blueprint of the row would have received (same technique as SaveUITestHelpers.h).
	virtual void ProcessEvent(UFunction* Function, void* Parms) override
	{
		if (Function != nullptr && Function->GetFName() == FName(TEXT("OnRowRefreshed")))
		{
			++RefreshEventCount;
			return;
		}
		Super::ProcessEvent(Function, Parms);
	}

// -----------PROPERTIES-----------
public:
	int32 RefreshEventCount = 0;
};

UCLASS(NotBlueprintable, NotBlueprintType, HideDropdown)
class UTestControlsPanel : public UControlsPanelWidget
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	virtual void ProcessEvent(UFunction* Function, void* Parms) override
	{
		if (Function != nullptr && Function->GetFName() == FName(TEXT("OnRowsRebuilt")))
		{
			++RowsRebuiltEventCount;
			return;
		}
		Super::ProcessEvent(Function, Parms);
	}

	// What the engine does when the widget leaves the screen (a C++ test has no viewport to remove it from). NativeDestruct is protected.
	void CallNativeDestruct() { NativeDestruct(); }

	// What Slate sends to the panel before the focused child sees the key (NativeOnPreviewKeyDown is protected).
	FReply CallPreviewKeyDown(const FKey& Key)
	{
		return NativeOnPreviewKeyDown(FGeometry(), FKeyEvent(Key, FModifierKeysState(), 0u, false, 0u, 0u));
	}

	FReply CallPreviewMouseDown(const FKey& Button)
	{
		TSet<FKey> Pressed;
		Pressed.Add(Button);
		return NativeOnPreviewMouseButtonDown(FGeometry(), FPointerEvent(0u, FVector2D::ZeroVector, FVector2D::ZeroVector, Pressed, Button, 0.f, FModifierKeysState()));
	}

	// Rows created by the seam, in creation order (the panel owns its own list: this one only serves the tests).
	UTestKeyBindingRow* FindCreatedRow(FName RowId) const
	{
		for (UTestKeyBindingRow* Row : CreatedRows)
		{
			if (Row != nullptr && Row->GetRowId() == RowId)
			{
				return Row;
			}
		}
		return nullptr;
	}

protected:
	// ASSUMED SIGNATURE (the spec only says "CreateRowWidget, virtual protected"): no parameter, returns the row widget.
	// If the real signature differs, this is the only place to adapt.
	virtual UKeyBindingRowWidget* CreateRowWidget() override
	{
		UTestKeyBindingRow* Row = NewObject<UTestKeyBindingRow>(this, UTestKeyBindingRow::StaticClass(), NAME_None, RF_Transient);
		if (Row != nullptr)
		{
			CreatedRows.Add(Row);
		}
		return Row;
	}

// -----------PROPERTIES-----------
public:
	UPROPERTY()
	TArray<TObjectPtr<UTestKeyBindingRow>> CreatedRows;

	int32 RowsRebuiltEventCount = 0;
};
