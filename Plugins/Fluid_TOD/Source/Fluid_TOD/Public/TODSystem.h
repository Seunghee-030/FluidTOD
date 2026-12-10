// Copyright 2026 Seunghee Lee. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "TOD_Types.h"

class ATODManager;

// Cache of the values last pushed to each component.
// Instead of calling SetXXX (-> MarkRenderStateDirty) unconditionally every tick,
// changes that are not visually noticeable are filtered out to reduce render
// state / scene proxy re-creation.
struct FTODAppliedLightingState
{
    bool bSunInitialized = false;
    bool bMoonInitialized = false;
    bool bSkyLightInitialized = false;
    bool bFogInitialized = false;
    bool bSkyAtmosphereInitialized = false;

    FTODSunMoonSettings Sun;
    FTODMoonSettings Moon;
    FTODSkyLightSettings SkyLight;
    FTODFogSettings Fog;
    FTODSkyAtmosphereSettings SkyAtmosphere;

    // Forces a full re-apply on the next update. Call whenever the actual component
    // values may have changed independently of this cache (components re-found,
    // cinematic override just ended, undo, preset load, ...).
    void ResetAll()
    {
        bSunInitialized = false;
        bMoonInitialized = false;
        bSkyLightInitialized = false;
        bFogInitialized = false;
        bSkyAtmosphereInitialized = false;
    }
};

struct FLUID_TOD_API FTODSystem
{
public:
    void FindComponents(ATODManager* Owner);

    void UpdateTOD(ATODManager* Owner, float CurrentTime);

    // Drops the evaluation cache (last evaluated time) and the applied-state cache so the
    // next UpdateTOD re-evaluates every curve and re-applies every component value, even if
    // the time did not change. Call after any rebake, preset load, graph sync or undo.
    void InvalidateEvaluationCache();

    void UpdateSunTimes(ATODManager* Owner);

    static float NormalizeTime(float Time);

    static float GetSeasonDeclinationDeg(ETODSeason Season);

    FQuat CalculatePivotRotation(
        const ATODManager* Owner,
        float InTime) const;

private:
    FTODAppliedLightingState AppliedState;

    // True if the previous tick was visually overridden by a cinematic (used to reset caches when it ends).
    bool bWasVisuallyOverridden = false;

    // Set by InvalidateEvaluationCache(); forces a curve re-evaluation on the next UpdateTOD.
    bool bEvaluationCacheDirty = true;

    // Bitmask of the required components that were found by the last FindComponents().
    // UpdateTOD only re-runs FindComponents when one of these became invalid, not every
    // frame for components the user intentionally removed.
    uint32 FoundComponentMask = 0;
    bool bComponentsSearched = false;
};