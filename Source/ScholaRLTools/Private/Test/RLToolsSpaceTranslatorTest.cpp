// Copyright (c) 2026 Advanced Micro Devices, Inc. All Rights Reserved.
#include "GymConnectors/RLToolsSpaceTranslator.h"
#include "Misc/AutomationTest.h"
#include "Spaces/BoxSpace.h"
#include "Spaces/DictSpace.h"
#include "Spaces/DiscreteSpace.h"
#include "Spaces/MultiBinarySpace.h"
#include "Spaces/MultiDiscreteSpace.h"
#include "Points/BoxPoint.h"
#include "Points/DictPoint.h"
#include "Points/DiscretePoint.h"
#include "Points/MultiBinaryPoint.h"
#include "Points/MultiDiscretePoint.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace
{
    // Obs: {"b": Box(2), "a": Discrete(3)}  -> sorted "a","b" -> 3 one-hot + 2 = 5
    // Act: {"move": Discrete(3), "aim": Box(1), "flags": MultiBinary(2)} -> sorted aim, flags, move -> 1 + 2 + 3 = 6
    FInteractionDefinition MixedDefinition()
    {
        FInteractionDefinition D;
        FDictSpace Obs;
        Obs.Spaces.Add(TEXT("b")).InitializeAs<FBoxSpace>(TArray<float>{-5.f, 0.f}, TArray<float>{5.f, 1.f});
        Obs.Spaces.Add(TEXT("a")).InitializeAs<FDiscreteSpace>(3);
        D.ObsSpaceDefn.InitializeAs<FDictSpace>(Obs);
        FDictSpace Act;
        Act.Spaces.Add(TEXT("move")).InitializeAs<FDiscreteSpace>(3);
        Act.Spaces.Add(TEXT("aim")).InitializeAs<FBoxSpace>(TArray<float>{-1.f}, TArray<float>{1.f});
        Act.Spaces.Add(TEXT("flags")).InitializeAs<FMultiBinarySpace>(2);
        D.ActionSpaceDefn.InitializeAs<FDictSpace>(Act);
        return D;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRLToolsSpaceTranslatorLayoutTest, "Schola.RLTools.GymConnector.SpaceTranslator.Layout",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FRLToolsSpaceTranslatorLayoutTest::RunTest(const FString&)
{
    FRLToolsSpaceTranslator T;
    FString Error;
    if (!TestTrue(TEXT("init"), T.Init(MixedDefinition(), Error))) { AddError(Error); return false; }
    TestEqual(TEXT("flat observations"), T.GetFlatObservationCount(), 5);
    TestEqual(TEXT("flat actions"), T.GetFlatActionCount(), 6);
    const FBoxSpace& ObsBox = T.GetFlatDefinition().ObsSpaceDefn.Get<FBoxSpace>();
    TestEqual(TEXT("one-hot bounds come first (sorted key 'a')"), ObsBox.Dimensions[0].High, 1.f);
    TestFalse(TEXT("box observation bounds are not enforced"), ObsBox.Dimensions[3].bHasLow || ObsBox.Dimensions[3].bHasHigh);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRLToolsSpaceTranslatorObservationTest, "Schola.RLTools.GymConnector.SpaceTranslator.FlattensObservation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FRLToolsSpaceTranslatorObservationTest::RunTest(const FString&)
{
    FRLToolsSpaceTranslator T;
    FString Error;
    T.Init(MixedDefinition(), Error);
    FDictPoint Obs;
    Obs.Points.Add(TEXT("b")).InitializeAs<FBoxPoint>(TArray<float>{2.5f, 0.25f});
    Obs.Points.Add(TEXT("a")).InitializeAs<FDiscretePoint>(2);
    TInstancedStruct<FPoint> Source, Flat;
    Source.InitializeAs<FDictPoint>(Obs);
    if (!TestTrue(TEXT("flatten"), T.FlattenObservation(Source, Flat, Error))) { AddError(Error); return false; }
    const TArray<float> Expected{0.f, 0.f, 1.f, 2.5f, 0.25f};
    TestEqual(TEXT("values"), Flat.Get<FBoxPoint>().Values, Expected);

    Obs.Points.Remove(TEXT("a"));
    Source.InitializeAs<FDictPoint>(Obs);
    TestFalse(TEXT("missing key is rejected"), T.FlattenObservation(Source, Flat, Error));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRLToolsSpaceTranslatorActionTest, "Schola.RLTools.GymConnector.SpaceTranslator.MapsActions",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FRLToolsSpaceTranslatorActionTest::RunTest(const FString&)
{
    FRLToolsSpaceTranslator T;
    FString Error;
    T.Init(MixedDefinition(), Error);
    // aim=0.3 | flags: +0.2 -> true, -0.4 -> false | move scores: -1, 0.9, 0.1 -> choice 1
    TInstancedStruct<FPoint> Flat, Source;
    Flat.InitializeAs<FBoxPoint>(TArray<float>{0.3f, 0.2f, -0.4f, -1.f, 0.9f, 0.1f});
    if (!TestTrue(TEXT("unflatten"), T.UnflattenAction(Flat, Source, Error))) { AddError(Error); return false; }
    const FDictPoint& Act = Source.Get<FDictPoint>();
    TestEqual(TEXT("box copied"), Act.Points[TEXT("aim")].Get<FBoxPoint>().Values[0], 0.3f);
    TestTrue(TEXT("bit 0 set"), Act.Points[TEXT("flags")].Get<FMultiBinaryPoint>().Values[0]);
    TestFalse(TEXT("bit 1 clear"), Act.Points[TEXT("flags")].Get<FMultiBinaryPoint>().Values[1]);
    TestEqual(TEXT("highest score chosen"), Act.Points[TEXT("move")].Get<FDiscretePoint>().Value, 1);

    Flat.InitializeAs<FBoxPoint>(TArray<float>{0.f, 0.f});
    TestFalse(TEXT("wrong width is rejected"), T.UnflattenAction(Flat, Source, Error));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRLToolsSpaceTranslatorRandomTest, "Schola.RLTools.GymConnector.SpaceTranslator.RandomActionsInRange",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FRLToolsSpaceTranslatorRandomTest::RunTest(const FString&)
{
    FRLToolsSpaceTranslator T;
    FString Error;
    T.Init(MixedDefinition(), Error);
    FRandomStream Random(7);
    TArray<int32> Seen{0, 0, 0};
    for (int32 Index = 0; Index < 300; ++Index)
    {
        TInstancedStruct<FPoint> Action;
        T.SampleRandomAction(Random, Action);
        const FDictPoint& Act = Action.Get<FDictPoint>();
        const float Aim = Act.Points[TEXT("aim")].Get<FBoxPoint>().Values[0];
        TestTrue(TEXT("box sample within bounds"), Aim >= -1.f && Aim <= 1.f);
        const int32 Move = Act.Points[TEXT("move")].Get<FDiscretePoint>().Value;
        if (!TestTrue(TEXT("discrete sample in range"), Move >= 0 && Move < 3)) return false;
        ++Seen[Move];
    }
    TestTrue(TEXT("every discrete choice is sampled"), Seen[0] > 0 && Seen[1] > 0 && Seen[2] > 0);
    return true;
}
#endif
