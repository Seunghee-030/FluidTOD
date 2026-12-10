// Copyright 2026 Seunghee Lee. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Curves/CurveFloat.h"
#include "Curves/CurveLinearColor.h"
#include "Engine/PostProcessVolume.h"
#include "Components/PostProcessComponent.h"
#include "TOD_Types.h"
#include "TODCurveFunctionLibrary.generated.h"

UCLASS()
class FLUID_TOD_API UTODCurveFunctionLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:

	// Curve Control
	UFUNCTION(BlueprintCallable, Category = "Fluid TOD|Advanced|Curves")
	static void ClearRuntimeFloatCurve(UPARAM(ref) FRuntimeFloatCurve& InCurve);

	UFUNCTION(BlueprintCallable, Category = "Fluid TOD|Advanced|Curves")
	static void AddKeyToRuntimeFloatCurve(UPARAM(ref) FRuntimeFloatCurve& InCurve, float InTime, float InValue, ERichCurveInterpMode InterpMode = RCIM_Linear);

	UFUNCTION(BlueprintCallable, Category = "Fluid TOD|Advanced|Curves")
	static void ClearRuntimeColorCurve(UPARAM(ref) FRuntimeCurveLinearColor& InCurve);

	UFUNCTION(BlueprintCallable, Category = "Fluid TOD|Advanced|Curves")
	static void AddKeyToRuntimeColorCurve(UPARAM(ref) FRuntimeCurveLinearColor& InCurve, float InTime, FLinearColor InColor, ERichCurveInterpMode InterpMode = RCIM_Linear);

	UFUNCTION(BlueprintPure, Category = "Fluid TOD|Advanced|Curves")
	static FLinearColor GetRuntimeColorCurveValue(const FRuntimeCurveLinearColor& InCurve, float InTime);

	// Auto-Seal
	UFUNCTION(BlueprintCallable, Category = "Fluid TOD|Advanced|Curves")
	static void SealTODCurveFor24Hours(UPARAM(ref) FRuntimeFloatCurve& InCurve);

	UFUNCTION(BlueprintCallable, Category = "Fluid TOD|Advanced|Curves")
	static void SealColorCurveFor24Hours(UPARAM(ref) FRuntimeCurveLinearColor& InCurve);
};
