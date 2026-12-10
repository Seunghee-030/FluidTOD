// Copyright 2026 Seunghee Lee. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "TOD_Types.h"
#include "TODCurveContainer.generated.h"

// Container that groups the five baked TOD curve sets (Sun, Moon, SkyLight, Fog, SkyAtmosphere).
UCLASS(EditInlineNew, DefaultToInstanced, BlueprintType)
class FLUID_TOD_API UTODCurveContainer : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Category = "Sun Curves")
	FTODSunCurveData SunCurves;

	UPROPERTY(EditAnywhere, Category = "Moon Curves")
	FTODMoonCurveData MoonCurves;

	UPROPERTY(EditAnywhere, Category = "SkyLight Curves")
	FTODSkyLightCurveData SkyLightCurves;

	UPROPERTY(EditAnywhere, Category = "Fog Curves")
	FTODFogCurveData FogCurves;

	UPROPERTY(EditAnywhere, Category = "SkyAtmosphere Curves")
	FTODSkyAtmosphereCurveData SkyAtmosphereCurves;

#if WITH_EDITOR
public:
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif
};