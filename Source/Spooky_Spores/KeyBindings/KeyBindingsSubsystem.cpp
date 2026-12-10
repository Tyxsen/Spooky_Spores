// Fill out your copyright notice in the Description page of Project Settings.

#include "KeyBindings/KeyBindingsSubsystem.h"

#include "CoreGlobals.h"
#include "HAL/FileManager.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "Internationalization/Internationalization.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Settings/SettingsSubsystem.h"
#include "Spooky_Spores.h"
#include "UObject/UObjectGlobals.h"

#define LOCTEXT_NAMESPACE "KeyBindings"

namespace
{
	const TCHAR* const KeyBindingsSlotName = TEXT("KeyBindings");

	// Frames after a capture during which Escape is still ignored by the controller
	const uint64 KeyBindingsEscapeGuardFrames = 1;

	// A mapping of an IMC as the system sees it: its key for this row, its IMC and its conflict group
	struct FKeyBindingsEffective
	{
		FKey Key;
		const UInputMappingContext* IMC = nullptr;
		FName Group = NAME_None;
	};

	// Index of the mapping (Action, DefaultKey) in the IMC asset, INDEX_NONE if it does not exist
	int32 KeyBindingsFindMappingIndex(const UInputMappingContext* IMC, const UInputAction* Action, FKey DefaultKey)
	{
		const TArray<FEnhancedActionKeyMapping>& Mappings = IMC->GetMappings();
		for (int32 Index = 0; Index < Mappings.Num(); ++Index)
		{
			if (Mappings[Index].Action.Get() == Action && Mappings[Index].Key == DefaultKey)
			{
				return Index;
			}
		}
		return INDEX_NONE;
	}

	bool KeyBindingsIsTargetValid(const FKeyBindingTarget& Target)
	{
		if (!Target.IMC || !Target.Action) return false;

		const int32 Index = KeyBindingsFindMappingIndex(Target.IMC, Target.Action, Target.DefaultKey);
		if (Index == INDEX_NONE) return false;

		// Only the first mapping is remapped: a second identical pair would silently keep the old key
		const TArray<FEnhancedActionKeyMapping>& Mappings = Target.IMC->GetMappings();
		for (int32 Other = Index + 1; Other < Mappings.Num(); ++Other)
		{
			if (Mappings[Other].Action.Get() == Target.Action.Get() && Mappings[Other].Key == Target.DefaultKey)
			{
				UE_LOG(LogSpooky_Spores, Warning, TEXT("IMC '%s' maps action '%s' on key '%s' more than once: only the first mapping is remapped"),
					*GetNameSafe(Target.IMC), *GetNameSafe(Target.Action), *Target.DefaultKey.ToString());
				break;
			}
		}
		return true;
	}

	// The mappings a row drives, with the key each one has when the row holds RowKey (linked ones are inert unless at default)
	void KeyBindingsCollectEffective(const FKeyBindingRow& Row, FKey RowKey, FKey RowDefaultKey, TArray<FKeyBindingsEffective>& OutEffective)
	{
		for (const FKeyBindingTarget& Target : Row.Targets)
		{
			OutEffective.Add({ RowKey, Target.IMC, Target.ConflictGroup });
		}
		const bool bAtDefault = (RowKey == RowDefaultKey);
		for (const FKeyBindingTarget& Target : Row.LinkedTargets)
		{
			OutEffective.Add({ bAtDefault ? Target.DefaultKey : FKey(EKeys::Invalid), Target.IMC, Target.ConflictGroup });
		}
	}
}

