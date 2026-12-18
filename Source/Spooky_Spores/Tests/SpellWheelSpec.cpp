// Automation Specs for the staff spell wheel, item 10b (docs/specs/item-10b-staff-wheel.md, removed at merge): USpellWheelComponent
// (sectors, virtual cursor, release, forced closes, global time dilation), the Character side (left click and aim while open, selection
// sync, held right click) and USpellWheelWidget (the FSpellWheelView it pushes).
// Written from the spec ("Comportement", "Criteres d'acceptation", "Cas limites", "API exposee") plus the public headers for signatures
// (the header comments of USpellWheelComponent state the vertical sign of AddCursorInput). Never from the implementation.
//
// Worlds: the component and widget Specs use a bare FTestWorldWrapper Game world and ASpellWheelTestPawn (Tests/SpellWheelTestHelpers.h);
// the Character Spec uses ItemUseTest::FWorldFixture and ATestItemUseManaCharacter (Tests/ItemUseTestHelpers.h).
// Every world starts from a NON default global time dilation (0.8): "gives back the previous value" must not be satisfied by a hard coded 1.
// The tests never tick a dilated world (a timer would run at the dilated speed): the state is read right after each call.
// Every test lists its mutation: the change of behaviour that must turn it red.
//
// Assumptions that the spec does not state (also listed in the report):
//   - AddCursorInput(Yaw, Pitch) moves the cursor by (Yaw, -Pitch) * CursorSensitivity (header: positive Pitch moves the cursor down);
//   - the exact 45 degree tie between two sectors and the exact dead zone radius are not tested (unspecified);
//   - the number of OnWheelCursorChanged broadcasts per call is not pinned (only that the last one matches the state);
//   - the first view a widget draws at initialisation is not asserted (only the views that follow a change).
//
// Not automated: Enhanced Input routing of Started / Completed / Canceled, the direction of the cursor in game, the diamond rendering,
// the feel of the slow motion, the camera coming back on close, a level reload with the wheel open, a WorldSettings destroyed by a world
// teardown (human test, listed in the report).

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/SpellWheelTestHelpers.h"
#include "Tests/ItemUseTestHelpers.h"
#include "Tests/HotbarTestListener.h"
#include "Tests/PlayerUITestHelpers.h"
#include "AIController.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/WorldSettings.h"
#include "Inventory/HotbarSubsystem.h"
#include "Items/UseStaffBehavior.h"
#include "Kismet/GameplayStatics.h"
#include "Spells/ManaComponent.h"
#include "Spells/SpellCastingComponent.h"
#include "Spells/SpellDefinition.h"
#include "Spells/SpellWheelComponent.h"
#include "UI/PlayerUIWidget.h"
#include "UI/SpellWheelWidget.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "Tests/AutomationCommon.h"

namespace SpellWheelSpecPrivate
{
	constexpr float BaseDilation = 0.8f;
	constexpr int32 StaffIndex = 7;
	constexpr int32 RemoteIndex = 8;

	// Raw DoAim deltas that push the cursor to the edge of the disk inside each sector (top, right, bottom, left = 0 to 3).
	// The cursor moves by (Yaw, -Pitch) * 0.02: 50 units reach the unit disk whatever the exact sensitivity of the defaults.
	struct FSpellWheelAim
	{
		float Yaw;
		float Pitch;
	};

	constexpr FSpellWheelAim SpellWheelSectorAims[4] = { { 0.0f, -50.0f }, { 50.0f, 0.0f }, { 0.0f, 50.0f }, { -50.0f, 0.0f } };

	struct FSpellWheelSectorCase
	{
		const TCHAR* What;
		FVector2D Cursor;
		float InnerRadius;
		int32 Expected;
	};

	// The four names of a view, in sector order. An empty string stands for "empty slot": the text must be empty.
	inline void ExpectNames(FAutomationTestBase& Test, const FString& What, const FSpellWheelView& View, const TArray<FString>& Expected)
	{
		if (!Test.TestEqual(*FString::Printf(TEXT("%s: always four names"), *What), View.SlotNames.Num(), Expected.Num()))
		{
			return;
		}
		for (int32 Index = 0; Index < Expected.Num(); ++Index)
		{
			if (Expected[Index].IsEmpty())
			{
				Test.TestTrue(*FString::Printf(TEXT("%s: name %d is empty text"), *What, Index), View.SlotNames[Index].IsEmpty());
			}
			else
			{
				Test.TestEqual(*FString::Printf(TEXT("%s: name %d"), *What, Index), View.SlotNames[Index].ToString(), Expected[Index]);
			}
		}
	}

	inline USpellDefinition* MakeNamedSpell(TArray<TStrongObjectPtr<UObject>>& Keep, const TCHAR* Name, float Cost = 25.0f, float Damage = 30.0f)
	{
		USpellDefinition* Spell = NewObject<USpellDefinition>(GetTransientPackage());
		Spell->DisplayName = FText::FromString(Name);
		Spell->ManaCost = Cost;
		Spell->Damage = Damage;
		Keep.Add(TStrongObjectPtr<UObject>(Spell));
		return Spell;
	}
}

// ----------------------------------------------------------------------------------------------------------------------------------
// Sectors: the pure function
// ----------------------------------------------------------------------------------------------------------------------------------

