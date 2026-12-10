// Copyright 2026 Seunghee Lee. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UObject/WeakObjectPtrTemplates.h"
#include "Engine/PostProcessVolume.h"
#include "TOD_Types.h"

class ATODManager;

// Runtime-only PPV cache entry. The PPV is held weakly so that deleting or
// streaming out a volume can never leave a dangling pointer behind (the cache
// is not a UPROPERTY and must not extend the actor's lifetime).
struct FTODPPVEntry
{
    float Time = 0.0f;
    TWeakObjectPtr<APostProcessVolume> PPV;
};

class FLUID_TOD_API FTODCurveEvaluator
{
public:
    static void ApplyPPVBlending(ATODManager* Owner, float CurrentTime);

    static void RebuildPPVCache(ATODManager* Owner);

    static void BakeTODCurves(ATODManager* Owner);

    static void GetTODSettingsAtTime(
        ATODManager* Owner,
        float InTime,
        FTODSunMoonSettings& OutSun,
        FTODMoonSettings& OutMoon,
        FTODSkyLightSettings& OutSkyLight,
        FTODFogSettings& OutFog,
        FTODSkyAtmosphereSettings& OutSkyAtmosphere
    );

    static float GetMoonSourceScaleAtTime(const class ATODManager* Owner, float InTime);
    static float GetMoonGlowScaleAtTime(const class ATODManager* Owner, float InTime);
    static float GetMoonIntensity(const class ATODManager* Owner, float InTime);

    static float GetSunIntensity(const class ATODManager* Owner, float InTime);

    static TArray<FRuntimeFloatCurve*> GetAllFloatCurves(class UTODCurveContainer* CurveData);
    static TArray<FRuntimeCurveLinearColor*> GetAllColorCurves(class UTODCurveContainer* CurveData);

    // Capture / restore per-key InterpMode of every baked curve.
    static FTODCurveDataModeSnapshot CaptureInterpModes(class UTODCurveContainer* CurveData);
    static void RestoreInterpModes(class UTODCurveContainer* CurveData, const FTODCurveDataModeSnapshot& Snapshot);

#if WITH_EDITOR
    static TArray<TPair<float, float>> SnapshotFloatCurve(const FRuntimeFloatCurve& Curve);
    static TArray<TArray<TPair<float, float>>> SnapshotColorCurve(const FRuntimeCurveLinearColor& Curve);

    static void SyncGraphEditToDataArray(ATODManager* Owner, class UTODCurveContainer* CurveData);
#endif
};