void UKeyBindingsSubsystem::InitializeFromCatalog(const UKeyBindingCatalog* Catalog, const FString& InSlotName)
{
	Rows.Reset();
	IMCCopies.Reset();
	CommittedKeys.Reset();
	PendingKeys.Reset();
	SlotName = InSlotName;
	CapturingRowId = NAME_None;
	bHasCaptured = false;
	LastCaptureEndFrame = 0;
	SourceCatalog = Catalog;

	if (!Catalog)
	{
		return;
	}

	for (const FKeyBindingRow& Row : Catalog->Rows)
	{
		if (Row.Id.IsNone())
		{
			UE_LOG(LogSpooky_Spores, Warning, TEXT("Key binding row ignored: empty Id"));
			continue;
		}
		if (FindRow(Row.Id))
		{
			UE_LOG(LogSpooky_Spores, Warning, TEXT("Key binding row '%s' ignored: duplicate Id"), *Row.Id.ToString());
			continue;
		}
		if (Row.Targets.IsEmpty())
		{
			UE_LOG(LogSpooky_Spores, Warning, TEXT("Key binding row '%s' ignored: no target"), *Row.Id.ToString());
			continue;
		}

		bool bAllTargetsExist = true;
		for (const FKeyBindingTarget& Target : Row.Targets)
		{
			bAllTargetsExist &= KeyBindingsIsTargetValid(Target);
		}
		for (const FKeyBindingTarget& Target : Row.LinkedTargets)
		{
			bAllTargetsExist &= KeyBindingsIsTargetValid(Target);
		}
		if (!bAllTargetsExist)
		{
			UE_LOG(LogSpooky_Spores, Warning, TEXT("Key binding row '%s' ignored: a target has no mapping (Action, DefaultKey) in its IMC"), *Row.Id.ToString());
			continue;
		}

		Rows.Add(Row);
		CommittedKeys.Add(Row.Id, GetRowDefaultKey(Row));
	}

	// The default keys must not conflict with each other (the load of the file relies on it to end)
	for (const FKeyBindingRow& Row : Rows)
	{
		for (const FKeyBindingConflict& Conflict : ComputeConflicts(Row, CommittedKeys))
		{
			if (Conflict.Kind == EKeyConflictKind::SameIMC)
			{
				UE_LOG(LogSpooky_Spores, Warning, TEXT("Key binding defaults of '%s' and '%s' conflict in the same IMC"), *Row.Id.ToString(), *Conflict.OtherRowId.ToString());
			}
		}
	}

	LoadFromFile();
	PendingKeys = CommittedKeys;
}

void UKeyBindingsSubsystem::SetCatalog(const UKeyBindingCatalog* Catalog)
{
	if (Catalog && SourceCatalog.Get() == Catalog) return;

	InitializeFromCatalog(Catalog, KeyBindingsSlotName);
}

TArray<FKeyBindingRow> UKeyBindingsSubsystem::GetRows() const
{
	return Rows;
}

FText UKeyBindingsSubsystem::GetRowDisplayName(FName RowId) const
{
	const FKeyBindingRow* Row = FindRow(RowId);
	return Row ? Row->DisplayName : FText::GetEmpty();
}

FText UKeyBindingsSubsystem::GetRowSection(FName RowId) const
{
	const FKeyBindingRow* Row = FindRow(RowId);
	return Row ? Row->Section : FText::GetEmpty();
}

FKey UKeyBindingsSubsystem::GetDefaultKey(FName RowId) const
{
	const FKeyBindingRow* Row = FindRow(RowId);
	if (!Row)
	{
		UE_LOG(LogSpooky_Spores, Warning, TEXT("GetDefaultKey: unknown key binding row '%s'"), *RowId.ToString());
		return EKeys::Invalid;
	}
	return GetRowDefaultKey(*Row);
}

FKey UKeyBindingsSubsystem::GetCommittedKey(FName RowId) const
{
	const FKey* Key = CommittedKeys.Find(RowId);
	if (!Key)
	{
		UE_LOG(LogSpooky_Spores, Warning, TEXT("GetCommittedKey: unknown key binding row '%s'"), *RowId.ToString());
		return EKeys::Invalid;
	}
	return *Key;
}

FKey UKeyBindingsSubsystem::GetPendingKey(FName RowId) const
{
	const FKey* Key = PendingKeys.Find(RowId);
	if (!Key)
	{
		UE_LOG(LogSpooky_Spores, Warning, TEXT("GetPendingKey: unknown key binding row '%s'"), *RowId.ToString());
		return EKeys::Invalid;
	}
	return *Key;
}