BEGIN_DEFINE_SPEC(FSpellWheelSectorsSpec, "SpookySpores.Spells.WheelSectors",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
END_DEFINE_SPEC(FSpellWheelSectorsSpec)

void FSpellWheelSectorsSpec::Define()
{
	using namespace SpellWheelSpecPrivate;

	// Spec: four sectors, top / right / bottom / left = 0 to 3 clockwise (Y up, X right).
	// Mutation (critical): the sectors are numbered counter clockwise, or Y is read downwards (top and bottom swapped), or the axes are swapped
	//           -> the matching axis lines turn red.
	It("Criterion sectors: the four axes give top right bottom left as 0 1 2 3 clockwise", [this]()
	{
		const float Dead = 0.25f;
		TestEqual(TEXT("top"), USpellWheelComponent::SectorFromCursor(FVector2D(0.0, 1.0), Dead), 0);
		TestEqual(TEXT("right"), USpellWheelComponent::SectorFromCursor(FVector2D(1.0, 0.0), Dead), 1);
		TestEqual(TEXT("bottom"), USpellWheelComponent::SectorFromCursor(FVector2D(0.0, -1.0), Dead), 2);
		TestEqual(TEXT("left"), USpellWheelComponent::SectorFromCursor(FVector2D(-1.0, 0.0), Dead), 3);
	});

	// Spec: each sector is a 90 degree quarter centred on its axis, so the borders are the diagonals. Each pair of points sits on both sides of
	// one diagonal, away from the exact 45 degree tie (unspecified).
	// Mutation (critical): the borders are shifted (sectors cut at 0 / 90 / 180 / 270 degrees instead of 45 / 135 / 225 / 315, the classic
	//           atan2 without the half-sector offset) -> every pair turns red; a border off by a few degrees turns the nearest pair red.
	It("Criterion sectors: both sides of each diagonal give the neighbouring sectors", [this]()
	{
		const float Dead = 0.25f;
		const FSpellWheelSectorCase Cases[] = {
			{ TEXT("just before the top-right diagonal"), FVector2D(0.4, 0.5), Dead, 0 },
			{ TEXT("just after the top-right diagonal"), FVector2D(0.5, 0.4), Dead, 1 },
			{ TEXT("just before the right-bottom diagonal"), FVector2D(0.5, -0.4), Dead, 1 },
			{ TEXT("just after the right-bottom diagonal"), FVector2D(0.4, -0.5), Dead, 2 },
			{ TEXT("just before the bottom-left diagonal"), FVector2D(-0.4, -0.5), Dead, 2 },
			{ TEXT("just after the bottom-left diagonal"), FVector2D(-0.5, -0.4), Dead, 3 },
			{ TEXT("just before the left-top diagonal"), FVector2D(-0.5, 0.4), Dead, 3 },
			{ TEXT("just after the left-top diagonal"), FVector2D(-0.4, 0.5), Dead, 0 },
		};
		for (const FSpellWheelSectorCase& Case : Cases)
		{
			TestEqual(Case.What, USpellWheelComponent::SectorFromCursor(Case.Cursor, Case.InnerRadius), Case.Expected);
		}
	});

	// Spec: within the dead zone no sector is aimed (-1). The radius is a parameter, not a constant.
	// Mutation (critical): the dead zone is ignored (the centre gives a sector) -> the first lines red; its radius is hard coded to 0.25 instead of
	//           InnerRadius -> the 0.5 and 0.05 lines red; the test is on one axis only -> the diagonal line red.
	It("Criterion sectors: the dead zone around the centre gives minus one and its radius is the parameter", [this]()
	{
		TestEqual(TEXT("exact centre"), USpellWheelComponent::SectorFromCursor(FVector2D(0.0, 0.0), 0.25f), -1);
		TestEqual(TEXT("diagonal inside the dead zone"), USpellWheelComponent::SectorFromCursor(FVector2D(0.1, 0.1), 0.25f), -1);
		TestEqual(TEXT("on an axis inside the dead zone"), USpellWheelComponent::SectorFromCursor(FVector2D(0.2, 0.0), 0.25f), -1);
		TestEqual(TEXT("on an axis outside the dead zone"), USpellWheelComponent::SectorFromCursor(FVector2D(0.3, 0.0), 0.25f), 1);
		TestEqual(TEXT("a larger dead zone swallows 0.3"), USpellWheelComponent::SectorFromCursor(FVector2D(0.3, 0.0), 0.5f), -1);
		TestEqual(TEXT("a larger dead zone still lets 0.6 through"), USpellWheelComponent::SectorFromCursor(FVector2D(0.6, 0.0), 0.5f), 1);
		TestEqual(TEXT("a tiny dead zone lets 0.1 through"), USpellWheelComponent::SectorFromCursor(FVector2D(0.1, 0.0), 0.05f), 1);
	});

	// Spec values: dead zone 0.25, sensitivity 0.02, slow motion 0.5 (tunable on the component, these are the shipped defaults).
	// Mutation: a default is changed (the slow motion left at 1, a dead zone of 0) -> the matching line red.
	It("Criterion defaults: dead zone 0.25 cursor sensitivity 0.02 and slow motion 0.5", [this]()
	{
		const USpellWheelComponent* Defaults = GetDefault<USpellWheelComponent>();
		TestEqual(TEXT("DeadZone"), Defaults->DeadZone, 0.25f, 0.00001f);
		TestEqual(TEXT("CursorSensitivity"), Defaults->CursorSensitivity, 0.02f, 0.00001f);
		TestEqual(TEXT("WheelTimeDilation"), Defaults->WheelTimeDilation, 0.5f, 0.00001f);
	});
}

// ----------------------------------------------------------------------------------------------------------------------------------
// USpellWheelComponent: cursor, release, forced closes, time dilation
// ----------------------------------------------------------------------------------------------------------------------------------

BEGIN_DEFINE_SPEC(FSpellWheelComponentSpec, "SpookySpores.Spells.WheelComponent",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

	TUniquePtr<FTestWorldWrapper> Wrapper;
	UWorld* World = nullptr;
	UHotbarSubsystem* Hotbar = nullptr;
	ASpellWheelTestPawn* Pawn = nullptr;
	USpellWheelComponent* Wheel = nullptr;
	TStrongObjectPtr<USpellWheelTestListener> WheelHeard;
	// Reused: its ActiveChanges array records every int32 it hears; bound here to OnSelectedSlotChanged.
	TStrongObjectPtr<UHotbarTestListener> SelectionHeard;
	TArray<TStrongObjectPtr<UObject>> Keep;

	bool RequireWorld();
	// A pawn carrying the wheel and the casting component, with the listeners bound.
	bool SpawnPawn();
	// Slots: Fire, Ice, empty, Wind (sector 2, the bottom one, is the empty one).
	void UseStandardSpells();
	// The Staff in slot 7 and active (what the real item does), whatever the previous test of the same world did.
	void PutStaffInHand();
	void Aim(int32 Sector);
	void ExpectDilation(const FString& What, float Expected);
	void ExpectAnnounced(const FString& What, const TArray<int32>& Expected);
	void ExpectOpenStates(const FString& What, const TArray<bool>& Expected);
	void ExpectSelection(const FString& What, int32 Expected);

END_DEFINE_SPEC(FSpellWheelComponentSpec)

bool FSpellWheelComponentSpec::RequireWorld()
{
	if (World == nullptr || Hotbar == nullptr || World->GetWorldSettings() == nullptr)
	{
		AddError(TEXT("Test world unavailable: harness problem, the assertions of this test did not run."));
		return false;
	}
	return true;
}

bool FSpellWheelComponentSpec::SpawnPawn()
{
	if (!RequireWorld())
	{
		return false;
	}
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	Pawn = World->SpawnActor<ASpellWheelTestPawn>(ASpellWheelTestPawn::StaticClass(), FTransform::Identity, Params);
	if (!TestNotNull(TEXT("harness: the pawn is spawned"), Pawn) || !TestNotNull(TEXT("harness: it has a wheel"), Pawn->Wheel.Get())
		|| !TestNotNull(TEXT("harness: it has a casting component"), Pawn->Spell.Get()))
	{
		return false;
	}
	Wheel = Pawn->Wheel;
	WheelHeard.Reset(NewObject<USpellWheelTestListener>(GetTransientPackage()));
	SelectionHeard.Reset(NewObject<UHotbarTestListener>(GetTransientPackage()));
	Wheel->OnWheelOpenChanged.AddDynamic(WheelHeard.Get(), &USpellWheelTestListener::HandleOpenChanged);
	Wheel->OnWheelCursorChanged.AddDynamic(WheelHeard.Get(), &USpellWheelTestListener::HandleCursorChanged);
	Pawn->Spell->OnSelectedSlotChanged.AddDynamic(SelectionHeard.Get(), &UHotbarTestListener::HandleActiveChanged);
	return true;
}

void FSpellWheelComponentSpec::UseStandardSpells()
{
	Pawn->Spell->SpellSlots.Reset();
	Pawn->Spell->SpellSlots.Add(SpellWheelSpecPrivate::MakeNamedSpell(Keep, TEXT("Fire")));
	Pawn->Spell->SpellSlots.Add(SpellWheelSpecPrivate::MakeNamedSpell(Keep, TEXT("Ice")));
	Pawn->Spell->SpellSlots.Add(nullptr);
	Pawn->Spell->SpellSlots.Add(SpellWheelSpecPrivate::MakeNamedSpell(Keep, TEXT("Wind")));
}

void FSpellWheelComponentSpec::PutStaffInHand()
{
	using namespace SpellWheelSpecPrivate;
	FHotbarSlot Slot;
	if (!Hotbar->GetSlotAt(StaffIndex, Slot) || Slot.Kind != EHotbarItemKind::Staff)
	{
		for (int32 Index = 0; Index < Hotbar->GetSlotCount(); ++Index)
		{
			if (Hotbar->GetSlotAt(Index, Slot) && Slot.Kind == EHotbarItemKind::Staff)
			{
				Hotbar->TryTransfer(EItemContainer::Hotbar, Index, EItemContainer::Hotbar, StaffIndex);
				break;
			}
		}
	}
	Hotbar->SetActiveSlot(StaffIndex);
	TestTrue(TEXT("harness: the Staff is at its slot and active"), Hotbar->GetActiveSlot() == StaffIndex
		&& Hotbar->GetSlotAt(StaffIndex, Slot) && Slot.Kind == EHotbarItemKind::Staff);
}

void FSpellWheelComponentSpec::Aim(int32 Sector)
{
	using namespace SpellWheelSpecPrivate;
	Wheel->AddCursorInput(SpellWheelSectorAims[Sector].Yaw, SpellWheelSectorAims[Sector].Pitch);
}

void FSpellWheelComponentSpec::ExpectDilation(const FString& What, float Expected)
{
	TestEqual(*FString::Printf(TEXT("%s: global time dilation"), *What), UGameplayStatics::GetGlobalTimeDilation(World), Expected, 0.00001f);
}

void FSpellWheelComponentSpec::ExpectAnnounced(const FString& What, const TArray<int32>& Expected)
{
	const TArray<int32>& Heard = SelectionHeard->ActiveChanges;
	if (!TestEqual(*FString::Printf(TEXT("%s: number of OnSelectedSlotChanged broadcasts"), *What), Heard.Num(), Expected.Num()))
	{
		return;
	}
	for (int32 Index = 0; Index < Expected.Num(); ++Index)
	{
		TestEqual(*FString::Printf(TEXT("%s: broadcast %d"), *What, Index), Heard[Index], Expected[Index]);
	}
}

void FSpellWheelComponentSpec::ExpectOpenStates(const FString& What, const TArray<bool>& Expected)
{
	const TArray<bool>& Heard = WheelHeard->OpenStates;
	if (!TestEqual(*FString::Printf(TEXT("%s: number of OnWheelOpenChanged broadcasts"), *What), Heard.Num(), Expected.Num()))
	{
		return;
	}
	for (int32 Index = 0; Index < Expected.Num(); ++Index)
	{
		TestEqual(*FString::Printf(TEXT("%s: open state %d"), *What, Index), Heard[Index], Expected[Index]);
	}
}

void FSpellWheelComponentSpec::ExpectSelection(const FString& What, int32 Expected)
{
	TestEqual(*FString::Printf(TEXT("%s: GetSelectedSlot"), *What), Pawn->Spell->GetSelectedSlot(), Expected);
}

void FSpellWheelComponentSpec::Define()
{
	using namespace SpellWheelSpecPrivate;

	BeforeEach([this]()
	{
		Pawn = nullptr;
		Wheel = nullptr;
		Wrapper = MakeUnique<FTestWorldWrapper>();
		World = (Wrapper->CreateTestWorld(EWorldType::Game) && Wrapper->BeginPlayInTestWorld()) ? Wrapper->GetTestWorld() : nullptr;
		Hotbar = World != nullptr ? World->GetSubsystem<UHotbarSubsystem>() : nullptr;
		if (World != nullptr && World->GetWorldSettings() != nullptr)
		{
			UGameplayStatics::SetGlobalTimeDilation(World, BaseDilation);
		}
	});

	AfterEach([this]()
	{
		WheelHeard.Reset();
		SelectionHeard.Reset();
		Keep.Reset();
		Pawn = nullptr;
		Wheel = nullptr;
		Hotbar = nullptr;
		Wrapper.Reset();
		World = nullptr;
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	Describe("Virtual cursor", [this]()
	{
		// Header: "Ignored while closed". Mutation: the closed guard is removed -> the cursor moves and a broadcast is heard -> red.
		It("Criterion cursor: AddCursorInput is ignored while the wheel is closed", [this]()
		{
			if (!SpawnPawn()) { return; }
			Wheel->AddCursorInput(50.0f, 50.0f);
			TestTrue(TEXT("the cursor stays at the centre"), Wheel->GetCursor().IsNearlyZero(0.00001));
			TestEqual(TEXT("nothing is announced"), WheelHeard->Cursors.Num(), 0);
		});

		// Spec: the cursor accumulates the raw deltas scaled by the sensitivity. Small inputs so that the clamp does not interfere.
		// Mutation (critical): the input replaces the cursor instead of accumulating (second line red), the sensitivity is ignored (the 10 units
		//           give 10 instead of 0.2), the input is normalised when small (always norm 1) -> the lines red.
		It("Criterion cursor: successive inputs accumulate scaled by the sensitivity and a small move is not normalised", [this]()
		{
			if (!SpawnPawn()) { return; }
			const float Sensitivity = Wheel->CursorSensitivity;
			TestTrue(TEXT("harness: opened"), Wheel->Open());
			Wheel->AddCursorInput(10.0f, 0.0f);
			TestTrue(TEXT("10 units of yaw move the cursor by 10 times the sensitivity"), Wheel->GetCursor().Equals(FVector2D(10.0f * Sensitivity, 0.0f), 0.0001));
			Wheel->AddCursorInput(10.0f, 0.0f);
			TestTrue(TEXT("a second input adds to the first"), Wheel->GetCursor().Equals(FVector2D(20.0f * Sensitivity, 0.0f), 0.0001));
			TestTrue(TEXT("harness: the cursor is well inside the disk"), Wheel->GetCursor().Size() < 0.9);
		});

		// Header: "Pitch has the sign of the camera pitch input (positive = looking down), so it moves the cursor down".
		// The in game direction stays a human check; this pins the documented sign.
		// Mutation (critical): the pitch is added with the wrong sign (mouse up moves the cursor down) -> the Y lines red; yaw and pitch swapped -> red.
		It("Criterion cursor: a positive yaw moves the cursor right and a positive pitch moves it down" , [this]()
		{
			if (!SpawnPawn()) { return; }
			const float Sensitivity = Wheel->CursorSensitivity;
			TestTrue(TEXT("harness: opened"), Wheel->Open());
			Wheel->AddCursorInput(10.0f, 0.0f);
			TestTrue(TEXT("yaw to the right"), Wheel->GetCursor().X > 0.0 && FMath::IsNearlyZero(Wheel->GetCursor().Y));
			Wheel->Close(false);
			TestTrue(TEXT("harness: reopened"), Wheel->Open());
			Wheel->AddCursorInput(0.0f, 10.0f);
			TestTrue(TEXT("pitch moves the cursor down (Y is up)"), Wheel->GetCursor().Equals(FVector2D(0.0f, -10.0f * Sensitivity), 0.0001));
		});

		// Spec: the cursor stays in the unit disk (norm 1), the direction is kept.
		// Mutation (critical): no clamp (norm 28) or a clamp per axis (a square: the corner gives norm 1.41) -> the norm line red;
		//           the clamp changes the direction (each axis clamped to 1 separately) -> the 45 degree line red.
		It("Criterion cursor: a huge input is clamped to the unit disk and keeps its direction" , [this]()
		{
			if (!SpawnPawn()) { return; }
			TestTrue(TEXT("harness: opened"), Wheel->Open());
			Wheel->AddCursorInput(1000.0f, 1000.0f);
			const FVector2D Cursor = Wheel->GetCursor();
			TestEqual(TEXT("the norm is exactly 1"), static_cast<float>(Cursor.Size()), 1.0f, 0.0001f);
			TestTrue(TEXT("right and down (pitch positive)"), Cursor.X > 0.0 && Cursor.Y < 0.0);
			TestEqual(TEXT("the direction (45 degrees) is kept"), static_cast<float>(Cursor.X + Cursor.Y), 0.0f, 0.0001f);
			Wheel->AddCursorInput(-5000.0f, 0.0f);
			TestEqual(TEXT("still inside the disk after a second huge input"), static_cast<float>(Wheel->GetCursor().Size()), 1.0f, 0.0001f);
		});

		// Spec: "cursor recentred at opening".
		// Mutation (critical): the opening keeps the previous cursor -> the cursor line red.
		It("Criterion cursor: each opening recentres the cursor" , [this]()
		{
			if (!SpawnPawn()) { return; }
			TestTrue(TEXT("harness: opened"), Wheel->Open());
			Aim(1);
			TestFalse(TEXT("harness: the cursor moved"), Wheel->GetCursor().IsNearlyZero(0.1));
			Wheel->Close(false);
			TestTrue(TEXT("harness: reopened"), Wheel->Open());
			TestTrue(TEXT("recentred"), Wheel->GetCursor().IsNearlyZero(0.00001));
			TestEqual(TEXT("so no sector is aimed"), Wheel->GetHoveredSector(), -1);
		});

		// Spec: GetHoveredSector is the sector under the cursor, even an empty one (sector 2 is empty here).
		// Mutation: the hovered sector ignores the empty slots (returns -1 for sector 2) or is rotated / mirrored -> the matching line red;
		//           the broadcast carries a stale sector -> the last broadcast line red.
		It("Criterion cursor: the hovered sector follows the cursor and the broadcast carries the same state" , [this]()
		{
			if (!SpawnPawn()) { return; }
			UseStandardSpells();
			for (int32 Sector = 0; Sector < 4; ++Sector)
			{
				TestTrue(TEXT("harness: opened"), Wheel->Open());
				TestEqual(*FString::Printf(TEXT("sector %d: nothing aimed at the centre"), Sector), Wheel->GetHoveredSector(), -1);
				Aim(Sector);
				TestEqual(*FString::Printf(TEXT("sector %d: hovered"), Sector), Wheel->GetHoveredSector(), Sector);
				if (TestTrue(TEXT("a cursor broadcast was heard"), WheelHeard->Cursors.Num() > 0))
				{
					TestTrue(*FString::Printf(TEXT("sector %d: the last broadcast cursor is the cursor"), Sector), WheelHeard->Cursors.Last().Equals(Wheel->GetCursor(), 0.00001));
					TestEqual(*FString::Printf(TEXT("sector %d: the last broadcast sector is the hovered sector"), Sector), WheelHeard->Sectors.Last(), Sector);
				}
				Wheel->Close(false);
			}
		});

		// Header and spec: Open false if already open (nothing changes); one broadcast per real change, none for a no-op.
		// Mutation: the second Open recentres the cursor / announces again / stores the slowed speed -> the matching line red;
		//           Close of a closed wheel announces false -> the last list red.
		It("Criterion cursor: a second Open is refused and changes nothing and the open signal is sent once per real change" , [this]()
		{
			if (!SpawnPawn()) { return; }
			TestTrue(TEXT("first Open"), Wheel->Open());
			Aim(1);
			const FVector2D CursorBefore = Wheel->GetCursor();
			TestFalse(TEXT("second Open is refused"), Wheel->Open());
			TestTrue(TEXT("the cursor was not recentred"), Wheel->GetCursor().Equals(CursorBefore, 0.00001));
			TestTrue(TEXT("still open"), Wheel->IsOpen());
			ExpectOpenStates(TEXT("after two Open"), { true });
			Wheel->Close(false);
			Wheel->Close(false);
			ExpectOpenStates(TEXT("after two Close"), { true, false });
		});
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	Describe("Release", [this]()
	{
		// Spec: releasing on a filled sector other than the selected one selects it.
		// Mutation (critical): the release selects the wrong index (sector and slot mixed up), validates nothing, or does not announce -> red.
		It("Criterion release: a filled sector other than the selected one selects it" , [this]()
		{
			if (!SpawnPawn()) { return; }
			UseStandardSpells();
			TestTrue(TEXT("harness: opened"), Wheel->Open());
			Aim(1);
			Wheel->Close(true);
			TestFalse(TEXT("closed"), Wheel->IsOpen());
			ExpectSelection(TEXT("after the first release"), 1);
			ExpectAnnounced(TEXT("after the first release"), { 1 });

			TestTrue(TEXT("harness: reopened"), Wheel->Open());
			Aim(3);
			Wheel->Close(true);
			ExpectSelection(TEXT("after the second release"), 3);
			ExpectAnnounced(TEXT("after the second release"), { 1, 3 });
		});

		// Spec: releasing on the already selected spell deselects it (back to the basic attack) and announces -1.
		// Mutation (critical): the toggle is missing (the selected spell stays selected, nothing announced) -> both lines red;
		//           the deselection forgets the broadcast -> the announced line red.
		It("Criterion release: the already selected sector is deselected and minus one is announced" , [this]()
		{
			if (!SpawnPawn()) { return; }
			UseStandardSpells();
			TestTrue(TEXT("harness: slot 1 selected"), Pawn->Spell->SelectSlot(1));
			SelectionHeard->Reset();
			TestTrue(TEXT("harness: opened"), Wheel->Open());
			Aim(1);
			Wheel->Close(true);
			ExpectSelection(TEXT("after releasing on the selected sector"), -1);
			ExpectAnnounced(TEXT("after releasing on the selected sector"), { -1 });
		});

		// Spec: the dead zone changes nothing, whether a spell is selected or not.
		// Mutation (critical): the dead zone deselects (the selected case goes to -1) or selects slot 0 (the empty case goes to 0) -> red;
		//           the dead zone announces -> the announced line red.
		It("Criterion release: the dead zone changes nothing and announces nothing" , [this]()
		{
			if (!SpawnPawn()) { return; }
			UseStandardSpells();
			TestTrue(TEXT("harness: opened"), Wheel->Open());
			Wheel->Close(true);
			ExpectSelection(TEXT("released at the centre with no selection"), -1);
			ExpectAnnounced(TEXT("released at the centre with no selection"), {});

			TestTrue(TEXT("harness: slot 3 selected"), Pawn->Spell->SelectSlot(3));
			SelectionHeard->Reset();
			TestTrue(TEXT("harness: reopened"), Wheel->Open());
			Wheel->AddCursorInput(5.0f, 0.0f);
			TestEqual(TEXT("harness: still in the dead zone"), Wheel->GetHoveredSector(), -1);
			Wheel->Close(true);
			TestFalse(TEXT("closed"), Wheel->IsOpen());
			ExpectSelection(TEXT("released in the dead zone with a selection"), 3);
			ExpectAnnounced(TEXT("released in the dead zone with a selection"), {});
		});

		// Spec: an empty sector changes nothing (sector 2 has no spell).
		// Mutation (critical): the empty sector clears the selection or selects it (SelectSlot refuses, but the code could clear first) -> red.
		It("Criterion release: an empty sector changes nothing and announces nothing" , [this]()
		{
			if (!SpawnPawn()) { return; }
			UseStandardSpells();
			TestTrue(TEXT("harness: opened"), Wheel->Open());
			Aim(2);
			TestEqual(TEXT("harness: the bottom sector is aimed"), Wheel->GetHoveredSector(), 2);
			Wheel->Close(true);
			ExpectSelection(TEXT("empty sector without selection"), -1);
			ExpectAnnounced(TEXT("empty sector without selection"), {});

			TestTrue(TEXT("harness: slot 1 selected"), Pawn->Spell->SelectSlot(1));
			SelectionHeard->Reset();
			TestTrue(TEXT("harness: reopened"), Wheel->Open());
			Aim(2);
			Wheel->Close(true);
			ExpectSelection(TEXT("empty sector with a selection"), 1);
			ExpectAnnounced(TEXT("empty sector with a selection"), {});
		});

		// Spec: a forced close (bValidate false) changes nothing.
		// Mutation: Close(false) validates like Close(true) -> the selection line red.
		It("Criterion release: Close without validation selects nothing" , [this]()
		{
			if (!SpawnPawn()) { return; }
			UseStandardSpells();
			TestTrue(TEXT("harness: opened"), Wheel->Open());
			Aim(3);
			Wheel->Close(false);
			TestFalse(TEXT("closed"), Wheel->IsOpen());
			ExpectSelection(TEXT("after Close(false)"), -1);
			ExpectAnnounced(TEXT("after Close(false)"), {});
		});

		// Header: "Does nothing if closed". Observable proofs: another system sets 0.6 after the close and a Close on the closed wheel must not
		// give back the value it stored; the aimed sector must not be validated a second time.
		// Mutation: Close has no IsOpen guard AND its restore is not idempotent (the stored 0.8 is written again) -> the dilation line red;
		//           it validates the sector the cursor was left on, if the cursor survives the close -> the selection line red.
		//           (A guard-less Close with an idempotent restore and a recentred cursor is not detectable from outside: header says "Idempotent".)
		It("Criterion release: Close on a closed wheel does nothing" , [this]()
		{
			if (!SpawnPawn()) { return; }
			UseStandardSpells();
			TestTrue(TEXT("harness: opened"), Wheel->Open());
			Aim(1);
			Wheel->Close(false);
			ExpectDilation(TEXT("harness: restored by the first close"), BaseDilation);
			UGameplayStatics::SetGlobalTimeDilation(World, 0.6f);
			Wheel->Close(true);
			ExpectDilation(TEXT("another system's speed is left alone"), 0.6f);
			ExpectSelection(TEXT("no stale validation"), -1);
			ExpectAnnounced(TEXT("no stale validation"), {});
			ExpectOpenStates(TEXT("no second close signal"), { true, false });
		});
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	Describe("Forced closes", [this]()
	{
		// Spec: an active slot change closes the wheel without validating (even with a sector aimed), the selection is untouched.
		// Mutation (critical): the change does not close (the wheel stays open on another item), or validates the aimed sector -> red.
		It("Criterion forced close: changing the active slot closes without validating" , [this]()
		{
			if (!SpawnPawn()) { return; }
			UseStandardSpells();
			PutStaffInHand();
			TestTrue(TEXT("harness: slot 0 selected"), Pawn->Spell->SelectSlot(0));
			SelectionHeard->Reset();
			TestTrue(TEXT("harness: opened"), Wheel->Open());
			Aim(1);
			TestTrue(TEXT("harness: another slot became active"), Hotbar->SetActiveSlot(3));
			TestFalse(TEXT("the wheel is closed"), Wheel->IsOpen());
			ExpectSelection(TEXT("the aimed sector was not validated"), 0);
			ExpectAnnounced(TEXT("no validation"), {});
			ExpectOpenStates(TEXT("signals"), { true, false });
		});

		// Spec: the staff leaving the hand (moved to another slot) closes the wheel; an unrelated change with the staff still in hand does not.
		// Mutation (critical): any hotbar change closes (control red) or none does (first part red); the check looks at the moved slot only.
		It("Criterion forced close: moving the Staff away closes the wheel and an unrelated change does not" , [this]()
		{
			if (!SpawnPawn()) { return; }
			PutStaffInHand();
			TestTrue(TEXT("harness: opened"), Wheel->Open());
			TestTrue(TEXT("harness: an unrelated slot receives a stack (the Staff stays in hand)"), Hotbar->TryAddPlayerResource(EResourceType::Wheat, 3));
			TestTrue(TEXT("control: the wheel stays open"), Wheel->IsOpen());
			ExpectDilation(TEXT("control: still slowed"), Wheel->WheelTimeDilation);

			TestTrue(TEXT("harness: the Staff moves to an empty slot"), Hotbar->TryTransfer(EItemContainer::Hotbar, StaffIndex, EItemContainer::Hotbar, 4));
			TestFalse(TEXT("the Staff left the hand: the wheel is closed"), Wheel->IsOpen());
			ExpectDilation(TEXT("the speed is back"), BaseDilation);
			TestFalse(TEXT("the selection is no longer active (no Staff in hand)"), Pawn->Spell->IsSelectionActive());
		});

		// Spec: every exit gives back EXACTLY the value stored at the opening (0.8 here, not 1), no matter how the wheel closes.
		// Mutation (critical): one exit path forgets the restore (the world stays at 0.5), restores a hard coded 1.0, or the EndPlay does not
		//           restore -> the line of that path turns red.
		It("Criterion time dilation: every exit path gives back exactly the previous speed" , [this]()
		{
			struct FExitPath
			{
				const TCHAR* Name;
				TFunction<void()> Run;
				bool bPawnDestroyed;
			};
			const TArray<FExitPath> Paths = {
				{ TEXT("Close with validation"), [this]() { Wheel->Close(true); }, false },
				{ TEXT("Close without validation"), [this]() { Wheel->Close(false); }, false },
				{ TEXT("active slot change"), [this]() { Hotbar->SetActiveSlot(3); }, false },
				{ TEXT("Staff moved away"), [this]() { Hotbar->TryTransfer(EItemContainer::Hotbar, StaffIndex, EItemContainer::Hotbar, 4); }, false },
				{ TEXT("pawn destroyed (EndPlay)"), [this]() { Pawn->Destroy(); }, true },
			};
			for (const FExitPath& Path : Paths)
			{
				UGameplayStatics::SetGlobalTimeDilation(World, BaseDilation);
				if (!SpawnPawn()) { return; }
				PutStaffInHand();
				if (!TestTrue(*FString::Printf(TEXT("%s: harness: opened"), Path.Name), Wheel->Open())) { return; }
				ExpectDilation(FString::Printf(TEXT("%s: while open"), Path.Name), Wheel->WheelTimeDilation);
				Path.Run();
				ExpectDilation(FString::Printf(TEXT("%s: after the exit"), Path.Name), BaseDilation);
				if (!Path.bPawnDestroyed)
				{
					TestFalse(*FString::Printf(TEXT("%s: closed"), Path.Name), Wheel->IsOpen());
					Pawn->Destroy();
				}
				Pawn = nullptr;
				Wheel = nullptr;
			}
		});

		// Spec: a screen that pauses the game closes the wheel without validating, the speed comes back, the selection is untouched.
		// (The controller test double records the modal state instead of really pausing: no GameMode in a test world.)
		// Mutation (critical): the controller does not close the wheel when a pausing screen opens (it would resume slowed after the pause) -> red;
		//           it validates the aimed sector -> the selection line red.
		It("Criterion forced close: a screen that pauses the game closes the wheel without validating" , [this]()
		{
			if (!SpawnPawn()) { return; }
			UseStandardSpells();
			TestTrue(TEXT("harness: slot 0 selected"), Pawn->Spell->SelectSlot(0));
			SelectionHeard->Reset();

			const FName ScreenId(TEXT("WheelTestPausingScreen"));
			ATestUIPlayerController* Controller = World->SpawnActorDeferred<ATestUIPlayerController>(
				ATestUIPlayerController::StaticClass(), FTransform::Identity, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
			if (!TestNotNull(TEXT("harness: controller spawned"), Controller)) { return; }
			FUIWidgetEntry Entry;
			Entry.Id = ScreenId;
			Entry.WidgetClass = UTestPlayerUIWidget::StaticClass();
			Entry.bPausesGame = true;
			Controller->SetEntries({ Entry });
			Controller->FinishSpawning(FTransform::Identity);
			Controller->Possess(Pawn);
			if (!TestTrue(TEXT("harness: the pawn is possessed"), Pawn->GetController() == Controller)) { return; }

			TestTrue(TEXT("harness: opened"), Wheel->Open());
			Aim(1);
			ExpectDilation(TEXT("harness: slowed"), Wheel->WheelTimeDilation);
			TestTrue(TEXT("harness: the pausing screen opens"), Controller->OpenUI(ScreenId));
			TestFalse(TEXT("the wheel is closed"), Wheel->IsOpen());
			ExpectDilation(TEXT("the speed is back"), BaseDilation);
			ExpectSelection(TEXT("not validated"), 0);
			ExpectAnnounced(TEXT("not validated"), {});
		});
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	Describe("Time dilation", [this]()
	{
		// Spec: the whole world slows to WheelTimeDilation (the property, not a constant) and the previous value comes back on close.
		// Mutation (critical): the slow motion ignores the property (always 0.5) -> the 0.3 line red; the restore sets 1.0 -> the last line red.
		It("Criterion time dilation: opening sets the speed of the property and closing gives back the previous one" , [this]()
		{
			if (!SpawnPawn()) { return; }
			ExpectDilation(TEXT("harness: starting from a non default speed"), BaseDilation);
			Wheel->WheelTimeDilation = 0.3f;
			TestTrue(TEXT("harness: opened"), Wheel->Open());
			ExpectDilation(TEXT("open"), 0.3f);
			Wheel->Close(true);
			ExpectDilation(TEXT("closed"), BaseDilation);
		});

		// Spec: no stacking. A second Open does not store the slowed speed as the one to restore.
		// Mutation (critical): the second Open overwrites the stored speed with 0.5 -> the close gives 0.5 instead of 0.8 -> red.
		It("Criterion time dilation: a second Open does not stack the slow motion" , [this]()
		{
			if (!SpawnPawn()) { return; }
			TestTrue(TEXT("first Open"), Wheel->Open());
			TestFalse(TEXT("second Open"), Wheel->Open());
			ExpectDilation(TEXT("open once"), Wheel->WheelTimeDilation);
			Wheel->Close(false);
			ExpectDilation(TEXT("after one Close"), BaseDilation);
		});

		// Spec: the cursor is fed with raw deltas: the slow motion does not slow it. The same inputs give the same cursor at 0.5 and at 1.0.
		// Mutation (critical): the input is multiplied by the dilation (or divided: the compensation) -> the two cursors differ -> red.
		It("Criterion cursor speed: the same inputs give the same cursor at slow motion 0.5 and at 1.0" , [this]()
		{
			if (!SpawnPawn()) { return; }
			FVector2D Slowed = FVector2D::ZeroVector;
			FVector2D Normal = FVector2D::ZeroVector;
			for (const float Dilation : { 0.5f, 1.0f })
			{
				Wheel->WheelTimeDilation = Dilation;
				TestTrue(TEXT("harness: opened"), Wheel->Open());
				ExpectDilation(FString::Printf(TEXT("harness: the world runs at %.1f"), Dilation), Dilation);
				Wheel->AddCursorInput(10.0f, 5.0f);
				Wheel->AddCursorInput(3.0f, -2.0f);
				(Dilation < 1.0f ? Slowed : Normal) = Wheel->GetCursor();
				Wheel->Close(false);
			}
			TestFalse(TEXT("harness: the cursor moved"), Slowed.IsNearlyZero(0.01));
			TestTrue(TEXT("same cursor"), Slowed.Equals(Normal, 0.00001));
		});
	});
}

// ----------------------------------------------------------------------------------------------------------------------------------
// The Character: left click and aim while open, selection sync, held right click
// ----------------------------------------------------------------------------------------------------------------------------------

BEGIN_DEFINE_SPEC(FSpellWheelCharacterSpec, "SpookySpores.Spells.WheelCharacter",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

	ItemUseTest::FWorldFixture Fx;
	ATestItemUseManaCharacter* Player = nullptr;
	USpellWheelComponent* Wheel = nullptr;
	TStrongObjectPtr<UTestUseCatalog> Catalog;
	TArray<TStrongObjectPtr<UObject>> Keep;

	bool SpawnPlayer();
	bool PossessWithAI();
	void UseSpells();
	void PutStaffInHand();
	void ExpectDilation(const FString& What, float Expected);
	void ExpectLeftClickIgnoredWhileOpen(const TCHAR* Name, TFunctionRef<void()> Click);

END_DEFINE_SPEC(FSpellWheelCharacterSpec)

bool FSpellWheelCharacterSpec::SpawnPlayer()
{
	if (!Fx.bReady || Fx.Base.World == nullptr || Fx.Base.World->GetWorldSettings() == nullptr)
	{
		AddError(TEXT("Test world, game instance or settings unavailable: harness problem, the assertions of this test did not run."));
		return false;
	}
	UGameplayStatics::SetGlobalTimeDilation(Fx.Base.World, SpellWheelSpecPrivate::BaseDilation);
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	Player = Fx.Base.World->SpawnActor<ATestItemUseManaCharacter>(ATestItemUseManaCharacter::StaticClass(), FTransform(FVector::ZeroVector), Params);
	if (!TestNotNull(TEXT("harness: the player is spawned"), Player))
	{
		return false;
	}
	Wheel = Player->FindComponentByClass<USpellWheelComponent>();
	Player->SetCatalog(Catalog.Get());
	return TestNotNull(TEXT("harness: the Character carries a spell wheel"), Wheel) && TestNotNull(TEXT("harness: it has a spell component"), Player->Spell.Get())
		&& TestNotNull(TEXT("harness: it has a mana component"), Player->Mana.Get());
}

bool FSpellWheelCharacterSpec::PossessWithAI()
{
	AAIController* Controller = Fx.Base.World->SpawnActor<AAIController>();
	if (!TestNotNull(TEXT("harness: controller spawned"), Controller))
	{
		return false;
	}
	Controller->Possess(Player);
	return TestTrue(TEXT("harness: the player is possessed"), Player->GetController() == Controller);
}

// Slots: Fire (25 mana, 30 damage), Ice (25, 50), empty, Wind (25, 30).
void FSpellWheelCharacterSpec::UseSpells()
{
	Player->Spell->SpellSlots.Reset();
	Player->Spell->SpellSlots.Add(SpellWheelSpecPrivate::MakeNamedSpell(Keep, TEXT("Fire"), 25.0f, 30.0f));
	Player->Spell->SpellSlots.Add(SpellWheelSpecPrivate::MakeNamedSpell(Keep, TEXT("Ice"), 25.0f, 50.0f));
	Player->Spell->SpellSlots.Add(nullptr);
	Player->Spell->SpellSlots.Add(SpellWheelSpecPrivate::MakeNamedSpell(Keep, TEXT("Wind"), 25.0f, 30.0f));
}

void FSpellWheelCharacterSpec::PutStaffInHand()
{
	Fx.Base.Hotbar->SetActiveSlot(SpellWheelSpecPrivate::StaffIndex);
	TestEqual(TEXT("harness: the Staff is the active slot"), Fx.Base.Hotbar->GetActiveSlot(), SpellWheelSpecPrivate::StaffIndex);
}

void FSpellWheelCharacterSpec::ExpectDilation(const FString& What, float Expected)
{
	TestEqual(*FString::Printf(TEXT("%s: global time dilation"), *What), UGameplayStatics::GetGlobalTimeDilation(Fx.Base.World), Expected, 0.00001f);
}

// Spec: with the wheel open the left click does nothing (no swing, no mana). Control: once closed the same call casts the selected spell.
void FSpellWheelCharacterSpec::ExpectLeftClickIgnoredWhileOpen(const TCHAR* Name, TFunctionRef<void()> Click)
{
	if (!SpawnPlayer()) { return; }
	UseSpells();
	PutStaffInHand();
	TestTrue(TEXT("harness: the Fire spell is selected"), Player->Spell->SelectSlot(0));
	if (!TestTrue(TEXT("harness: the selection is active with the Staff in hand"), Player->Spell->IsSelectionActive())) { return; }
	if (!TestTrue(TEXT("harness: the wheel opens"), Wheel->Open())) { return; }
	const float ManaBefore = Player->Mana->GetMana();

	Click();
	TestEqual(*FString::Printf(TEXT("%s with the wheel open: no swing started"), Name), Player->Spell->GetLastCastDamage(), 0.0f);
	TestEqual(*FString::Printf(TEXT("%s with the wheel open: no mana spent"), Name), Player->Mana->GetMana(), ManaBefore);

	Wheel->Close(false);
	Click();
	TestEqual(*FString::Printf(TEXT("control: %s with the wheel closed casts the selected spell"), Name), Player->Spell->GetLastCastDamage(), 30.0f);
	TestEqual(*FString::Printf(TEXT("control: %s spent the mana of the spell"), Name), Player->Mana->GetMana(), ManaBefore - 25.0f);
}

void FSpellWheelCharacterSpec::Define()
{
	using namespace SpellWheelSpecPrivate;

	BeforeEach([this]()
	{
		Player = nullptr;
		Wheel = nullptr;
		Catalog.Reset(NewObject<UTestUseCatalog>(GetTransientPackage()));
		GetDefault<UTestHeldBehaviorE>()->ResetHeld();
		GetDefault<UTestHeldBehaviorF>()->ResetHeld();
		Fx.Begin(*this, 4, 10);
	});

	AfterEach([this]()
	{
		Keep.Reset();
		Player = nullptr;
		Wheel = nullptr;
		Catalog.Reset();
		Fx.End(*this);
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	Describe("Left click and aim with the wheel open", [this]()
	{
		// Spec: "clic gauche ignore roue ouverte". Two entry points, one test each (a swing cooldown would hide the second control).
		// Mutation (critical): the open wheel is not checked by DoPrimaryAction -> a swing starts (damage 30, mana spent) -> red.
		It("Criterion left click: DoPrimaryAction does nothing with the wheel open" , [this]()
		{
			ExpectLeftClickIgnoredWhileOpen(TEXT("DoPrimaryAction"), [this]() { Player->CallPrimaryAction(); });
		});

		// Mutation (critical): the open wheel is not checked by DoCastSpell -> red.
		It("Criterion left click: DoCastSpell does nothing with the wheel open" , [this]()
		{
			ExpectLeftClickIgnoredWhileOpen(TEXT("DoCastSpell"), [this]() { Player->CallCastSpell(); });
		});

		// Spec: with the wheel open the mouse moves the cursor and the camera does not turn.
		// Mutation (critical): DoAim keeps turning the camera while open -> the AimYaw / AimPitch lines red; DoAim does not feed the cursor
		//           (or feeds it the wrong axes) -> the cursor line red; the camera stays locked after the close -> the last lines red.
		It("Criterion aim: with the wheel open DoAim moves the cursor and leaves the camera alone" , [this]()
		{
			if (!SpawnPlayer() || !PossessWithAI()) { return; }
			const float Sensitivity = Wheel->CursorSensitivity;
			Player->CallAim(3.0f, 2.0f);
			TestEqual(TEXT("control: the closed wheel lets the camera turn (yaw)"), Player->AimYaw, 3.0f, 0.0001f);
			TestEqual(TEXT("control: the closed wheel lets the camera turn (pitch)"), Player->AimPitch, 2.0f, 0.0001f);

			PutStaffInHand();
			TestTrue(TEXT("harness: opened"), Wheel->Open());
			Player->CallAim(30.0f, 10.0f);
			TestEqual(TEXT("open: the camera does not turn (yaw)"), Player->AimYaw, 3.0f, 0.0001f);
			TestEqual(TEXT("open: the camera does not turn (pitch)"), Player->AimPitch, 2.0f, 0.0001f);
			TestTrue(TEXT("open: the cursor took the deltas"), Wheel->GetCursor().Equals(FVector2D(30.0f * Sensitivity, -10.0f * Sensitivity), 0.0001));

			Wheel->Close(false);
			Player->CallAim(1.0f, 1.0f);
			TestEqual(TEXT("closed again: the camera turns (yaw)"), Player->AimYaw, 4.0f, 0.0001f);
			TestEqual(TEXT("closed again: the camera turns (pitch)"), Player->AimPitch, 3.0f, 0.0001f);
		});

		// Spec: the slow motion is global and the player is NOT compensated (CustomTimeDilation untouched).
		// Mutation (critical): the wheel compensates the player (CustomTimeDilation set to 1 / WheelTimeDilation, or reset to 1 on close) -> red.
		It("Criterion time dilation: the Character keeps its own custom time dilation" , [this]()
		{
			if (!SpawnPlayer()) { return; }
			Player->CustomTimeDilation = 1.7f;
			TestTrue(TEXT("harness: opened"), Wheel->Open());
			ExpectDilation(TEXT("open"), Wheel->WheelTimeDilation);
			TestEqual(TEXT("open: the Character is not compensated"), Player->CustomTimeDilation, 1.7f, 0.00001f);
			Wheel->Close(false);
			TestEqual(TEXT("closed: untouched"), Player->CustomTimeDilation, 1.7f, 0.00001f);
		});
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	Describe("Selection follows the Staff", [this]()
	{
		// Spec: the spell selection replaces the basic attack only while the Staff is the active item.
		// Mutation (critical): the sync is done once (BeginPlay only), or only on an active slot change, or never turned off -> one of the lines red;
		//           a load that puts the Staff into the active slot is missed (sync on the active slot signal only) -> the last line red.
		It("Criterion selection: IsSelectionActive is true only while the Staff is the active item" , [this]()
		{
			if (!SpawnPlayer()) { return; }
			UHotbarSubsystem* Hotbar = Fx.Base.Hotbar;
			TestFalse(TEXT("an empty slot is active at the start"), Player->Spell->IsSelectionActive());
			PutStaffInHand();
			TestTrue(TEXT("Staff active"), Player->Spell->IsSelectionActive());
			TestTrue(TEXT("harness: another slot"), Hotbar->SetActiveSlot(2));
			TestFalse(TEXT("another slot active"), Player->Spell->IsSelectionActive());
			TestTrue(TEXT("harness: the Remote slot"), Hotbar->SetActiveSlot(RemoteIndex));
			TestFalse(TEXT("the Remote is not the Staff"), Player->Spell->IsSelectionActive());

			PutStaffInHand();
			TestTrue(TEXT("Staff active again"), Player->Spell->IsSelectionActive());
			TestTrue(TEXT("harness: the Staff moves away"), Hotbar->TryTransfer(EItemContainer::Hotbar, StaffIndex, EItemContainer::Hotbar, 3));
			TestFalse(TEXT("the Staff left the active slot: inactive"), Player->Spell->IsSelectionActive());

			TestTrue(TEXT("harness: slot 0 active"), Hotbar->SetActiveSlot(0));
			TestFalse(TEXT("slot 0 is empty"), Player->Spell->IsSelectionActive());
			TestTrue(TEXT("harness: a load puts the Staff in the active slot 0"),
				Hotbar->ReadSave(SpellWheelTest::BuildHotbarSection(0, RemoteIndex), Hotbar->GetSaveVersion()));
			TestTrue(TEXT("after the load the Staff is in hand"), Player->Spell->IsSelectionActive());
		});

		// Spec: a Character that starts with the Staff already active (BeginPlay) has the selection enabled.
		// Mutation: BeginPlay does not sync -> red.
		It("Criterion selection: a Character created with the Staff active starts with the selection active" , [this]()
		{
			if (!Fx.bReady) { AddError(TEXT("harness: fixture unavailable")); return; }
			TestTrue(TEXT("harness: the Staff slot is active before the Character exists"), Fx.Base.Hotbar->SetActiveSlot(StaffIndex));
			if (!SpawnPlayer()) { return; }
			TestTrue(TEXT("selection active from the start"), Player->Spell->IsSelectionActive());
		});
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	Describe("Held right click", [this]()
	{
		// Spec: the Staff behavior opens the wheel on the press and validates on the release. Real UUseStaffBehavior through the Character.
		// Mutation (critical): the release does not validate (Close(false)) -> the selection lines red; the press does not open -> red;
		//           the release does not give the speed back -> the dilation line red.
		It("Criterion held use: pressing opens the wheel and releasing validates the aimed spell and gives the speed back" , [this]()
		{
			if (!SpawnPlayer() || !PossessWithAI()) { return; }
			Catalog->SetStaff(UUseStaffBehavior::StaticClass());
			UseSpells();
			PutStaffInHand();

			Player->CallUseActiveItem();
			if (!TestTrue(TEXT("the press opens the wheel"), Wheel->IsOpen())) { return; }
			ExpectDilation(TEXT("open"), Wheel->WheelTimeDilation);
			Player->CallAim(50.0f, 0.0f);
			TestEqual(TEXT("the mouse aims the right sector"), Wheel->GetHoveredSector(), 1);
			Player->CallUseActiveItemReleased();
			TestFalse(TEXT("the release closes the wheel"), Wheel->IsOpen());
			TestEqual(TEXT("the aimed spell is selected"), Player->Spell->GetSelectedSlot(), 1);
			ExpectDilation(TEXT("closed"), BaseDilation);

			// Same gesture on the same sector: back to the basic attack.
			Player->CallUseActiveItem();
			Player->CallAim(50.0f, 0.0f);
			Player->CallUseActiveItemReleased();
			TestEqual(TEXT("the same sector again deselects"), Player->Spell->GetSelectedSlot(), -1);
		});

		// Spec: the release goes to the behavior whose TryUse succeeded, even if the active slot changed since; a second release (Canceled
		// then Completed) does nothing.
		// Mutation (critical): the release re-reads the active slot (the Remote behavior F is released instead of E) -> the F / E lines red;
		//           the held behavior is not cleared after the release (second release counted) -> the last line red.
		It("Criterion held use: the release goes to the behavior that was used even after a slot change and only once" , [this]()
		{
			if (!SpawnPlayer()) { return; }
			Catalog->SetStaff(UTestHeldBehaviorE::StaticClass());
			Catalog->SetRemote(UTestHeldBehaviorF::StaticClass());
			PutStaffInHand();
			UTestHeldBehaviorE* HeldE = GetMutableDefault<UTestHeldBehaviorE>();
			UTestHeldBehaviorF* HeldF = GetMutableDefault<UTestHeldBehaviorF>();

			Player->CallUseActiveItem();
			TestEqual(TEXT("the Staff behavior was used"), HeldE->Calls, 1);
			TestTrue(TEXT("harness: the active slot changes to the Remote while held"), Fx.Base.Hotbar->SetActiveSlot(RemoteIndex));
			Player->CallUseActiveItemReleased();
			TestEqual(TEXT("the Staff behavior is the one released"), HeldE->ReleaseCalls, 1);
			TestEqual(TEXT("the Remote behavior is not released"), HeldF->ReleaseCalls, 0);
			TestEqual(TEXT("the Remote behavior was never used"), HeldF->Calls, 0);
			TestTrue(TEXT("the release context names the user"), HeldE->LastReleaseContext.User == Player);

			Player->CallUseActiveItemReleased();
			TestEqual(TEXT("a second release (Canceled then Completed) does nothing"), HeldE->ReleaseCalls, 1);
		});

		// Spec: only a use that was done (TryUse true) is released; a release with nothing held does nothing.
		// Mutation (critical): the behavior is remembered before knowing if TryUse succeeded -> the failed use is released -> red;
		//           the remembered behavior survives its release (the old one is released again after a failed use) -> the last line red.
		It("Criterion held use: a failed use and a release with nothing held release nothing" , [this]()
		{
			if (!SpawnPlayer()) { return; }
			Catalog->SetStaff(UTestHeldBehaviorE::StaticClass());
			PutStaffInHand();
			UTestHeldBehaviorE* HeldE = GetMutableDefault<UTestHeldBehaviorE>();

			Player->CallUseActiveItemReleased();
			TestEqual(TEXT("nothing was held: nothing released"), HeldE->ReleaseCalls, 0);

			HeldE->bResult = false;
			Player->CallUseActiveItem();
			TestEqual(TEXT("harness: the behavior was asked"), HeldE->Calls, 1);
			Player->CallUseActiveItemReleased();
			TestEqual(TEXT("TryUse answered false: nothing to release"), HeldE->ReleaseCalls, 0);

			HeldE->bResult = true;
			Player->CallUseActiveItem();
			Player->CallUseActiveItemReleased();
			TestEqual(TEXT("control: a successful use is released once"), HeldE->ReleaseCalls, 1);

			HeldE->bResult = false;
			Player->CallUseActiveItem();
			Player->CallUseActiveItemReleased();
			TestEqual(TEXT("a later failed use does not release the old behavior again"), HeldE->ReleaseCalls, 1);
		});
	});
}

// ----------------------------------------------------------------------------------------------------------------------------------
// USpellWheelWidget: the views it pushes
// ----------------------------------------------------------------------------------------------------------------------------------

BEGIN_DEFINE_SPEC(FSpellWheelWidgetSpec, "SpookySpores.UI.SpellWheel",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

	TUniquePtr<FTestWorldWrapper> Wrapper;
	UWorld* World = nullptr;
	APlayerController* Controller = nullptr;
	TArray<TStrongObjectPtr<UObject>> Keep;

	bool RequireWorld();
	// A pawn whose slots carry these names (an empty string = an empty slot).
	ASpellWheelTestPawn* SpawnPawn(const TArray<FString>& Names);
	USpellWheelTestWidget* MakeWidget();
	void Init(USpellWheelTestWidget* Widget, APawn* Pawn);

END_DEFINE_SPEC(FSpellWheelWidgetSpec)

bool FSpellWheelWidgetSpec::RequireWorld()
{
	if (World == nullptr || Controller == nullptr)
	{
		AddError(TEXT("Test world unavailable: harness problem, the assertions of this test did not run."));
		return false;
	}
	return true;
}

ASpellWheelTestPawn* FSpellWheelWidgetSpec::SpawnPawn(const TArray<FString>& Names)
{
	if (!RequireWorld())
	{
		return nullptr;
	}
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ASpellWheelTestPawn* Pawn = World->SpawnActor<ASpellWheelTestPawn>(ASpellWheelTestPawn::StaticClass(), FTransform::Identity, Params);
	if (!TestNotNull(TEXT("harness: pawn spawned"), Pawn) || !TestNotNull(TEXT("harness: pawn has a wheel"), Pawn->Wheel.Get())
		|| !TestNotNull(TEXT("harness: pawn has a casting component"), Pawn->Spell.Get()))
	{
		return nullptr;
	}
	Pawn->Spell->SpellSlots.Reset();
	for (const FString& Name : Names)
	{
		Pawn->Spell->SpellSlots.Add(Name.IsEmpty() ? nullptr : SpellWheelSpecPrivate::MakeNamedSpell(Keep, *Name));
	}
	return Pawn;
}

USpellWheelTestWidget* FSpellWheelWidgetSpec::MakeWidget()
{
	USpellWheelTestWidget* Widget = NewObject<USpellWheelTestWidget>(World, USpellWheelTestWidget::StaticClass(), NAME_None, RF_Transient);
	Keep.Add(TStrongObjectPtr<UObject>(Widget));
	return Widget;
}

void FSpellWheelWidgetSpec::Init(USpellWheelTestWidget* Widget, APawn* Pawn)
{
	IPlayerUIWidget::Execute_InitializeForPlayer(Widget, Controller, Pawn);
}

void FSpellWheelWidgetSpec::Define()
{
	using namespace SpellWheelSpecPrivate;

	BeforeEach([this]()
	{
		Controller = nullptr;
		Wrapper = MakeUnique<FTestWorldWrapper>();
		World = (Wrapper->CreateTestWorld(EWorldType::Game) && Wrapper->BeginPlayInTestWorld()) ? Wrapper->GetTestWorld() : nullptr;
		if (World != nullptr)
		{
			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			Controller = World->SpawnActor<APlayerController>(APlayerController::StaticClass(), FTransform::Identity, Params);
		}
	});

	AfterEach([this]()
	{
		Keep.Reset();
		Controller = nullptr;
		Wrapper.Reset();
		World = nullptr;
	});

	// Spec: the widget pushes the whole view at every change: open state, cursor, hovered sector, selected slot and the four names.
	// Mutation (critical): a field is not filled (the names stay empty, bOpen stays false, the hovered sector is not updated on a cursor move,
	//           the selection change pushes nothing) -> the matching line red.
	It("Criterion widget: every change pushes a view that matches the wheel and the spells" , [this]()
	{
		ASpellWheelTestPawn* Pawn = SpawnPawn({ TEXT("Fire"), TEXT("Ice"), TEXT(""), TEXT("Wind") });
		if (Pawn == nullptr) { return; }
		USpellWheelTestWidget* Widget = MakeWidget();
		Init(Widget, Pawn);

		TestTrue(TEXT("harness: opened"), Pawn->Wheel->Open());
		FSpellWheelView View = Widget->GetLastView();
		TestTrue(TEXT("opened: bOpen"), View.bOpen);
		TestEqual(TEXT("opened: nothing hovered"), View.HoveredSector, -1);
		TestEqual(TEXT("opened: nothing selected"), View.SelectedSlot, -1);
		TestTrue(TEXT("opened: cursor at the centre"), View.Cursor.IsNearlyZero(0.00001));
		SpellWheelSpecPrivate::ExpectNames(*this, TEXT("opened"), View, { TEXT("Fire"), TEXT("Ice"), TEXT(""), TEXT("Wind") });

		Pawn->Wheel->AddCursorInput(50.0f, 0.0f);
		View = Widget->GetLastView();
		TestTrue(TEXT("moved: the view cursor is the wheel cursor"), View.Cursor.Equals(Pawn->Wheel->GetCursor(), 0.00001));
		TestEqual(TEXT("moved: the right sector is hovered"), View.HoveredSector, 1);

		TestTrue(TEXT("harness: Wind selected"), Pawn->Spell->SelectSlot(3));
		View = Widget->GetLastView();
		TestEqual(TEXT("selected: the view carries the selected slot"), View.SelectedSlot, 3);
		TestTrue(TEXT("selected: the wheel is still open in the view"), View.bOpen);

		Pawn->Wheel->Close(false);
		TestFalse(TEXT("closed: bOpen is false"), Widget->GetLastView().bOpen);
	});

	// Spec: always four names, an empty text for a missing or empty slot.
	// Mutation (critical): the array follows the number of slots (one name for one slot) or a null slot crashes / shows garbage -> red.
	It("Criterion widget: there are always four names with empty texts for the missing slots" , [this]()
	{
		ASpellWheelTestPawn* Pawn = SpawnPawn({ TEXT("Fire") });
		if (Pawn == nullptr) { return; }
		USpellWheelTestWidget* Widget = MakeWidget();
		Init(Widget, Pawn);
		TestTrue(TEXT("harness: opened"), Pawn->Wheel->Open());
		SpellWheelSpecPrivate::ExpectNames(*this, TEXT("one spell"), Widget->GetLastView(), { TEXT("Fire"), TEXT(""), TEXT(""), TEXT("") });
	});

	// Spec: InitializeForPlayer is idempotent and unbinds the previous pawn first.
	// Mutation (critical): the old pawn stays bound -> its wheel keeps pushing views to the widget -> the first line red;
	//           the new pawn is not bound -> the second line red.
	It("Criterion widget: a new pawn replaces the old one and the old one is forgotten" , [this]()
	{
		ASpellWheelTestPawn* PawnA = SpawnPawn({ TEXT("Fire") });
		ASpellWheelTestPawn* PawnB = SpawnPawn({ TEXT("Ice") });
		if (PawnA == nullptr || PawnB == nullptr) { return; }
		USpellWheelTestWidget* Widget = MakeWidget();
		Init(Widget, PawnA);
		Init(Widget, PawnB);
		const int32 ViewsBefore = Widget->Views.Num();

		TestTrue(TEXT("harness: A opens"), PawnA->Wheel->Open());
		TestEqual(TEXT("the old pawn pushes nothing"), Widget->Views.Num(), ViewsBefore);
		TestTrue(TEXT("harness: B opens"), PawnB->Wheel->Open());
		TestTrue(TEXT("the new pawn pushes a view"), Widget->Views.Num() > ViewsBefore);
		TestTrue(TEXT("that view is open"), Widget->GetLastView().bOpen);
		SpellWheelSpecPrivate::ExpectNames(*this, TEXT("that view carries the names of the new pawn"), Widget->GetLastView(), { TEXT("Ice"), TEXT(""), TEXT(""), TEXT("") });
	});

	// Spec: idempotent initialisation. A widget initialised twice with the same pawn gets exactly as many views as a widget initialised once.
	// (A duplicate binding made with AddUniqueDynamic would be invisible here: the unique add is a valid implementation.)
	// Mutation: the pawn is bound twice (AddDynamic twice, no unbind first) -> the second widget receives twice the views -> red.
	It("Criterion widget: initialising twice with the same pawn does not double the views" , [this]()
	{
		ASpellWheelTestPawn* PawnOnce = SpawnPawn({ TEXT("Fire") });
		ASpellWheelTestPawn* PawnTwice = SpawnPawn({ TEXT("Fire") });
		if (PawnOnce == nullptr || PawnTwice == nullptr) { return; }
		USpellWheelTestWidget* Once = MakeWidget();
		USpellWheelTestWidget* Twice = MakeWidget();
		Init(Once, PawnOnce);
		Init(Twice, PawnTwice);
		Init(Twice, PawnTwice);
		const int32 OnceBefore = Once->Views.Num();
		const int32 TwiceBefore = Twice->Views.Num();

		TestTrue(TEXT("harness: opened"), PawnOnce->Wheel->Open());
		PawnOnce->Wheel->AddCursorInput(10.0f, 0.0f);
		TestTrue(TEXT("harness: opened"), PawnTwice->Wheel->Open());
		PawnTwice->Wheel->AddCursorInput(10.0f, 0.0f);
		const int32 OnceDelta = Once->Views.Num() - OnceBefore;
		TestTrue(TEXT("harness: the once-initialised widget received views"), OnceDelta > 0);
		TestEqual(TEXT("the twice-initialised widget received the same number of views"), Twice->Views.Num() - TwiceBefore, OnceDelta);
	});

	// Spec: a null pawn gives a closed wheel and the widget stays detached.
	// Mutation (critical): the null pawn leaves the previous (open) view on screen -> the first line red; it leaves the old pawn bound -> the
	//           second line red.
	It("Criterion widget: a null pawn shows a closed wheel and detaches" , [this]()
	{
		ASpellWheelTestPawn* Pawn = SpawnPawn({ TEXT("Fire") });
		if (Pawn == nullptr) { return; }
		USpellWheelTestWidget* Widget = MakeWidget();
		Init(Widget, Pawn);
		TestTrue(TEXT("harness: opened"), Pawn->Wheel->Open());
		TestTrue(TEXT("harness: the view is open"), Widget->GetLastView().bOpen);

		Init(Widget, nullptr);
		TestFalse(TEXT("the view is closed after a null pawn"), Widget->GetLastView().bOpen);
		const int32 ViewsBefore = Widget->Views.Num();
		Pawn->Wheel->AddCursorInput(10.0f, 0.0f);
		TestEqual(TEXT("the old pawn is no longer followed"), Widget->Views.Num(), ViewsBefore);
	});

	// Spec: NativeDestruct unbinds, NativeConstruct rebinds (RemoveFromParent then AddToViewport).
	// Mutation: NativeDestruct keeps the bindings (the first line red); NativeConstruct does not rebind (the last line red).
	It("Criterion widget: leaving the screen unbinds and coming back rebinds" , [this]()
	{
		ASpellWheelTestPawn* Pawn = SpawnPawn({ TEXT("Fire") });
		if (Pawn == nullptr) { return; }
		USpellWheelTestWidget* Widget = MakeWidget();
		Init(Widget, Pawn);
		TestTrue(TEXT("harness: opened"), Pawn->Wheel->Open());

		Widget->CallNativeDestruct();
		const int32 ViewsBefore = Widget->Views.Num();
		Pawn->Wheel->AddCursorInput(10.0f, 0.0f);
		TestEqual(TEXT("detached after NativeDestruct"), Widget->Views.Num(), ViewsBefore);

		Widget->CallNativeConstruct();
		Pawn->Wheel->AddCursorInput(10.0f, 0.0f);
		TestTrue(TEXT("followed again after NativeConstruct"), Widget->Views.Num() > ViewsBefore);
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
