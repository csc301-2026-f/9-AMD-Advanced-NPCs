// Copyright (c) 2026 Advanced Micro Devices, Inc. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "StructUtils/InstancedStruct.h"
#include "Common/InteractionDefinition.h"
#include "Spaces/BoxSpaceDimension.h"
#include "Math/RandomStream.h"

struct FSpace;
struct FPoint;

/**
 * Translates an arbitrary Schola interaction definition (Dict, Box, Discrete, MultiDiscrete,
 * MultiBinary) to and from the flat Box spaces the RLtools backend accepts.
 *
 * Observations: Box values are copied; Discrete/MultiDiscrete become one-hot; MultiBinary becomes 0/1.
 * Actions: Box values are copied; each Discrete(N) choice becomes N scores in [-1, 1] and the highest
 * score is chosen; MultiBinary becomes one score per bit (score > 0 means true).
 * Dict entries are laid out in sorted key order so the layout is stable across runs.
 */
class FRLToolsSpaceTranslator
{
public:
    /** Builds the layout. Returns false (with Error) for unsupported spaces such as Text. */
    bool Init(const FInteractionDefinition& Source, FString& Error);

    /** The flat Box definition to hand to URLToolsNPCPolicy::Init. */
    const FInteractionDefinition& GetFlatDefinition() const { return FlatDefinition; }
    int32 GetFlatObservationCount() const { return ObservationCount; }
    int32 GetFlatActionCount() const { return ActionCount; }

    /** Source observation point -> flat FBoxPoint. */
    bool FlattenObservation(const TInstancedStruct<FPoint>& Source, TInstancedStruct<FPoint>& OutFlat, FString& Error) const;

    /** Flat FBoxPoint action from the learner -> action point in the source action space. */
    bool UnflattenAction(const TInstancedStruct<FPoint>& Flat, TInstancedStruct<FPoint>& OutSource, FString& Error) const;

    /** A uniformly random action in the source action space (the no-learning baseline). */
    void SampleRandomAction(FRandomStream& Random, TInstancedStruct<FPoint>& OutSource) const;

private:
    static int32 CountObservation(const TInstancedStruct<FSpace>& Space, TArray<FBoxSpaceDimension>& OutDims, FString& Error);
    static int32 CountAction(const TInstancedStruct<FSpace>& Space, TArray<FBoxSpaceDimension>& OutDims, FString& Error);
    static bool WriteObservation(const TInstancedStruct<FSpace>& Space, const TInstancedStruct<FPoint>& Point, TArray<float>& Out, FString& Error);
    static bool ReadAction(const TInstancedStruct<FSpace>& Space, const float*& Cursor, TInstancedStruct<FPoint>& Out, FString& Error);
    static void RandomAction(const TInstancedStruct<FSpace>& Space, FRandomStream& Random, TInstancedStruct<FPoint>& Out);

    FInteractionDefinition Source;
    FInteractionDefinition FlatDefinition;
    int32 ObservationCount = 0;
    int32 ActionCount = 0;
};
