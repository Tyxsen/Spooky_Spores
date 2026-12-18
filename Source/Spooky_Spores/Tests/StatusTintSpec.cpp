// Automation Specs for the tint of the status effects (item 12: docs/specs/item-12-spell-light.md, removed at merge):
// UStatusEffectComponent::GetActiveTintColor, the priority between tinting effects and the overlay put on the mesh of the owner.
// Written from the spec only ("Comportement" Teinte / Ou / Priorite, "Criteres d'acceptation", "API exposee", "Cas limites").
//
// Worlds: bare FTestWorldWrapper Game world. The colour Specs use ATestStatusVictim (no mesh, no TintMaterial: the colour is a property of
// the active effects, independent of the rendering). The overlay Specs add a UStaticMeshComponent (no asset needed) to the victim, or use a
// real AEnemySoldier (ACharacter::GetMesh); TintMaterial is the engine default surface material: the overlay put on the mesh must be
// a UMaterialInstanceDynamic whose "TintColor" vector parameter carries the colour (the contract of the spec: one MID per component).
// Time advances by steps of 0.05 s.
//
// What is NOT covered here (rendering): that the tint is visible, covers the whole mesh, an attached weapon, or that M_StatusTint is
// translucent: see the asset Specs of SpellEffectSpec.cpp and the PIE check of the spec.
//
// Assumption not stated by the spec: the spec names the vector parameter "TintColor" (API section, "M_StatusTint") and the MID as the
// overlay; the Specs read the colour back from the MID of the overlay by that name.

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/StatusEffectTestHelpers.h"
#include "Tests/ServantCombatTestHelpers.h"
#include "Components/MeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "StatusEffects/StatusEffectComponent.h"
#include "StatusEffects/StatusEffectDefinition.h"
#include "UObject/StrongObjectPtr.h"
#include "Tests/AutomationCommon.h"

namespace StatusTintSpecPrivate
{
	const FLinearColor Blue(0.2f, 0.5f, 1.0f);
	const FLinearColor Red(1.0f, 0.15f, 0.1f);
	const FLinearColor Yellow(1.0f, 0.85f, 0.2f);

	// The colour carried by the overlay of the mesh. False when the overlay is not a dynamic material instance (or is null).
	inline bool ReadOverlayColor(const UMeshComponent* Mesh, FLinearColor& OutColor)
	{
		UMaterialInstanceDynamic* Instance = (Mesh != nullptr) ? Cast<UMaterialInstanceDynamic>(Mesh->GetOverlayMaterial()) : nullptr;
		if (Instance == nullptr)
		{
			return false;
		}
		OutColor = Instance->K2_GetVectorParameterValue(TEXT("TintColor"));
		return true;
	}
}

