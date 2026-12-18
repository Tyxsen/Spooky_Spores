// Automation Specs for the key remapping subsystem (UKeyBindingsSubsystem): catalog, copies of mapping contexts, saved file, refused keys,
// conflicts (SameIMC / Masked), CanSave / SaveAndApply, capture, pending / discard, QWERTY layout, reset.
// Source of truth: docs/specs/key-remapping.md (removed at merge), acceptance criteria 1 to 10 and its edge cases. Written from the spec only.
//
// No world and no controller here: the subsystem lives under a bare UGameInstance (ClassWithin = UGameInstance, never Init()-ed, so the real
// "KeyBindings" slot is never read) and is initialized through the test seam InitializeFromCatalog(Catalog, UniqueSlot). The catalog and its
// mapping contexts are transient objects built by KeyBindingsTestPrivate::FFixture (Tests/KeyBindingsTestHelpers.h).
// Every test lists its mutation: the change of behaviour that must turn it red.
//
// Not automated here (see the report): the controller applying ResolveIMC inside ApplyMappingContext (the test controller overrides that
// seam), the real key routing, the warning logs (the framework only fails on Error, and an expected-message filter would also hide an Error).

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/KeyBindingsTestHelpers.h"
#include "Algo/Reverse.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "InputModifiers.h"
#include "InputTriggers.h"
#include "KeyBindings/KeyBindingCatalog.h"
#include "KeyBindings/KeyBindingsSubsystem.h"
#include "Math/RandomStream.h"
#include "Misc/ScopeExit.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

