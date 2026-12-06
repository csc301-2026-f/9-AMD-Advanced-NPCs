// Copyright (c) 2026 Advanced Micro Devices, Inc. All Rights Reserved.
#include "Async/Async.h"
#include "Misc/AutomationTest.h"
#include "Points/BoxPoint.h"
#include "Policies/SharedPolicyTypes.h"
#include "SharedPolicyStepperTestTypes.h"
#include "Steppers/SharedPolicyStepper.h"
#include "TestStepper.h"

// Named, not anonymous: unity builds would collide on an anonymous helper.
namespace SharedPolicyStepperTest
{
	enum class EHeadAction : int32
	{
		Combat = 0,
		Support = 1,
	};

	struct FFixture
	{
		const FName Combat = TEXT("Combat");
		const FName Support = TEXT("Support");
		UTestAgent* Guard = NewObject<UTestAgent>();
		UTestAgent* Medic = NewObject<UTestAgent>();
		UMockSharedPolicy* Policy = NewObject<UMockSharedPolicy>();
		USharedPolicyStepper* Stepper = NewObject<USharedPolicyStepper>();

		FFixture()
		{
			Policy->RegisterHead(Combat, static_cast<int32>(EHeadAction::Combat));
			Policy->RegisterHead(Support, static_cast<int32>(EHeadAction::Support));
		}

		TArray<FSharedNPCBinding> MixedBindings() const
		{
			return {FSharedNPCBinding(Guard, Combat), FSharedNPCBinding(Medic, Support)};
		}

		int32 ActionFor(FName Head) const
		{
			return static_cast<int32>(Head == Combat ? EHeadAction::Combat : EHeadAction::Support);
		}
	};

	/** Checks that the stepper still binds exactly Guard, then Medic, to the given heads. */
	void TestBindings(FAutomationTestBase& Test, const TCHAR* Label, const FFixture& Fixture, FName GuardHead,
		FName MedicHead)
	{
		const TArray<FSharedNPCBinding>& Bindings = Fixture.Stepper->NPCBindings;
		if (!Test.TestEqual(FString::Printf(TEXT("%s: two bindings"), Label), Bindings.Num(), 2))
		{
			return;
		}
		Test.TestTrue(FString::Printf(TEXT("%s: Guard is bound first"), Label), Bindings[0].Agent.GetObject() == Fixture.Guard);
		Test.TestEqual(FString::Printf(TEXT("%s: Guard's head"), Label), Bindings[0].Head, GuardHead);
		Test.TestTrue(FString::Printf(TEXT("%s: Medic is bound second"), Label), Bindings[1].Agent.GetObject() == Fixture.Medic);
		Test.TestEqual(FString::Printf(TEXT("%s: Medic's head"), Label), Bindings[1].Head, MedicHead);
	}

