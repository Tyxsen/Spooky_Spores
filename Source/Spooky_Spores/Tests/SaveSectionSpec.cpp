// Automation Spec for FSaveSection (docs/specs/save.md, removed at merge): criterion C5, the writers and the non-finite flag that C8 relies on.
// Pure logic, no world. Written from the spec and the public header only (signatures), never from the implementation.
//
// C5 is the trust boundary of a loaded file: every getter must return false and leave the output UNTOUCHED when the key is missing, has the
// wrong JSON type, is NaN or infinite, is out of [Min, Max] (inclusive) or when a list is longer than MaxCount. Every "false" below is paired
// with a "true" control on the same call shape, so that a getter that always returns false cannot pass, and every output is pre-filled with a
// sentinel so that "untouched" is observable.
// A NaN or an infinity cannot come from a real JSON file, but a double beyond the range of the target type can: the tests build such sections
// by hand (FSaveSection wraps any FJsonObject) and also use SetFloat / SetVector, whatever they store.
// Every test lists its mutation: the change of behaviour that must turn it red.
//
// Not covered (the spec does not say): a fractional number read by TryGetInt (1.5), the JSON shape of a vector (partial vectors cannot be forged),
// an int stored then read as float.

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/SaveTestParticipants.h"
#include "Save/SaveSection.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include <limits>

namespace SaveSectionSpecPrivate
{
	constexpr int32 IntSentinel = -777;
	constexpr float FloatSentinel = -7.5f;
	const FVector VectorSentinel(-1.0, -2.0, -3.0);
	const FString TextSentinel(TEXT("untouched"));
}