bool UKeyBindingsSubsystem::TrySetPendingKey(FName RowId, FKey Key, FText& OutRefusal)
{
	OutRefusal = FText::GetEmpty();

	const FKeyBindingRow* Row = FindRow(RowId);
	if (!Row)
	{
		UE_LOG(LogSpooky_Spores, Warning, TEXT("TrySetPendingKey: unknown key binding row '%s'"), *RowId.ToString());
		OutRefusal = LOCTEXT("UnknownRow", "Action inconnue.");
		return false;
	}

	const FText Refusal = GetKeyRefusal(*Row, Key);
	if (!Refusal.IsEmpty())
	{
		OutRefusal = Refusal;
		return false;
	}

	FKey& PendingKey = PendingKeys.FindChecked(RowId);
	if (PendingKey != Key)
	{
		PendingKey = Key;
		OnBindingsChanged.Broadcast();
	}
	return true;
}

void UKeyBindingsSubsystem::ResetRowToDefault(FName RowId)
{
	const FKeyBindingRow* Row = FindRow(RowId);
	if (!Row)
	{
		UE_LOG(LogSpooky_Spores, Warning, TEXT("ResetRowToDefault: unknown key binding row '%s'"), *RowId.ToString());
		return;
	}

	FKey& PendingKey = PendingKeys.FindChecked(RowId);
	const FKey DefaultKey = GetRowDefaultKey(*Row);
	if (PendingKey != DefaultKey)
	{
		PendingKey = DefaultKey;
		OnBindingsChanged.Broadcast();
	}
}

void UKeyBindingsSubsystem::ResetAllToDefault()
{
	bool bChanged = false;
	for (const FKeyBindingRow& Row : Rows)
	{
		FKey& PendingKey = PendingKeys.FindChecked(Row.Id);
		const FKey DefaultKey = GetRowDefaultKey(Row);
		if (PendingKey != DefaultKey)
		{
			PendingKey = DefaultKey;
			bChanged = true;
		}
	}
	if (bChanged)
	{
		OnBindingsChanged.Broadcast();
	}
}

void UKeyBindingsSubsystem::ApplyQwertyLayout()
{
	const TPair<FName, FKey> Layout[] =
	{
		{ KeyBindingRowIds::MoveForward, EKeys::W },
		{ KeyBindingRowIds::MoveLeft, EKeys::A },
		{ KeyBindingRowIds::MoveBackward, EKeys::S },
		{ KeyBindingRowIds::MoveRight, EKeys::D }
	};

	bool bChanged = false;
	for (const TPair<FName, FKey>& Entry : Layout)
	{
		FKey* PendingKey = PendingKeys.Find(Entry.Key);
		if (!PendingKey)
		{
			UE_LOG(LogSpooky_Spores, Warning, TEXT("ApplyQwertyLayout: no key binding row '%s'"), *Entry.Key.ToString());
			continue;
		}
		if (*PendingKey != Entry.Value)
		{
			*PendingKey = Entry.Value;
			bChanged = true;
		}
	}
	if (bChanged)
	{
		OnBindingsChanged.Broadcast();
	}
}

void UKeyBindingsSubsystem::DiscardPending()
{
	EndCapture();

	if (PendingKeys.OrderIndependentCompareEqual(CommittedKeys)) return;

	PendingKeys = CommittedKeys;
	OnBindingsChanged.Broadcast();
}

bool UKeyBindingsSubsystem::CanSave(FText& OutReason) const
{
	OutReason = FText::GetEmpty();

	FName RowId;
	FName OtherRowId;
	if (!HasSameIMCConflict(PendingKeys, RowId, OtherRowId)) return true;

	FKeyBindingConflict Conflict;
	Conflict.OtherRowId = OtherRowId;
	Conflict.Kind = EKeyConflictKind::SameIMC;
	const FKeyBindingRow* Row = FindRow(RowId);
	OutReason = FText::Format(LOCTEXT("CannotSave", "\u00ab {0} \u00bb : {1}"),
		Row ? Row->DisplayName : FText::FromName(RowId), GetConflictMessage(Conflict));
	return false;
}