	/** Steps once, then checks for one policy call with Guard's row before Medic's, and each NPC's action. */
	void StepAndTestRouting(FAutomationTestBase& Test, const TCHAR* Label, const FFixture& Fixture, FName GuardHead,
		FName MedicHead)
	{
		const int32 CallsBefore = Fixture.Policy->ThinkCalls;
		Fixture.Stepper->Step();
		Test.TestEqual(FString::Printf(TEXT("%s: one BatchedThinkWithHeads call"), Label),
			Fixture.Policy->ThinkCalls - CallsBefore, 1);
		Test.TestEqual(FString::Printf(TEXT("%s: one observation per NPC"), Label), Fixture.Policy->LastObservations.Num(), 2);
		if (Test.TestEqual(FString::Printf(TEXT("%s: one head per NPC"), Label), Fixture.Policy->LastHeads.Num(), 2))
		{
			Test.TestEqual(FString::Printf(TEXT("%s: row 0 uses Guard's head"), Label), Fixture.Policy->LastHeads[0], GuardHead);
			Test.TestEqual(FString::Printf(TEXT("%s: row 1 uses Medic's head"), Label), Fixture.Policy->LastHeads[1], MedicHead);
		}
		Test.TestEqual(FString::Printf(TEXT("%s: Guard received its head's action"), Label),
			Fixture.Guard->GetLastActionReceived(), Fixture.ActionFor(GuardHead));
		Test.TestEqual(FString::Printf(TEXT("%s: Medic received its head's action"), Label),
			Fixture.Medic->GetLastActionReceived(), Fixture.ActionFor(MedicHead));
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSharedPolicyStepperTwoNpcTest, "Schola.Inference.SharedPolicy.Stepper.TwoNpcRouting",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FSharedPolicyStepperTwoNpcTest::RunTest(const FString& Parameters)
{
	SharedPolicyStepperTest::FFixture Fixture;
	TestTrue(TEXT("Init with Guard->Combat and Medic->Support"),
		Fixture.Stepper->Init(Fixture.MixedBindings(), Fixture.Policy));

	Fixture.Stepper->Step();

	TestEqual(TEXT("Guard received the Combat action"), Fixture.Guard->GetLastActionReceived(),
		static_cast<int32>(SharedPolicyStepperTest::EHeadAction::Combat));
	TestEqual(TEXT("Medic received the Support action"), Fixture.Medic->GetLastActionReceived(),
		static_cast<int32>(SharedPolicyStepperTest::EHeadAction::Support));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSharedPolicyStepperCollectsObservationsTest,
	"Schola.Inference.SharedPolicy.Stepper.CollectsObservations",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FSharedPolicyStepperCollectsObservationsTest::RunTest(const FString& Parameters)
{
	SharedPolicyStepperTest::FFixture Fixture;
	TestTrue(TEXT("Init succeeds"), Fixture.Stepper->Init(Fixture.MixedBindings(), Fixture.Policy));

	Fixture.Stepper->Step();

	TestEqual(TEXT("Policy received one observation per NPC"), Fixture.Policy->LastObservations.Num(), 2);
	TestEqual(TEXT("Policy received one head per NPC"), Fixture.Policy->LastHeads.Num(), 2);
	TestEqual(TEXT("First head is Combat"), Fixture.Policy->LastHeads[0], Fixture.Combat);
	TestEqual(TEXT("Second head is Support"), Fixture.Policy->LastHeads[1], Fixture.Support);
	TestTrue(TEXT("First observation is a box point"), Fixture.Policy->LastObservations[0].GetPtr<FBoxPoint>() != nullptr);
	TestTrue(TEXT("Second observation is a box point"), Fixture.Policy->LastObservations[1].GetPtr<FBoxPoint>() != nullptr);
	TestEqual(TEXT("One BatchedThinkWithHeads call"), Fixture.Policy->ThinkCalls, 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSharedPolicyStepperSharedHeadTest, "Schola.Inference.SharedPolicy.Stepper.SharedHead",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FSharedPolicyStepperSharedHeadTest::RunTest(const FString& Parameters)
{
	SharedPolicyStepperTest::FFixture Fixture;
	const TArray<FSharedNPCBinding> Bindings = {
		FSharedNPCBinding(Fixture.Guard, Fixture.Combat), FSharedNPCBinding(Fixture.Medic, Fixture.Combat)};
	TestTrue(TEXT("Two NPCs may share Combat"), Fixture.Stepper->Init(Bindings, Fixture.Policy));

	Fixture.Stepper->Step();

	TestEqual(TEXT("Guard received Combat"), Fixture.Guard->GetLastActionReceived(),
		static_cast<int32>(SharedPolicyStepperTest::EHeadAction::Combat));
	TestEqual(TEXT("Medic received Combat"), Fixture.Medic->GetLastActionReceived(),
		static_cast<int32>(SharedPolicyStepperTest::EHeadAction::Combat));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSharedPolicyStepperInvalidHeadTest, "Schola.Inference.SharedPolicy.Stepper.InvalidHead",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FSharedPolicyStepperInvalidHeadTest::RunTest(const FString& Parameters)
{
	AddExpectedError(TEXT("uses unregistered head"), EAutomationExpectedErrorFlags::Contains, 1);
	SharedPolicyStepperTest::FFixture Fixture;
	const TArray<FSharedNPCBinding> Bindings = {FSharedNPCBinding(Fixture.Guard, TEXT("Unknown"))};
	TestFalse(TEXT("Unknown head is rejected at Init"), Fixture.Stepper->Init(Bindings, Fixture.Policy));
	TestEqual(TEXT("Failed Init stores no bindings"), Fixture.Stepper->NPCBindings.Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSharedPolicyStepperDuplicateAgentTest,
	"Schola.Inference.SharedPolicy.Stepper.DuplicateAgent",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FSharedPolicyStepperDuplicateAgentTest::RunTest(const FString& Parameters)
{
	AddExpectedError(TEXT("an agent may have only one head"), EAutomationExpectedErrorFlags::Contains, 1);
	SharedPolicyStepperTest::FFixture Fixture;
	const TArray<FSharedNPCBinding> Bindings = {
		FSharedNPCBinding(Fixture.Guard, Fixture.Combat), FSharedNPCBinding(Fixture.Guard, Fixture.Support)};
	TestFalse(TEXT("Duplicate NPC is rejected at Init"), Fixture.Stepper->Init(Bindings, Fixture.Policy));
	TestEqual(TEXT("Failed Init stores no bindings"), Fixture.Stepper->NPCBindings.Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSharedPolicyStepperActionCountTest,
	"Schola.Inference.SharedPolicy.Stepper.ActionCountMismatch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FSharedPolicyStepperActionCountTest::RunTest(const FString& Parameters)
{
	AddExpectedError(TEXT("does not match number of agents"), EAutomationExpectedErrorFlags::Contains, 1);
	SharedPolicyStepperTest::FFixture Fixture;
	TestTrue(TEXT("Init succeeds"), Fixture.Stepper->Init(Fixture.MixedBindings(), Fixture.Policy));
	Fixture.Policy->ForcedActionCount = 1;

	Fixture.Stepper->Step();

	TestEqual(TEXT("Think was called"), Fixture.Policy->ThinkCalls, 1);
	TestEqual(TEXT("Guard was not given a short action list"), Fixture.Guard->GetLastActionReceived(), -1);
	TestEqual(TEXT("Medic was not given a short action list"), Fixture.Medic->GetLastActionReceived(), -1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSharedPolicyStepperThinkFailureTest,
	"Schola.Inference.SharedPolicy.Stepper.ThinkFailure",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FSharedPolicyStepperThinkFailureTest::RunTest(const FString& Parameters)
{
	AddExpectedError(TEXT("Policy failed to think"), EAutomationExpectedErrorFlags::Contains, 1);
	SharedPolicyStepperTest::FFixture Fixture;
	TestTrue(TEXT("Init succeeds"), Fixture.Stepper->Init(Fixture.MixedBindings(), Fixture.Policy));
	Fixture.Policy->bThinkSucceeds = false;

	Fixture.Stepper->Step();

	TestEqual(TEXT("Think was called"), Fixture.Policy->ThinkCalls, 1);
	TestEqual(TEXT("Guard keeps the default action"), Fixture.Guard->GetLastActionReceived(), -1);
	TestEqual(TEXT("Medic keeps the default action"), Fixture.Medic->GetLastActionReceived(), -1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSharedPolicyStepperEmptyBindingsTest,
	"Schola.Inference.SharedPolicy.Stepper.EmptyBindings",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FSharedPolicyStepperEmptyBindingsTest::RunTest(const FString& Parameters)
{
	AddExpectedError(TEXT("NPC bindings are empty"), EAutomationExpectedErrorFlags::Contains, 1);
	SharedPolicyStepperTest::FFixture Fixture;
	TestFalse(TEXT("Empty bindings are rejected"),
		Fixture.Stepper->Init(TArray<FSharedNPCBinding>(), Fixture.Policy));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSharedPolicyStepperNullPolicyTest,
	"Schola.Inference.SharedPolicy.Stepper.NullPolicy",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FSharedPolicyStepperNullPolicyTest::RunTest(const FString& Parameters)
{
	AddExpectedError(TEXT("Initialized with no native ISharedPolicy"), EAutomationExpectedErrorFlags::Contains, 1);
	SharedPolicyStepperTest::FFixture Fixture;
	TestFalse(TEXT("Null policy is rejected"), Fixture.Stepper->Init(Fixture.MixedBindings(), nullptr));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSharedPolicyStepperDestroyedPolicyTest,
	"Schola.Inference.SharedPolicy.Stepper.DestroyedPolicy",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FSharedPolicyStepperDestroyedPolicyTest::RunTest(const FString& Parameters)
{
	AddExpectedError(TEXT("No policy to use for stepping"), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedError(TEXT("Initialized with no native ISharedPolicy"), EAutomationExpectedErrorFlags::Contains, 1);
	SharedPolicyStepperTest::FFixture Fixture;
	if (!TestTrue(TEXT("Init succeeds"), Fixture.Stepper->Init(Fixture.MixedBindings(), Fixture.Policy)))
	{
		return false;
	}

	Fixture.Policy->MarkAsGarbage();
	Fixture.Stepper->Step();
	TestEqual(TEXT("Step() does not call a destroyed policy"), Fixture.Policy->ThinkCalls, 0);
	TestEqual(TEXT("Guard keeps the default action"), Fixture.Guard->GetLastActionReceived(), -1);
	TestEqual(TEXT("Medic keeps the default action"), Fixture.Medic->GetLastActionReceived(), -1);

	TestFalse(TEXT("Init rejects a destroyed policy"), Fixture.Stepper->Init(Fixture.MixedBindings(), Fixture.Policy));
	TestEqual(TEXT("Failed Init stores no bindings"), Fixture.Stepper->NPCBindings.Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSharedPolicyStepperInitDuringStepTest,
	"Schola.Inference.SharedPolicy.Stepper.InitRejectedDuringStep",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FSharedPolicyStepperInitDuringStepTest::RunTest(const FString& Parameters)
{
	AddExpectedError(TEXT("Cannot initialize during Step"), EAutomationExpectedErrorFlags::Contains, 1);
	SharedPolicyStepperTest::FFixture Fixture;
	UTestAgent* Scout = NewObject<UTestAgent>();
	if (!TestTrue(TEXT("Init succeeds"), Fixture.Stepper->Init(Fixture.MixedBindings(), Fixture.Policy)))
	{
		return false;
	}

	// Same binding count, so swapping the bindings mid-step would hand Guard's action to Scout.
	const TArray<FSharedNPCBinding> Replacement = {
		FSharedNPCBinding(Scout, Fixture.Combat), FSharedNPCBinding(Fixture.Medic, Fixture.Support)};
	bool bInitDuringStep = true;
	Fixture.Policy->OnThink = [&Fixture, &Replacement, &bInitDuringStep]()
	{
		bInitDuringStep = Fixture.Stepper->Init(Replacement, Fixture.Policy);
	};
	SharedPolicyStepperTest::StepAndTestRouting(
		*this, TEXT("Step with an Init from inside it"), Fixture, Fixture.Combat, Fixture.Support);
	TestFalse(TEXT("The Init made during Step() is rejected"), bInitDuringStep);
	SharedPolicyStepperTest::TestBindings(*this, TEXT("After the rejected Init"), Fixture, Fixture.Combat, Fixture.Support);
	TestEqual(TEXT("Scout was not stepped"), Scout->GetLastActionReceived(), -1);

	Fixture.Policy->OnThink.Reset();
	TestTrue(TEXT("The same Init succeeds between steps"), Fixture.Stepper->Init(Replacement, Fixture.Policy));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSharedPolicyStepperNestedStepTest,
	"Schola.Inference.SharedPolicy.Stepper.NestedStepRejected",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FSharedPolicyStepperNestedStepTest::RunTest(const FString& Parameters)
{
	AddExpectedError(TEXT("is already running"), EAutomationExpectedErrorFlags::Contains, 1);
	SharedPolicyStepperTest::FFixture Fixture;
	if (!TestTrue(TEXT("Init succeeds"), Fixture.Stepper->Init(Fixture.MixedBindings(), Fixture.Policy)))
	{
		return false;
	}

	// Nest only once, so a missing guard fails the test instead of recursing without end.
	bool bNested = false;
	Fixture.Policy->OnThink = [&Fixture, &bNested]()
	{
		if (!bNested)
		{
			bNested = true;
			Fixture.Stepper->Step();
		}
	};
	SharedPolicyStepperTest::StepAndTestRouting(
		*this, TEXT("Step with a nested Step"), Fixture, Fixture.Combat, Fixture.Support);

	Fixture.Policy->OnThink.Reset();
	SharedPolicyStepperTest::StepAndTestRouting(*this, TEXT("Next step"), Fixture, Fixture.Combat, Fixture.Support);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSharedPolicyStepperUpdateHeadSwitchTest,
	"Schola.Inference.SharedPolicy.Stepper.UpdateAgentHead.SwitchesHead",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FSharedPolicyStepperUpdateHeadSwitchTest::RunTest(const FString& Parameters)
{
	SharedPolicyStepperTest::FFixture Fixture;
	if (!TestTrue(TEXT("Init with Guard->Combat and Medic->Support"),
			Fixture.Stepper->Init(Fixture.MixedBindings(), Fixture.Policy)))
	{
		return false;
	}
	SharedPolicyStepperTest::StepAndTestRouting(*this, TEXT("Before the switch"), Fixture, Fixture.Combat, Fixture.Support);

	TestTrue(TEXT("Guard switches to Support"), Fixture.Stepper->UpdateAgentHead(Fixture.Guard, Fixture.Support));
	SharedPolicyStepperTest::TestBindings(*this, TEXT("After the switch"), Fixture, Fixture.Support, Fixture.Support);
	SharedPolicyStepperTest::StepAndTestRouting(
		*this, TEXT("Step after the switch"), Fixture, Fixture.Support, Fixture.Support);
	TestEqual(TEXT("Two steps made two BatchedThinkWithHeads calls"), Fixture.Policy->ThinkCalls, 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSharedPolicyStepperUpdateHeadBackTest,
	"Schola.Inference.SharedPolicy.Stepper.UpdateAgentHead.SwitchesBack",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FSharedPolicyStepperUpdateHeadBackTest::RunTest(const FString& Parameters)
{
	SharedPolicyStepperTest::FFixture Fixture;
	if (!TestTrue(TEXT("Init succeeds"), Fixture.Stepper->Init(Fixture.MixedBindings(), Fixture.Policy)))
	{
		return false;
	}
	SharedPolicyStepperTest::StepAndTestRouting(*this, TEXT("Initial heads"), Fixture, Fixture.Combat, Fixture.Support);
	TestTrue(TEXT("Guard switches to Support"), Fixture.Stepper->UpdateAgentHead(Fixture.Guard, Fixture.Support));
	SharedPolicyStepperTest::StepAndTestRouting(*this, TEXT("Guard on Support"), Fixture, Fixture.Support, Fixture.Support);

	TestTrue(TEXT("Guard switches back to Combat"), Fixture.Stepper->UpdateAgentHead(Fixture.Guard, Fixture.Combat));
	SharedPolicyStepperTest::TestBindings(*this, TEXT("After switching back"), Fixture, Fixture.Combat, Fixture.Support);
	SharedPolicyStepperTest::StepAndTestRouting(*this, TEXT("Guard back on Combat"), Fixture, Fixture.Combat, Fixture.Support);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSharedPolicyStepperUpdateHeadUnknownTest,
	"Schola.Inference.SharedPolicy.Stepper.UpdateAgentHead.UnknownHead",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FSharedPolicyStepperUpdateHeadUnknownTest::RunTest(const FString& Parameters)
{
	AddExpectedError(TEXT("uses unregistered head 'Unknown'"), EAutomationExpectedErrorFlags::Contains, 1);
	SharedPolicyStepperTest::FFixture Fixture;
	if (!TestTrue(TEXT("Init succeeds"), Fixture.Stepper->Init(Fixture.MixedBindings(), Fixture.Policy)))
	{
		return false;
	}
	SharedPolicyStepperTest::StepAndTestRouting(*this, TEXT("Before the rejected update"), Fixture, Fixture.Combat, Fixture.Support);

	TestFalse(TEXT("Unregistered head is rejected"), Fixture.Stepper->UpdateAgentHead(Fixture.Guard, TEXT("Unknown")));
	SharedPolicyStepperTest::TestBindings(*this, TEXT("After the rejected update"), Fixture, Fixture.Combat, Fixture.Support);
	SharedPolicyStepperTest::StepAndTestRouting(
		*this, TEXT("Step after the rejected update"), Fixture, Fixture.Combat, Fixture.Support);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSharedPolicyStepperUpdateHeadUnboundTest,
	"Schola.Inference.SharedPolicy.Stepper.UpdateAgentHead.UnboundAgent",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FSharedPolicyStepperUpdateHeadUnboundTest::RunTest(const FString& Parameters)
{
	AddExpectedError(TEXT("is not bound to this stepper"), EAutomationExpectedErrorFlags::Contains, 1);
	SharedPolicyStepperTest::FFixture Fixture;
	UTestAgent* Scout = NewObject<UTestAgent>();
	if (!TestTrue(TEXT("Init succeeds"), Fixture.Stepper->Init(Fixture.MixedBindings(), Fixture.Policy)))
	{
		return false;
	}

	TestFalse(TEXT("A valid agent that is not bound is rejected"),
		Fixture.Stepper->UpdateAgentHead(Scout, Fixture.Support));
	SharedPolicyStepperTest::TestBindings(*this, TEXT("After the rejected update"), Fixture, Fixture.Combat, Fixture.Support);
	SharedPolicyStepperTest::StepAndTestRouting(
		*this, TEXT("Step after the rejected update"), Fixture, Fixture.Combat, Fixture.Support);
	TestEqual(TEXT("The unbound agent was not stepped"), Scout->GetLastActionReceived(), -1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSharedPolicyStepperUpdateHeadInvalidTest,
	"Schola.Inference.SharedPolicy.Stepper.UpdateAgentHead.InvalidRequests",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FSharedPolicyStepperUpdateHeadInvalidTest::RunTest(const FString& Parameters)
{
	AddExpectedError(TEXT("No valid policy"), EAutomationExpectedErrorFlags::Contains, 2);
	AddExpectedError(TEXT("No valid agent to update"), EAutomationExpectedErrorFlags::Contains, 2);
	AddExpectedError(TEXT("has no head"), EAutomationExpectedErrorFlags::Contains, 1);
	SharedPolicyStepperTest::FFixture Fixture;
	TestFalse(TEXT("A stepper that was never initialized rejects updates"),
		Fixture.Stepper->UpdateAgentHead(Fixture.Guard, Fixture.Support));
	TestEqual(TEXT("The uninitialized stepper still has no bindings"), Fixture.Stepper->NPCBindings.Num(), 0);

	if (!TestTrue(TEXT("Init succeeds"), Fixture.Stepper->Init(Fixture.MixedBindings(), Fixture.Policy)))
	{
		return false;
	}
	UTestAgent* Destroyed = NewObject<UTestAgent>();
	Destroyed->MarkAsGarbage();
	TestFalse(TEXT("A null agent is rejected"),
		Fixture.Stepper->UpdateAgentHead(TScriptInterface<IAgent>(), Fixture.Support));
	TestFalse(TEXT("A destroyed agent is rejected"), Fixture.Stepper->UpdateAgentHead(Destroyed, Fixture.Support));
	TestFalse(TEXT("NAME_None is rejected"), Fixture.Stepper->UpdateAgentHead(Fixture.Guard, NAME_None));
	SharedPolicyStepperTest::TestBindings(*this, TEXT("After rejected requests"), Fixture, Fixture.Combat, Fixture.Support);
	SharedPolicyStepperTest::StepAndTestRouting(
		*this, TEXT("Step after rejected requests"), Fixture, Fixture.Combat, Fixture.Support);

	Fixture.Policy->MarkAsGarbage();
	TestFalse(TEXT("A destroyed policy rejects updates"), Fixture.Stepper->UpdateAgentHead(Fixture.Guard, Fixture.Support));
	SharedPolicyStepperTest::TestBindings(
		*this, TEXT("After the policy was destroyed"), Fixture, Fixture.Combat, Fixture.Support);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSharedPolicyStepperUpdateHeadSameTest,
	"Schola.Inference.SharedPolicy.Stepper.UpdateAgentHead.SameHead",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FSharedPolicyStepperUpdateHeadSameTest::RunTest(const FString& Parameters)
{
	SharedPolicyStepperTest::FFixture Fixture;
	if (!TestTrue(TEXT("Init succeeds"), Fixture.Stepper->Init(Fixture.MixedBindings(), Fixture.Policy)))
	{
		return false;
	}

	TestTrue(TEXT("Assigning Guard's current head succeeds"), Fixture.Stepper->UpdateAgentHead(Fixture.Guard, Fixture.Combat));
	TestTrue(TEXT("Repeating it also succeeds"), Fixture.Stepper->UpdateAgentHead(Fixture.Guard, Fixture.Combat));
	SharedPolicyStepperTest::TestBindings(
		*this, TEXT("After assigning the current head"), Fixture, Fixture.Combat, Fixture.Support);
	SharedPolicyStepperTest::StepAndTestRouting(
		*this, TEXT("Step after assigning the current head"), Fixture, Fixture.Combat, Fixture.Support);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSharedPolicyStepperUpdateHeadBlueprintStyleTest,
	"Schola.Inference.SharedPolicy.Stepper.UpdateAgentHead.BlueprintStyleAgent",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FSharedPolicyStepperUpdateHeadBlueprintStyleTest::RunTest(const FString& Parameters)
{
	SharedPolicyStepperTest::FFixture Fixture;
	// Blueprint-implemented agents have an object but no native interface pointer.
	TScriptInterface<IAgent> BlueprintStyleGuard;
	BlueprintStyleGuard.SetObject(Fixture.Guard);
	BlueprintStyleGuard.SetInterface(nullptr);
	TScriptInterface<IAgent> BlueprintStyleMedic;
	BlueprintStyleMedic.SetObject(Fixture.Medic);
	BlueprintStyleMedic.SetInterface(nullptr);
	if (!TestTrue(TEXT("Init accepts a Blueprint-style binding"),
			Fixture.Stepper->Init({FSharedNPCBinding(Fixture.Guard, Fixture.Combat),
									  FSharedNPCBinding(BlueprintStyleMedic, Fixture.Support)},
				Fixture.Policy)))
	{
		return false;
	}

	TestTrue(TEXT("A Blueprint-style handle finds Guard's native binding"),
		Fixture.Stepper->UpdateAgentHead(BlueprintStyleGuard, Fixture.Support));
	TestTrue(TEXT("A native handle finds Medic's Blueprint-style binding"),
		Fixture.Stepper->UpdateAgentHead(Fixture.Medic, Fixture.Combat));
	SharedPolicyStepperTest::TestBindings(*this, TEXT("After updates by object"), Fixture, Fixture.Support, Fixture.Combat);
	SharedPolicyStepperTest::StepAndTestRouting(
		*this, TEXT("Step after updates by object"), Fixture, Fixture.Support, Fixture.Combat);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSharedPolicyStepperUpdateHeadDuringStepTest,
	"Schola.Inference.SharedPolicy.Stepper.UpdateAgentHead.RejectedDuringStep",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FSharedPolicyStepperUpdateHeadDuringStepTest::RunTest(const FString& Parameters)
{
	AddExpectedError(TEXT("Cannot change heads during Step"), EAutomationExpectedErrorFlags::Contains, 1);
	SharedPolicyStepperTest::FFixture Fixture;
	if (!TestTrue(TEXT("Init succeeds"), Fixture.Stepper->Init(Fixture.MixedBindings(), Fixture.Policy)))
	{
		return false;
	}

	bool bUpdatedDuringStep = true;
	Fixture.Policy->OnThink = [&Fixture, &bUpdatedDuringStep]()
	{
		bUpdatedDuringStep = Fixture.Stepper->UpdateAgentHead(Fixture.Guard, Fixture.Support);
	};
	SharedPolicyStepperTest::StepAndTestRouting(
		*this, TEXT("Step with an update from inside it"), Fixture, Fixture.Combat, Fixture.Support);
	TestFalse(TEXT("The update made during Step() is rejected"), bUpdatedDuringStep);
	SharedPolicyStepperTest::TestBindings(*this, TEXT("After the rejected update"), Fixture, Fixture.Combat, Fixture.Support);

	Fixture.Policy->OnThink.Reset();
	TestTrue(TEXT("The same update succeeds between steps"), Fixture.Stepper->UpdateAgentHead(Fixture.Guard, Fixture.Support));
	SharedPolicyStepperTest::StepAndTestRouting(*this, TEXT("Next step"), Fixture, Fixture.Support, Fixture.Support);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSharedPolicyStepperUpdateHeadOffGameThreadTest,
	"Schola.Inference.SharedPolicy.Stepper.UpdateAgentHead.RejectedOffGameThread",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FSharedPolicyStepperUpdateHeadOffGameThreadTest::RunTest(const FString& Parameters)
{
	AddExpectedError(TEXT("Must be called on the game thread"), EAutomationExpectedErrorFlags::Contains, 1);
	SharedPolicyStepperTest::FFixture Fixture;
	if (!TestTrue(TEXT("Init succeeds"), Fixture.Stepper->Init(Fixture.MixedBindings(), Fixture.Policy)))
	{
		return false;
	}

	// Built here so the worker thread touches no UObject before UpdateAgentHead() rejects the call.
	USharedPolicyStepper* Stepper = Fixture.Stepper;
	const TScriptInterface<IAgent> Guard(Fixture.Guard);
	const FName Support = Fixture.Support;
	TFuture<bool> OffGameThreadUpdate = Async(EAsyncExecution::Thread,
		[Stepper, Guard, Support]() { return Stepper->UpdateAgentHead(Guard, Support); });
	TestFalse(TEXT("An update from another thread is rejected"), OffGameThreadUpdate.Get());
	SharedPolicyStepperTest::TestBindings(*this, TEXT("After the rejected update"), Fixture, Fixture.Combat, Fixture.Support);
	SharedPolicyStepperTest::StepAndTestRouting(
		*this, TEXT("Step after the rejected update"), Fixture, Fixture.Combat, Fixture.Support);
	return true;
}
