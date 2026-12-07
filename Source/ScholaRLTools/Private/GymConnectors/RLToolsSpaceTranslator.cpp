// Copyright (c) 2026 Advanced Micro Devices, Inc. All Rights Reserved.
#include "GymConnectors/RLToolsSpaceTranslator.h"
#include "Spaces/BoxSpace.h"
#include "Spaces/BoxSpaceDimension.h"
#include "Spaces/DictSpace.h"
#include "Spaces/DiscreteSpace.h"
#include "Spaces/MultiBinarySpace.h"
#include "Spaces/MultiDiscreteSpace.h"
#include "Points/BoxPoint.h"
#include "Points/DictPoint.h"
#include "Points/DiscretePoint.h"
#include "Points/MultiBinaryPoint.h"
#include "Points/MultiDiscretePoint.h"

namespace
{
    TArray<FString> SortedKeys(const FDictSpace& Dict)
    {
        TArray<FString> Keys;
        Dict.Spaces.GetKeys(Keys);
        Keys.Sort();
        return Keys;
    }

    void AddUnitDims(TArray<FBoxSpaceDimension>& OutDims, int32 Count, float Low, float High)
    {
        for (int32 Index = 0; Index < Count; ++Index) OutDims.Emplace(Low, High);
    }

    int32 ArgMax(const float* Values, int32 Count)
    {
        int32 Best = 0;
        for (int32 Index = 1; Index < Count; ++Index)
        {
            if (Values[Index] > Values[Best]) Best = Index;
        }
        return Best;
    }
}

bool FRLToolsSpaceTranslator::Init(const FInteractionDefinition& InSource, FString& Error)
{
    Source = InSource;
    TArray<FBoxSpaceDimension> ObsDims, ActDims;
    ObservationCount = CountObservation(Source.ObsSpaceDefn, ObsDims, Error);
    if (ObservationCount <= 0)
    {
        if (Error.IsEmpty()) Error = TEXT("Observation space is empty.");
        return false;
    }
    ActionCount = CountAction(Source.ActionSpaceDefn, ActDims, Error);
    if (ActionCount <= 0)
    {
        if (Error.IsEmpty()) Error = TEXT("Action space is empty.");
        return false;
    }
    FlatDefinition = FInteractionDefinition();
    FlatDefinition.ObsSpaceDefn.InitializeAs<FBoxSpace>(ObsDims);
    FlatDefinition.ActionSpaceDefn.InitializeAs<FBoxSpace>(ActDims);
    return true;
}

int32 FRLToolsSpaceTranslator::CountObservation(const TInstancedStruct<FSpace>& Space, TArray<FBoxSpaceDimension>& OutDims, FString& Error)
{
    if (const FBoxSpace* Box = Space.GetPtr<FBoxSpace>())
    {
        // Observation bounds are declared, not enforced: upstream sensors can exceed them, and SB3 feeds the raw
        // values. Declare the dimensions unbounded so RLtools sees the same unclipped values.
        for (FBoxSpaceDimension Dim : Box->Dimensions)
        {
            Dim.bHasLow = false;
            Dim.bHasHigh = false;
            OutDims.Add(Dim);
        }
        return Box->Dimensions.Num();
    }
    if (const FDiscreteSpace* Discrete = Space.GetPtr<FDiscreteSpace>())
    {
        AddUnitDims(OutDims, Discrete->High, 0.f, 1.f);
        return Discrete->High;
    }
    if (const FMultiDiscreteSpace* Multi = Space.GetPtr<FMultiDiscreteSpace>())
    {
        int32 Total = 0;
        for (int32 High : Multi->High) Total += High;
        AddUnitDims(OutDims, Total, 0.f, 1.f);
        return Total;
    }
    if (const FMultiBinarySpace* Binary = Space.GetPtr<FMultiBinarySpace>())
    {
        AddUnitDims(OutDims, Binary->Shape, 0.f, 1.f);
        return Binary->Shape;
    }
    if (const FDictSpace* Dict = Space.GetPtr<FDictSpace>())
    {
        int32 Total = 0;
        for (const FString& Key : SortedKeys(*Dict))
        {
            const int32 Count = CountObservation(Dict->Spaces[Key], OutDims, Error);
            if (Count < 0) return -1;
            Total += Count;
        }
        return Total;
    }
    Error = FString::Printf(TEXT("Unsupported observation space type %s."),
        Space.GetScriptStruct() ? *Space.GetScriptStruct()->GetName() : TEXT("<none>"));
    return -1;
}