bool UKeyBindingsSubsystem::SaveAndApply(FText& OutReason)
{
	if (!CanSave(OutReason)) return false;

	if (!WriteFile(PendingKeys))
	{
		OutReason = LOCTEXT("WriteFailed", "\u00c9criture du fichier des touches impossible.");
		return false;
	}

	CommittedKeys = PendingKeys;
	for (const TPair<TObjectPtr<UInputMappingContext>, TObjectPtr<UInputMappingContext>>& Pair : IMCCopies)
	{
		ApplyCommittedKeys(Pair.Key, Pair.Value);
	}

	OnBindingsApplied.Broadcast();
	OnBindingsChanged.Broadcast();
	return true;
}

int32 UKeyBindingsSubsystem::GetPendingChangeCount() const
{
	int32 Count = 0;
	for (const FKeyBindingRow& Row : Rows)
	{
		Count += IsRowModified(Row.Id) ? 1 : 0;
	}
	return Count;
}

int32 UKeyBindingsSubsystem::GetConflictCount() const
{
	int32 Count = 0;
	for (const FKeyBindingRow& Row : Rows)
	{
		Count += ComputeConflicts(Row, PendingKeys).IsEmpty() ? 0 : 1;
	}
	return Count;
}

bool UKeyBindingsSubsystem::IsRowModified(FName RowId) const
{
	const FKey* Pending = PendingKeys.Find(RowId);
	const FKey* Committed = CommittedKeys.Find(RowId);
	return Pending && Committed && *Pending != *Committed;
}

TArray<FKeyBindingConflict> UKeyBindingsSubsystem::GetConflicts(FName RowId) const
{
	const FKeyBindingRow* Row = FindRow(RowId);
	return Row ? ComputeConflicts(*Row, PendingKeys) : TArray<FKeyBindingConflict>();
}

FText UKeyBindingsSubsystem::GetConflictMessage(const FKeyBindingConflict& Conflict) const
{
	const FKeyBindingRow* Other = FindRow(Conflict.OtherRowId);
	const FText OtherName = Other ? Other->DisplayName : FText::FromName(Conflict.OtherRowId);

	if (Conflict.Kind == EKeyConflictKind::SameIMC)
	{
		return FText::Format(LOCTEXT("SameIMCConflict", "M\u00eame touche que \u00ab {0} \u00bb : sauvegarde impossible tant que les deux actions la partagent"), OtherName);
	}
	return FText::Format(LOCTEXT("MaskedConflict", "M\u00eame touche que \u00ab {0} \u00bb : une seule des deux fonctionnera"), OtherName);
}

bool UKeyBindingsSubsystem::BeginCapture(FName RowId)
{
	if (!FindRow(RowId))
	{
		UE_LOG(LogSpooky_Spores, Warning, TEXT("BeginCapture: unknown key binding row '%s'"), *RowId.ToString());
		return false;
	}

	CapturingRowId = RowId;
	OnBindingsChanged.Broadcast();
	return true;
}

void UKeyBindingsSubsystem::CancelCapture()
{
	EndCapture();
}

bool UKeyBindingsSubsystem::HandleCaptureKey(FKey Key, FText& OutRefusal)
{
	OutRefusal = FText::GetEmpty();
	if (!IsCapturing()) return false;

	if (Key == EKeys::Escape)
	{
		EndCapture();
		return true;
	}

	if (!TrySetPendingKey(CapturingRowId, Key, OutRefusal)) return false;

	EndCapture();
	return true;
}

bool UKeyBindingsSubsystem::IsCapturing() const
{
	return !CapturingRowId.IsNone();
}

FName UKeyBindingsSubsystem::GetCapturingRowId() const
{
	return CapturingRowId;
}

