// Automation Spec for block 5 of docs/specs/save-5b2.md (removed at merge): the harvested resource nodes (UHarvestedNodesSubsystem, the nodes
// AHarvestableResource) and the physics grabbable objects (APhysicsGrabbable). Criteria C10 and C11.
// Written from the spec and the public headers only: no .cpp of Source/ was read.
//
// World: SaveSpec::FFixture (real USaveSubsystem on a temporary folder, GameInstance attached after the world is created). The nodes subsystem cannot
// register itself in Initialize in this harness: the tests register it by hand. A level reload is two successive worlds in one test (the GameInstance
// outlives them); the nodes are spawned with the same names in both (the spec says the actor name is the identity, stable because it is stored in
// the level file).
// A node is harvested through its real harvest path: the private UFUNCTION HandleHealthDepleted (reflection), then OnInteract if it is still alive
// (the spec does not say which of the two harvests a node without health component). The drops are real AResourceDrop actors.
// The grabbables are ATestSaveGrabbable (APhysicsGrabbable with an engine sphere that simulates physics); their physics needs the physics scene of
// the test world and a control object proves it runs (harness line).
// Every test lists its mutation: the change of behaviour that must turn it red.
//
// Not covered here: the real trees and rocks of Lvl_Principal, a node with health that was only damaged (out of scope: it comes back at full health),
// the Blueprint children of APhysicsGrabbable (the class path is compared as written), a non finite Location (not representable in JSON),
// HarvestedNodes registering in Initialize and leaving in Deinitialize (PIE test of Timeo), the exact wording of the orphan log (not in the spec).

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/SaveSpecHelpers.h"
#include "Tests/SaveSpecTestActors.h"
#include "Tests/FieldPlotTestHelpers.h"
#include "Interaction/Interactable.h"
#include "Interaction/PhysicsGrabbable.h"
#include "Resources/HarvestableResource.h"
#include "Resources/HarvestedNodesSubsystem.h"
#include "Resources/ResourceDrop.h"
#include "Save/SaveSubsystem.h"
#include "EngineUtils.h"

namespace SaveWorldObjectsSpecPrivate
{
	const FString SlotA(TEXT("Manual1"));
	const FString SlotB(TEXT("Manual2"));

	struct FForgedVariant
	{
		const TCHAR* Name;
		TFunction<void(const TSharedPtr<FJsonObject>& Data)> Apply;
	};
}