int32 FRLToolsSpaceTranslator::CountAction(const TInstancedStruct<FSpace>& Space, TArray<FBoxSpaceDimension>& OutDims, FString& Error)
{
    if (const FBoxSpace* Box = Space.GetPtr<FBoxSpace>())
    {
        OutDims.Append(Box->Dimensions);
        return Box->Dimensions.Num();
    }
    if (const FDiscreteSpace* Discrete = Space.GetPtr<FDiscreteSpace>())
    {
        AddUnitDims(OutDims, Discrete->High, -1.f, 1.f);
        return Discrete->High;
    }
    if (const FMultiDiscreteSpace* Multi = Space.GetPtr<FMultiDiscreteSpace>())
    {
        int32 Total = 0;
        for (int32 High : Multi->High) Total += High;
        AddUnitDims(OutDims, Total, -1.f, 1.f);
        return Total;
    }
    if (const FMultiBinarySpace* Binary = Space.GetPtr<FMultiBinarySpace>())
    {
        AddUnitDims(OutDims, Binary->Shape, -1.f, 1.f);
        return Binary->Shape;
    }
    if (const FDictSpace* Dict = Space.GetPtr<FDictSpace>())
    {
        int32 Total = 0;
        for (const FString& Key : SortedKeys(*Dict))
        {
            const int32 Count = CountAction(Dict->Spaces[Key], OutDims, Error);
            if (Count < 0) return -1;
            Total += Count;
        }
        return Total;
    }
    Error = FString::Printf(TEXT("Unsupported action space type %s."),
        Space.GetScriptStruct() ? *Space.GetScriptStruct()->GetName() : TEXT("<none>"));
    return -1;
}

bool FRLToolsSpaceTranslator::FlattenObservation(const TInstancedStruct<FPoint>& Point, TInstancedStruct<FPoint>& OutFlat, FString& Error) const
{
    TArray<float> Values;
    Values.Reserve(ObservationCount);
    if (!WriteObservation(Source.ObsSpaceDefn, Point, Values, Error)) return false;
    if (Values.Num() != ObservationCount)
    {
        Error = FString::Printf(TEXT("Observation flattened to %d values, expected %d."), Values.Num(), ObservationCount);
        return false;
    }
    OutFlat.InitializeAs<FBoxPoint>(Values);
    return true;
}

bool FRLToolsSpaceTranslator::WriteObservation(const TInstancedStruct<FSpace>& Space, const TInstancedStruct<FPoint>& Point, TArray<float>& Out, FString& Error)
{
    if (Space.GetPtr<FBoxSpace>())
    {
        const FBoxPoint* Box = Point.GetPtr<FBoxPoint>();
        if (!Box) { Error = TEXT("Expected a Box observation."); return false; }
        Out.Append(Box->Values);
        return true;
    }
    if (const FDiscreteSpace* Discrete = Space.GetPtr<FDiscreteSpace>())
    {
        const FDiscretePoint* Value = Point.GetPtr<FDiscretePoint>();
        if (!Value) { Error = TEXT("Expected a Discrete observation."); return false; }
        for (int32 Index = 0; Index < Discrete->High; ++Index) Out.Add(Index == Value->Value ? 1.f : 0.f);
        return true;
    }
    if (const FMultiDiscreteSpace* Multi = Space.GetPtr<FMultiDiscreteSpace>())
    {
        const FMultiDiscretePoint* Values = Point.GetPtr<FMultiDiscretePoint>();
        if (!Values || Values->Values.Num() != Multi->High.Num()) { Error = TEXT("Expected a matching MultiDiscrete observation."); return false; }
        for (int32 Slot = 0; Slot < Multi->High.Num(); ++Slot)
        {
            for (int32 Index = 0; Index < Multi->High[Slot]; ++Index) Out.Add(Index == Values->Values[Slot] ? 1.f : 0.f);
        }
        return true;
    }
    if (Space.GetPtr<FMultiBinarySpace>())
    {
        const FMultiBinaryPoint* Bits = Point.GetPtr<FMultiBinaryPoint>();
        if (!Bits) { Error = TEXT("Expected a MultiBinary observation."); return false; }
        for (bool Bit : Bits->Values) Out.Add(Bit ? 1.f : 0.f);
        return true;
    }
    if (const FDictSpace* Dict = Space.GetPtr<FDictSpace>())
    {
        const FDictPoint* Entries = Point.GetPtr<FDictPoint>();
        if (!Entries) { Error = TEXT("Expected a Dict observation."); return false; }
        for (const FString& Key : SortedKeys(*Dict))
        {
            const TInstancedStruct<FPoint>* Entry = Entries->Points.Find(Key);
            if (!Entry) { Error = FString::Printf(TEXT("Observation is missing key '%s'."), *Key); return false; }
            if (!WriteObservation(Dict->Spaces[Key], *Entry, Out, Error)) return false;
        }
        return true;
    }
    Error = TEXT("Unsupported observation space.");
    return false;
}

