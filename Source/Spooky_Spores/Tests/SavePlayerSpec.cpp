// Automation Spec for block 1 of docs/specs/save-5b2.md (removed at merge): the player (ASpooky_SporesCharacter) as a save participant, its play time,
// and the three restore setters of the health / stamina / mana components. Criteria C1, C2 and C3.
// Written from the spec and the public headers only: no .cpp of Source/ was read.
//
// World: SaveSpec::FFixture (real USaveSubsystem on a temporary folder, GameInstance attached after the world is created). The pawn is
// ATestSavePlayer (a concrete subclass carrying the four components; the real class is abstract) possessed by an AAIController, which is enough to
// give it a control rotation without wiring the input system. The movement component tick is switched off: no floor in the test world, the pose
// stays what the test set. The pawn registers itself at BeginPlay (spawned after the attachment).
// Every test lists its mutation: the change of behaviour that must turn it red.
//
// Not covered here: the real Character Blueprint (components added in BP_FirstPersonCharacter), the hand-over of a reload (the real pawn comes from
// the PlayerStart), "world time frozen while paused" (to confirm in PIE, decision 3 of the spec), a second pawn refused by the core.
// A NaN or infinite Location cannot exist in a JSON file (the writer refuses it, SaveSectionSpec covers the reader): only the finite
// out-of-bounds values are forged here.

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/SaveSpecHelpers.h"
#include "Tests/SaveSpecTestActors.h"
#include "Tests/EnemyTestActors.h"
#include "AIController.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Save/SaveSubsystem.h"
#include "UObject/StrongObjectPtr.h"

namespace SavePlayerSpecPrivate
{
	const FString SlotA(TEXT("Manual1"));
	const FString SlotB(TEXT("Manual2"));

	// Everything the Player section restores, as the test sets it and reads it back.
	struct FPlayerState
	{
		FVector Location;
		FRotator Rotation;
		float Health;
		float Stamina;
		float Mana;
	};

	// The state of the file (S) and a different one the live pawn is put in before the load (K).
	const FPlayerState SavedState{ FVector(1234.5, -678.25, 5000.75), FRotator(20.0, 130.0, 3.0), 0.4f, 0.3f, 0.65f };
	const FPlayerState OtherState{ FVector(111.5, 222.5, 3333.5), FRotator(5.0, 50.0, 0.0), 0.2f, 0.5f, 0.7f };

	struct FForgedVariant
	{
		const TCHAR* Name;
		TFunction<void(const TSharedPtr<FJsonObject>& Data)> Apply;
	};
}