bool UKeyBindingsSubsystem::IsEscapeGuardActive() const
{
	return IsCapturing() || (bHasCaptured && GFrameCounter - LastCaptureEndFrame <= KeyBindingsEscapeGuardFrames);
}

UInputMappingContext* UKeyBindingsSubsystem::ResolveIMC(const UInputMappingContext* Source)
{
	if (!Source) return nullptr;

	// The map is keyed by the asset pointer; the source itself is never written
	UInputMappingContext* MutableSource = const_cast<UInputMappingContext*>(Source);
	if (const TObjectPtr<UInputMappingContext>* Existing = IMCCopies.Find(MutableSource))
	{
		return *Existing;
	}

	const bool bIsDriven = Rows.ContainsByPredicate([Source](const FKeyBindingRow& Row)
	{
		return Row.Targets.ContainsByPredicate([Source](const FKeyBindingTarget& Target) { return Target.IMC.Get() == Source; })
			|| Row.LinkedTargets.ContainsByPredicate([Source](const FKeyBindingTarget& Target) { return Target.IMC.Get() == Source; });
	});
	if (!bIsDriven) return MutableSource;

	UInputMappingContext* Copy = DuplicateObject<UInputMappingContext>(Source, this);
	Copy->SetFlags(RF_Transient);
	ApplyCommittedKeys(Source, Copy);
	IMCCopies.Add(MutableSource, Copy);
	return Copy;
}

void UKeyBindingsSubsystem::LoadFromFile()
{
	const FString FilePath = USettingsSubsystem::GetSettingsFilePath(SlotName);
	if (!FPaths::FileExists(FilePath))
	{
		UE_LOG(LogSpooky_Spores, Log, TEXT("No key bindings file '%s': defaults used"), *FilePath);
		return;
	}

	// LoadFileToString converts any byte sequence without asserting (invalid UTF-8 is replaced)
	FString Content;
	if (!FFileHelper::LoadFileToString(Content, *FilePath))
	{
		UE_LOG(LogSpooky_Spores, Warning, TEXT("Key bindings file '%s' is unreadable: defaults used"), *FilePath);
		return;
	}

	// The file can be edited by hand. Ids are compared as strings against the rows, key names as strings against the engine
	// keys (never turned into FName). Values are never logged (a line can be huge).
	TMap<FString, TArray<FString>> FileEntries;
	TArray<FString> Lines;
	Content.ParseIntoArrayLines(Lines);
	for (const FString& Line : Lines)
	{
		FString IdText;
		FString KeyText;
		if (Line.Split(TEXT("="), &IdText, &KeyText))
		{
			FileEntries.FindOrAdd(IdText.TrimStartAndEnd().ToLower()).Add(KeyText.TrimStartAndEnd());
		}
	}
	if (FileEntries.IsEmpty()) return;

	TMap<FString, FKey> KnownKeys;
	TArray<FKey> AllKeys;
	EKeys::GetAllKeys(AllKeys);
	for (const FKey& Key : AllKeys)
	{
		KnownKeys.Add(Key.ToString(), Key);
	}

	for (const FKeyBindingRow& Row : Rows)
	{
		const TArray<FString>* Values = FileEntries.Find(Row.Id.ToString().ToLower());
		if (!Values) continue;

		if (Values->Num() != 1)
		{
			UE_LOG(LogSpooky_Spores, Warning, TEXT("Key bindings file: row '%s' appears %d times, default used"), *Row.Id.ToString(), Values->Num());
			continue;
		}

		const FKey* Key = (*Values)[0].IsEmpty() ? nullptr : KnownKeys.Find((*Values)[0]);
		if (!Key)
		{
			UE_LOG(LogSpooky_Spores, Warning, TEXT("Key bindings file: row '%s' has an empty or unknown key, default used"), *Row.Id.ToString());
			continue;
		}
		if (!GetKeyRefusal(Row, *Key).IsEmpty())
		{
			UE_LOG(LogSpooky_Spores, Warning, TEXT("Key bindings file: key '%s' is not allowed on row '%s', default used"), *Key->ToString(), *Row.Id.ToString());
			continue;
		}

		CommittedKeys[Row.Id] = *Key;
	}

	// Same key twice in the same IMC: every row involved goes back to its default, whatever the order of the lines. Repeated
	// because a row back to default can conflict with another one. Ends: each pass that goes on moves a row to its default.
	bool bResetSomething = true;
	while (bResetSomething)
	{
		bResetSomething = false;

		TSet<FName> RowsInConflict;
		for (const FKeyBindingRow& Row : Rows)
		{
			for (const FKeyBindingConflict& Conflict : ComputeConflicts(Row, CommittedKeys))
			{
				if (Conflict.Kind == EKeyConflictKind::SameIMC)
				{
					RowsInConflict.Add(Row.Id);
				}
			}
		}

		for (const FName& RowId : RowsInConflict)
		{
			const FKey DefaultKey = GetRowDefaultKey(*FindRow(RowId));
			FKey& CommittedKey = CommittedKeys.FindChecked(RowId);
			if (CommittedKey != DefaultKey)
			{
				UE_LOG(LogSpooky_Spores, Warning, TEXT("Key bindings file: row '%s' conflicts with another one in the same IMC, default used"), *RowId.ToString());
				CommittedKey = DefaultKey;
				bResetSomething = true;
			}
		}
	}
}