BEGIN_DEFINE_SPEC(FSaveWorldObjectsSpec, "SpookySpores.Save.WorldObjects",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

	SaveSpec::FFixture Fx;

	bool Open();
	void IgnoreLogs();
	// The world's nodes registry, registered as a save participant by hand.
	UHarvestedNodesSubsystem* UseNodes();
	AHarvestableResource* SpawnNode(const TCHAR* Name, const FVector& Where);
	// The real harvest path. True if the node is gone afterwards.
	bool Harvest(AHarvestableResource* Node);
	int32 CountDropsNow() const;
	void DestroyAllDrops();
	int32 CountNodes() const;
	// Ids of the Removed list of a file, sorted.
	TArray<FString> RemovedIds(const FString& Slot) const;
	ATestSaveGrabbable* SpawnGrabbable(const TCHAR* Name, const FVector& Where, const FRotator& Rotation);

END_DEFINE_SPEC(FSaveWorldObjectsSpec)

bool FSaveWorldObjectsSpec::Open()
{
	return Fx.StartWorld(*this);
}

void FSaveWorldObjectsSpec::IgnoreLogs()
{
	AddExpectedMessage(TEXT(".*"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
}

UHarvestedNodesSubsystem* FSaveWorldObjectsSpec::UseNodes()
{
	UHarvestedNodesSubsystem* Nodes = Fx.World != nullptr ? Fx.World->GetSubsystem<UHarvestedNodesSubsystem>() : nullptr;
	if (!TestNotNull(TEXT("harness: the world has a UHarvestedNodesSubsystem"), Nodes)) { return nullptr; }
	TestTrue(TEXT("harness: the nodes registry registers as a save participant"), Fx.RegisterByHand(Nodes));
	return Nodes;
}

AHarvestableResource* FSaveWorldObjectsSpec::SpawnNode(const TCHAR* Name, const FVector& Where)
{
	FActorSpawnParameters Params;
	Params.Name = FName(Name);
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AHarvestableResource* Node = Fx.World->SpawnActor<AHarvestableResource>(AHarvestableResource::StaticClass(), FTransform(Where), Params);
	if (Node == nullptr || !SaveSpec::SetDropEntries(Node, { FieldPlotTest::MakeEntry(AResourceDrop::StaticClass(), EResourceType::Wood, 2, 3) }))
	{
		AddError(TEXT("Harness problem: the node could not be built."));
		return nullptr;
	}
	return Node;
}

bool FSaveWorldObjectsSpec::Harvest(AHarvestableResource* Node)
{
	if (UFunction* Function = Node->FindFunction(TEXT("HandleHealthDepleted")))
	{
		Node->ProcessEvent(Function, nullptr);
	}
	if (IsValid(Node))
	{
		AActor* Visitor = FieldPlotTest::SpawnPlainActor(Fx.World, TEXT("Visitor"));
		if (Visitor == nullptr)
		{
			Visitor = Node;
		}
		IInteractable::Execute_OnInteract(Node, Visitor);
	}
	return !IsValid(Node);
}

int32 FSaveWorldObjectsSpec::CountDropsNow() const
{
	return FieldPlotTest::CountDrops(Fx.World);
}

void FSaveWorldObjectsSpec::DestroyAllDrops()
{
	TArray<AResourceDrop*> Drops;
	for (TActorIterator<AResourceDrop> Iter(Fx.World); Iter; ++Iter)
	{
		Drops.Add(*Iter);
	}
	for (AResourceDrop* Drop : Drops)
	{
		Drop->Destroy();
	}
}

int32 FSaveWorldObjectsSpec::CountNodes() const
{
	int32 Count = 0;
	for (TActorIterator<AHarvestableResource> Iter(Fx.World); Iter; ++Iter)
	{
		Count += IsValid(*Iter) ? 1 : 0;
	}
	return Count;
}

TArray<FString> FSaveWorldObjectsSpec::RemovedIds(const FString& Slot) const
{
	TArray<FString> Ids;
	const TSharedPtr<FJsonObject> Data = SaveTest::SectionData(Fx.Env.ReadJson(Slot), TEXT("HarvestedNodes"));
	for (const TSharedPtr<FJsonObject>& Entry : SaveSpec::DataList(Data, TEXT("Removed")))
	{
		Ids.Add(SaveSpec::Str(Entry, TEXT("Id")));
	}
	Ids.Sort();
	return Ids;
}

ATestSaveGrabbable* FSaveWorldObjectsSpec::SpawnGrabbable(const TCHAR* Name, const FVector& Where, const FRotator& Rotation)
{
	FActorSpawnParameters Params;
	Params.Name = FName(Name);
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	return Fx.World->SpawnActor<ATestSaveGrabbable>(ATestSaveGrabbable::StaticClass(), FTransform(Rotation, Where), Params);
}

void FSaveWorldObjectsSpec::Define()
{
	using namespace SaveWorldObjectsSpecPrivate;

	BeforeEach([this]()
	{
		Fx.Begin();
	});

	AfterEach([this]()
	{
		Fx.End(*this);
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// C10: harvested nodes
	// ------------------------------------------------------------------------------------------------------------------------------

	// World 1: NodeA is harvested (its drops are generated: control), the drops are removed (so that the file has no dynamic actor), the file is saved.
	// World 2 (a reload): NodeA and NodeB are alive. The load destroys NodeA WITHOUT a drop (the drop count stays 0), NodeB stays. A harvest of NodeB
	// after the load adds to the set: the next file lists both.
	// Mutation: the load goes through HarvestAndDestroy -> drops appear, the drop line turns red; NodeA is not destroyed -> its line turns red;
	//           every live node is destroyed -> NodeB's line turns red; the Id is not written, or written as a number or a class name -> the
	//           Removed list lines turn red; NotifyHarvested is not called before Destroy (the node is only forgotten at EndPlay) -> the count is 0
	//           in world 1, red; a harvest after the load replaces the set instead of adding -> the last list misses NodeA, red.
	It("C10 a harvested node is destroyed without a drop in a new world and another node stays", [this]()
	{
		if (!Open()) { return; }
		UHarvestedNodesSubsystem* Nodes = UseNodes();
		AHarvestableResource* A = Nodes != nullptr ? SpawnNode(TEXT("NodeA"), FVector(0.0, 0.0, 100.0)) : nullptr;
		AHarvestableResource* B = Nodes != nullptr ? SpawnNode(TEXT("NodeB"), FVector(500.0, 0.0, 100.0)) : nullptr;
		if (!TestTrue(TEXT("harness: registry and two nodes"), A != nullptr && B != nullptr)) { return; }
		TestEqual(TEXT("nothing harvested yet"), Nodes->GetRemovedCount(), 0);

		if (!TestTrue(TEXT("harness: NodeA is harvested and gone"), Harvest(A))) { return; }
		TestTrue(TEXT("control: the harvest generated drops"), CountDropsNow() > 0);
		DestroyAllDrops();
		TestEqual(TEXT("one node is recorded as harvested"), Nodes->GetRemovedCount(), 1);
		TestTrue(TEXT("NodeB is untouched"), IsValid(B));
		TestTrue(TEXT("SaveGame returns true"), Fx.Env.Save->SaveGame(SlotA));
		TestEqual(TEXT("the file lists NodeA and only NodeA (the Id is the actor name)"), FString::Join(RemovedIds(SlotA), TEXT("|")), FString(TEXT("NodeA")));

		Fx.EndWorld();
		if (!Open()) { return; }
		UHarvestedNodesSubsystem* Nodes2 = UseNodes();
		AHarvestableResource* A2 = Nodes2 != nullptr ? SpawnNode(TEXT("NodeA"), FVector(0.0, 0.0, 100.0)) : nullptr;
		AHarvestableResource* B2 = Nodes2 != nullptr ? SpawnNode(TEXT("NodeB"), FVector(500.0, 0.0, 100.0)) : nullptr;
		if (!TestTrue(TEXT("harness: registry and the two nodes of the new world"), A2 != nullptr && B2 != nullptr)) { return; }
		TestEqual(TEXT("harness: no drop in the new world"), CountDropsNow(), 0);

		FSaveLoadReport Report;
		TestTrue(TEXT("LoadGame"), Fx.Env.Save->LoadGameWithReport(SlotA, Report));
		TestEqual(TEXT("the section is not refused"), Report.Refused, 0);
		TestFalse(TEXT("NodeA is destroyed by the load"), IsValid(A2));
		TestTrue(TEXT("NodeB stays"), IsValid(B2));
		TestEqual(TEXT("the load generated no drop"), CountDropsNow(), 0);
		TestEqual(TEXT("the set holds NodeA"), Nodes2->GetRemovedCount(), 1);

		if (!TestTrue(TEXT("harness: NodeB is harvested after the load"), Harvest(B2))) { return; }
		TestTrue(TEXT("control: a harvest after the load still generates drops"), CountDropsNow() > 0);
		DestroyAllDrops();
		TestEqual(TEXT("the set holds both"), Nodes2->GetRemovedCount(), 2);
		TestTrue(TEXT("SaveGame again"), Fx.Env.Save->SaveGame(SlotB));
		TestEqual(TEXT("the next file lists both nodes"), FString::Join(RemovedIds(SlotB), TEXT("|")), FString(TEXT("NodeA|NodeB")));
	});

	// The set is REPLACED by the file, and what is no longer there does not come back: world 1 harvests NodeA and saves {NodeA}. In world 2 NodeB is
	// harvested BEFORE the load: after the load the set is {NodeA} only (NodeB is not in the file), NodeB is not resurrected, NodeC stays.
	// Mutation: the file is merged into the current set -> the next file lists NodeB too, red; a node is recreated by the load -> the node count
	//           line turns red.
	It("C10 the set of removed nodes is replaced by the one of the file and a dead node is not resurrected", [this]()
	{
		if (!Open()) { return; }
		UHarvestedNodesSubsystem* Nodes = UseNodes();
		AHarvestableResource* A = Nodes != nullptr ? SpawnNode(TEXT("NodeA"), FVector(0.0, 0.0, 100.0)) : nullptr;
		if (!TestNotNull(TEXT("harness: registry and NodeA"), A)) { return; }
		if (!TestTrue(TEXT("harness: NodeA harvested"), Harvest(A))) { return; }
		DestroyAllDrops();
		TestTrue(TEXT("SaveGame returns true"), Fx.Env.Save->SaveGame(SlotA));

		Fx.EndWorld();
		if (!Open()) { return; }
		UHarvestedNodesSubsystem* Nodes2 = UseNodes();
		AHarvestableResource* A2 = Nodes2 != nullptr ? SpawnNode(TEXT("NodeA"), FVector(0.0, 0.0, 100.0)) : nullptr;
		AHarvestableResource* B2 = Nodes2 != nullptr ? SpawnNode(TEXT("NodeB"), FVector(500.0, 0.0, 100.0)) : nullptr;
		AHarvestableResource* C2 = Nodes2 != nullptr ? SpawnNode(TEXT("NodeC"), FVector(1000.0, 0.0, 100.0)) : nullptr;
		if (!TestTrue(TEXT("harness: three nodes"), A2 != nullptr && B2 != nullptr && C2 != nullptr)) { return; }
		if (!TestTrue(TEXT("harness: NodeB harvested before the load"), Harvest(B2))) { return; }
		DestroyAllDrops();
		TestEqual(TEXT("harness: the set holds NodeB"), Nodes2->GetRemovedCount(), 1);

		FSaveLoadReport Report;
		TestTrue(TEXT("LoadGame"), Fx.Env.Save->LoadGameWithReport(SlotA, Report));
		TestFalse(TEXT("NodeA is destroyed"), IsValid(A2));
		TestTrue(TEXT("NodeC stays"), IsValid(C2));
		TestEqual(TEXT("only NodeC is alive: the harvested NodeB did not come back"), CountNodes(), 1);
		TestEqual(TEXT("the set is the one of the file"), Nodes2->GetRemovedCount(), 1);
		TestTrue(TEXT("SaveGame again"), Fx.Env.Save->SaveGame(SlotB));
		TestEqual(TEXT("the next file lists NodeA only"), FString::Join(RemovedIds(SlotB), TEXT("|")), FString(TEXT("NodeA")));
	});

	// A node that ends play for another reason than a harvest (destroyed by hand, a world teardown) is not a harvested node: the harvest is announced
	// explicitly, before Destroy.
	// Mutation: EndPlay records the node as removed -> the count is 1, red; the section is not written when the set is empty -> the section line
	//           turns red.
	It("C10 a node destroyed without a harvest is not recorded as harvested", [this]()
	{
		if (!Open()) { return; }
		UHarvestedNodesSubsystem* Nodes = UseNodes();
		AHarvestableResource* A = Nodes != nullptr ? SpawnNode(TEXT("NodeA"), FVector(0.0, 0.0, 100.0)) : nullptr;
		AHarvestableResource* B = Nodes != nullptr ? SpawnNode(TEXT("NodeB"), FVector(500.0, 0.0, 100.0)) : nullptr;
		if (!TestTrue(TEXT("harness: registry and two nodes"), A != nullptr && B != nullptr)) { return; }
		B->Destroy();
		TestEqual(TEXT("a plain Destroy is not a harvest"), Nodes->GetRemovedCount(), 0);
		TestTrue(TEXT("SaveGame returns true"), Fx.Env.Save->SaveGame(SlotA));
		TestTrue(TEXT("the HarvestedNodes section is written even when nothing was harvested"),
			SaveTest::SectionObject(Fx.Env.ReadJson(SlotA), TEXT("HarvestedNodes")).IsValid());
		TestEqual(TEXT("and it lists nothing"), RemovedIds(SlotA).Num(), 0);
	});

	// An Id without a live node (the node does not exist in the level any more) is logged and NOT carried over to the next file. The valid Id of the
	// same list is still applied.
	// Mutation: the orphan is kept in the set -> the count is 2 and the next file lists it, red; the orphan aborts the section -> NodeA is not
	//           destroyed, red; the orphan is silently ignored (no log) -> the log line turns red.
	It("C10 an orphan id is logged and does not reach the next save", [this]()
	{
		if (!Open()) { return; }
		IgnoreLogs();
		UHarvestedNodesSubsystem* Nodes = UseNodes();
		AHarvestableResource* A = Nodes != nullptr ? SpawnNode(TEXT("NodeA"), FVector(0.0, 0.0, 100.0)) : nullptr;
		AHarvestableResource* B = Nodes != nullptr ? SpawnNode(TEXT("NodeB"), FVector(500.0, 0.0, 100.0)) : nullptr;
		if (!TestTrue(TEXT("harness: registry and two nodes"), A != nullptr && B != nullptr)) { return; }
		TestTrue(TEXT("SaveGame returns true"), Fx.Env.Save->SaveGame(SlotA));
		const TSharedPtr<FJsonObject> Pristine = Fx.Env.ReadJson(SlotA);

		SaveTest::FSaveLogCapture Capture;
		FSaveLoadReport Report;
		const bool bLoaded = Fx.LoadForged(*this, SlotA, Pristine, [](const TSharedPtr<FJsonObject>& Root)
		{
			const TSharedPtr<FJsonObject> Data = SaveTest::SectionData(Root, TEXT("HarvestedNodes"));
			if (!Data.IsValid()) { return; }
			TArray<TSharedPtr<FJsonValue>> List;
			const TCHAR* Ids[] = { TEXT("NodeA"), TEXT("GhostNode") };
			for (const TCHAR* Id : Ids)
			{
				const TSharedPtr<FJsonObject> Entry = MakeShared<FJsonObject>();
				Entry->SetStringField(TEXT("Id"), Id);
				List.Add(MakeShared<FJsonValueObject>(Entry));
			}
			Data->SetArrayField(TEXT("Removed"), List);
		}, Report);
		if (!TestTrue(TEXT("harness: load called"), bLoaded)) { return; }
		TestEqual(TEXT("the section is not refused because of an orphan"), Report.Refused, 0);
		TestFalse(TEXT("the valid Id is applied: NodeA is destroyed"), IsValid(A));
		TestTrue(TEXT("NodeB stays"), IsValid(B));
		TestEqual(TEXT("the orphan is not kept in the set"), Nodes->GetRemovedCount(), 1);

		GLog->FlushThreadedLogs();
		bool bLogged = false;
		for (const SaveTest::FSaveLogCapture::FLine& Line : Capture.Lines)
		{
			bLogged = bLogged || Line.Text.Contains(TEXT("GhostNode")) || Line.Text.Contains(TEXT("orphan"));
		}
		TestTrue(TEXT("the orphan is logged (a line names it or says orphan)"), bLogged);

		TestTrue(TEXT("SaveGame again"), Fx.Env.Save->SaveGame(SlotB));
		TestEqual(TEXT("the next file lists NodeA only"), FString::Join(RemovedIds(SlotB), TEXT("|")), FString(TEXT("NodeA")));
	});

	// Frontier of trust: nothing is destroyed by a refused section (all or nothing). The 4097th entry is past the list bound (MaxCount 4096).
	// Mutation: the list bound is missing or larger -> the 4097 variant is applied, red; an entry without an Id is skipped instead of refusing the
	//           section -> NodeA is destroyed, red; the Id length is not checked -> red; the entries are applied while being read -> NodeA is
	//           destroyed before the bad entry is reached, red.
	It("C10 an invalid list of removed nodes is refused as a whole and destroys nothing", [this]()
	{
		if (!Open()) { return; }
		IgnoreLogs();
		UHarvestedNodesSubsystem* Nodes = UseNodes();
		AHarvestableResource* A = Nodes != nullptr ? SpawnNode(TEXT("NodeA"), FVector(0.0, 0.0, 100.0)) : nullptr;
		if (!TestNotNull(TEXT("harness: registry and NodeA"), A)) { return; }
		TestTrue(TEXT("SaveGame returns true"), Fx.Env.Save->SaveGame(SlotA));
		const TSharedPtr<FJsonObject> Pristine = Fx.Env.ReadJson(SlotA);

		const auto MakeEntry = [](const FString& Id, bool bWithId)
		{
			const TSharedPtr<FJsonObject> Entry = MakeShared<FJsonObject>();
			if (bWithId) { Entry->SetStringField(TEXT("Id"), Id); }
			return MakeShared<FJsonValueObject>(Entry);
		};
		TArray<FForgedVariant> Variants;
		Variants.Add({ TEXT("4097 entries"), [&MakeEntry](const TSharedPtr<FJsonObject>& Data)
		{
			TArray<TSharedPtr<FJsonValue>> List;
			List.Add(MakeEntry(TEXT("NodeA"), true));
			for (int32 Index = 1; Index < 4097; ++Index) { List.Add(MakeEntry(FString::Printf(TEXT("Orphan%d"), Index), true)); }
			Data->SetArrayField(TEXT("Removed"), List);
		} });
		Variants.Add({ TEXT("an entry without an Id"), [&MakeEntry](const TSharedPtr<FJsonObject>& Data)
		{
			Data->SetArrayField(TEXT("Removed"), { MakeEntry(TEXT("NodeA"), true), MakeEntry(FString(), false) });
		} });
		Variants.Add({ TEXT("an Id of 257 characters"), [&MakeEntry](const TSharedPtr<FJsonObject>& Data)
		{
			Data->SetArrayField(TEXT("Removed"), { MakeEntry(TEXT("NodeA"), true), MakeEntry(FString::ChrN(257, TEXT('x')), true) });
		} });

		for (const FForgedVariant& Variant : Variants)
		{
			FSaveLoadReport Report;
			const bool bLoaded = Fx.LoadForged(*this, SlotA, Pristine, [&Variant](const TSharedPtr<FJsonObject>& Root)
			{
				const TSharedPtr<FJsonObject> Data = SaveTest::SectionData(Root, TEXT("HarvestedNodes"));
				if (Data.IsValid()) { Variant.Apply(Data); }
			}, Report);
			if (!TestTrue(FString::Printf(TEXT("harness: %s: file written and load called"), Variant.Name), bLoaded)) { continue; }
			TestEqual(FString::Printf(TEXT("%s: the section is refused"), Variant.Name), Report.Refused, 1);
			TestTrue(FString::Printf(TEXT("%s: NodeA is still alive"), Variant.Name), IsValid(A));
			TestEqual(FString::Printf(TEXT("%s: the set is unchanged"), Variant.Name), Nodes->GetRemovedCount(), 0);
		}
	});

	// ------------------------------------------------------------------------------------------------------------------------------
	// C11: physics grabbables
	// ------------------------------------------------------------------------------------------------------------------------------

	// GrabA and GrabB fall for 0.3 s (so both are in the air and moving) and are saved. GrabA is then moved far away, turned and given a velocity;
	// GrabB is NOT moved. After the load both are exactly at their saved pose with no velocity, and both fall again afterwards (they are awake).
	// A third object (control) proves that the physics of the test world runs. The rotation uses all three angles.
	// Mutation: the rotation is written or read in the wrong component order -> the rotation line turns red; the location is not restored -> red;
	//           the velocities are not zeroed -> the velocity lines turn red; the pose of an unmoved object is recomputed or offset -> GrabB's
	//           lines turn red; the object is restored asleep (no WakeRigidBody) -> it does not fall, the last lines turn red (when the engine
	//           does not wake a teleported body by itself).
	It("C11 a moved and turned grabbable is restored at its saved pose without velocity and an unmoved one does not move", [this]()
	{
		if (!Open()) { return; }
		ATestSaveGrabbable* A = SpawnGrabbable(TEXT("GrabA"), FVector(0.0, 0.0, 50000.0), FRotator(15.0, 40.0, -25.0));
		ATestSaveGrabbable* B = SpawnGrabbable(TEXT("GrabB"), FVector(2000.0, 0.0, 50000.0), FRotator(-30.0, 100.0, 10.0));
		ATestSaveGrabbable* Control = SpawnGrabbable(TEXT("GrabControl"), FVector(4000.0, 0.0, 50000.0), FRotator::ZeroRotator);
		if (!TestTrue(TEXT("harness: three grabbables"), A != nullptr && B != nullptr && Control != nullptr)) { return; }
		if (!TestTrue(TEXT("harness: the three have a simulating root (mesh and physics body)"),
			A->HasSimulatingRootForTest() && B->HasSimulatingRootForTest() && Control->HasSimulatingRootForTest())) { return; }
		TestTrue(TEXT("the key is in the Grabbable family"), A->GetSaveKey().ToString().StartsWith(TEXT("Grabbable.")));

		Fx.Tick(0.3);
		if (!TestTrue(TEXT("harness: the control object fell (the physics of the test world runs)"), Control->GetActorLocation().Z < 50000.0 - 5.0)) { return; }
		const FVector SavedA = A->GetActorLocation();
		const FQuat SavedRotationA = A->GetActorQuat();
		const FVector SavedB = B->GetActorLocation();
		const FQuat SavedRotationB = B->GetActorQuat();
		if (!TestTrue(TEXT("harness: the saved objects are moving"), A->GetBodyForTest()->GetPhysicsLinearVelocity().Z < -50.0)) { return; }

		TestTrue(TEXT("SaveGame returns true"), Fx.Env.Save->SaveGame(SlotA));
		const TSharedPtr<FJsonObject> Data = SaveTest::SectionData(Fx.Env.ReadJson(SlotA), A->GetSaveKey().ToString());
		if (!TestTrue(TEXT("the grabbable registered itself at BeginPlay"), Data.IsValid())) { return; }
		TestEqual(TEXT("the class is written"), SaveSpec::Str(Data, TEXT("Class")), A->GetClass()->GetPathName());
		TestTrue(TEXT("Location and Rotation are written"), Data->HasField(TEXT("Location")) && Data->HasField(TEXT("Rotation")));

		A->SetActorLocationAndRotation(FVector(-9000.0, 800.0, 40000.0), FRotator::ZeroRotator, false, nullptr, ETeleportType::TeleportPhysics);
		A->GetBodyForTest()->SetPhysicsLinearVelocity(FVector(800.0, 0.0, 0.0));
		A->GetBodyForTest()->SetPhysicsAngularVelocityInDegrees(FVector(0.0, 0.0, 90.0));

		FSaveLoadReport Report;
		TestTrue(TEXT("LoadGame"), Fx.Env.Save->LoadGameWithReport(SlotA, Report));
		TestEqual(TEXT("no section is refused"), Report.Refused, 0);
		TestTrue(FString::Printf(TEXT("the moved object is back at its saved location (got %s, expected %s)"), *A->GetActorLocation().ToString(), *SavedA.ToString()),
			A->GetActorLocation().Equals(SavedA, 0.01));
		TestTrue(TEXT("and at its saved rotation"), FMath::RadiansToDegrees(A->GetActorQuat().AngularDistance(SavedRotationA)) < 0.05);
		TestTrue(TEXT("the moved object has no linear velocity"), A->GetBodyForTest()->GetPhysicsLinearVelocity().IsNearlyZero(1.0));
		TestTrue(TEXT("nor angular velocity"), A->GetBodyForTest()->GetPhysicsAngularVelocityInDegrees().IsNearlyZero(1.0));
		TestTrue(TEXT("the unmoved object is at its saved location"), B->GetActorLocation().Equals(SavedB, 0.01));
		TestTrue(TEXT("and at its saved rotation"), FMath::RadiansToDegrees(B->GetActorQuat().AngularDistance(SavedRotationB)) < 0.05);
		TestTrue(TEXT("the unmoved object, which was falling, has no velocity either"), B->GetBodyForTest()->GetPhysicsLinearVelocity().IsNearlyZero(1.0));

		Fx.Tick(0.5);
		TestTrue(FString::Printf(TEXT("the restored object falls again (Z %f from %f)"), A->GetActorLocation().Z, SavedA.Z), A->GetActorLocation().Z < SavedA.Z - 10.0);
		TestTrue(FString::Printf(TEXT("and so does the unmoved one (Z %f from %f)"), B->GetActorLocation().Z, SavedB.Z), B->GetActorLocation().Z < SavedB.Z - 10.0);
	});

	// One valid file, one variant per invalid value. The live object was moved and has a velocity: a refusal must leave BOTH untouched (the velocity
	// is zeroed only by an accepted read). The pristine file, loaded last, is accepted (so the refusals come from the edit).
	// Mutation: the class is not compared -> the other-class variant is applied, red; a bound is missing -> the huge location is applied, red;
	//           the pose is applied before the rotation is validated -> the location changes although refused, red; the velocity is zeroed before the
	//           validation -> the velocity line turns red; a missing field is read as zero -> the object jumps to the origin, red.
	It("C11 an invalid grabbable section is refused and the object keeps its pose and its velocity", [this]()
	{
		if (!Open()) { return; }
		IgnoreLogs();
		ATestSaveGrabbable* A = SpawnGrabbable(TEXT("GrabA"), FVector(100.0, 200.0, 50000.0), FRotator(10.0, 20.0, 30.0));
		if (!TestTrue(TEXT("harness: a grabbable with a simulating root"), A != nullptr && A->HasSimulatingRootForTest())) { return; }
		TestTrue(TEXT("SaveGame returns true"), Fx.Env.Save->SaveGame(SlotA));
		const TSharedPtr<FJsonObject> Pristine = Fx.Env.ReadJson(SlotA);
		const FString Key = A->GetSaveKey().ToString();

		const FVector MovedTo(-9000.0, 800.0, 40000.0);
		const FVector Velocity(800.0, 0.0, 0.0);
		const auto MoveAway = [A, &MovedTo, &Velocity]()
		{
			A->SetActorLocationAndRotation(MovedTo, FRotator::ZeroRotator, false, nullptr, ETeleportType::TeleportPhysics);
			A->GetBodyForTest()->SetPhysicsLinearVelocity(Velocity);
		};

		bool bShapeKnown = true;
		TArray<FForgedVariant> Variants;
		Variants.Add({ TEXT("another class"), [](const TSharedPtr<FJsonObject>& Data)
			{ Data->SetStringField(TEXT("Class"), TEXT("/Script/Spooky_Spores.PhysicsGrabbable")); } });
		Variants.Add({ TEXT("Location beyond the world"), [&bShapeKnown](const TSharedPtr<FJsonObject>& Data)
			{ bShapeKnown &= SaveSpec::SetVectorComponent(Data, TEXT("Location"), 0, 1.0e30); } });
		Variants.Add({ TEXT("Location just beyond HALF_WORLD_MAX"), [&bShapeKnown](const TSharedPtr<FJsonObject>& Data)
			{ bShapeKnown &= SaveSpec::SetVectorComponent(Data, TEXT("Location"), 2, 1.1 * HALF_WORLD_MAX); } });
		Variants.Add({ TEXT("Location missing"), [](const TSharedPtr<FJsonObject>& Data) { Data->RemoveField(TEXT("Location")); } });
		Variants.Add({ TEXT("Rotation beyond 3600"), [&bShapeKnown](const TSharedPtr<FJsonObject>& Data)
			{ bShapeKnown &= SaveSpec::SetVectorComponent(Data, TEXT("Rotation"), 1, 3601.0); } });
		Variants.Add({ TEXT("Rotation missing"), [](const TSharedPtr<FJsonObject>& Data) { Data->RemoveField(TEXT("Rotation")); } });

		for (const FForgedVariant& Variant : Variants)
		{
			MoveAway();
			FSaveLoadReport Report;
			const bool bLoaded = Fx.LoadForged(*this, SlotA, Pristine, [&Variant, &Key](const TSharedPtr<FJsonObject>& Root)
			{
				const TSharedPtr<FJsonObject> Data = SaveTest::SectionData(Root, Key);
				if (Data.IsValid()) { Variant.Apply(Data); }
			}, Report);
			if (!TestTrue(FString::Printf(TEXT("harness: %s: file written and load called"), Variant.Name), bLoaded)) { continue; }
			TestEqual(FString::Printf(TEXT("%s: the section is refused"), Variant.Name), Report.Refused, 1);
			TestTrue(FString::Printf(TEXT("%s: the object did not move (got %s)"), Variant.Name, *A->GetActorLocation().ToString()), A->GetActorLocation().Equals(MovedTo, 0.01));
			TestTrue(FString::Printf(TEXT("%s: its velocity is untouched"), Variant.Name), A->GetBodyForTest()->GetPhysicsLinearVelocity().Equals(Velocity, 1.0));
		}
		TestTrue(TEXT("harness: the Location and Rotation of the section are a list or an X / Y / Z object"), bShapeKnown);

		MoveAway();
		FSaveLoadReport Control;
		TestTrue(TEXT("control: LoadGame of the unforged file"), Fx.LoadForged(*this, SlotA, Pristine, [](const TSharedPtr<FJsonObject>&) {}, Control));
		TestEqual(TEXT("control: the unforged file is accepted"), Control.Refused, 0);
		TestTrue(TEXT("control: the object is back at its saved location"), A->GetActorLocation().Equals(FVector(100.0, 200.0, 50000.0), 0.01));
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