BEGIN_DEFINE_SPEC(FSavePlayerSpec, "SpookySpores.Save.Player",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

	SaveSpec::FFixture Fx;
	TStrongObjectPtr<USaveHealthListener> Listener;

	bool Open();
	// The core may log a refusal at Warning level: not what these tests assert.
	void IgnoreLogs();
	ATestSavePlayer* SpawnPlayer(const TCHAR* Name, const FVector& Where);
	// A controller that possesses the pawn (null on failure).
	AAIController* Possess(APawn* Pawn);
	void ApplyState(ATestSavePlayer* Pawn, AController* Controller, const SavePlayerSpecPrivate::FPlayerState& State) const;
	void ExpectState(const FString& What, ATestSavePlayer* Pawn, AController* Controller, const SavePlayerSpecPrivate::FPlayerState& State);

END_DEFINE_SPEC(FSavePlayerSpec)

bool FSavePlayerSpec::Open()
{
	Listener.Reset();
	return Fx.StartWorld(*this);
}

void FSavePlayerSpec::IgnoreLogs()
{
	AddExpectedMessage(TEXT(".*"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
}

ATestSavePlayer* FSavePlayerSpec::SpawnPlayer(const TCHAR* Name, const FVector& Where)
{
	FActorSpawnParameters Params;
	Params.Name = FName(Name);
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ATestSavePlayer* Pawn = Fx.World->SpawnActor<ATestSavePlayer>(ATestSavePlayer::StaticClass(), FTransform(Where), Params);
	if (Pawn != nullptr && Pawn->GetCharacterMovement() != nullptr)
	{
		// No floor in the test world: freeze the physical movement so that the pose stays what the test set.
		Pawn->GetCharacterMovement()->SetComponentTickEnabled(false);
	}
	return Pawn;
}

AAIController* FSavePlayerSpec::Possess(APawn* Pawn)
{
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AAIController* Controller = Fx.World->SpawnActor<AAIController>(AAIController::StaticClass(), FTransform::Identity, Params);
	if (Controller != nullptr)
	{
		Controller->Possess(Pawn);
	}
	return (Controller != nullptr && Pawn->GetController() == Controller) ? Controller : nullptr;
}

void FSavePlayerSpec::ApplyState(ATestSavePlayer* Pawn, AController* Controller, const SavePlayerSpecPrivate::FPlayerState& State) const
{
	Pawn->SetActorLocation(State.Location, false, nullptr, ETeleportType::TeleportPhysics);
	Controller->SetControlRotation(State.Rotation);
	Pawn->TestHealth->SetHealthPercent(State.Health);
	Pawn->TestStamina->RestoreStaminaRatio(State.Stamina);
	Pawn->TestMana->SetManaRatio(State.Mana);
}

void FSavePlayerSpec::ExpectState(const FString& What, ATestSavePlayer* Pawn, AController* Controller, const SavePlayerSpecPrivate::FPlayerState& State)
{
	TestTrue(FString::Printf(TEXT("%s: location (got %s)"), *What, *Pawn->GetActorLocation().ToString()), Pawn->GetActorLocation().Equals(State.Location, 0.01));
	TestTrue(FString::Printf(TEXT("%s: control rotation (got %s)"), *What, *Controller->GetControlRotation().ToString()),
		(Controller->GetControlRotation() - State.Rotation).GetNormalized().IsNearlyZero(0.01));
	SaveSpec::ExpectNear(*this, What + TEXT(": health ratio"), Pawn->TestHealth->GetHealthPercent(), State.Health, 1.0e-4);
	SaveSpec::ExpectNear(*this, What + TEXT(": stamina ratio"), Pawn->TestStamina->GetStaminaRatio(), State.Stamina, 1.0e-4);
	SaveSpec::ExpectNear(*this, What + TEXT(": mana ratio"), Pawn->TestMana->GetManaRatio(), State.Mana, 1.0e-4);
}

void FSavePlayerSpec::Define()
{
	using namespace SavePlayerSpecPrivate;

	BeforeEach([this]()
	{
		Listener.Reset();
		Fx.Begin();
	});

	AfterEach([this]()
	{
		Listener.Reset();
		Fx.End(*this);
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// C1
	// ------------------------------------------------------------------------------------------------------------------------------

	// Every field has its own distinct value (nothing is a default, nothing is shared between the three ratios) and the live pawn is put somewhere
	// else, moving, before the load.
	// Mutation: the location is not restored or restored at the feet instead of the capsule centre -> the location line turns red; the rotation is
	//           written or read as (Yaw, Pitch, Roll) -> the rotation line turns red; one ratio is not restored, or two are swapped -> its line
	//           turns red; StopMovementImmediately is missing -> the velocity line turns red; a teleport that is not physical changes nothing here
	//           (no body) and is covered by the pose being exact.
	It("C1 the saved pose and the three ratios come back and the pawn is stopped", [this]()
	{
		if (!Open()) { return; }
		ATestSavePlayer* Pawn = SpawnPlayer(TEXT("SavePawn"), FVector(0.0, 0.0, 5000.0));
		AAIController* Controller = Pawn != nullptr ? Possess(Pawn) : nullptr;
		if (!TestTrue(TEXT("harness: a pawn possessed by a controller"), Pawn != nullptr && Controller != nullptr)) { return; }
		if (!TestTrue(TEXT("harness: the pawn carries its three components"), Pawn->TestHealth && Pawn->TestStamina && Pawn->TestMana)) { return; }

		ApplyState(Pawn, Controller, SavedState);
		TestTrue(TEXT("SaveGame returns true"), Fx.Env.Save->SaveGame(SlotA));
		const TSharedPtr<FJsonObject> Data = SaveTest::SectionData(Fx.Env.ReadJson(SlotA), TEXT("Player"));
		if (!TestTrue(TEXT("the pawn registered itself at BeginPlay: a Player section is in the file"), Data.IsValid())) { return; }
		const TCHAR* Fields[] = { TEXT("Location"), TEXT("ControlRotation"), TEXT("Health"), TEXT("Stamina"), TEXT("Mana"), TEXT("PlayTime") };
		for (const TCHAR* Field : Fields)
		{
			TestTrue(FString::Printf(TEXT("the Player section has %s"), Field), Data->HasField(Field));
		}

		ApplyState(Pawn, Controller, OtherState);
		Pawn->GetCharacterMovement()->Velocity = FVector(500.0, 0.0, -200.0);
		if (!TestFalse(TEXT("harness: the pawn is moving before the load"), Pawn->GetVelocity().IsNearlyZero())) { return; }

		FSaveLoadReport Report;
		TestTrue(TEXT("LoadGame"), Fx.Env.Save->LoadGameWithReport(SlotA, Report));
		TestEqual(TEXT("the Player section is not refused"), Report.Refused, 0);
		TestTrue(TEXT("the Player section is applied"), Report.Applied >= 1);
		ExpectState(TEXT("after the load"), Pawn, Controller, SavedState);
		TestTrue(TEXT("the pawn is stopped"), Pawn->GetVelocity().IsNearlyZero());
	});

	// Mutation: PrepareForSave does not call UGrabComponent::Release -> the component still holds after SaveGame, red; the held object is not
	//           written (it is skipped while held) -> its Grabbable section is missing, red.
	It("C1 a held object is released before the write and is written as an ordinary grabbable", [this]()
	{
		if (!Open()) { return; }
		ATestSavePlayer* Pawn = SpawnPlayer(TEXT("SavePawn"), FVector(0.0, 0.0, 5000.0));
		AAIController* Controller = Pawn != nullptr ? Possess(Pawn) : nullptr;
		FActorSpawnParameters Params;
		Params.Name = FName(TEXT("HeldObject"));
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		ATestSaveGrabbable* Held = Fx.World->SpawnActor<ATestSaveGrabbable>(ATestSaveGrabbable::StaticClass(), FTransform(FVector(300.0, 0.0, 5000.0)), Params);
		if (!TestTrue(TEXT("harness: pawn controller and object spawned"), Pawn != nullptr && Controller != nullptr && Held != nullptr)) { return; }
		if (!TestTrue(TEXT("harness: the object has a simulating body"), Held->HasSimulatingRootForTest())) { return; }

		Pawn->TestGrab->Grab(Held->GetBodyForTest());
		if (!TestTrue(TEXT("harness: the grab component holds the object (the spec does not say what Grab needs: if this line fails the harness is wrong)"),
			Pawn->TestGrab->IsHolding())) { return; }

		TestTrue(TEXT("SaveGame returns true"), Fx.Env.Save->SaveGame(SlotA));
		TestFalse(TEXT("the object was released by PrepareForSave"), Pawn->TestGrab->IsHolding());
		const TSharedPtr<FJsonObject> Root = Fx.Env.ReadJson(SlotA);
		const TSharedPtr<FJsonObject> HeldData = SaveTest::SectionData(Root, Held->GetSaveKey().ToString());
		TestTrue(TEXT("the released object is written as an ordinary Grabbable section"), HeldData.IsValid() && HeldData->HasField(TEXT("Location")));
		TestTrue(TEXT("its key is in the Grabbable family"), Held->GetSaveKey().ToString().StartsWith(TEXT("Grabbable.")));
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// C2
	// ------------------------------------------------------------------------------------------------------------------------------

	// One valid file, then one variant per invalid value. The live pawn sits in another state (K): a refused section must leave ALL of it, so the
	// "Mana invalid with a valid Health in the same section" variant proves the all-or-nothing rule. The control (the pristine file) first proves
	// that the refusals come from the edit and not from the harness.
	// Mutation: a ratio bound is missing or off by one -> that variant is applied (Refused 0, state changed), red; the values are applied as they are
	//           read and validated afterwards -> the Mana variant leaves Health changed, red; an out-of-bounds value is clamped -> the state changes, red;
	//           a missing mandatory field (Location / PlayTime / ControlRotation) is treated as zero -> the pawn moves to the origin, red.
	It("C2 an invalid Player section is refused as a whole and the pawn is unchanged", [this]()
	{
		if (!Open()) { return; }
		IgnoreLogs();
		ATestSavePlayer* Pawn = SpawnPlayer(TEXT("SavePawn"), FVector(0.0, 0.0, 5000.0));
		AAIController* Controller = Pawn != nullptr ? Possess(Pawn) : nullptr;
		if (!TestTrue(TEXT("harness: pawn and controller"), Pawn != nullptr && Controller != nullptr)) { return; }

		ApplyState(Pawn, Controller, SavedState);
		TestTrue(TEXT("SaveGame returns true"), Fx.Env.Save->SaveGame(SlotA));
		const TSharedPtr<FJsonObject> Pristine = Fx.Env.ReadJson(SlotA);

		ApplyState(Pawn, Controller, OtherState);
		FSaveLoadReport Control;
		TestTrue(TEXT("control: LoadGame of the unforged file"), Fx.LoadForged(*this, SlotA, Pristine, [](const TSharedPtr<FJsonObject>&) {}, Control));
		TestEqual(TEXT("control: the unforged file is accepted"), Control.Refused, 0);
		ExpectState(TEXT("control"), Pawn, Controller, SavedState);

		bool bShapeKnown = true;
		TArray<FForgedVariant> Variants;
		Variants.Add({ TEXT("Health above 1"), [](const TSharedPtr<FJsonObject>& Data) { Data->SetNumberField(TEXT("Health"), 1.5); } });
		Variants.Add({ TEXT("Health below 0"), [](const TSharedPtr<FJsonObject>& Data) { Data->SetNumberField(TEXT("Health"), -0.1); } });
		Variants.Add({ TEXT("Stamina above 1"), [](const TSharedPtr<FJsonObject>& Data) { Data->SetNumberField(TEXT("Stamina"), 2.0); } });
		Variants.Add({ TEXT("Mana below 0 with a valid Health"), [](const TSharedPtr<FJsonObject>& Data) { Data->SetNumberField(TEXT("Mana"), -1.0); } });
		Variants.Add({ TEXT("Mana above 1 with a valid Health"), [](const TSharedPtr<FJsonObject>& Data) { Data->SetNumberField(TEXT("Mana"), 1.5); } });
		Variants.Add({ TEXT("Location beyond the world"), [&bShapeKnown](const TSharedPtr<FJsonObject>& Data)
			{ bShapeKnown &= SaveSpec::SetVectorComponent(Data, TEXT("Location"), 1, 1.0e30); } });
		Variants.Add({ TEXT("Location just beyond HALF_WORLD_MAX"), [&bShapeKnown](const TSharedPtr<FJsonObject>& Data)
			{ bShapeKnown &= SaveSpec::SetVectorComponent(Data, TEXT("Location"), 2, -1.1 * HALF_WORLD_MAX); } });
		Variants.Add({ TEXT("Location missing"), [](const TSharedPtr<FJsonObject>& Data) { Data->RemoveField(TEXT("Location")); } });
		Variants.Add({ TEXT("ControlRotation beyond 3600"), [&bShapeKnown](const TSharedPtr<FJsonObject>& Data)
			{ bShapeKnown &= SaveSpec::SetVectorComponent(Data, TEXT("ControlRotation"), 1, 3601.0); } });
		Variants.Add({ TEXT("ControlRotation missing"), [](const TSharedPtr<FJsonObject>& Data) { Data->RemoveField(TEXT("ControlRotation")); } });
		Variants.Add({ TEXT("PlayTime negative"), [](const TSharedPtr<FJsonObject>& Data) { Data->SetNumberField(TEXT("PlayTime"), -1.0); } });
		Variants.Add({ TEXT("PlayTime above 1e9"), [](const TSharedPtr<FJsonObject>& Data) { Data->SetNumberField(TEXT("PlayTime"), 1000000001.0); } });
		Variants.Add({ TEXT("PlayTime missing"), [](const TSharedPtr<FJsonObject>& Data) { Data->RemoveField(TEXT("PlayTime")); } });

		for (const FForgedVariant& Variant : Variants)
		{
			ApplyState(Pawn, Controller, OtherState);
			FSaveLoadReport Report;
			const bool bLoaded = Fx.LoadForged(*this, SlotA, Pristine, [&Variant](const TSharedPtr<FJsonObject>& Root)
			{
				const TSharedPtr<FJsonObject> Data = SaveTest::SectionData(Root, TEXT("Player"));
				if (Data.IsValid()) { Variant.Apply(Data); }
			}, Report);
			if (!TestTrue(FString::Printf(TEXT("harness: %s: file written and load called"), Variant.Name), bLoaded)) { continue; }
			TestEqual(FString::Printf(TEXT("%s: the section is refused"), Variant.Name), Report.Refused, 1);
			TestEqual(FString::Printf(TEXT("%s: nothing applied"), Variant.Name), Report.Applied, 0);
			ExpectState(FString::Printf(TEXT("%s: the pawn is unchanged"), Variant.Name), Pawn, Controller, OtherState);
		}
		TestTrue(TEXT("harness: the Location and ControlRotation of the section are a list or an X / Y / Z object"), bShapeKnown);
	});

	// The boundaries are valid: ratios 0 and 1, PlayTime 0 and 1e9. A restored Health of 0 is a plain value (decision 1 of the spec): no death
	// is announced and the component is not dead.
	// Mutation: a bound is exclusive (< instead of <=) -> the section is refused, red; the restore of 0 health goes through the damage path or
	//           broadcasts OnDeath -> the death count is not 0, red; it sets bIsDead -> IsDead is true, red.
	It("C2 the boundary values are accepted and a restored health of 0 is not a death", [this]()
	{
		if (!Open()) { return; }
		ATestSavePlayer* Pawn = SpawnPlayer(TEXT("SavePawn"), FVector(0.0, 0.0, 5000.0));
		AAIController* Controller = Pawn != nullptr ? Possess(Pawn) : nullptr;
		if (!TestTrue(TEXT("harness: pawn and controller"), Pawn != nullptr && Controller != nullptr)) { return; }
		TestTrue(TEXT("SaveGame returns true"), Fx.Env.Save->SaveGame(SlotA));
		const TSharedPtr<FJsonObject> Pristine = Fx.Env.ReadJson(SlotA);
		Listener.Reset(NewObject<USaveHealthListener>());
		Pawn->TestHealth->OnDeath.AddDynamic(Listener.Get(), &USaveHealthListener::HandleDeath);
		ApplyState(Pawn, Controller, OtherState);

		FSaveLoadReport Report;
		const bool bLoaded = Fx.LoadForged(*this, SlotA, Pristine, [](const TSharedPtr<FJsonObject>& Root)
		{
			const TSharedPtr<FJsonObject> Data = SaveTest::SectionData(Root, TEXT("Player"));
			if (!Data.IsValid()) { return; }
			Data->SetNumberField(TEXT("Health"), 0.0);
			Data->SetNumberField(TEXT("Stamina"), 1.0);
			Data->SetNumberField(TEXT("Mana"), 0.0);
			Data->SetNumberField(TEXT("PlayTime"), 1.0e9);
		}, Report);
		if (!TestTrue(TEXT("harness: load called"), bLoaded)) { return; }
		TestEqual(TEXT("the boundary values are not refused"), Report.Refused, 0);
		TestTrue(TEXT("and are applied"), Report.Applied >= 1);
		SaveSpec::ExpectNear(*this, TEXT("health ratio 0"), Pawn->TestHealth->GetHealthPercent(), 0.0, 1.0e-4);
		SaveSpec::ExpectNear(*this, TEXT("stamina ratio 1"), Pawn->TestStamina->GetStaminaRatio(), 1.0, 1.0e-4);
		SaveSpec::ExpectNear(*this, TEXT("mana ratio 0"), Pawn->TestMana->GetManaRatio(), 0.0, 1.0e-4);
		TestEqual(TEXT("no OnDeath was broadcast by the restore"), Listener->DeathCount, 0);
		TestFalse(TEXT("the health component is not dead"), Pawn->TestHealth->IsDead());
	});

	// A pawn with none of the three components writes no ratio and reads a file that has some without error (they are ignored).
	// Mutation: the writer dereferences a missing component (crash) or writes 0 for it -> the HasField lines turn red; the reader refuses the
	//           section because a ratio has no component to go to -> Refused is 1 and the location is not restored, red.
	It("C2 a pawn without health stamina and mana components writes no ratio and reads a file that has some", [this]()
	{
		if (!Open()) { return; }
		FActorSpawnParameters Params;
		Params.Name = FName(TEXT("BarePawn"));
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		ATestSaveBarePlayer* Pawn = Fx.World->SpawnActor<ATestSaveBarePlayer>(ATestSaveBarePlayer::StaticClass(), FTransform(FVector(10.0, 20.0, 5000.0)), Params);
		if (!TestNotNull(TEXT("harness: bare pawn spawned"), Pawn)) { return; }
		if (!TestTrue(TEXT("harness: the bare pawn really has none of the three components"),
			Pawn->FindComponentByClass<UHealthComponent>() == nullptr && Pawn->FindComponentByClass<UStaminaComponent>() == nullptr
			&& Pawn->FindComponentByClass<UManaComponent>() == nullptr)) { return; }
		Pawn->GetCharacterMovement()->SetComponentTickEnabled(false);
		Pawn->SetActorLocation(FVector(777.0, -888.0, 4321.0), false, nullptr, ETeleportType::TeleportPhysics);

		TestTrue(TEXT("SaveGame returns true"), Fx.Env.Save->SaveGame(SlotA));
		const TSharedPtr<FJsonObject> Pristine = Fx.Env.ReadJson(SlotA);
		const TSharedPtr<FJsonObject> Data = SaveTest::SectionData(Pristine, TEXT("Player"));
		if (!TestTrue(TEXT("the bare pawn still writes a Player section"), Data.IsValid())) { return; }
		TestFalse(TEXT("no Health is written"), Data->HasField(TEXT("Health")));
		TestFalse(TEXT("no Stamina is written"), Data->HasField(TEXT("Stamina")));
		TestFalse(TEXT("no Mana is written"), Data->HasField(TEXT("Mana")));
		TestTrue(TEXT("Location is written"), Data->HasField(TEXT("Location")));
		TestTrue(TEXT("PlayTime is written"), Data->HasField(TEXT("PlayTime")));

		Pawn->SetActorLocation(FVector(-5.0, -6.0, 100.0), false, nullptr, ETeleportType::TeleportPhysics);
		FSaveLoadReport Report;
		const bool bLoaded = Fx.LoadForged(*this, SlotA, Pristine, [](const TSharedPtr<FJsonObject>& Root)
		{
			const TSharedPtr<FJsonObject> Section = SaveTest::SectionData(Root, TEXT("Player"));
			if (!Section.IsValid()) { return; }
			Section->SetNumberField(TEXT("Health"), 0.5);
			Section->SetNumberField(TEXT("Stamina"), 0.5);
			Section->SetNumberField(TEXT("Mana"), 0.5);
		}, Report);
		if (!TestTrue(TEXT("harness: load called"), bLoaded)) { return; }
		TestEqual(TEXT("the ratios of the file are ignored, the section is not refused"), Report.Refused, 0);
		TestTrue(TEXT("the section is applied"), Report.Applied >= 1);
		TestTrue(TEXT("the location is restored (no controller: the control rotation is simply ignored)"),
			Pawn->GetActorLocation().Equals(FVector(777.0, -888.0, 4321.0), 0.01));
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// C3
	// ------------------------------------------------------------------------------------------------------------------------------

	// The world time is NOT zero when the file is read (2 s) and 5 s pass afterwards: the total must be saved + 5, neither 5 (the loaded time
	// forgotten) nor saved + 7 (the world time at the restore not subtracted). 3720.2 s is 1:02:00.2: the format has hours, a padded minute and a
	// padded second, and the fraction is far from .5 so that truncation and rounding give the same text.
	// Mutation: PlayTimeAtRestore is not set -> 7 s instead of 3725.2, red; WorldTimeAtRestore is not set (stays 0) -> 3727.2, red;
	//           the metadata is written in seconds, or without the hour, or with an unpadded minute -> the header line turns red.
	It("C3 after reading a play time the next write is that time plus the elapsed time and the header says so as H:MM:SS", [this]()
	{
		if (!Open()) { return; }
		ATestSavePlayer* Pawn = SpawnPlayer(TEXT("SavePawn"), FVector(0.0, 0.0, 5000.0));
		AAIController* Controller = Pawn != nullptr ? Possess(Pawn) : nullptr;
		if (!TestTrue(TEXT("harness: pawn and controller"), Pawn != nullptr && Controller != nullptr)) { return; }
		Fx.Tick(2.0);
		TestTrue(TEXT("SaveGame returns true"), Fx.Env.Save->SaveGame(SlotA));
		const TSharedPtr<FJsonObject> Pristine = Fx.Env.ReadJson(SlotA);

		FSaveLoadReport Report;
		const bool bLoaded = Fx.LoadForged(*this, SlotA, Pristine, [](const TSharedPtr<FJsonObject>& Root)
		{
			const TSharedPtr<FJsonObject> Data = SaveTest::SectionData(Root, TEXT("Player"));
			if (Data.IsValid()) { Data->SetNumberField(TEXT("PlayTime"), 3720.2); }
		}, Report);
		if (!TestTrue(TEXT("harness: load called"), bLoaded)) { return; }
		TestEqual(TEXT("the forged play time is accepted"), Report.Refused, 0);

		Fx.Tick(5.0);
		TestTrue(TEXT("SaveGame returns true after the elapsed time"), Fx.Env.Save->SaveGame(SlotB));
		const TSharedPtr<FJsonObject> Data = SaveTest::SectionData(Fx.Env.ReadJson(SlotB), TEXT("Player"));
		if (!TestTrue(TEXT("the second file has a Player section"), Data.IsValid())) { return; }
		SaveSpec::ExpectNear(*this, TEXT("PlayTime written = saved + elapsed (5 s)"), SaveSpec::Num(Data, TEXT("PlayTime")), 3725.2, 0.1);

		FSaveSlotHeader Header;
		if (!TestTrue(TEXT("ReadSlotHeader of the second file"), Fx.Env.Save->ReadSlotHeader(SlotB, Header))) { return; }
		const FString* Text = Header.Metadata.Find(FName(TEXT("PlayTime")));
		TestEqual(TEXT("the PlayTime metadata is H:MM:SS"), Text != nullptr ? *Text : FString(TEXT("<absent>")), FString(TEXT("1:02:05")));
	});

	// A new game (nothing read): the written time is the world time (PlayTimeAtRestore and WorldTimeAtRestore are 0 by default).
	// Mutation: the written time is not derived from the world time (a constant, or the real clock) -> red.
	It("C3 without any read the written play time is the world time", [this]()
	{
		if (!Open()) { return; }
		ATestSavePlayer* Pawn = SpawnPlayer(TEXT("SavePawn"), FVector(0.0, 0.0, 5000.0));
		if (!TestNotNull(TEXT("harness: pawn"), Pawn)) { return; }
		Fx.Tick(3.0);
		const double WorldTime = Fx.World->GetTimeSeconds();
		TestTrue(TEXT("harness: some world time has passed"), WorldTime > 2.5);
		TestTrue(TEXT("SaveGame returns true"), Fx.Env.Save->SaveGame(SlotA));
		const TSharedPtr<FJsonObject> Data = SaveTest::SectionData(Fx.Env.ReadJson(SlotA), TEXT("Player"));
		if (!TestTrue(TEXT("a Player section exists"), Data.IsValid())) { return; }
		SaveSpec::ExpectNear(*this, TEXT("PlayTime = world time"), SaveSpec::Num(Data, TEXT("PlayTime")), WorldTime, 0.05);
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// The three restore setters (API of the spec): clamp, no side effect.
	// ------------------------------------------------------------------------------------------------------------------------------

	// Mutation: no clamp -> 1.7 or -0.3 is kept, red; OnHealthChanged not emitted, or twice -> the count line turns red; the restore calls the
	//           damage path or broadcasts OnDeath at 0 -> the death count is not 0, red; it sets bIsDead -> IsDead is true, red.
	It("API SetHealthPercent clamps announces the change once and never kills", [this]()
	{
		if (!Fx.StartWorld(*this)) { return; }
		ATestDestructible* Target = Fx.World->SpawnActor<ATestDestructible>(ATestDestructible::StaticClass(), FTransform::Identity);
		UHealthComponent* Health = Target != nullptr ? Target->GetHealthComponent_Implementation() : nullptr;
		if (!TestNotNull(TEXT("harness: destructible with a health component"), Health)) { return; }
		Listener.Reset(NewObject<USaveHealthListener>());
		Health->OnHealthChanged.AddDynamic(Listener.Get(), &USaveHealthListener::HandleHealthChanged);
		Health->OnDeath.AddDynamic(Listener.Get(), &USaveHealthListener::HandleDeath);

		Health->SetHealthPercent(0.35f);
		SaveSpec::ExpectNear(*this, TEXT("ratio 0.35"), Health->GetHealthPercent(), 0.35, 1.0e-4);
		TestEqual(TEXT("one OnHealthChanged"), Listener->ChangedCount, 1);
		TestTrue(TEXT("with a positive maximum"), Listener->LastMaxHealth > 0.0f);
		SaveSpec::ExpectNear(*this, TEXT("the announced values are consistent with the ratio"), Listener->LastNewHealth / Listener->LastMaxHealth, 0.35, 1.0e-4);

		Health->SetHealthPercent(1.7f);
		SaveSpec::ExpectNear(*this, TEXT("1.7 is clamped to 1"), Health->GetHealthPercent(), 1.0, 1.0e-4);
		Health->SetHealthPercent(-0.3f);
		SaveSpec::ExpectNear(*this, TEXT("-0.3 is clamped to 0"), Health->GetHealthPercent(), 0.0, 1.0e-4);
		TestEqual(TEXT("no OnDeath at 0"), Listener->DeathCount, 0);
		TestFalse(TEXT("not dead at 0"), Health->IsDead());
	});

	// Mutation: the sprint is not stopped -> IsSprinting stays true, red; the regeneration waits for RegenDelay (4 s, not saved) -> the ratio
	//           is still 0.5 after 1 s, red; no clamp -> 1.5 or -1 is kept, red.
	It("API RestoreStaminaRatio clamps stops the sprint and recharges at once", [this]()
	{
		if (!Fx.StartWorld(*this)) { return; }
		ATestSavePlayer* Pawn = SpawnPlayer(TEXT("SavePawn"), FVector(0.0, 0.0, 5000.0));
		if (!TestTrue(TEXT("harness: pawn with a stamina component"), Pawn != nullptr && Pawn->TestStamina != nullptr)) { return; }
		UStaminaComponent* Stamina = Pawn->TestStamina;
		Stamina->TryStartSprint();
		if (!TestTrue(TEXT("harness: the sprint started"), Stamina->IsSprinting())) { return; }

		Stamina->RestoreStaminaRatio(0.5f);
		TestFalse(TEXT("the sprint is stopped"), Stamina->IsSprinting());
		SaveSpec::ExpectNear(*this, TEXT("ratio 0.5"), Stamina->GetStaminaRatio(), 0.5, 1.0e-4);
		Fx.Tick(1.0);
		TestTrue(FString::Printf(TEXT("the stamina recharges without waiting for the regen delay (ratio %f after 1 s)"), Stamina->GetStaminaRatio()),
			Stamina->GetStaminaRatio() > 0.6f && Stamina->GetStaminaRatio() <= 1.0f);

		Stamina->RestoreStaminaRatio(1.5f);
		SaveSpec::ExpectNear(*this, TEXT("1.5 is clamped to 1"), Stamina->GetStaminaRatio(), 1.0, 1.0e-4);
		Stamina->RestoreStaminaRatio(-1.0f);
		SaveSpec::ExpectNear(*this, TEXT("-1 is clamped to 0"), Stamina->GetStaminaRatio(), 0.0, 1.0e-4);
	});

	// Mutation: no clamp -> red; the setter ignores its argument -> the 0.4 line turns red.
	It("API SetManaRatio sets and clamps", [this]()
	{
		if (!Fx.StartWorld(*this)) { return; }
		ATestSavePlayer* Pawn = SpawnPlayer(TEXT("SavePawn"), FVector(0.0, 0.0, 5000.0));
		if (!TestTrue(TEXT("harness: pawn with a mana component"), Pawn != nullptr && Pawn->TestMana != nullptr)) { return; }
		Pawn->TestMana->SetManaRatio(0.4f);
		SaveSpec::ExpectNear(*this, TEXT("ratio 0.4"), Pawn->TestMana->GetManaRatio(), 0.4, 1.0e-4);
		Pawn->TestMana->SetManaRatio(1.5f);
		SaveSpec::ExpectNear(*this, TEXT("1.5 is clamped to 1"), Pawn->TestMana->GetManaRatio(), 1.0, 1.0e-4);
		Pawn->TestMana->SetManaRatio(-1.0f);
		SaveSpec::ExpectNear(*this, TEXT("-1 is clamped to 0"), Pawn->TestMana->GetManaRatio(), 0.0, 1.0e-4);
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