bool UKeyBindingsSubsystem::WriteFile(const TMap<FName, FKey>& Keys) const
{
	// One "Id=Key" line per row that differs from its default (a default changed later in an IMC is still followed)
	FString Content;
	for (const FKeyBindingRow& Row : Rows)
	{
		const FKey& Key = Keys.FindChecked(Row.Id);
		if (Key != GetRowDefaultKey(Row))
		{
			Content += FString::Printf(TEXT("%s=%s"), *Row.Id.ToString(), *Key.ToString());
			Content += LINE_TERMINATOR;
		}
	}

	const FString FilePath = USettingsSubsystem::GetSettingsFilePath(SlotName);
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(FilePath), true);
	if (!FFileHelper::SaveStringToFile(Content, *FilePath))
	{
		UE_LOG(LogSpooky_Spores, Warning, TEXT("Failed to write the key bindings file '%s'"), *FilePath);
		return false;
	}
	return true;
}

FText UKeyBindingsSubsystem::GetKeyRefusal(const FKeyBindingRow& Row, FKey Key) const
{
	if (!Key.IsValid())
	{
		return LOCTEXT("RefusedInvalid", "Touche inconnue.");
	}
	if (Key == EKeys::Escape)
	{
		return LOCTEXT("RefusedEscape", "\u00c9chap est r\u00e9serv\u00e9e au menu.");
	}
	if (Key == EKeys::Tilde)
	{
		return LOCTEXT("RefusedTilde", "Cette touche est r\u00e9serv\u00e9e \u00e0 la console.");
	}
	if (Key.IsGamepadKey() || Key.IsTouch())
	{
		return LOCTEXT("RefusedDevice", "Seuls le clavier et la souris sont g\u00e9r\u00e9s.");
	}
	if (Key.IsMouseButton())
	{
		// The wheel carries the mouse flag too: only the five buttons are accepted
		const bool bIsWhitelisted = Key == EKeys::LeftMouseButton || Key == EKeys::RightMouseButton || Key == EKeys::MiddleMouseButton
			|| Key == EKeys::ThumbMouseButton || Key == EKeys::ThumbMouseButton2;
		if (!bIsWhitelisted)
		{
			return LOCTEXT("RefusedMouse", "Cette entr\u00e9e de la souris n'est pas permise.");
		}
		if (!Row.bAllowMouse)
		{
			return LOCTEXT("RefusedMouseRow", "La souris n'est pas permise pour cette action.");
		}
		return FText::GetEmpty();
	}
	if (!Key.IsDigital())
	{
		return LOCTEXT("RefusedAxis", "Seules les touches \u00e0 deux \u00e9tats sont permises.");
	}
	return FText::GetEmpty();
}