BEGIN_DEFINE_SPEC(FStatusTintSpec, "SpookySpores.StatusEffects.Tint",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

	TUniquePtr<FTestWorldWrapper> Wrapper;
	UWorld* World = nullptr;
	bool bWorldReady = false;
	TArray<TStrongObjectPtr<UObject>> Keep;

	bool RequireWorld();
	void TickFor(float Seconds);
	ATestStatusVictim* SpawnVictim();
	// Victim with a mesh component, a TintMaterial, and (optionally) an overlay already on the mesh.
	ATestStatusVictim* SpawnMeshVictim(UMeshComponent*& OutMesh, bool bWithTintMaterial);
	UStatusEffectDefinition* MakeTint(float Duration, const FLinearColor& Color, bool bTints);
	// A material that is not the tint one, to stand for the overlay a mesh may already have.
	UMaterialInterface* MakeForeignOverlay();
	// True when the overlay of the mesh carries Expected in its "TintColor" parameter.
	bool OverlayHasColor(const UMeshComponent* Mesh, const FLinearColor& Expected) const;

END_DEFINE_SPEC(FStatusTintSpec)

bool FStatusTintSpec::RequireWorld()
{
	if (!bWorldReady)
	{
		AddError(TEXT("Test world could not be created or started: harness problem, the assertions of this test did not run."));
	}
	return bWorldReady;
}

void FStatusTintSpec::TickFor(float Seconds)
{
	StatusEffectTest::TickFor(*Wrapper, Seconds);
}

ATestStatusVictim* FStatusTintSpec::SpawnVictim()
{
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ATestStatusVictim* Victim = World->SpawnActor<ATestStatusVictim>(ATestStatusVictim::StaticClass(), FTransform(FVector::ZeroVector), Params);
	TestNotNull(TEXT("harness: victim spawned"), Victim);
	return Victim;
}

ATestStatusVictim* FStatusTintSpec::SpawnMeshVictim(UMeshComponent*& OutMesh, bool bWithTintMaterial)
{
	OutMesh = nullptr;
	ATestStatusVictim* Victim = SpawnVictim();
	if (Victim == nullptr) { return nullptr; }
	UStaticMeshComponent* Mesh = NewObject<UStaticMeshComponent>(Victim, TEXT("TintTestMesh"));
	Mesh->SetupAttachment(Victim->GetRootComponent());
	Mesh->RegisterComponent();
	OutMesh = Mesh;
	if (bWithTintMaterial)
	{
		Victim->Status->TintMaterial = UMaterial::GetDefaultMaterial(MD_Surface);
	}
	return Victim;
}

UStatusEffectDefinition* FStatusTintSpec::MakeTint(float Duration, const FLinearColor& Color, bool bTints)
{
	UStatusEffectDefinition* Definition = StatusEffectTest::MakeDefinition(Keep, Duration, 0.0f, 0.0f, false, false);
	Definition->bTintsOwner = bTints;
	Definition->TintColor = Color;
	return Definition;
}

UMaterialInterface* FStatusTintSpec::MakeForeignOverlay()
{
	UMaterialInstanceDynamic* Foreign = UMaterialInstanceDynamic::Create(UMaterial::GetDefaultMaterial(MD_Surface), GetTransientPackage());
	Keep.Add(TStrongObjectPtr<UObject>(Foreign));
	return Foreign;
}

bool FStatusTintSpec::OverlayHasColor(const UMeshComponent* Mesh, const FLinearColor& Expected) const
{
	FLinearColor Actual;
	return StatusTintSpecPrivate::ReadOverlayColor(Mesh, Actual) && Actual.Equals(Expected, 0.0001f);
}

void FStatusTintSpec::Define()
{
	BeforeEach([this]()
	{
		Keep.Reset();
		Wrapper = MakeUnique<FTestWorldWrapper>();
		bWorldReady = Wrapper->CreateTestWorld(EWorldType::Game) && Wrapper->BeginPlayInTestWorld();
		World = Wrapper->GetTestWorld();
		if (!bWorldReady)
		{
			TArray<FString> Messages;
			Wrapper->AppendErrorMessages(Messages);
			for (const FString& Message : Messages) { AddError(FString::Printf(TEXT("FTestWorldWrapper: %s"), *Message)); }
		}
	});

	AfterEach([this]()
	{
		Wrapper.Reset(); // actors first, then what they were bound to
		World = nullptr;
		bWorldReady = false;
		Keep.Reset();
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// Criterion 7: GetActiveTintColor. Colours differ from the default (white) so that a default value cannot pass for the effect's one.
	// Mutation (critical): bTintsOwner is not read (an untinted effect still gives a colour) -> the "does not tint" line turns red; the
	//           colour returned is the default white instead of the effect's -> the colour line turns red; the colour is not cleared at the
	//           expiry (tint stuck) -> the last line turns red; the function answers true with no effect -> the first line turns red.
	It("Criterion 7: the active tint colour follows the tinting effects only", [this]()
	{
		if (!RequireWorld()) { return; }
		ATestStatusVictim* Victim = SpawnVictim();
		if (Victim == nullptr) { return; }
		FLinearColor Color = FLinearColor::Black;

		TestFalse(TEXT("no effect: no tint"), Victim->Status->GetActiveTintColor(Color));

		UStatusEffectDefinition* Plain = MakeTint(5.0f, StatusTintSpecPrivate::Red, false);
		TestTrue(TEXT("harness: apply an effect with bTintsOwner false"), Victim->Status->ApplyEffect(Plain, nullptr, nullptr));
		TestFalse(TEXT("an effect that does not tint gives no colour even if it carries one"), Victim->Status->GetActiveTintColor(Color));
		Victim->Status->RemoveEffect(Plain);

		UStatusEffectDefinition* Tinting = MakeTint(0.3f, StatusTintSpecPrivate::Blue, true);
		TestTrue(TEXT("harness: apply a tinting effect"), Victim->Status->ApplyEffect(Tinting, nullptr, nullptr));
		TestTrue(TEXT("a tinting effect gives a colour"), Victim->Status->GetActiveTintColor(Color));
		TestTrue(*FString::Printf(TEXT("and it is the colour of the effect (%s)"), *Color.ToString()), Color.Equals(StatusTintSpecPrivate::Blue, 0.0001f));

		TickFor(0.5f);
		TestFalse(TEXT("harness: the effect expired"), Victim->Status->HasEffect(Tinting));
		TestFalse(TEXT("no tint after the expiry"), Victim->Status->GetActiveTintColor(Color));
	});

	// Criterion 8: the last tinting effect applied wins, a refresh does not reorder, retirement gives back the other.
	// Mutation (critical): the first applied wins (blue instead of red) -> the first colour line turns red; the colour depends on the asset
	//           and not on the order (the second victim, applied the other way round) -> the second victim line turns red; a refresh moves the
	//           effect to the end (blue after the refresh of A) -> the "after the refresh" line turns red; an untinted effect applied last
	//           hides the tint -> the "untinted" line turns red; the colour is not recomputed at a retirement -> the "blue again" line;
	//           the last retirement leaves a colour -> the last line turns red.
	It("Criterion 8: with two tinting effects the last applied wins a refresh does not reorder and each retirement gives back the other", [this]()
	{
		if (!RequireWorld()) { return; }
		ATestStatusVictim* Victim = SpawnVictim();
		ATestStatusVictim* Reversed = SpawnVictim();
		if (Victim == nullptr || Reversed == nullptr) { return; }
		UStatusEffectDefinition* FrostLike = MakeTint(5.0f, StatusTintSpecPrivate::Blue, true);
		UStatusEffectDefinition* FireLike = MakeTint(5.0f, StatusTintSpecPrivate::Red, true);
		UStatusEffectDefinition* Untinted = MakeTint(5.0f, StatusTintSpecPrivate::Yellow, false);
		FLinearColor Color = FLinearColor::Black;

		TestTrue(TEXT("harness: first the frost-like effect"), Victim->Status->ApplyEffect(FrostLike, nullptr, nullptr));
		TestTrue(TEXT("harness: then the fire-like effect"), Victim->Status->ApplyEffect(FireLike, nullptr, nullptr));
		TestTrue(TEXT("two tinting effects: a colour"), Victim->Status->GetActiveTintColor(Color));
		TestTrue(*FString::Printf(TEXT("the last applied (red) wins (%s)"), *Color.ToString()), Color.Equals(StatusTintSpecPrivate::Red, 0.0001f));

		TestTrue(TEXT("harness: refresh the frost-like effect"), Victim->Status->ApplyEffect(FrostLike, nullptr, nullptr));
		TestTrue(TEXT("still a colour after the refresh"), Victim->Status->GetActiveTintColor(Color));
		TestTrue(*FString::Printf(TEXT("the refresh did not reorder: still red (%s)"), *Color.ToString()), Color.Equals(StatusTintSpecPrivate::Red, 0.0001f));

		TestTrue(TEXT("harness: an untinted effect applied last"), Victim->Status->ApplyEffect(Untinted, nullptr, nullptr));
		TestTrue(TEXT("the untinted effect does not hide the tint"), Victim->Status->GetActiveTintColor(Color) && Color.Equals(StatusTintSpecPrivate::Red, 0.0001f));

		TestTrue(TEXT("harness: remove the fire-like effect"), Victim->Status->RemoveEffect(FireLike));
		TestTrue(TEXT("the other tint is back"), Victim->Status->GetActiveTintColor(Color));
		TestTrue(*FString::Printf(TEXT("blue again (%s)"), *Color.ToString()), Color.Equals(StatusTintSpecPrivate::Blue, 0.0001f));

		TestTrue(TEXT("harness: remove the frost-like effect"), Victim->Status->RemoveEffect(FrostLike));
		TestFalse(TEXT("both tinting effects removed: no tint (the untinted one remains active)"), Victim->Status->GetActiveTintColor(Color));
		TestTrue(TEXT("harness: the untinted effect is still there"), Victim->Status->HasEffect(Untinted));

		// The other way round: the order of application decides, not the asset.
		TestTrue(TEXT("harness: first the fire-like effect"), Reversed->Status->ApplyEffect(FireLike, nullptr, nullptr));
		TestTrue(TEXT("harness: then the frost-like effect"), Reversed->Status->ApplyEffect(FrostLike, nullptr, nullptr));
		TestTrue(TEXT("a colour"), Reversed->Status->GetActiveTintColor(Color));
		TestTrue(*FString::Printf(TEXT("the last applied (blue) wins on the other victim (%s)"), *Color.ToString()), Color.Equals(StatusTintSpecPrivate::Blue, 0.0001f));
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// Criterion 9, overlay with no original: the tint is a dynamic material instance carrying the colour, the end clears it.
	// Mutation (critical): SetOverlayMaterial is never called, or called with TintMaterial itself (no instance, the colour cannot be
	//           carried) -> the first overlay line turns red; the colour is not pushed to the instance -> the colour line turns red; the
	//           end of the effect (the EXPIRY path, not RemoveEffect) does not run the update -> the overlay stays and the last line turns red.
	It("Criterion 9: a tinting effect puts a dynamic instance with its colour on the mesh overlay and the expiry clears it", [this]()
	{
		if (!RequireWorld()) { return; }
		UMeshComponent* Mesh = nullptr;
		ATestStatusVictim* Victim = SpawnMeshVictim(Mesh, true);
		if (Victim == nullptr || Mesh == nullptr) { return; }
		TestNull(TEXT("harness: the mesh has no overlay at the start"), Mesh->GetOverlayMaterial());

		UStatusEffectDefinition* Tinting = MakeTint(0.3f, StatusTintSpecPrivate::Blue, true);
		TestTrue(TEXT("harness: apply the tinting effect"), Victim->Status->ApplyEffect(Tinting, nullptr, nullptr));
		TestTrue(TEXT("the overlay is a dynamic material instance"), Cast<UMaterialInstanceDynamic>(Mesh->GetOverlayMaterial()) != nullptr);
		TestTrue(TEXT("it carries the colour of the effect"), OverlayHasColor(Mesh, StatusTintSpecPrivate::Blue));

		TickFor(0.5f);
		TestFalse(TEXT("harness: the effect expired"), Victim->Status->HasEffect(Tinting));
		TestNull(TEXT("the overlay is cleared at the expiry (it was empty before the tint)"), Mesh->GetOverlayMaterial());
	});

	// Criterion 9 + 8 on the mesh, the original overlay: memorised before the FIRST tint only, one instance, restored at the last end.
	// Mutation (critical): the original is read again at each update (the second tint memorises the first tint's instance) -> after both
	//           tints end, the overlay is that instance, tint stuck: the last line turns red; the restoration sets null instead of the
	//           memorised overlay -> the same line turns red; a new instance is created for each tint -> the "same instance" line turns red;
	//           the colour is not recomputed when the last applied tint ends -> the "blue again" line turns red.
	It("Criterion 9: with two tints on a mesh that has an overlay the original is restored when the last one ends", [this]()
	{
		if (!RequireWorld()) { return; }
		UMeshComponent* Mesh = nullptr;
		ATestStatusVictim* Victim = SpawnMeshVictim(Mesh, true);
		if (Victim == nullptr || Mesh == nullptr) { return; }
		UMaterialInterface* Foreign = MakeForeignOverlay();
		Mesh->SetOverlayMaterial(Foreign);
		if (!TestTrue(TEXT("harness: the overlay is in place"), Mesh->GetOverlayMaterial() == Foreign)) { return; }
		UStatusEffectDefinition* FrostLike = MakeTint(5.0f, StatusTintSpecPrivate::Blue, true);
		UStatusEffectDefinition* FireLike = MakeTint(5.0f, StatusTintSpecPrivate::Red, true);

		TestTrue(TEXT("harness: apply the frost-like effect"), Victim->Status->ApplyEffect(FrostLike, nullptr, nullptr));
		UMaterialInterface* FirstTint = Mesh->GetOverlayMaterial();
		TestTrue(TEXT("the tint replaces the original overlay"), FirstTint != Foreign && OverlayHasColor(Mesh, StatusTintSpecPrivate::Blue));

		TestTrue(TEXT("harness: apply the fire-like effect"), Victim->Status->ApplyEffect(FireLike, nullptr, nullptr));
		TestTrue(TEXT("the second tint is red"), OverlayHasColor(Mesh, StatusTintSpecPrivate::Red));
		TestTrue(TEXT("it reuses the same instance (one per component)"), Mesh->GetOverlayMaterial() == FirstTint);

		TestTrue(TEXT("harness: remove the fire-like effect"), Victim->Status->RemoveEffect(FireLike));
		TestTrue(TEXT("blue again, the overlay is still a tint"), Mesh->GetOverlayMaterial() == FirstTint && OverlayHasColor(Mesh, StatusTintSpecPrivate::Blue));

		TestTrue(TEXT("harness: remove the frost-like effect"), Victim->Status->RemoveEffect(FrostLike));
		TestTrue(TEXT("the original overlay is restored, not the tint instance and not null"), Mesh->GetOverlayMaterial() == Foreign);
	});

	// Criterion 9, what must NOT touch the overlay: an effect that does not tint, and a component without TintMaterial.
	// Mutation: bTintsOwner is ignored by the overlay update -> the first overlay line turns red; a missing TintMaterial still replaces the
	//           overlay (null instance) or crashes -> the second overlay line turns red or the test crashes; the effect is not applied when
	//           the tint cannot be (the application is aborted) -> the HasEffect lines turn red.
	It("Criterion 9: an untinting effect or a component without TintMaterial leaves the mesh overlay alone and the effect applies", [this]()
	{
		if (!RequireWorld()) { return; }
		UMeshComponent* Mesh = nullptr;
		ATestStatusVictim* Victim = SpawnMeshVictim(Mesh, true);
		if (Victim == nullptr || Mesh == nullptr) { return; }
		UMaterialInterface* Foreign = MakeForeignOverlay();
		Mesh->SetOverlayMaterial(Foreign);

		UStatusEffectDefinition* Plain = MakeTint(5.0f, StatusTintSpecPrivate::Red, false);
		TestTrue(TEXT("harness: apply an untinting effect"), Victim->Status->ApplyEffect(Plain, nullptr, nullptr));
		TestTrue(TEXT("the overlay is untouched by an effect with bTintsOwner false"), Mesh->GetOverlayMaterial() == Foreign);
		Victim->Status->RemoveEffect(Plain);

		// No TintMaterial: the tint is skipped (a Warning at most), the effect is applied all the same.
		Victim->Status->TintMaterial = nullptr;
		UStatusEffectDefinition* Tinting = MakeTint(5.0f, StatusTintSpecPrivate::Blue, true);
		TestTrue(TEXT("a tinting effect is accepted without TintMaterial"), Victim->Status->ApplyEffect(Tinting, nullptr, nullptr));
		TestTrue(TEXT("and it is active"), Victim->Status->HasEffect(Tinting));
		TestTrue(TEXT("the overlay is untouched without TintMaterial"), Mesh->GetOverlayMaterial() == Foreign);
		TestTrue(TEXT("harness: remove it"), Victim->Status->RemoveEffect(Tinting));
		TestTrue(TEXT("the overlay is still the original after the end"), Mesh->GetOverlayMaterial() == Foreign);
	});

	// Criterion 9, no mesh at all: the effect applies and ends, nothing crashes.
	// Mutation: the mesh is dereferenced without a null test at the application or at the end -> crash (a test world has no other
	//           guard); the application is refused when there is no mesh -> the first line turns red.
	It("Criterion 9: a tinting effect on an owner without mesh is applied and ends without error", [this]()
	{
		if (!RequireWorld()) { return; }
		ATestStatusVictim* Victim = SpawnVictim();
		if (Victim == nullptr) { return; }
		Victim->Status->TintMaterial = UMaterial::GetDefaultMaterial(MD_Surface);
		TestNull(TEXT("harness: the victim really has no mesh component"), Victim->FindComponentByClass<UMeshComponent>());

		UStatusEffectDefinition* Tinting = MakeTint(0.3f, StatusTintSpecPrivate::Blue, true);
		FLinearColor Color = FLinearColor::Black;
		TestTrue(TEXT("the effect is applied"), Victim->Status->ApplyEffect(Tinting, nullptr, nullptr));
		TestTrue(TEXT("it is active and gives its colour"), Victim->Status->HasEffect(Tinting) && Victim->Status->GetActiveTintColor(Color));
		TickFor(0.5f);
		TestFalse(TEXT("it ended by itself"), Victim->Status->HasEffect(Tinting));
	});

	// Criterion 9, the real owner of the feature: a Character, whose mesh is ACharacter::GetMesh().
	// Mutation: the mesh is looked up by another rule that misses the Character mesh (or the soldier is not tinted at all) -> the overlay
	//           lines turn red.
	It("Criterion 9: a soldier is tinted on its character mesh and gets its overlay back", [this]()
	{
		if (!RequireWorld()) { return; }
		ATestPassiveEnemySoldier* Soldier = ServantCombatTest::SpawnEnemy(World, TEXT("TintSoldier"), FVector::ZeroVector);
		if (!TestNotNull(TEXT("harness: soldier"), Soldier)) { return; }
		UStatusEffectComponent* Status = Soldier->FindComponentByClass<UStatusEffectComponent>();
		if (!TestTrue(TEXT("harness: status component and character mesh"), Status != nullptr && Soldier->GetMesh() != nullptr)) { return; }
		Status->TintMaterial = UMaterial::GetDefaultMaterial(MD_Surface);

		UStatusEffectDefinition* Tinting = MakeTint(5.0f, StatusTintSpecPrivate::Yellow, true);
		TestTrue(TEXT("harness: apply the tinting effect"), Status->ApplyEffect(Tinting, nullptr, nullptr));
		TestTrue(TEXT("the soldier mesh carries the colour"), OverlayHasColor(Soldier->GetMesh(), StatusTintSpecPrivate::Yellow));
		TestTrue(TEXT("harness: remove it"), Status->RemoveEffect(Tinting));
		TestNull(TEXT("the overlay of the soldier mesh is cleared"), Soldier->GetMesh()->GetOverlayMaterial());
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