BEGIN_DEFINE_SPEC(FKeyBindingsSubsystemSpec, "SpookySpores.KeyBindings.Subsystem",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

	KeyBindingsTestPrivate::FFixture Fx;
	KeyBindingsTestPrivate::FRealFileGuard RealFileGuard;
	UKeyBindingsSubsystem* Sub = nullptr;

	// TrySetPendingKey that must be accepted.
	bool SetPending(FName Id, const FKey& Key);
	// SaveAndApply that must be accepted.
	bool SaveOk();
	void ExpectPending(FName Id, const FKey& Expected, const FString& What);
	void ExpectCommitted(const UKeyBindingsSubsystem* S, FName Id, const FKey& Expected, const FString& What);
	// Every row of the catalog is at its default key except the ones listed.
	void ExpectCommittedExcept(const UKeyBindingsSubsystem* S, const TMap<FName, FKey>& Overrides, const FString& What);
	void ExpectPendingExcept(const UKeyBindingsSubsystem* S, const TMap<FName, FKey>& Overrides, const FString& What);
	// Reloads the file in a fresh subsystem (Sub points to it afterwards).
	void Reload();

END_DEFINE_SPEC(FKeyBindingsSubsystemSpec)

bool FKeyBindingsSubsystemSpec::SetPending(FName Id, const FKey& Key)
{
	FText Refusal;
	return TestTrue(FString::Printf(TEXT("harness: TrySetPendingKey(%s, %s) is accepted"), *Id.ToString(), *KeyBindingsTestPrivate::KeyLabel(Key)),
	                Sub->TrySetPendingKey(Id, Key, Refusal));
}

bool FKeyBindingsSubsystemSpec::SaveOk()
{
	FText Reason;
	return TestTrue(TEXT("harness: SaveAndApply is accepted"), Sub->SaveAndApply(Reason));
}

void FKeyBindingsSubsystemSpec::ExpectPending(FName Id, const FKey& Expected, const FString& What)
{
	KeyBindingsTestPrivate::ExpectKey(*this, FString::Printf(TEXT("%s: pending key of %s"), *What, *Id.ToString()), Sub->GetPendingKey(Id), Expected);
}

void FKeyBindingsSubsystemSpec::ExpectCommitted(const UKeyBindingsSubsystem* S, FName Id, const FKey& Expected, const FString& What)
{
	KeyBindingsTestPrivate::ExpectKey(*this, FString::Printf(TEXT("%s: committed key of %s"), *What, *Id.ToString()), S->GetCommittedKey(Id), Expected);
}

void FKeyBindingsSubsystemSpec::ExpectCommittedExcept(const UKeyBindingsSubsystem* S, const TMap<FName, FKey>& Overrides, const FString& What)
{
	for (const FName& Id : Fx.RowIds)
	{
		const FKey* Override = Overrides.Find(Id);
		ExpectCommitted(S, Id, Override != nullptr ? *Override : S->GetDefaultKey(Id), What);
	}
}

void FKeyBindingsSubsystemSpec::ExpectPendingExcept(const UKeyBindingsSubsystem* S, const TMap<FName, FKey>& Overrides, const FString& What)
{
	for (const FName& Id : Fx.RowIds)
	{
		const FKey* Override = Overrides.Find(Id);
		KeyBindingsTestPrivate::ExpectKey(*this, FString::Printf(TEXT("%s: pending key of %s"), *What, *Id.ToString()), S->GetPendingKey(Id),
		                                  Override != nullptr ? *Override : S->GetDefaultKey(Id));
	}
}

void FKeyBindingsSubsystemSpec::Reload()
{
	Sub = Fx.MakeSubsystem();
}

void FKeyBindingsSubsystemSpec::Define()
{
	using namespace KeyBindingsTestPrivate;

	BeforeEach([this]()
	{
		RealFileGuard.Capture();
		Fx.Build();
		Sub = Fx.MakeSubsystem();
	});

	AfterEach([this]()
	{
		Sub = nullptr;
		Fx.Cleanup();
		RealFileGuard.Verify(*this);
	});

	// ---------------------------------------------------------------------------------------------------------------
	// Criterion 1: application on transient copies
	// ---------------------------------------------------------------------------------------------------------------

	// Mutation: the remap is applied to the source IMC (asset) -> the source lines turn red; applied at TrySetPendingKey instead of SaveAndApply ->
	//           the "pending only" line turns red; a mapping is rebuilt with MapKey (modifiers lost) -> the Swizzle / Scalar lines turn red;
	//           every mapping of the action is remapped instead of the (action, default key) one -> the gamepad line and the S / Q lines turn red;
	//           ResolveIMC builds a new copy at every call -> the "same copy" line turns red.
	It("Criterion 1: SaveAndApply remaps the IMC copy only and keeps modifiers and the other mappings", [this]()
	{
		UInputMappingContext* Copy = Sub->ResolveIMC(Fx.ImcGameplay);
		if (!TestNotNull(TEXT("ResolveIMC returns a copy"), Copy)) { return; }
		TestTrue(TEXT("the copy is not the asset itself"), Copy != Fx.ImcGameplay);
		ExpectKeys(*this, TEXT("before: copy Jump"), Copy, Fx.Jump, { EKeys::SpaceBar, EKeys::Gamepad_FaceButton_Bottom });

		if (!SetPending(IdJump, EKeys::F) || !SetPending(IdMoveForward, EKeys::W) || !SetPending(IdHotbar1, EKeys::K)) { return; }
		ExpectKeys(*this, TEXT("pending only: copy Jump still default"), Copy, Fx.Jump, { EKeys::SpaceBar, EKeys::Gamepad_FaceButton_Bottom });
		ExpectKeys(*this, TEXT("pending only: copy Move still default"), Copy, Fx.Move, { EKeys::Z, EKeys::S, EKeys::Q, EKeys::D });
		TestTrue(TEXT("pending only: the whole copy is still the default one"), SameMappingKeys(Copy, Fx.ImcGameplay));

		if (!SaveOk()) { return; }
		TestTrue(TEXT("the copy is updated in place (the controller already holds it)"), Sub->ResolveIMC(Fx.ImcGameplay) == Copy);
		ExpectKeys(*this, TEXT("copy Jump"), Copy, Fx.Jump, { EKeys::F, EKeys::Gamepad_FaceButton_Bottom });
		ExpectKeys(*this, TEXT("copy Move"), Copy, Fx.Move, { EKeys::W, EKeys::S, EKeys::Q, EKeys::D });
		TestEqual(TEXT("the copy keeps the same number of mappings"), Copy->GetMappings().Num(), Fx.ImcGameplay->GetMappings().Num());

		// Modifiers survive, on the moved mapping and on the untouched ones.
		const FEnhancedActionKeyMapping* Forward = FindMapping(Copy, Fx.Move, EKeys::W);
		if (TestNotNull(TEXT("the forward mapping now sits on W"), Forward) && TestEqual(TEXT("forward keeps its single modifier"), Forward->Modifiers.Num(), 1))
		{
			const UInputModifierSwizzleAxis* Swizzle = Cast<UInputModifierSwizzleAxis>(Forward->Modifiers[0].Get());
			if (TestNotNull(TEXT("forward modifier is still a Swizzle"), Swizzle))
			{
				TestTrue(TEXT("with the same axis order"), Swizzle->Order == EInputAxisSwizzle::YXZ);
			}
		}
		const FEnhancedActionKeyMapping* Backward = FindMapping(Copy, Fx.Move, EKeys::S);
		if (TestNotNull(TEXT("the backward mapping is still on S"), Backward))
		{
			TestEqual(TEXT("backward keeps Swizzle and Negate"), Backward->Modifiers.Num(), 2);
		}
		const FEnhancedActionKeyMapping* Slot = FindMapping(Copy, Fx.Hotbar, EKeys::K);
		if (TestNotNull(TEXT("hotbar slot 1 now sits on K"), Slot) && TestEqual(TEXT("it keeps its Scalar"), Slot->Modifiers.Num(), 1))
		{
			const UInputModifierScalar* Scalar = Cast<UInputModifierScalar>(Slot->Modifiers[0].Get());
			if (TestNotNull(TEXT("the modifier is still a Scalar"), Scalar))
			{
				TestTrue(TEXT("with the same value"), Scalar->Scalar.Equals(FFixture::HotbarScalar(1)));
			}
		}
		const FEnhancedActionKeyMapping* Slot2 = FindMapping(Copy, Fx.Hotbar, EKeys::Two);
		if (TestNotNull(TEXT("hotbar slot 2 is untouched"), Slot2) && TestEqual(TEXT("and keeps its Scalar"), Slot2->Modifiers.Num(), 1))
		{
			const UInputModifierScalar* Scalar = Cast<UInputModifierScalar>(Slot2->Modifiers[0].Get());
			TestTrue(TEXT("slot 2 Scalar value"), Scalar != nullptr && Scalar->Scalar.Equals(FFixture::HotbarScalar(2)));
		}

		// The asset is never modified (the editor would mark it dirty in PIE).
		ExpectKeys(*this, TEXT("source Jump"), Fx.ImcGameplay, Fx.Jump, { EKeys::SpaceBar, EKeys::Gamepad_FaceButton_Bottom });
		ExpectKeys(*this, TEXT("source Move"), Fx.ImcGameplay, Fx.Move, { EKeys::Z, EKeys::S, EKeys::Q, EKeys::D });
		ExpectKeys(*this, TEXT("source Hotbar"), Fx.ImcGameplay, Fx.Hotbar, { EKeys::One, EKeys::Ampersand, EKeys::Two, EKeys::E_AccentAigu });
	});

	// Mutation: a context without row is copied (and so returned as another object) -> the "as is" line turns red;
	//           ResolveIMC before the catalog returns a copy or null -> the first lines turn red.
	It("Edge case: ResolveIMC returns the source before the catalog and for a context without row", [this]()
	{
		UKeyBindingsSubsystem* Fresh = NewObject<UKeyBindingsSubsystem>(Fx.BareGameInstance.Get());
		TStrongObjectPtr<UKeyBindingsSubsystem> KeepFresh(Fresh);
		TestTrue(TEXT("no catalog yet: the source is returned"), Fresh->ResolveIMC(Fx.ImcGameplay) == Fx.ImcGameplay);

		TestTrue(TEXT("a context no row targets is returned as is"), Sub->ResolveIMC(Fx.ImcCommon) == Fx.ImcCommon);
		TestTrue(TEXT("a context with rows is a copy"), Sub->ResolveIMC(Fx.ImcGameplay) != Fx.ImcGameplay);
		TestTrue(TEXT("every context with rows has its own copy"), Sub->ResolveIMC(Fx.ImcInvTab) != Fx.ImcInvTab
			&& Sub->ResolveIMC(Fx.ImcInvScreen) != Fx.ImcInvScreen && Sub->ResolveIMC(Fx.ImcInvTab) != Sub->ResolveIMC(Fx.ImcInvScreen));
	});

	// Mutation: a row whose mapping is missing makes the initialization crash / log an Error (failed test) -> red;
	//           the ghost row creates a mapping on its default key -> the "no J" line turns red; it stops the init of the next rows -> the Jump line turns red.
	It("Edge case: a row whose mapping does not exist is ignored and the other rows still work", [this]()
	{
		Fx.AddGhostRow();
		Reload();
		if (!SetPending(IdJump, EKeys::G) || !SaveOk()) { return; }
		UInputMappingContext* Copy = Sub->ResolveIMC(Fx.ImcGameplay);
		if (!TestNotNull(TEXT("copy"), Copy)) { return; }
		ExpectKeys(*this, TEXT("Jump is remapped as usual"), Copy, Fx.Jump, { EKeys::G, EKeys::Gamepad_FaceButton_Bottom });
		TestTrue(TEXT("no mapping was invented on the ghost default key (J)"), FindMapping(Copy, Fx.Jump, EKeys::J) == nullptr);
		TestEqual(TEXT("the copy has the source's mapping count"), Copy->GetMappings().Num(), Fx.ImcGameplay->GetMappings().Num());
	});

	// Mutation: DisplayName and Section are swapped -> the exact-value lines turn red; the first row is returned for any Id -> the Inventory row and
	//           the Jump / Sprint pair differ from the expected text, red; the section is read from the wrong row (previous / next) -> red.
	It("Behaviour: GetRowDisplayName and GetRowSection return the exact texts of each row", [this]()
	{
		// Fixture texts: DisplayName "Row <Id>", Section "Exploration" or "Inventory".
		TestEqual(TEXT("name of Jump"), Sub->GetRowDisplayName(IdJump).ToString(), FString(TEXT("Row Jump")));
		TestEqual(TEXT("name of Sprint (another row of the same section)"), Sub->GetRowDisplayName(IdSprint).ToString(), FString(TEXT("Row Sprint")));
		TestEqual(TEXT("name of Drop one"), Sub->GetRowDisplayName(IdDropOne).ToString(), FString(TEXT("Row DropOne")));
		TestEqual(TEXT("section of Jump"), Sub->GetRowSection(IdJump).ToString(), FString(TEXT("Exploration")));
		TestEqual(TEXT("section of the first row (Move forward)"), Sub->GetRowSection(IdMoveForward).ToString(), FString(TEXT("Exploration")));
		TestEqual(TEXT("section of Drop one"), Sub->GetRowSection(IdDropOne).ToString(), FString(TEXT("Inventory")));
		TestEqual(TEXT("section of the last row (Swap 1)"), Sub->GetRowSection(IdSwap1).ToString(), FString(TEXT("Inventory")));
		TestEqual(TEXT("name of the last row"), Sub->GetRowDisplayName(IdSwap1).ToString(), FString(TEXT("Row HotbarSwap1")));
	});

	// Mutation: an unknown / empty Id returns the first row, the last row or a placeholder text -> the emptiness lines turn red;
	//           the lookup logs an Error or crashes on NAME_None -> the framework fails the test; the ignored row is still listed -> its lines turn red.
	It("Edge case: an unknown an empty or an ignored Id gives an empty text", [this]()
	{
		TestTrue(TEXT("unknown Id: empty name"), Sub->GetRowDisplayName(FName(TEXT("NoSuchRow"))).IsEmpty());
		TestTrue(TEXT("unknown Id: empty section"), Sub->GetRowSection(FName(TEXT("NoSuchRow"))).IsEmpty());
		TestTrue(TEXT("NAME_None: empty name"), Sub->GetRowDisplayName(NAME_None).IsEmpty());
		TestTrue(TEXT("NAME_None: empty section"), Sub->GetRowSection(NAME_None).IsEmpty());

		// A row whose target mapping does not exist is ignored at initialization: its Id is unknown.
		Fx.AddGhostRow();
		Reload();
		TestTrue(TEXT("ignored row: empty name"), Sub->GetRowDisplayName(IdGhost).IsEmpty());
		TestTrue(TEXT("ignored row: empty section"), Sub->GetRowSection(IdGhost).IsEmpty());
		TestEqual(TEXT("valid rows are still served after the ignored one"), Sub->GetRowDisplayName(IdJump).ToString(), FString(TEXT("Row Jump")));
	});

	// ---------------------------------------------------------------------------------------------------------------
	// Criterion 2: the saved file
	// ---------------------------------------------------------------------------------------------------------------

	// Mutation: all rows are written instead of the modified ones -> the line set differs, red; the pending (not committed) value is written -> red;
	//           a row put back to its default keeps its line -> the second ExpectFileLines turns red; the file is not read at init -> the reload lines turn red;
	//           the loaded keys are not applied to the copy -> the last line turns red.
	It("Criterion 2: the file holds exactly the modified rows and a reload gives the same keys", [this]()
	{
		TestFalse(TEXT("initialization writes nothing"), SlotExists(Fx.SlotName));
		if (!SetPending(IdJump, EKeys::F) || !SetPending(IdHotbar1, EKeys::K)) { return; }
		TestFalse(TEXT("a pending change writes nothing"), SlotExists(Fx.SlotName));
		if (!SaveOk()) { return; }
		ExpectFileLines(*this, TEXT("after the first save"), Fx.SlotName, { TEXT("Jump=F"), TEXT("Hotbar1=K") });

		Reload();
		ExpectCommittedExcept(Sub, { { IdJump, EKeys::F }, { IdHotbar1, EKeys::K } }, TEXT("reloaded"));
		ExpectPendingExcept(Sub, { { IdJump, EKeys::F }, { IdHotbar1, EKeys::K } }, TEXT("reloaded"));
		ExpectKey(*this, TEXT("default of Jump is not the saved key"), Sub->GetDefaultKey(IdJump), EKeys::SpaceBar);
		UInputMappingContext* Copy = Sub->ResolveIMC(Fx.ImcGameplay);
		if (TestNotNull(TEXT("copy of the reloaded subsystem"), Copy))
		{
			ExpectKeys(*this, TEXT("the loaded Jump key is applied to the copy"), Copy, Fx.Jump, { EKeys::F, EKeys::Gamepad_FaceButton_Bottom });
		}

		if (!SetPending(IdJump, EKeys::SpaceBar) || !SaveOk()) { return; }
		ExpectFileLines(*this, TEXT("Jump back to its default"), Fx.SlotName, { TEXT("Hotbar1=K") });
		Sub->ResetRowToDefault(IdHotbar1);
		if (!SaveOk()) { return; }
		ExpectFileLines(*this, TEXT("everything at the default"), Fx.SlotName, {});
	});

	// ---------------------------------------------------------------------------------------------------------------
	// Criterion 3: hostile file
	// ---------------------------------------------------------------------------------------------------------------

	// Mutation: the key name goes through FName / FKey(FName) conversion, or is not checked against EKeys::GetAllKeys -> an unknown name is accepted
	//           (red) ; IsKeyAccepted is skipped at load -> Escape / Tilde / gamepad / mouse on the inventory row are accepted (red);
	//           an empty value or a duplicated Id is kept -> OpenServants / MoveLeft are not at the default (red); a load error aborts the whole
	//           file -> the valid lines at the end are lost (red); an assertion or an Error in any case fails the test.
	It("Criterion 3: a hostile file reverts only the faulty lines and applies the others without Error", [this]()
	{
		FString VeryLong = TEXT("MoveRight=");
		VeryLong.Append(FString::ChrN(100000, TEXT('X')));
		const TArray<FString> Lines = {
			TEXT("Jump=NotARealKey"),                         // unknown key
			TEXT("Sprint=Escape"),                            // refused key
			TEXT("MoveForward=Tilde"),                        // refused key (console)
			TEXT("DropOne=LeftMouseButton"),                  // mouse on a row without bAllowMouse
			TEXT("MoveLeft="),                                // empty value
			TEXT("OpenServants=H"),                           // duplicated Id: both lines are faulty
			TEXT("OpenServants=J"),
			TEXT("UseActiveItem=Gamepad_FaceButton_Bottom"),  // gamepad key
			TEXT("MoveBackward=MouseX"),                      // mouse axis
			VeryLong,                                         // a line of 100000 characters
			TEXT("Bogus=F"),                                  // unknown row
			TEXT("a line without separator"),
			TEXT("=F"),                                       // no Id
			TEXT("Hotbar1=K"),                                // valid
			TEXT("OpenInventory=I"),                          // valid
			TEXT("PrimaryAction=ThumbMouseButton")            // valid: a side button on an Exploration row
		};
		if (!ForgeLines(Fx.SlotName, Lines)) { AddError(TEXT("harness: the file could not be written")); return; }
		Reload();

		const TMap<FName, FKey> Expected = { { IdHotbar1, EKeys::K }, { IdOpenInventory, EKeys::I }, { IdPrimary, EKeys::ThumbMouseButton } };
		ExpectCommittedExcept(Sub, Expected, TEXT("hostile file"));
		ExpectPendingExcept(Sub, Expected, TEXT("hostile file"));
		FText Reason;
		TestTrue(TEXT("the loaded state has no blocking conflict"), Sub->CanSave(Reason));
		TestEqual(TEXT("and no conflict at all"), Sub->GetConflictCount(), 0);
		UInputMappingContext* Copy = Sub->ResolveIMC(Fx.ImcGameplay);
		if (TestNotNull(TEXT("copy"), Copy))
		{
			ExpectKeys(*this, TEXT("the valid line is applied (open inventory)"), Copy, Fx.OpenInv, { EKeys::I });
			ExpectKeys(*this, TEXT("the faulty line is not (jump)"), Copy, Fx.Jump, { EKeys::SpaceBar, EKeys::Gamepad_FaceButton_Bottom });
		}
	});

	// Mutation: the loader trusts the bytes (asserts / ensures on a malformed file, loops on garbage, reads out of bounds) -> an Error or a crash, red;
	//           garbage is turned into a key by chance -> a row leaves its default, red.
	It("Criterion 3: random bytes leave every row at its default", [this]()
	{
		for (int32 Seed = 1; Seed <= 6; ++Seed)
		{
			FRandomStream Stream(Seed);
			TArray<uint8> Bytes;
			Bytes.SetNumUninitialized(8192);
			for (uint8& Byte : Bytes)
			{
				Byte = static_cast<uint8>(Stream.RandRange(0, 255));
			}
			if (!ForgeBytes(Fx.SlotName, Bytes)) { AddError(TEXT("harness: the file could not be written")); return; }
			Reload();
			ExpectCommittedExcept(Sub, {}, FString::Printf(TEXT("random bytes, seed %d"), Seed));
		}
	});

	// Mutation: the conflicts of the file are not checked -> the two rows keep F (red); "the first one wins" -> the first line keeps F in the
	//           order where it comes first (red); a single pass -> in the chain the third line keeps Space next to Jump (red);
	//           a conflicting pair also reverts the unrelated Hotbar1 line -> the Hotbar1 line turns red.
	It("Criterion 3: two SameIMC lines of the file go back to the default in any order and the revert is repeated until stable", [this]()
	{
		for (int32 Order = 0; Order < 2; ++Order)
		{
			const FString Label = Order == 0 ? TEXT("file order A then B") : TEXT("file order B then A");

			TArray<FString> Pair = { TEXT("Jump=F"), TEXT("Sprint=F"), TEXT("Hotbar1=K") };
			if (Order == 1) { Algo::Reverse(Pair); }
			ForgeLines(Fx.SlotName, Pair);
			Reload();
			ExpectCommittedExcept(Sub, { { IdHotbar1, EKeys::K } }, Label + TEXT(" (pair)"));
			FText Reason;
			TestTrue(*(Label + TEXT(": the loaded state can be saved")), Sub->CanSave(Reason));

			// Chain: Jump and Sprint collide on F and go back to the default. Jump's default (Space) then collides with the third line.
			TArray<FString> Chain = { TEXT("Jump=F"), TEXT("Sprint=F"), TEXT("PrimaryAction=SpaceBar") };
			if (Order == 1) { Algo::Reverse(Chain); }
			ForgeLines(Fx.SlotName, Chain);
			Reload();
			ExpectCommittedExcept(Sub, {}, Label + TEXT(" (chain)"));
			TestEqual(*(Label + TEXT(" (chain): no conflict is left")), Sub->GetConflictCount(), 0);
		}
	});

	// Mutation: a Masked conflict is reverted at load like a SameIMC one -> DropOne is back to A, red; it is loaded but not reported -> the conflict lines turn red.
	It("Criterion 3: a Masked conflict in the file is loaded as is", [this]()
	{
		ForgeLines(Fx.SlotName, { TEXT("DropOne=E") });
		Reload();
		ExpectCommittedExcept(Sub, { { IdDropOne, EKeys::E } }, TEXT("masked file"));
		TestTrue(TEXT("DropOne reports Masked with OpenInventory"), HasConflict(Sub->GetConflicts(IdDropOne), IdOpenInventory, EKeyConflictKind::Masked));
		FText Reason;
		TestTrue(TEXT("a Masked conflict does not block the save"), Sub->CanSave(Reason));
	});

	// ---------------------------------------------------------------------------------------------------------------
	// Criterion 4: refused keys
	// ---------------------------------------------------------------------------------------------------------------

	// Mutation: Tilde (or Escape, a gamepad key, an axis, the wheel, a touch key, an invalid key) is not refused -> its own line turns red;
	//           a refusal resets the pending key to the default instead of leaving it -> the "pending unchanged" line turns red (it was moved to G first);
	//           the refusal text is left empty -> the reason line turns red.
	It("Criterion 4: refused keys leave the pending key untouched and give a reason", [this]()
	{
		if (!SetPending(IdJump, EKeys::G)) { return; }
		const TArray<FKey> Refused = { EKeys::Escape, EKeys::Tilde, EKeys::Gamepad_FaceButton_Bottom, EKeys::MouseX, EKeys::MouseY,
		                               EKeys::MouseWheelAxis, EKeys::MouseScrollUp, EKeys::MouseScrollDown, EKeys::TouchKeys[0], FKey() };
		for (const FKey& Key : Refused)
		{
			FText Refusal;
			const FString Name = KeyLabel(Key);
			TestFalse(*FString::Printf(TEXT("%s is refused"), *Name), Sub->TrySetPendingKey(IdJump, Key, Refusal));
			TestFalse(*FString::Printf(TEXT("%s: the refusal has a text"), *Name), Refusal.IsEmpty());
			ExpectPending(IdJump, EKeys::G, FString::Printf(TEXT("after refusing %s"), *Name));
		}
	});

	// Mutation: mouse buttons are accepted on rows without bAllowMouse -> the inventory lines turn red; one whitelisted button is refused
	//           (e.g. the side buttons) -> its Exploration line turns red; the whitelist is replaced by "any mouse key" -> covered by the axis / wheel
	//           lines of the previous test.
	It("Criterion 4: mouse buttons are accepted on an Exploration row and refused on an Inventory row", [this]()
	{
		ExpectKey(*this, TEXT("left click is a default"), Sub->GetDefaultKey(IdPrimary), EKeys::LeftMouseButton);
		ExpectKey(*this, TEXT("right click is a default"), Sub->GetDefaultKey(IdUseItem), EKeys::RightMouseButton);

		const TArray<FKey> Buttons = { EKeys::LeftMouseButton, EKeys::RightMouseButton, EKeys::MiddleMouseButton, EKeys::ThumbMouseButton, EKeys::ThumbMouseButton2 };
		for (const FKey& Button : Buttons)
		{
			FText Refusal;
			const FString Name = KeyLabel(Button);
			TestTrue(*FString::Printf(TEXT("%s is accepted on an Exploration row"), *Name), Sub->TrySetPendingKey(IdJump, Button, Refusal));
			ExpectPending(IdJump, Button, FString::Printf(TEXT("after accepting %s"), *Name));
		}

		if (!SetPending(IdDropOne, EKeys::K)) { return; }
		for (const FKey& Button : Buttons)
		{
			FText Refusal;
			const FString Name = KeyLabel(Button);
			TestFalse(*FString::Printf(TEXT("%s is refused on an Inventory row"), *Name), Sub->TrySetPendingKey(IdDropOne, Button, Refusal));
			TestFalse(*FString::Printf(TEXT("%s: the refusal has a text"), *Name), Refusal.IsEmpty());
			ExpectPending(IdDropOne, EKeys::K, FString::Printf(TEXT("after refusing %s on the inventory row"), *Name));
		}
	});

	// ---------------------------------------------------------------------------------------------------------------
	// Criteria 5 and 6: conflicts
	// ---------------------------------------------------------------------------------------------------------------

	// Mutation: the conflict is reported on one side only -> the second GetConflicts line turns red; the kind is Masked instead of SameIMC -> red;
	//           CanSave ignores SameIMC -> the CanSave line turns red; SaveAndApply writes anyway, or applies to the copy before checking -> the file /
	//           copy lines turn red; the message ignores the other row or the kind -> the message lines turn red;
	//           resolving the conflict leaves CanSave false -> the last lines turn red.
	It("Criterion 5: the same key on two rows of the same IMC blocks the save and nothing is written or applied", [this]()
	{
		if (!SetPending(IdJump, EKeys::F) || !SetPending(IdSprint, EKeys::F)) { return; }
		const TArray<FKeyBindingConflict> OfJump = Sub->GetConflicts(IdJump);
		const TArray<FKeyBindingConflict> OfSprint = Sub->GetConflicts(IdSprint);
		TestEqual(TEXT("Jump has exactly one conflict"), OfJump.Num(), 1);
		TestEqual(TEXT("Sprint has exactly one conflict"), OfSprint.Num(), 1);
		TestTrue(TEXT("Jump reports Sprint as SameIMC"), HasConflict(OfJump, IdSprint, EKeyConflictKind::SameIMC));
		TestTrue(TEXT("Sprint reports Jump as SameIMC"), HasConflict(OfSprint, IdJump, EKeyConflictKind::SameIMC));
		TestEqual(TEXT("two rows are in conflict"), Sub->GetConflictCount(), 2);
		TestTrue(TEXT("an unrelated row has no conflict"), Sub->GetConflicts(IdUseItem).IsEmpty());

		FText Reason;
		TestFalse(TEXT("CanSave is false"), Sub->CanSave(Reason));
		TestFalse(TEXT("with a reason"), Reason.IsEmpty());
		if (OfJump.Num() == 1)
		{
			const FString Message = Sub->GetConflictMessage(OfJump[0]).ToString();
			TestTrue(TEXT("the message names the other row"), Message.Contains(TEXT("Row Sprint")));
		}

		bool bApplied = false;
		const FDelegateHandle Handle = Sub->OnBindingsApplied.AddLambda([&bApplied]() { bApplied = true; });
		FText SaveReason;
		TestFalse(TEXT("SaveAndApply is refused"), Sub->SaveAndApply(SaveReason));
		Sub->OnBindingsApplied.Remove(Handle);
		TestFalse(TEXT("no file is written"), SlotExists(Fx.SlotName));
		TestFalse(TEXT("no rebuild of the control mappings is requested"), bApplied);
		UInputMappingContext* Copy = Sub->ResolveIMC(Fx.ImcGameplay);
		if (TestNotNull(TEXT("copy"), Copy))
		{
			ExpectKeys(*this, TEXT("copy Jump unchanged"), Copy, Fx.Jump, { EKeys::SpaceBar, EKeys::Gamepad_FaceButton_Bottom });
			ExpectKeys(*this, TEXT("copy Sprint unchanged"), Copy, Fx.Sprint, { EKeys::LeftShift });
		}
		ExpectCommitted(Sub, IdJump, EKeys::SpaceBar, TEXT("after the refused save"));

		// Resolving the conflict unblocks the save.
		if (!SetPending(IdSprint, EKeys::LeftShift)) { return; }
		TestTrue(TEXT("the conflict is gone"), Sub->GetConflicts(IdJump).IsEmpty() && Sub->GetConflicts(IdSprint).IsEmpty());
		TestTrue(TEXT("CanSave is true again"), Sub->CanSave(Reason));
		TestTrue(TEXT("and the save goes through"), Sub->SaveAndApply(SaveReason));
		ExpectFileLines(*this, TEXT("after the resolved save"), Fx.SlotName, { TEXT("Jump=F") });
	});

	// Mutation: the conflict check ignores linked targets -> Hotbar2 on the AZERTY key of Hotbar1 is not reported, red.
	It("Criterion 5: linked targets count in the conflict check", [this]()
	{
		if (!SetPending(IdHotbar2, EKeys::Ampersand)) { return; } // the AZERTY key linked to slot 1, same IMC and group
		TestTrue(TEXT("Hotbar2 reports Hotbar1"), HasConflict(Sub->GetConflicts(IdHotbar2), IdHotbar1, EKeyConflictKind::SameIMC));
		TestTrue(TEXT("Hotbar1 reports Hotbar2"), HasConflict(Sub->GetConflicts(IdHotbar1), IdHotbar2, EKeyConflictKind::SameIMC));
		FText Reason;
		TestFalse(TEXT("the save is blocked"), Sub->CanSave(Reason));
	});

	// Mutation: the group is ignored (a key shared by Exploration and Inventory is reported) -> the first block turns red;
	//           two targets of one row conflict with each other (a row against itself) -> the DropOne block turns red;
	//           an Invalid effective key counts as a shared key -> the two-digits block turns red (see the report: the spec is silent on Invalid).
	It("Criterion 5: no conflict across groups, inside one row or between inert keys", [this]()
	{
		FText Reason;
		TestEqual(TEXT("the default catalog has no conflict"), Sub->GetConflictCount(), 0);
		TestTrue(TEXT("and can be saved"), Sub->CanSave(Reason));

		if (!SetPending(IdJump, EKeys::A)) { return; } // Inventory's Drop one is on A: another group
		TestTrue(TEXT("Jump on A: no conflict with Drop one (other group)"), Sub->GetConflicts(IdJump).IsEmpty() && Sub->GetConflicts(IdDropOne).IsEmpty());
		TestTrue(TEXT("Jump on A: the save is possible"), Sub->CanSave(Reason));
		Sub->ResetAllToDefault();

		TestTrue(TEXT("Drop one and Drop the stack share A by default without conflict"), Sub->GetConflicts(IdDropOne).IsEmpty());
		if (!SetPending(IdDropOne, EKeys::K)) { return; }
		TestTrue(TEXT("Drop one on K: its two targets share K without conflict"), Sub->GetConflicts(IdDropOne).IsEmpty() && Sub->GetConflictCount() == 0);
		Sub->ResetAllToDefault();

		// Two digits remapped: both AZERTY keys are inert (Invalid) in the same IMC and group.
		if (!SetPending(IdHotbar1, EKeys::K) || !SetPending(IdHotbar2, EKeys::L)) { return; }
		TestEqual(TEXT("two remapped digits: no conflict"), Sub->GetConflictCount(), 0);
		TestTrue(TEXT("and the save is possible"), Sub->CanSave(Reason));
	});

	// Mutation: Masked is reported as SameIMC (or not reported) -> the kind lines turn red; CanSave blocks on Masked -> the CanSave line turns red;
	//           SaveAndApply refuses or "fixes" one of the two keys -> the file / copy lines turn red; GetConflictCount counts only one kind -> the counts turn red;
	//           the Masked message is the SameIMC one -> the message line turns red.
	It("Criterion 6: Drop one on the open key is Masked on both sides and the save keeps both keys", [this]()
	{
		if (!SetPending(IdDropOne, EKeys::E)) { return; }
		const TArray<FKeyBindingConflict> OfDrop = Sub->GetConflicts(IdDropOne);
		TestEqual(TEXT("Drop one has exactly one conflict"), OfDrop.Num(), 1);
		TestTrue(TEXT("Drop one reports the open inventory row as Masked"), HasConflict(OfDrop, IdOpenInventory, EKeyConflictKind::Masked));
		TestTrue(TEXT("the open inventory row reports Drop one as Masked"), HasConflict(Sub->GetConflicts(IdOpenInventory), IdDropOne, EKeyConflictKind::Masked));
		TestEqual(TEXT("two rows in conflict"), Sub->GetConflictCount(), 2);
		FText Reason;
		TestTrue(TEXT("CanSave stays true"), Sub->CanSave(Reason));

		if (OfDrop.Num() == 1)
		{
			const FString MaskedMessage = Sub->GetConflictMessage(OfDrop[0]).ToString();
			TestTrue(TEXT("the message names the other row"), MaskedMessage.Contains(TEXT("Row OpenInventory")));
			FKeyBindingConflict AsSame = OfDrop[0];
			AsSame.Kind = EKeyConflictKind::SameIMC;
			TestTrue(TEXT("the message depends on the kind"), MaskedMessage != Sub->GetConflictMessage(AsSame).ToString());
		}

		if (!SaveOk()) { return; }
		ExpectFileLines(*this, TEXT("masked save"), Fx.SlotName, { TEXT("DropOne=E") });
		ExpectKeys(*this, TEXT("copy Drop one"), Sub->ResolveIMC(Fx.ImcInvTab), Fx.DropOne, { EKeys::E });
		ExpectKeys(*this, TEXT("the close key is kept (both E and Tab)"), Sub->ResolveIMC(Fx.ImcInvScreen), Fx.ToggleInv, { EKeys::E, EKeys::Tab });
		ExpectKeys(*this, TEXT("the open key is kept"), Sub->ResolveIMC(Fx.ImcGameplay), Fx.OpenInv, { EKeys::E });

		Reload();
		TestTrue(TEXT("after a reload the Masked conflict is still reported"), HasConflict(Sub->GetConflicts(IdDropOne), IdOpenInventory, EKeyConflictKind::Masked));

		// Both kinds at once: the count adds the rows of the two pairs.
		if (!SetPending(IdJump, EKeys::F) || !SetPending(IdSprint, EKeys::F)) { return; }
		TestEqual(TEXT("one Masked pair and one SameIMC pair: four rows"), Sub->GetConflictCount(), 4);
		TestFalse(TEXT("the SameIMC pair blocks the save"), Sub->CanSave(Reason));
	});

	// ---------------------------------------------------------------------------------------------------------------
	// Criterion 7: linked targets
	// ---------------------------------------------------------------------------------------------------------------

	// Mutation: the stack mapping stays on A -> the DropStack line turns red; the chord trigger is lost (mapping rebuilt) or the Ctrl mapping is remapped
	//           -> the chord / Ctrl lines turn red; the asset is modified -> the source line turns red.
	It("Criterion 7: Drop one on K moves Drop the stack with it and keeps the Ctrl chord", [this]()
	{
		if (!SetPending(IdDropOne, EKeys::K) || !SaveOk()) { return; }
		UInputMappingContext* Copy = Sub->ResolveIMC(Fx.ImcInvTab);
		if (!TestNotNull(TEXT("copy"), Copy)) { return; }
		ExpectKeys(*this, TEXT("Drop one"), Copy, Fx.DropOne, { EKeys::K });
		ExpectKeys(*this, TEXT("Drop the stack follows"), Copy, Fx.DropStack, { EKeys::K });
		ExpectKeys(*this, TEXT("Ctrl is intact"), Copy, Fx.ModCtrl, { EKeys::LeftControl });
		const FEnhancedActionKeyMapping* Stack = FindMapping(Copy, Fx.DropStack, EKeys::K);
		if (TestNotNull(TEXT("the stack mapping exists on K"), Stack) && TestEqual(TEXT("it keeps its single trigger"), Stack->Triggers.Num(), 1))
		{
			const UInputTriggerChordAction* Chord = Cast<UInputTriggerChordAction>(Stack->Triggers[0].Get());
			if (TestNotNull(TEXT("the trigger is still a chord"), Chord))
			{
				TestTrue(TEXT("on the Ctrl action"), Chord->ChordAction.Get() == Fx.ModCtrl);
			}
		}
		ExpectKeys(*this, TEXT("source Drop one"), Fx.ImcInvTab, Fx.DropOne, { EKeys::A });
		ExpectKeys(*this, TEXT("source Drop the stack"), Fx.ImcInvTab, Fx.DropStack, { EKeys::A });
	});

	// Mutation: all mappings of the close action follow (both keys move) -> the Tab line turns red; the close action does not follow -> the E line
	//           turns red; the Tab row moves the E mapping (default keys confused) -> the second block turns red.
	It("Criterion 7: Open inventory on K moves the E close mapping only and Open servants moves the Tab one only", [this]()
	{
		if (!SetPending(IdOpenInventory, EKeys::K) || !SaveOk()) { return; }
		ExpectKeys(*this, TEXT("open action"), Sub->ResolveIMC(Fx.ImcGameplay), Fx.OpenInv, { EKeys::K });
		ExpectKeys(*this, TEXT("close action: E moved to K, Tab untouched"), Sub->ResolveIMC(Fx.ImcInvScreen), Fx.ToggleInv, { EKeys::K, EKeys::Tab });
		ExpectKeys(*this, TEXT("source close action"), Fx.ImcInvScreen, Fx.ToggleInv, { EKeys::E, EKeys::Tab });

		if (!SetPending(IdOpenServants, EKeys::J) || !SaveOk()) { return; }
		ExpectKeys(*this, TEXT("close action: Tab moved to J, K kept"), Sub->ResolveIMC(Fx.ImcInvScreen), Fx.ToggleInv, { EKeys::K, EKeys::J });
		ExpectKeys(*this, TEXT("servants open action"), Sub->ResolveIMC(Fx.ImcGameplay), Fx.OpenServ, { EKeys::J });
	});

	// Mutation: the linked AZERTY key stays on its key -> two keys fire the slot (Ampersand line red); it is removed instead of made Invalid ->
	//           the Invalid line turns red; the Scalar is lost on one of the mappings -> the Scalar lines turn red; the other slot is touched -> red.
	It("Criterion 7: a digit on K sets its AZERTY key to Invalid and keeps the Scalar", [this]()
	{
		if (!SetPending(IdHotbar1, EKeys::K) || !SaveOk()) { return; }
		UInputMappingContext* Copy = Sub->ResolveIMC(Fx.ImcGameplay);
		if (!TestNotNull(TEXT("copy"), Copy)) { return; }
		ExpectKeys(*this, TEXT("hotbar keys"), Copy, Fx.Hotbar, { EKeys::K, EKeys::Invalid, EKeys::Two, EKeys::E_AccentAigu });
		TestTrue(TEXT("the AZERTY key no longer fires the slot"), FindMapping(Copy, Fx.Hotbar, EKeys::Ampersand) == nullptr);
		TestTrue(TEXT("the digit itself no longer fires it either"), FindMapping(Copy, Fx.Hotbar, EKeys::One) == nullptr);
		const FEnhancedActionKeyMapping* Inert = FindMapping(Copy, Fx.Hotbar, EKeys::Invalid);
		if (TestNotNull(TEXT("an inert mapping remains"), Inert) && TestEqual(TEXT("it keeps its modifier"), Inert->Modifiers.Num(), 1))
		{
			const UInputModifierScalar* Scalar = Cast<UInputModifierScalar>(Inert->Modifiers[0].Get());
			TestTrue(TEXT("with the slot Scalar"), Scalar != nullptr && Scalar->Scalar.Equals(FFixture::HotbarScalar(1)));
		}
		ExpectKeys(*this, TEXT("source hotbar"), Fx.ImcGameplay, Fx.Hotbar, { EKeys::One, EKeys::Ampersand, EKeys::Two, EKeys::E_AccentAigu });
	});

	// Mutation: ResetRowToDefault forgets the linked targets (stack, close key, AZERTY key stay moved) -> the SameMappingKeys lines turn red;
	//           it resets the other rows too -> the "others stay" lines turn red; it also writes the file or the copy before the save -> red.
	It("Criterion 7: ResetRowToDefault restores the row and its linked targets and only that row", [this]()
	{
		if (!SetPending(IdDropOne, EKeys::K) || !SetPending(IdOpenInventory, EKeys::J) || !SetPending(IdHotbar1, EKeys::L) || !SaveOk()) { return; }
		TestFalse(TEXT("precondition: the copy of the inventory tab was really moved"), SameMappingKeys(Sub->ResolveIMC(Fx.ImcInvTab), Fx.ImcInvTab));

		Sub->ResetRowToDefault(IdDropOne);
		ExpectPending(IdDropOne, EKeys::A, TEXT("reset"));
		ExpectPending(IdOpenInventory, EKeys::J, TEXT("others stay (open inventory)"));
		ExpectPending(IdHotbar1, EKeys::L, TEXT("others stay (hotbar 1)"));
		TestTrue(TEXT("the reset alone changes no copy"), !SameMappingKeys(Sub->ResolveIMC(Fx.ImcInvTab), Fx.ImcInvTab));
		Sub->ResetRowToDefault(IdOpenInventory);
		Sub->ResetRowToDefault(IdHotbar1);

		if (!SaveOk()) { return; }
		TestTrue(TEXT("tab context back to the source"), SameMappingKeys(Sub->ResolveIMC(Fx.ImcInvTab), Fx.ImcInvTab));
		TestTrue(TEXT("screen context back to the source"), SameMappingKeys(Sub->ResolveIMC(Fx.ImcInvScreen), Fx.ImcInvScreen));
		TestTrue(TEXT("gameplay context back to the source"), SameMappingKeys(Sub->ResolveIMC(Fx.ImcGameplay), Fx.ImcGameplay));
		ExpectFileLines(*this, TEXT("all reset"), Fx.SlotName, {});
	});

	// ---------------------------------------------------------------------------------------------------------------
	// Criterion 8: QWERTY and reset all
	// ---------------------------------------------------------------------------------------------------------------

	// Mutation: only Forward and Left are set (backward and right left at X / Y) -> their lines turn red; another row is reset or changed -> the
	//           Jump / default lines turn red; the layout is applied at once (copy or file written) -> the pre-save lines turn red;
	//           the keys are set on the wrong rows (Left on D...) -> the key lines turn red.
	It("Criterion 8: ApplyQwertyLayout sets exactly W A S D on the four movement rows in pending", [this]()
	{
		if (!SetPending(IdMoveBackward, EKeys::X) || !SetPending(IdMoveRight, EKeys::Y) || !SetPending(IdJump, EKeys::F)) { return; }
		Sub->ApplyQwertyLayout();
		const TMap<FName, FKey> Expected = { { IdMoveForward, EKeys::W }, { IdMoveLeft, EKeys::A }, { IdMoveBackward, EKeys::S },
		                                     { IdMoveRight, EKeys::D }, { IdJump, EKeys::F } };
		ExpectPendingExcept(Sub, Expected, TEXT("after the layout"));
		TestEqual(TEXT("three rows differ from the saved keys (forward, left, jump)"), Sub->GetPendingChangeCount(), 3);
		TestFalse(TEXT("nothing is written before the save"), SlotExists(Fx.SlotName));
		ExpectKeys(*this, TEXT("the copy is untouched before the save"), Sub->ResolveIMC(Fx.ImcGameplay), Fx.Move, { EKeys::Z, EKeys::S, EKeys::Q, EKeys::D });

		if (!SaveOk()) { return; }
		UInputMappingContext* Copy = Sub->ResolveIMC(Fx.ImcGameplay);
		ExpectKeys(*this, TEXT("movement keys after the save"), Copy, Fx.Move, { EKeys::W, EKeys::S, EKeys::A, EKeys::D });
		const FEnhancedActionKeyMapping* Forward = FindMapping(Copy, Fx.Move, EKeys::W);
		TestTrue(TEXT("W kept the forward Swizzle"), Forward != nullptr && Forward->Modifiers.Num() == 1 && Cast<UInputModifierSwizzleAxis>(Forward->Modifiers[0].Get()) != nullptr);
		const FEnhancedActionKeyMapping* Left = FindMapping(Copy, Fx.Move, EKeys::A);
		TestTrue(TEXT("A kept the left Negate"), Left != nullptr && Left->Modifiers.Num() == 1 && Cast<UInputModifierNegate>(Left->Modifiers[0].Get()) != nullptr);
		ExpectFileLines(*this, TEXT("QWERTY file (S and D equal the defaults)"), Fx.SlotName, { TEXT("MoveForward=W"), TEXT("MoveLeft=A"), TEXT("Jump=F") });
	});

	// Mutation: ResetAllToDefault also rewrites the file or the copy -> the file / copy lines turn red; it forgets a row -> the pending line turns red;
	//           it resets the committed keys (not only the pending ones) -> the committed line turns red.
	It("Criterion 8: ResetAllToDefault only changes the pending keys until the save", [this]()
	{
		if (!SetPending(IdJump, EKeys::F) || !SaveOk()) { return; }
		if (!SetPending(IdSprint, EKeys::G)) { return; }
		Sub->ResetAllToDefault();
		ExpectPendingExcept(Sub, {}, TEXT("after reset all"));
		ExpectCommitted(Sub, IdJump, EKeys::F, TEXT("reset all is pending only"));
		TestEqual(TEXT("one row differs from the saved keys (Jump)"), Sub->GetPendingChangeCount(), 1);
		ExpectFileLines(*this, TEXT("file unchanged by the reset"), Fx.SlotName, { TEXT("Jump=F") });
		ExpectKeys(*this, TEXT("copy unchanged by the reset"), Sub->ResolveIMC(Fx.ImcGameplay), Fx.Jump, { EKeys::F, EKeys::Gamepad_FaceButton_Bottom });

		if (!SaveOk()) { return; }
		ExpectFileLines(*this, TEXT("file after the save"), Fx.SlotName, {});
		ExpectKeys(*this, TEXT("copy after the save"), Sub->ResolveIMC(Fx.ImcGameplay), Fx.Jump, { EKeys::SpaceBar, EKeys::Gamepad_FaceButton_Bottom });
		ExpectCommittedExcept(Sub, {}, TEXT("after the save"));
	});

	// ---------------------------------------------------------------------------------------------------------------
	// Criterion 9: pending and discard
	// ---------------------------------------------------------------------------------------------------------------

	// Mutation: the count compares to the default instead of the saved key -> the "saved value restores 0" lines turn red; IsRowModified is true as
	//           soon as the row is touched -> the IsRowModified lines turn red; the count is incremented per call instead of per row -> red.
	It("Criterion 9: the pending count compares with the saved keys", [this]()
	{
		TestEqual(TEXT("nothing pending"), Sub->GetPendingChangeCount(), 0);
		if (!SetPending(IdJump, EKeys::F)) { return; }
		TestEqual(TEXT("one change"), Sub->GetPendingChangeCount(), 1);
		TestTrue(TEXT("Jump is modified"), Sub->IsRowModified(IdJump));
		TestFalse(TEXT("Sprint is not"), Sub->IsRowModified(IdSprint));
		if (!SetPending(IdSprint, EKeys::G)) { return; }
		TestEqual(TEXT("two changes"), Sub->GetPendingChangeCount(), 2);
		if (!SetPending(IdJump, EKeys::F)) { return; }
		TestEqual(TEXT("the same value twice is still one row"), Sub->GetPendingChangeCount(), 2);
		if (!SetPending(IdJump, EKeys::SpaceBar)) { return; }
		TestEqual(TEXT("Jump back to the saved key: one change left"), Sub->GetPendingChangeCount(), 1);
		TestFalse(TEXT("Jump is no longer modified"), Sub->IsRowModified(IdJump));
		if (!SetPending(IdSprint, EKeys::LeftShift)) { return; }
		TestEqual(TEXT("all back: zero"), Sub->GetPendingChangeCount(), 0);

		// After a save the reference is the saved key, not the default.
		if (!SetPending(IdJump, EKeys::F) || !SaveOk()) { return; }
		TestEqual(TEXT("saved: zero"), Sub->GetPendingChangeCount(), 0);
		TestFalse(TEXT("saved: not modified"), Sub->IsRowModified(IdJump));
		if (!SetPending(IdJump, EKeys::SpaceBar)) { return; }
		TestEqual(TEXT("the default now differs from the saved key"), Sub->GetPendingChangeCount(), 1);
		TestTrue(TEXT("and the row is modified"), Sub->IsRowModified(IdJump));
		if (!SetPending(IdJump, EKeys::F)) { return; }
		TestEqual(TEXT("back on the saved key: zero"), Sub->GetPendingChangeCount(), 0);
	});

	// Mutation: DiscardPending restores the defaults instead of the saved keys -> the Jump line turns red; it keeps the capture -> the capture lines
	//           turn red; it touches the copy -> the copy line turns red.
	It("Criterion 9: DiscardPending restores the saved keys and ends the capture without touching the copy", [this]()
	{
		if (!SetPending(IdJump, EKeys::G) || !SaveOk()) { return; }
		if (!SetPending(IdJump, EKeys::F) || !SetPending(IdSprint, EKeys::H)) { return; }
		TestTrue(TEXT("a capture is running"), Sub->BeginCapture(IdPrimary));

		Sub->DiscardPending();
		ExpectPending(IdJump, EKeys::G, TEXT("discard (saved key, not the default)"));
		ExpectPending(IdSprint, EKeys::LeftShift, TEXT("discard"));
		TestEqual(TEXT("no pending change"), Sub->GetPendingChangeCount(), 0);
		TestFalse(TEXT("the capture is over"), Sub->IsCapturing());
		ExpectKeys(*this, TEXT("the copy did not move"), Sub->ResolveIMC(Fx.ImcGameplay), Fx.Jump, { EKeys::G, EKeys::Gamepad_FaceButton_Bottom });
		ExpectCommitted(Sub, IdJump, EKeys::G, TEXT("discard"));
	});

	// ---------------------------------------------------------------------------------------------------------------
	// Criterion 10 and capture
	// ---------------------------------------------------------------------------------------------------------------

	// Mutation: HandleCaptureKey without a capture still sets the key -> the first block turns red; Escape changes the key (resets it) -> the Escape block
	//           turns red; a refused key ends the capture -> the "keeps the capture" line turns red; a refused key has no reason -> red;
	//           a mouse button on an Inventory row is accepted -> its block turns red; the capture is not ended by a valid key -> red.
	It("Criterion 10: capture accepts a key and ends, refuses a bad key and keeps going, and Escape ends it without change", [this]()
	{
		TestFalse(TEXT("no capture at first"), Sub->IsCapturing());
		FText Refusal;
		TestFalse(TEXT("a key without capture is not consumed"), Sub->HandleCaptureKey(EKeys::F, Refusal));
		ExpectPending(IdJump, EKeys::SpaceBar, TEXT("key without capture"));

		TestTrue(TEXT("BeginCapture on a row"), Sub->BeginCapture(IdJump));
		TestTrue(TEXT("capturing"), Sub->IsCapturing());
		TestTrue(TEXT("the capturing row is Jump"), Sub->GetCapturingRowId() == IdJump);
		TestFalse(TEXT("a refused key (Tilde) is not a completed capture"), Sub->HandleCaptureKey(EKeys::Tilde, Refusal));
		TestFalse(TEXT("the refusal has a reason"), Refusal.IsEmpty());
		TestTrue(TEXT("the capture goes on"), Sub->IsCapturing());
		ExpectPending(IdJump, EKeys::SpaceBar, TEXT("after the refused key"));
		TestTrue(TEXT("a valid key completes the capture"), Sub->HandleCaptureKey(EKeys::F, Refusal));
		TestFalse(TEXT("the capture is over"), Sub->IsCapturing());
		ExpectPending(IdJump, EKeys::F, TEXT("after the valid key"));

		// Escape: ends the capture and changes nothing (the row keeps its earlier pending key, not the default).
		TestTrue(TEXT("second capture"), Sub->BeginCapture(IdJump));
		TestTrue(TEXT("Escape completes the capture"), Sub->HandleCaptureKey(EKeys::Escape, Refusal));
		TestFalse(TEXT("the capture is over"), Sub->IsCapturing());
		ExpectPending(IdJump, EKeys::F, TEXT("after Escape"));
		TestEqual(TEXT("Escape changed no other key"), Sub->GetPendingChangeCount(), 1);

		// A mouse button on an Inventory row is ignored: the capture continues.
		TestTrue(TEXT("capture of an Inventory row"), Sub->BeginCapture(IdDropOne));
		TestFalse(TEXT("a mouse button is not a completed capture there"), Sub->HandleCaptureKey(EKeys::LeftMouseButton, Refusal));
		TestTrue(TEXT("the capture goes on"), Sub->IsCapturing());
		ExpectPending(IdDropOne, EKeys::A, TEXT("after the mouse button"));
		TestTrue(TEXT("a keyboard key then completes it"), Sub->HandleCaptureKey(EKeys::K, Refusal));
		ExpectPending(IdDropOne, EKeys::K, TEXT("after the keyboard key"));

		// A key already used elsewhere is captured (the conflict is shown, not refused).
		TestTrue(TEXT("capture of Sprint"), Sub->BeginCapture(IdSprint));
		TestTrue(TEXT("F is accepted although Jump has it"), Sub->HandleCaptureKey(EKeys::F, Refusal));
		TestTrue(TEXT("and the conflict exists"), HasConflict(Sub->GetConflicts(IdSprint), IdJump, EKeyConflictKind::SameIMC));
	});

	// Mutation: CancelCapture applies or resets a key -> the pending line turns red; CancelCapture leaves the capture running -> red.
	It("Criterion 10: CancelCapture ends the capture and changes nothing", [this]()
	{
		if (!SetPending(IdSprint, EKeys::G)) { return; }
		TestTrue(TEXT("capture"), Sub->BeginCapture(IdSprint));
		Sub->CancelCapture();
		TestFalse(TEXT("capture over"), Sub->IsCapturing());
		ExpectPending(IdSprint, EKeys::G, TEXT("after cancel"));
	});

	// Mutation: the guard only looks at IsCapturing -> the same-frame line turns red; it never expires -> the last line turns red;
	//           it only lasts while a frame counter does not move (not frame based) -> the "10 frames" line turns red;
	//           an Escape that ends the capture does not arm the guard -> the Escape block turns red.
	//           the guard lasts only the end frame (<= 1 becomes <= 0) -> the "+1 frame" lines turn red.
	It("Criterion 10: the Escape guard covers the capture and the frame after it ends then expires", [this]()
	{
		FText Refusal;
		TestFalse(TEXT("no guard at rest"), Sub->IsEscapeGuardActive());
		TestTrue(TEXT("capture"), Sub->BeginCapture(IdJump));
		TestTrue(TEXT("guard during the capture"), Sub->IsEscapeGuardActive());
		AdvanceFrames(10);
		TestTrue(TEXT("a long capture stays guarded"), Sub->IsEscapeGuardActive());
		TestTrue(TEXT("valid key"), Sub->HandleCaptureKey(EKeys::F, Refusal));
		TestTrue(TEXT("guard in the frame where the capture ended"), Sub->IsEscapeGuardActive());
		AdvanceFrames(1);
		TestTrue(TEXT("guard still active +1 frame after the end"), Sub->IsEscapeGuardActive());
		AdvanceFrames(1);
		TestFalse(TEXT("guard expired at +2 frames"), Sub->IsEscapeGuardActive());

		TestTrue(TEXT("capture again"), Sub->BeginCapture(IdJump));
		TestTrue(TEXT("Escape ends it"), Sub->HandleCaptureKey(EKeys::Escape, Refusal));
		TestTrue(TEXT("guard in the frame where Escape ended the capture"), Sub->IsEscapeGuardActive());
		AdvanceFrames(1);
		TestTrue(TEXT("and +1 frame after"), Sub->IsEscapeGuardActive());
		AdvanceFrames(1);
		TestFalse(TEXT("guard expired again"), Sub->IsEscapeGuardActive());
	});

	// ---------------------------------------------------------------------------------------------------------------
	// Events and write failure
	// ---------------------------------------------------------------------------------------------------------------

	// Mutation: OnBindingsApplied is not broadcast (the controller never rebuilds) -> the count stays 0, red; broadcast on a pending change -> red;
	//           OnBindingsChanged is not broadcast on a pending change or at the start of a capture (the panel never refreshes) -> red.
	It("Behaviour: OnBindingsApplied fires once per accepted save and OnBindingsChanged on a pending or capture change", [this]()
	{
		int32 AppliedCount = 0;
		const FDelegateHandle Handle = Sub->OnBindingsApplied.AddLambda([&AppliedCount]() { ++AppliedCount; });
		ON_SCOPE_EXIT { Sub->OnBindingsApplied.Remove(Handle); };
		TStrongObjectPtr<UTestKeyBindingsListener> Listener(NewObject<UTestKeyBindingsListener>());
		Sub->OnBindingsChanged.AddDynamic(Listener.Get(), &UTestKeyBindingsListener::HandleChanged);
		ON_SCOPE_EXIT { Sub->OnBindingsChanged.RemoveDynamic(Listener.Get(), &UTestKeyBindingsListener::HandleChanged); };

		if (!SetPending(IdJump, EKeys::F)) { return; }
		TestTrue(TEXT("a pending change notifies"), Listener->Count >= 1);
		TestEqual(TEXT("a pending change does not request a rebuild"), AppliedCount, 0);
		const int32 CountBeforeCapture = Listener->Count;
		TestTrue(TEXT("capture"), Sub->BeginCapture(IdSprint));
		TestTrue(TEXT("starting a capture notifies"), Listener->Count > CountBeforeCapture);
		Sub->CancelCapture();

		if (!SaveOk()) { return; }
		TestEqual(TEXT("one accepted save: one rebuild request"), AppliedCount, 1);
	});

	// Mutation: a failed write is ignored (returns true, applies the copy) -> the return / copy / committed lines turn red.
	// Expected-message filter: the spec does not say how a write failure is logged; an Error or a Warning is tolerated here.
	It("Edge case: SaveAndApply returns false and applies nothing when the file cannot be written", [this]()
	{
		AddExpectedMessage(TEXT(".*"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, -1);
		// A directory where the file should be makes the write fail.
		const FString Path = SlotFile(Fx.SlotName);
		IFileManager::Get().MakeDirectory(*Path, true);
		ON_SCOPE_EXIT { IFileManager::Get().DeleteDirectory(*Path, false, true); };
		if (!TestTrue(TEXT("harness: the obstacle exists"), IFileManager::Get().DirectoryExists(*Path))) { return; }

		if (!SetPending(IdJump, EKeys::F)) { return; }
		bool bApplied = false;
		const FDelegateHandle Handle = Sub->OnBindingsApplied.AddLambda([&bApplied]() { bApplied = true; });
		ON_SCOPE_EXIT { Sub->OnBindingsApplied.Remove(Handle); };
		FText Reason;
		TestFalse(TEXT("the save fails"), Sub->SaveAndApply(Reason));
		ExpectKeys(*this, TEXT("the copy is untouched"), Sub->ResolveIMC(Fx.ImcGameplay), Fx.Jump, { EKeys::SpaceBar, EKeys::Gamepad_FaceButton_Bottom });
		ExpectCommitted(Sub, IdJump, EKeys::SpaceBar, TEXT("after the failed write"));
		TestFalse(TEXT("no rebuild is requested"), bApplied);
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