const FKeyBindingRow* UKeyBindingsSubsystem::FindRow(FName RowId) const
{
	return Rows.FindByPredicate([RowId](const FKeyBindingRow& Row)
	{
		return Row.Id == RowId;
	});
}

FKey UKeyBindingsSubsystem::GetRowDefaultKey(const FKeyBindingRow& Row) const
{
	// Rows without a target are rejected at initialization
	return Row.Targets[0].DefaultKey;
}

TArray<FKeyBindingConflict> UKeyBindingsSubsystem::ComputeConflicts(const FKeyBindingRow& Row, const TMap<FName, FKey>& Keys) const
{
	TArray<FKeyBindingsEffective> Own;
	KeyBindingsCollectEffective(Row, Keys.FindChecked(Row.Id), GetRowDefaultKey(Row), Own);

	TArray<FKeyBindingConflict> Conflicts;
	for (const FKeyBindingRow& Other : Rows)
	{
		if (Other.Id == Row.Id) continue;

		TArray<FKeyBindingsEffective> OtherEffective;
		KeyBindingsCollectEffective(Other, Keys.FindChecked(Other.Id), GetRowDefaultKey(Other), OtherEffective);

		bool bConflicts = false;
		bool bSameIMC = false;
		for (const FKeyBindingsEffective& A : Own)
		{
			for (const FKeyBindingsEffective& B : OtherEffective)
			{
				if (A.Key.IsValid() && A.Key == B.Key && A.Group == B.Group)
				{
					bConflicts = true;
					bSameIMC |= (A.IMC == B.IMC);
				}
			}
		}

		if (bConflicts)
		{
			FKeyBindingConflict Conflict;
			Conflict.OtherRowId = Other.Id;
			Conflict.Kind = bSameIMC ? EKeyConflictKind::SameIMC : EKeyConflictKind::Masked;
			Conflicts.Add(Conflict);
		}
	}
	return Conflicts;
}

bool UKeyBindingsSubsystem::HasSameIMCConflict(const TMap<FName, FKey>& Keys, FName& OutRowId, FName& OutOtherRowId) const
{
	for (const FKeyBindingRow& Row : Rows)
	{
		for (const FKeyBindingConflict& Conflict : ComputeConflicts(Row, Keys))
		{
			if (Conflict.Kind == EKeyConflictKind::SameIMC)
			{
				OutRowId = Row.Id;
				OutOtherRowId = Conflict.OtherRowId;
				return true;
			}
		}
	}
	return false;
}

void UKeyBindingsSubsystem::ApplyCommittedKeys(const UInputMappingContext* Source, UInputMappingContext* Copy) const
{
	// The mapping is found in the untouched source (Action + default key), then written at the same index in the copy
	for (const FKeyBindingRow& Row : Rows)
	{
		const FKey RowKey = CommittedKeys.FindChecked(Row.Id);
		const bool bAtDefault = (RowKey == GetRowDefaultKey(Row));

		for (const FKeyBindingTarget& Target : Row.Targets)
		{
			if (Target.IMC.Get() != Source) continue;
			Copy->GetMapping(KeyBindingsFindMappingIndex(Source, Target.Action, Target.DefaultKey)).Key = RowKey;
		}
		for (const FKeyBindingTarget& Target : Row.LinkedTargets)
		{
			if (Target.IMC.Get() != Source) continue;
			Copy->GetMapping(KeyBindingsFindMappingIndex(Source, Target.Action, Target.DefaultKey)).Key = bAtDefault ? Target.DefaultKey : FKey(EKeys::Invalid);
		}
	}
}

void UKeyBindingsSubsystem::EndCapture()
{
	if (!IsCapturing()) return;

	CapturingRowId = NAME_None;
	LastCaptureEndFrame = GFrameCounter;
	bHasCaptured = true;
	OnBindingsChanged.Broadcast();
}

#undef LOCTEXT_NAMESPACE