BEGIN_DEFINE_SPEC(FSaveSectionSpec, "SpookySpores.Save.Section",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
END_DEFINE_SPEC(FSaveSectionSpec)

void FSaveSectionSpec::Define()
{
	using namespace SaveSectionSpecPrivate;

	// Mutation: one setter writes under the wrong type or the wrong key (a float stored as int, a vector as three loose keys that the getter
	//           does not rebuild) -> that line turns red; a getter ignores the key and returns a constant -> red.
	It("Criterion 5: a valid value of every type is read back with true", [this]()
	{
		FSaveSection Section;
		const FString Text = FString(TEXT("Caf")) + FString::Chr(0x00E9);
		Section.SetInt(TEXT("I"), 42);
		Section.SetFloat(TEXT("F"), 0.1f);
		Section.SetBool(TEXT("B"), true);
		Section.SetString(TEXT("S"), Text);
		Section.SetVector(TEXT("V"), FVector(0.5, -2.25, 1048576.0));

		int32 OutInt = IntSentinel;
		float OutFloat = FloatSentinel;
		bool bOutBool = false;
		FString OutText = TextSentinel;
		FVector OutVector = VectorSentinel;
		TestTrue(TEXT("TryGetInt true"), Section.TryGetInt(TEXT("I"), OutInt, -100, 100));
		TestEqual(TEXT("int value"), OutInt, 42);
		TestTrue(TEXT("TryGetFloat true"), Section.TryGetFloat(TEXT("F"), OutFloat, -1.0f, 1.0f));
		TestTrue(TEXT("float is bit exact (JSON double)"), OutFloat == 0.1f);
		TestTrue(TEXT("TryGetBool true"), Section.TryGetBool(TEXT("B"), bOutBool));
		TestTrue(TEXT("bool value"), bOutBool);
		TestTrue(TEXT("TryGetString true"), Section.TryGetString(TEXT("S"), OutText));
		TestEqual(TEXT("string value (non-ASCII kept)"), OutText, Text);
		TestTrue(TEXT("TryGetVector true"), Section.TryGetVector(TEXT("V"), OutVector));
		TestTrue(TEXT("vector value"), OutVector == FVector(0.5, -2.25, 1048576.0));
		TestTrue(TEXT("HasField is true for a written key"), Section.HasField(TEXT("I")));
	});

	// Mutation: the interval is exclusive (Min or Max moved inward) -> the 0 / 10 true lines turn red; one bound is not checked -> the matching
	//           false line turns red; an out-of-range value is clamped and returned with true -> red.
	It("Criterion 5: bounds are inclusive and an out-of-range value gives false with the output untouched", [this]()
	{
		FSaveSection Section;
		Section.SetInt(TEXT("I"), 10);
		Section.SetFloat(TEXT("F"), 0.5f);

		int32 OutInt = IntSentinel;
		TestTrue(TEXT("int == Max is accepted"), Section.TryGetInt(TEXT("I"), OutInt, 0, 10));
		TestEqual(TEXT("int == Max read"), OutInt, 10);
		OutInt = IntSentinel;
		TestTrue(TEXT("int == Min is accepted"), Section.TryGetInt(TEXT("I"), OutInt, 10, 20));
		OutInt = IntSentinel;
		TestFalse(TEXT("int above Max is refused"), Section.TryGetInt(TEXT("I"), OutInt, 0, 9));
		TestEqual(TEXT("int output untouched (above)"), OutInt, IntSentinel);
		TestFalse(TEXT("int below Min is refused"), Section.TryGetInt(TEXT("I"), OutInt, 11, 20));
		TestEqual(TEXT("int output untouched (below)"), OutInt, IntSentinel);

		float OutFloat = FloatSentinel;
		TestTrue(TEXT("float == Min == Max is accepted"), Section.TryGetFloat(TEXT("F"), OutFloat, 0.5f, 0.5f));
		TestEqual(TEXT("float read"), OutFloat, 0.5f);
		OutFloat = FloatSentinel;
		TestFalse(TEXT("float above Max is refused"), Section.TryGetFloat(TEXT("F"), OutFloat, 0.0f, 0.4f));
		TestFalse(TEXT("float below Min is refused"), Section.TryGetFloat(TEXT("F"), OutFloat, 0.6f, 1.0f));
		TestEqual(TEXT("float output untouched"), OutFloat, FloatSentinel);
	});

	// Mutation: a missing key returns true with a default value (0 / empty) -> red; the output is reset to a default before returning false -> red.
	It("Criterion 5: an absent key gives false with the output untouched for every getter", [this]()
	{
		FSaveSection Section;
		Section.SetInt(TEXT("Other"), 1);
		int32 OutInt = IntSentinel;
		float OutFloat = FloatSentinel;
		bool bOutBool = true;
		FString OutText = TextSentinel;
		FVector OutVector = VectorSentinel;
		TArray<FSaveSection> OutList;
		OutList.AddDefaulted(2);

		TestFalse(TEXT("TryGetInt"), Section.TryGetInt(TEXT("Nope"), OutInt, MIN_int32, MAX_int32));
		TestFalse(TEXT("TryGetFloat"), Section.TryGetFloat(TEXT("Nope"), OutFloat, -1.0e30f, 1.0e30f));
		TestFalse(TEXT("TryGetBool"), Section.TryGetBool(TEXT("Nope"), bOutBool));
		TestFalse(TEXT("TryGetString"), Section.TryGetString(TEXT("Nope"), OutText));
		TestFalse(TEXT("TryGetVector"), Section.TryGetVector(TEXT("Nope"), OutVector));
		TestFalse(TEXT("TryGetArray"), Section.TryGetArray(TEXT("Nope"), OutList, 10));
		TestFalse(TEXT("HasField is false"), Section.HasField(TEXT("Nope")));
		TestEqual(TEXT("int untouched"), OutInt, IntSentinel);
		TestEqual(TEXT("float untouched"), OutFloat, FloatSentinel);
		TestTrue(TEXT("bool untouched"), bOutBool);
		TestEqual(TEXT("string untouched"), OutText, TextSentinel);
		TestTrue(TEXT("vector untouched"), OutVector == VectorSentinel);
		TestEqual(TEXT("list untouched"), OutList.Num(), 2);
	});

	// Mutation: the getters read the number or text without checking the JSON type (a bool read as 1, a string parsed as a number, a scalar read
	//           as a vector) -> the matching line turns red.
	It("Criterion 5: a value of the wrong type gives false with the output untouched", [this]()
	{
		FSaveSection Section;
		Section.SetString(TEXT("Str"), TEXT("123"));
		Section.SetBool(TEXT("Flag"), true);
		Section.SetInt(TEXT("Num"), 1);
		Section.SetVector(TEXT("Vec"), FVector(1.0, 2.0, 3.0));
		FSaveSection Entry = Section.AddArrayEntry(TEXT("List"));
		Entry.SetInt(TEXT("V"), 1);

		int32 OutInt = IntSentinel;
		float OutFloat = FloatSentinel;
		bool bOutBool = false;
		FString OutText = TextSentinel;
		FVector OutVector = VectorSentinel;
		TArray<FSaveSection> OutList;

		TestFalse(TEXT("a numeric string is not an int"), Section.TryGetInt(TEXT("Str"), OutInt, MIN_int32, MAX_int32));
		TestFalse(TEXT("a numeric string is not a float"), Section.TryGetFloat(TEXT("Str"), OutFloat, -1.0e30f, 1.0e30f));
		TestFalse(TEXT("a bool is not an int"), Section.TryGetInt(TEXT("Flag"), OutInt, MIN_int32, MAX_int32));
		TestFalse(TEXT("a bool is not a float"), Section.TryGetFloat(TEXT("Flag"), OutFloat, -1.0e30f, 1.0e30f));
		TestFalse(TEXT("a number is not a bool"), Section.TryGetBool(TEXT("Num"), bOutBool));
		TestFalse(TEXT("a number is not a string"), Section.TryGetString(TEXT("Num"), OutText));
		TestFalse(TEXT("a number is not a vector"), Section.TryGetVector(TEXT("Num"), OutVector));
		TestFalse(TEXT("a string is not a vector"), Section.TryGetVector(TEXT("Str"), OutVector));
		TestFalse(TEXT("a vector is not an int"), Section.TryGetInt(TEXT("Vec"), OutInt, MIN_int32, MAX_int32));
		TestFalse(TEXT("a vector is not a string"), Section.TryGetString(TEXT("Vec"), OutText));
		TestFalse(TEXT("a number is not a list"), Section.TryGetArray(TEXT("Num"), OutList, 10));
		TestFalse(TEXT("a list is not an int"), Section.TryGetInt(TEXT("List"), OutInt, MIN_int32, MAX_int32));
		TestEqual(TEXT("int untouched"), OutInt, IntSentinel);
		TestEqual(TEXT("float untouched"), OutFloat, FloatSentinel);
		TestFalse(TEXT("bool untouched"), bOutBool);
		TestEqual(TEXT("string untouched"), OutText, TextSentinel);
		TestTrue(TEXT("vector untouched"), OutVector == VectorSentinel);
		TestEqual(TEXT("list untouched"), OutList.Num(), 0);

		// Controls: the same keys read with their own type are accepted.
		TestTrue(TEXT("control: Str as string"), Section.TryGetString(TEXT("Str"), OutText));
		TestTrue(TEXT("control: Flag as bool"), Section.TryGetBool(TEXT("Flag"), bOutBool));
		TestTrue(TEXT("control: Num as int"), Section.TryGetInt(TEXT("Num"), OutInt, MIN_int32, MAX_int32));
		TestTrue(TEXT("control: Vec as vector"), Section.TryGetVector(TEXT("Vec"), OutVector));
		TestTrue(TEXT("control: List as list"), Section.TryGetArray(TEXT("List"), OutList, 10));
	});

	// The check that only the finiteness test can do: the bounds are widened to +-infinity, so "out of range" can never be the reason of the refusal
	// (NaN also compares false with every bound: a range check alone lets it through).
	// Mutation: TryGetFloat has no IsFinite check -> a NaN or an infinity is returned with true -> every false line turns red.
	It("Criterion 5: NaN and infinity are refused by TryGetFloat even with unbounded limits", [this]()
	{
		const float Inf = SaveTest::InfValue();
		FSaveSection Section;
		Section.SetFloat(TEXT("NaN"), SaveTest::NaNValue());
		Section.SetFloat(TEXT("PosInf"), Inf);
		Section.SetFloat(TEXT("NegInf"), -Inf);
		Section.SetFloat(TEXT("Finite"), 1.0f);

		// The same values built directly in the JSON, bypassing the setters.
		const TSharedPtr<FJsonObject> Raw = MakeShared<FJsonObject>();
		Raw->SetNumberField(TEXT("NaN"), static_cast<double>(SaveTest::NaNValue()));
		Raw->SetNumberField(TEXT("PosInf"), static_cast<double>(Inf));
		const FSaveSection RawSection(Raw);

		float Out = FloatSentinel;
		TestFalse(TEXT("SetFloat NaN"), Section.TryGetFloat(TEXT("NaN"), Out, -Inf, Inf));
		TestFalse(TEXT("SetFloat +inf"), Section.TryGetFloat(TEXT("PosInf"), Out, -Inf, Inf));
		TestFalse(TEXT("SetFloat -inf"), Section.TryGetFloat(TEXT("NegInf"), Out, -Inf, Inf));
		TestFalse(TEXT("raw JSON NaN"), RawSection.TryGetFloat(TEXT("NaN"), Out, -Inf, Inf));
		TestFalse(TEXT("raw JSON +inf"), RawSection.TryGetFloat(TEXT("PosInf"), Out, -Inf, Inf));
		TestEqual(TEXT("output untouched"), Out, FloatSentinel);
		TestTrue(TEXT("control: a finite float with the same unbounded limits is accepted"), Section.TryGetFloat(TEXT("Finite"), Out, -Inf, Inf));
		TestEqual(TEXT("control value"), Out, 1.0f);
	});

	// A JSON number can be finite as a double yet not fit in a float: the narrowing would turn it into an infinity. With +-infinity bounds, only a
	// check done on the float result (or against FLT_MAX) can refuse it; a finiteness test on the double alone lets it through.
	// Mutation: the finiteness / range check is done on the double before the narrowing -> 1e39 is returned as an infinity with true, red;
	//           the check is removed -> same; the limit is too strict (refuses 3e38) -> the control line turns red.
	It("Criterion 5: a finite number above FLT_MAX is refused by TryGetFloat and the output is untouched", [this]()
	{
		const float Inf = SaveTest::InfValue();
		const TSharedPtr<FJsonObject> Raw = MakeShared<FJsonObject>();
		Raw->SetNumberField(TEXT("TooBig"), 1.0e39);
		Raw->SetNumberField(TEXT("TooNegative"), -1.0e39);
		Raw->SetNumberField(TEXT("JustFits"), 3.0e38);
		const FSaveSection Section(Raw);

		float Out = FloatSentinel;
		TestFalse(TEXT("1e39 with infinite bounds"), Section.TryGetFloat(TEXT("TooBig"), Out, -Inf, Inf));
		TestEqual(TEXT("output untouched after 1e39"), Out, FloatSentinel);
		TestFalse(TEXT("-1e39 with infinite bounds"), Section.TryGetFloat(TEXT("TooNegative"), Out, -Inf, Inf));
		TestEqual(TEXT("output untouched after -1e39"), Out, FloatSentinel);
		TestTrue(TEXT("control: 3e38 fits in a float and is accepted"), Section.TryGetFloat(TEXT("JustFits"), Out, -Inf, Inf));
		TestEqual(TEXT("control value"), Out, 3.0e38f);
	});

	// Mutation: TryGetVector checks only the range / type, not each component -> the false lines turn red.
	It("Criterion 5: a vector with a NaN or infinite component is refused", [this]()
	{
		FSaveSection Section;
		Section.SetVector(TEXT("NaNX"), FVector(std::numeric_limits<double>::quiet_NaN(), 0.0, 0.0));
		Section.SetVector(TEXT("InfZ"), FVector(0.0, 0.0, std::numeric_limits<double>::infinity()));
		Section.SetVector(TEXT("Ok"), FVector(1.0, 2.0, 3.0));

		FVector Out = VectorSentinel;
		TestFalse(TEXT("NaN component"), Section.TryGetVector(TEXT("NaNX"), Out));
		TestFalse(TEXT("infinite component"), Section.TryGetVector(TEXT("InfZ"), Out));
		TestTrue(TEXT("output untouched"), Out == VectorSentinel);
		TestTrue(TEXT("control: a finite vector is accepted"), Section.TryGetVector(TEXT("Ok"), Out));
		TestTrue(TEXT("control value"), Out == FVector(1.0, 2.0, 3.0));
	});

	// A JSON number is a double: converting 3 000 000 000 or NaN to int32 without a check wraps around (or is undefined). Both are "out of bounds".
	// Mutation: the double is cast to int32 before the range check -> 3e9 wraps into the range or NaN becomes 0 -> true, red.
	It("Criterion 5: a number outside the int32 range or NaN is refused by TryGetInt", [this]()
	{
		const TSharedPtr<FJsonObject> Raw = MakeShared<FJsonObject>();
		Raw->SetNumberField(TEXT("Big"), 3000000000.0);
		Raw->SetNumberField(TEXT("Small"), -3000000000.0);
		Raw->SetNumberField(TEXT("NaN"), static_cast<double>(SaveTest::NaNValue()));
		Raw->SetNumberField(TEXT("Max"), 2147483647.0);
		Raw->SetNumberField(TEXT("Min"), -2147483648.0);
		const FSaveSection Section(Raw);

		int32 Out = IntSentinel;
		TestFalse(TEXT("3e9"), Section.TryGetInt(TEXT("Big"), Out, MIN_int32, MAX_int32));
		TestFalse(TEXT("-3e9"), Section.TryGetInt(TEXT("Small"), Out, MIN_int32, MAX_int32));
		TestFalse(TEXT("NaN"), Section.TryGetInt(TEXT("NaN"), Out, MIN_int32, MAX_int32));
		TestEqual(TEXT("output untouched"), Out, IntSentinel);
		TestTrue(TEXT("control: INT32_MAX is accepted"), Section.TryGetInt(TEXT("Max"), Out, MIN_int32, MAX_int32));
		TestEqual(TEXT("INT32_MAX value"), Out, MAX_int32);
		TestTrue(TEXT("control: INT32_MIN is accepted"), Section.TryGetInt(TEXT("Min"), Out, MIN_int32, MAX_int32));
		TestEqual(TEXT("INT32_MIN value"), Out, MIN_int32);
	});

	// Mutation: the MaxCount check is ">=" (a list of exactly MaxCount is refused) or "<=" misplaced (a longer list is accepted) -> red;
	//           Out is cleared or partially filled before the failure is detected -> the sentinel line turns red;
	//           Out is appended to instead of replaced on success -> the count line turns red;
	//           a list of numbers is accepted as a list of sections -> red.
	It("Criterion 5: a list longer than MaxCount is refused and the output is replaced only on success", [this]()
	{
		FSaveSection Section;
		for (int32 Index = 0; Index < 3; ++Index)
		{
			FSaveSection Entry = Section.AddArrayEntry(TEXT("List"));
			Entry.SetInt(TEXT("V"), Index * 10);
		}

		TArray<FSaveSection> Out;
		Out.AddDefaulted(1); // sentinel: one element
		TestFalse(TEXT("3 entries with MaxCount 2 is refused"), Section.TryGetArray(TEXT("List"), Out, 2));
		TestEqual(TEXT("output untouched on failure"), Out.Num(), 1);

		TestTrue(TEXT("3 entries with MaxCount 3 is accepted"), Section.TryGetArray(TEXT("List"), Out, 3));
		if (TestEqual(TEXT("output replaced (not appended) on success"), Out.Num(), 3))
		{
			for (int32 Index = 0; Index < 3; ++Index)
			{
				int32 Value = IntSentinel;
				TestTrue(TEXT("entry readable"), Out[Index].TryGetInt(TEXT("V"), Value, 0, 100));
				TestEqual(TEXT("entries keep their order"), Value, Index * 10);
			}
		}

		// A list that is not made of objects is not a list of sections.
		const TSharedPtr<FJsonObject> Raw = MakeShared<FJsonObject>();
		TArray<TSharedPtr<FJsonValue>> Numbers;
		Numbers.Add(MakeShared<FJsonValueNumber>(1.0));
		Numbers.Add(MakeShared<FJsonValueNumber>(2.0));
		Raw->SetArrayField(TEXT("Numbers"), Numbers);
		TArray<TSharedPtr<FJsonValue>> Mixed;
		Mixed.Add(MakeShared<FJsonValueObject>(MakeShared<FJsonObject>()));
		Mixed.Add(MakeShared<FJsonValueNumber>(2.0));
		Raw->SetArrayField(TEXT("Mixed"), Mixed);
		const FSaveSection RawSection(Raw);
		TArray<FSaveSection> RawOut;
		RawOut.AddDefaulted(1);
		TestFalse(TEXT("a list of numbers is refused"), RawSection.TryGetArray(TEXT("Numbers"), RawOut, 10));
		TestFalse(TEXT("a list with one non-object is refused"), RawSection.TryGetArray(TEXT("Mixed"), RawOut, 10));
		TestEqual(TEXT("output untouched"), RawOut.Num(), 1);
	});

	// Mutation: AddArrayEntry returns a detached copy (writes after the call are lost) -> the list entries are empty, red;
	//           a copy of a section deep-copies the data (the spec says copies share it) -> the copy line turns red;
	//           the same entry is returned twice -> the entries are not independent, red.
	It("Writers: an entry returned by AddArrayEntry writes into its parent and sections share their data", [this]()
	{
		FSaveSection Section;
		FSaveSection First = Section.AddArrayEntry(TEXT("List"));
		FSaveSection Second = Section.AddArrayEntry(TEXT("List"));
		First.SetInt(TEXT("V"), 1);
		Second.SetInt(TEXT("V"), 2); // written after both entries exist

		TArray<FSaveSection> Out;
		if (TestTrue(TEXT("list readable"), Section.TryGetArray(TEXT("List"), Out, 10)) && TestEqual(TEXT("two entries"), Out.Num(), 2))
		{
			int32 A = IntSentinel;
			int32 B = IntSentinel;
			TestTrue(TEXT("first entry value"), Out[0].TryGetInt(TEXT("V"), A, 0, 10));
			TestTrue(TEXT("second entry value"), Out[1].TryGetInt(TEXT("V"), B, 0, 10));
			TestEqual(TEXT("first entry is its own"), A, 1);
			TestEqual(TEXT("second entry is its own"), B, 2);
		}

		FSaveSection Copy = Section;
		Copy.SetInt(TEXT("Shared"), 5);
		int32 Shared = IntSentinel;
		TestTrue(TEXT("a write through a copy is visible in the original (handle)"), Section.TryGetInt(TEXT("Shared"), Shared, 0, 10));
	});

	// Mutation: HasField is implemented as "TryGet succeeds" (false for a present but invalid value) -> the second line turns red.
	It("API: HasField tells an absent key from a present one whatever its type or value", [this]()
	{
		FSaveSection Section;
		Section.SetString(TEXT("Str"), TEXT("abc"));
		Section.SetFloat(TEXT("Bad"), SaveTest::NaNValue());
		int32 Out = IntSentinel;
		TestFalse(TEXT("the string is not an int"), Section.TryGetInt(TEXT("Str"), Out, MIN_int32, MAX_int32));
		TestTrue(TEXT("but the key exists"), Section.HasField(TEXT("Str")));
		TestFalse(TEXT("an unknown key does not exist"), Section.HasField(TEXT("Unknown")));
	});

	// Support of C8: the save system refuses to write a file when a participant wrote a value JSON cannot hold.
	// Mutation: only SetFloat raises the flag (SetVector forgotten) -> the vector line turns red; an array entry has its own flag that the parent
	//           does not see -> the entry line turns red; the flag is raised for finite values too (e.g. 0 or FLT_MAX) -> the control line turns red.
	It("Criterion 8 (support): HasNonFiniteValue flags NaN and infinity from SetFloat and SetVector and from array entries only", [this]()
	{
		FSaveSection Clean;
		Clean.SetFloat(TEXT("Zero"), 0.0f);
		Clean.SetFloat(TEXT("Max"), std::numeric_limits<float>::max());
		Clean.SetFloat(TEXT("Lowest"), std::numeric_limits<float>::lowest());
		Clean.SetVector(TEXT("Vec"), FVector(0.0, -1.0, 1.0e30));
		FSaveSection CleanEntry = Clean.AddArrayEntry(TEXT("List"));
		CleanEntry.SetFloat(TEXT("X"), 1.5f);
		TestFalse(TEXT("control: finite values do not raise the flag"), Clean.HasNonFiniteValue());

		FSaveSection NaNFloat;
		NaNFloat.SetFloat(TEXT("X"), SaveTest::NaNValue());
		TestTrue(TEXT("SetFloat NaN"), NaNFloat.HasNonFiniteValue());

		FSaveSection InfFloat;
		InfFloat.SetFloat(TEXT("X"), -SaveTest::InfValue());
		TestTrue(TEXT("SetFloat -inf"), InfFloat.HasNonFiniteValue());

		FSaveSection InfVector;
		InfVector.SetVector(TEXT("X"), FVector(0.0, 0.0, std::numeric_limits<double>::infinity()));
		TestTrue(TEXT("SetVector with an infinite component"), InfVector.HasNonFiniteValue());

		FSaveSection Parent;
		FSaveSection Entry = Parent.AddArrayEntry(TEXT("List"));
		TestFalse(TEXT("an empty entry does not raise the flag"), Parent.HasNonFiniteValue());
		Entry.SetFloat(TEXT("X"), SaveTest::NaNValue());
		TestTrue(TEXT("a NaN written in an array entry raises the flag of the parent"), Parent.HasNonFiniteValue());

		FSaveSection Original;
		FSaveSection Copy = Original;
		Copy.SetFloat(TEXT("X"), SaveTest::InfValue());
		TestTrue(TEXT("a copy shares the flag of its original"), Original.HasNonFiniteValue());
	});

	// "int32 / float exacts" (spec): the values go through real JSON text, not only through the in-memory object.
	// Mutation: floats are written with too few digits (e.g. %g with 6 digits) -> 0.1f or FLT_MAX comes back different, red;
	//           ints go through float -> INT32_MAX comes back as 2147483648, red.
	It("Criterion 5 (edge): int32 and float survive a round trip through JSON text exactly", [this]()
	{
		FSaveSection Section;
		Section.SetInt(TEXT("Max"), MAX_int32);
		Section.SetInt(TEXT("Min"), MIN_int32);
		Section.SetInt(TEXT("Odd"), 16777217); // not representable as a float: catches an int stored through a float
		Section.SetFloat(TEXT("Tenth"), 0.1f);
		Section.SetFloat(TEXT("Big"), std::numeric_limits<float>::max());
		Section.SetFloat(TEXT("Tiny"), std::numeric_limits<float>::min());

		FString Text;
		const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Text);
		if (!TestTrue(TEXT("harness: the section serializes"), FJsonSerializer::Serialize(Section.GetJson().ToSharedRef(), Writer))) { return; }
		TSharedPtr<FJsonObject> Parsed;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
		if (!TestTrue(TEXT("harness: the text parses back"), FJsonSerializer::Deserialize(Reader, Parsed) && Parsed.IsValid())) { return; }
		const FSaveSection Reloaded(Parsed);

		int32 OutInt = IntSentinel;
		TestTrue(TEXT("INT32_MAX read"), Reloaded.TryGetInt(TEXT("Max"), OutInt, MIN_int32, MAX_int32));
		TestEqual(TEXT("INT32_MAX exact"), OutInt, MAX_int32);
		TestTrue(TEXT("INT32_MIN read"), Reloaded.TryGetInt(TEXT("Min"), OutInt, MIN_int32, MAX_int32));
		TestEqual(TEXT("INT32_MIN exact"), OutInt, MIN_int32);
		TestTrue(TEXT("16777217 read"), Reloaded.TryGetInt(TEXT("Odd"), OutInt, MIN_int32, MAX_int32));
		TestEqual(TEXT("16777217 exact"), OutInt, 16777217);

		float OutFloat = FloatSentinel;
		const float Huge = std::numeric_limits<float>::max();
		TestTrue(TEXT("0.1f read"), Reloaded.TryGetFloat(TEXT("Tenth"), OutFloat, -Huge, Huge));
		TestTrue(TEXT("0.1f bit exact"), OutFloat == 0.1f);
		TestTrue(TEXT("FLT_MAX read"), Reloaded.TryGetFloat(TEXT("Big"), OutFloat, -Huge, Huge));
		TestTrue(TEXT("FLT_MAX bit exact"), OutFloat == Huge);
		TestTrue(TEXT("FLT_MIN read"), Reloaded.TryGetFloat(TEXT("Tiny"), OutFloat, -Huge, Huge));
		TestTrue(TEXT("FLT_MIN bit exact"), OutFloat == std::numeric_limits<float>::min());
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