bool FRLToolsSpaceTranslator::UnflattenAction(const TInstancedStruct<FPoint>& Flat, TInstancedStruct<FPoint>& OutSource, FString& Error) const
{
    const FBoxPoint* Box = Flat.GetPtr<FBoxPoint>();
    if (!Box || Box->Values.Num() != ActionCount)
    {
        Error = FString::Printf(TEXT("Expected a flat action of %d values."), ActionCount);
        return false;
    }
    const float* Cursor = Box->Values.GetData();
    return ReadAction(Source.ActionSpaceDefn, Cursor, OutSource, Error);
}

bool FRLToolsSpaceTranslator::ReadAction(const TInstancedStruct<FSpace>& Space, const float*& Cursor, TInstancedStruct<FPoint>& Out, FString& Error)
{
    if (const FBoxSpace* Box = Space.GetPtr<FBoxSpace>())
    {
        TArray<float> Values(Cursor, Box->Dimensions.Num());
        Cursor += Box->Dimensions.Num();
        Out.InitializeAs<FBoxPoint>(Values, Box->Shape.IsEmpty() ? TArray<int>{Box->Dimensions.Num()} : Box->Shape);
        return true;
    }
    if (const FDiscreteSpace* Discrete = Space.GetPtr<FDiscreteSpace>())
    {
        Out.InitializeAs<FDiscretePoint>(ArgMax(Cursor, Discrete->High));
        Cursor += Discrete->High;
        return true;
    }
    if (const FMultiDiscreteSpace* Multi = Space.GetPtr<FMultiDiscreteSpace>())
    {
        TArray<int> Choices;
        for (int32 High : Multi->High)
        {
            Choices.Add(ArgMax(Cursor, High));
            Cursor += High;
        }
        Out.InitializeAs<FMultiDiscretePoint>(Choices);
        return true;
    }
    if (const FMultiBinarySpace* Binary = Space.GetPtr<FMultiBinarySpace>())
    {
        TArray<bool> Bits;
        for (int32 Index = 0; Index < Binary->Shape; ++Index) Bits.Add(Cursor[Index] > 0.f);
        Cursor += Binary->Shape;
        Out.InitializeAs<FMultiBinaryPoint>(Bits);
        return true;
    }
    if (const FDictSpace* Dict = Space.GetPtr<FDictSpace>())
    {
        FDictPoint Result;
        for (const FString& Key : SortedKeys(*Dict))
        {
            TInstancedStruct<FPoint> Entry;
            if (!ReadAction(Dict->Spaces[Key], Cursor, Entry, Error)) return false;
            Result.Points.Add(Key, MoveTemp(Entry));
        }
        Out.InitializeAs<FDictPoint>(MoveTemp(Result));
        return true;
    }
    Error = TEXT("Unsupported action space.");
    return false;
}

void FRLToolsSpaceTranslator::SampleRandomAction(FRandomStream& Random, TInstancedStruct<FPoint>& OutSource) const
{
    RandomAction(Source.ActionSpaceDefn, Random, OutSource);
}

void FRLToolsSpaceTranslator::RandomAction(const TInstancedStruct<FSpace>& Space, FRandomStream& Random, TInstancedStruct<FPoint>& Out)
{
    if (const FBoxSpace* Box = Space.GetPtr<FBoxSpace>())
    {
        TArray<float> Values;
        for (const FBoxSpaceDimension& Dim : Box->Dimensions) Values.Add(Random.FRandRange(Dim.Low, Dim.High));
        Out.InitializeAs<FBoxPoint>(Values, Box->Shape.IsEmpty() ? TArray<int>{Box->Dimensions.Num()} : Box->Shape);
    }
    else if (const FDiscreteSpace* Discrete = Space.GetPtr<FDiscreteSpace>())
    {
        Out.InitializeAs<FDiscretePoint>(Random.RandHelper(Discrete->High));
    }
    else if (const FMultiDiscreteSpace* Multi = Space.GetPtr<FMultiDiscreteSpace>())
    {
        TArray<int> Choices;
        for (int32 High : Multi->High) Choices.Add(Random.RandHelper(High));
        Out.InitializeAs<FMultiDiscretePoint>(Choices);
    }
    else if (const FMultiBinarySpace* Binary = Space.GetPtr<FMultiBinarySpace>())
    {
        TArray<bool> Bits;
        for (int32 Index = 0; Index < Binary->Shape; ++Index) Bits.Add(Random.RandHelper(2) == 1);
        Out.InitializeAs<FMultiBinaryPoint>(Bits);
    }
    else if (const FDictSpace* Dict = Space.GetPtr<FDictSpace>())
    {
        FDictPoint Result;
        for (const FString& Key : SortedKeys(*Dict))
        {
            TInstancedStruct<FPoint> Entry;
            RandomAction(Dict->Spaces[Key], Random, Entry);
            Result.Points.Add(Key, MoveTemp(Entry));
        }
        Out.InitializeAs<FDictPoint>(MoveTemp(Result));
    }
}
