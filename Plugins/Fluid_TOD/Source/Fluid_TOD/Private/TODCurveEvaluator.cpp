// Copyright 2026 Seunghee Lee. All Rights Reserved.

#include "TODCurveEvaluator.h"
#include "TODManager.h"
#include "TODCurveFunctionLibrary.h"
#include "Fluid_TOD.h"
#include "Curves/RichCurve.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/World.h"
#include "Components/PostProcessComponent.h"

#if WITH_EDITOR
#include "Editor.h"
#include "Framework/Notifications/NotificationManager.h"
#include "Widgets/Notifications/SNotificationList.h"
#endif

namespace
{
	constexpr float TODHours = 24.0f;
	constexpr float TODBoundaryTolerance = 0.001f;

	float NormalizeTODTimeForBake(float Time)
	{
		return FTODSystem::NormalizeTime(Time);
	}

	bool IsTwentyFourBoundary(float Time)
	{
		return FMath::IsNearlyEqual(Time, TODHours, TODBoundaryTolerance);
	}

	// A curve without keys is not evaluated; Default (usually the struct default) is kept.
	float EvalCurveOrDefault(const FRuntimeFloatCurve& Curve, float SafeTime, float Default)
	{
		if (const FRichCurve* Rich = Curve.GetRichCurveConst())
		{
			if (Rich->GetNumKeys() > 0) return Rich->Eval(SafeTime);
		}
		return Default;
	}

	// Only valid when the first canonical slot is the 0h slot: duplicates it at 24h so the
	// curve closes the day on itself. Without a 0h slot use AddCircularBoundaryKeys instead.
	void AddTwentyFourBoundaryFromEarliest(TArray<FTODMasterData>& DataArray)
	{
		if (DataArray.Num() == 0) return;

		if (IsTwentyFourBoundary(DataArray.Last().Time)) return;

		FTODMasterData BoundaryData = DataArray[0];
		BoundaryData.Time = TODHours;
		DataArray.Add(BoundaryData);
	}

	// Canonical data is normalized to [0, 24) and sorted, so a 0h slot is always first.
	bool HasZeroHourSlot(const TArray<FTODMasterData>& Canonical)
	{
		return Canonical.Num() > 0 && FMath::IsNearlyEqual(Canonical[0].Time, 0.0f, TODBoundaryTolerance);
	}

	// Weight of the FIRST slot at midnight when wrapping from the last slot (tL) to the first slot (tF + 24h).
	float ComputeMidnightWrapAlpha(float FirstTime, float LastTime)
	{
		const float BeforeMidnight = TODHours - LastTime;
		const float Denominator = BeforeMidnight + FirstTime;
		return (Denominator > UE_KINDA_SMALL_NUMBER) ? FMath::Clamp(BeforeMidnight / Denominator, 0.0f, 1.0f) : 0.0f;
	}

	// Value the curve should have at 0h / 24h when there is no 0h slot: linear interpolation
	// across midnight between the last slot and the first slot of the next day.
	float ComputeMidnightWrapValue(float FirstValue, float LastValue, float FirstTime, float LastTime)
	{
		return FMath::Lerp(LastValue, FirstValue, ComputeMidnightWrapAlpha(FirstTime, LastTime));
	}

	// Adds the virtual 0h and 24h keys (same value) to a curve baked from data without a 0h slot.
	void AddCircularBoundaryKeys(FRichCurve* Rich, float FirstTime, float LastTime)
	{
		if (!Rich || Rich->GetNumKeys() == 0) return;

		const float WrapValue = ComputeMidnightWrapValue(Rich->Eval(FirstTime), Rich->Eval(LastTime), FirstTime, LastTime);

		const FKeyHandle ZeroHandle = Rich->AddKey(0.0f, WrapValue);
		Rich->SetKeyInterpMode(ZeroHandle, RCIM_Linear);
		const FKeyHandle EndHandle = Rich->AddKey(TODHours, WrapValue);
		Rich->SetKeyInterpMode(EndHandle, RCIM_Linear);

		Rich->PreInfinityExtrap = RCCE_Cycle;
		Rich->PostInfinityExtrap = RCCE_Cycle;
	}

	TArray<FTODMasterData> BuildCanonicalTODData(
		const TArray<FTODMasterData>& SourceData,
		bool bRequireValidPPV,
		TArray<FString>* OutDroppedNames = nullptr)
	{
		struct FCanonicalEntry
		{
			FTODMasterData Data;
			bool bCameFromTwentyFour = false;
		};

		TArray<FCanonicalEntry> Entries;

		for (const FTODMasterData& Source : SourceData)
		{
			if (bRequireValidPPV && !IsValid(Source.PPV))
			{
				continue;
			}

			FTODMasterData Copy = Source;
			const bool bCameFromTwentyFour = IsTwentyFourBoundary(Copy.Time);
			Copy.Time = NormalizeTODTimeForBake(Copy.Time);

			const int32 ExistingIndex = Entries.IndexOfByPredicate(
				[&Copy](const FCanonicalEntry& Entry)
				{
					return FMath::IsNearlyEqual(Entry.Data.Time, Copy.Time, TODBoundaryTolerance);
				});

			if (ExistingIndex == INDEX_NONE)
			{
				FCanonicalEntry NewEntry;
				NewEntry.Data = Copy;
				NewEntry.bCameFromTwentyFour = bCameFromTwentyFour;
				Entries.Add(NewEntry);
			}
			else if (Entries[ExistingIndex].bCameFromTwentyFour && !bCameFromTwentyFour)
			{
				// A real 0h slot replaces a slot that came from 24h
				Entries[ExistingIndex].Data = Copy;
				Entries[ExistingIndex].bCameFromTwentyFour = false;
			}
			else
			{
				// Duplicate time: dropped
				if (OutDroppedNames)
				{
					OutDroppedNames->Add(Copy.Name.IsEmpty() ? TEXT("(Unnamed)") : Copy.Name);
				}
			}
		}

		TArray<FTODMasterData> Result;
		for (const FCanonicalEntry& Entry : Entries)
		{
			Result.Add(Entry.Data);
		}

		Result.Sort([](const FTODMasterData& A, const FTODMasterData& B)
			{
				return A.Time < B.Time;
			});

		return Result;
	}

	void FlattenSeamTangentRich(FRichCurve* Rich)
	{
		if (!Rich || Rich->GetNumKeys() < 2) return;

		FKeyHandle FirstHandle = Rich->GetFirstKeyHandle();
		FKeyHandle LastHandle = Rich->GetLastKeyHandle();

		if (FMath::IsNearlyEqual(Rich->GetKey(FirstHandle).Value, Rich->GetKey(LastHandle).Value, UE_KINDA_SMALL_NUMBER))
		{
			Rich->SetKeyTangentMode(FirstHandle, RCTM_User);
			Rich->SetKeyTangentMode(LastHandle, RCTM_User);
			Rich->SetKeyInterpMode(FirstHandle, RCIM_Cubic);
			Rich->SetKeyInterpMode(LastHandle, RCIM_Cubic);

			FRichCurveKey& FirstKey = Rich->GetKey(FirstHandle);
			FRichCurveKey& LastKey = Rich->GetKey(LastHandle);
			FirstKey.ArriveTangent = FirstKey.LeaveTangent = 0.0f;
			LastKey.ArriveTangent = LastKey.LeaveTangent = 0.0f;
		}
	}

	void FlattenSeamTangent(FRuntimeFloatCurve& InCurve)
	{
		FlattenSeamTangentRich(InCurve.GetRichCurve());
	}

	void FlattenSeamTangentColor(FRuntimeCurveLinearColor& InCurve)
	{
		for (int32 i = 0; i < 4; ++i)
		{
			FlattenSeamTangentRich(&InCurve.ColorCurves[i]);
		}
	}

	// Mirror the InterpMode of the 0h key onto the 24h key
	void MirrorBoundaryInterpMode(FRichCurve* Rich)
	{
		if (!Rich || Rich->GetNumKeys() < 2) return;

		const FKeyHandle FirstHandle = Rich->GetFirstKeyHandle();
		const FKeyHandle LastHandle = Rich->GetLastKeyHandle();

		if (FMath::IsNearlyEqual(Rich->GetKeyTime(FirstHandle), 0.0f, TODBoundaryTolerance) &&
			FMath::IsNearlyEqual(Rich->GetKeyTime(LastHandle), TODHours, TODBoundaryTolerance))
		{
			Rich->SetKeyInterpMode(LastHandle, Rich->GetKeyInterpMode(FirstHandle));
		}
	}

	void FixCyclicSeamTangents(FRichCurve* Rich)
	{
		if (!Rich) return;

		const int32 NumKeys = Rich->GetNumKeys();
		if (NumKeys < 2) return;

		if (NumKeys < 3)
		{
			FlattenSeamTangentRich(Rich);
			return;
		}

		FKeyHandle FirstHandle = Rich->GetFirstKeyHandle();
		FKeyHandle LastHandle = Rich->GetLastKeyHandle();

		const float FirstTime = Rich->GetKeyTime(FirstHandle);
		const float LastTime = Rich->GetKeyTime(LastHandle);

		if (!FMath::IsNearlyEqual(FirstTime, 0.0f, TODBoundaryTolerance) ||
			!FMath::IsNearlyEqual(LastTime, TODHours, TODBoundaryTolerance))
		{
			FlattenSeamTangentRich(Rich);
			return;
		}

		TArray<TPair<float, float>> Snapshot;
		for (auto It = Rich->GetKeyIterator(); It; ++It)
		{
			Snapshot.Add(TPair<float, float>(It->Time, It->Value));
		}

		const TPair<float, float> SecondKey = Snapshot[1];
		const TPair<float, float> SecondLastKey = Snapshot[Snapshot.Num() - 2];
		const FKeyHandle PadAfterHandle = Rich->AddKey(SecondKey.Key + TODHours, SecondKey.Value);
		const FKeyHandle PadBeforeHandle = Rich->AddKey(SecondLastKey.Key - TODHours, SecondLastKey.Value);

		Rich->SetKeyTangentMode(FirstHandle, RCTM_Auto);
		Rich->SetKeyTangentMode(LastHandle, RCTM_Auto);

		Rich->AutoSetTangents(0.0f);
		Rich->SetKeyTangentMode(FirstHandle, RCTM_User);
		Rich->SetKeyTangentMode(LastHandle, RCTM_User);

		Rich->DeleteKey(PadAfterHandle);
		Rich->DeleteKey(PadBeforeHandle);
	}

	// Source PPVs are user actors: only write when the value actually differs, and record the
	// change for undo in editor worlds. Never called per frame (bake / cache rebuild only).
	void SetSourcePPVBlendWeight(APostProcessVolume* PPV, float NewWeight)
	{
		if (!PPV || PPV->BlendWeight == NewWeight) return;

#if WITH_EDITOR
		const UWorld* World = PPV->GetWorld();
		if (!World || !World->IsGameWorld())
		{
			PPV->Modify();
		}
#endif
		PPV->BlendWeight = NewWeight;
	}

	// Post process materials are cross-faded instead of snapped: Prev contributes (1 - Alpha) * Weight,
	// Next contributes Alpha * Weight (merged when both volumes use the same blendable).
	void BlendWeightedBlendables(FPostProcessSettings& Out, const FPostProcessSettings& Prev, const FPostProcessSettings& Next, float Alpha)
	{
		TArray<FWeightedBlendable>& OutArray = Out.WeightedBlendables.Array;
		OutArray.Reset();

		auto AddScaled = [&OutArray](const FWeightedBlendables& Source, float Scale)
			{
				for (const FWeightedBlendable& Blendable : Source.Array)
				{
					if (!Blendable.Object || Blendable.Weight <= 0.0f) continue;

					const float ScaledWeight = Blendable.Weight * Scale;
					if (FWeightedBlendable* Existing = OutArray.FindByPredicate(
						[&Blendable](const FWeightedBlendable& Entry) { return Entry.Object == Blendable.Object; }))
					{
						Existing->Weight += ScaledWeight;
					}
					else
					{
						OutArray.Add(FWeightedBlendable(ScaledWeight, Blendable.Object));
					}
				}
			};

		AddScaled(Prev.WeightedBlendables, 1.0f - Alpha);
		AddScaled(Next.WeightedBlendables, Alpha);
	}

	void ApplyPPVCompensation(ATODManager* Owner, float CurrentTime)
	{
		if (!Owner || !IsValid(Owner->RuntimePPVComponent))
		{
			return;
		}

		const float SafeTime = NormalizeTODTimeForBake(CurrentTime);
		FPostProcessSettings& Settings = Owner->RuntimePPVComponent->Settings;

		// Exposure offset (added)
		if (const FRichCurve* Curve = Owner->PPV_ExposureCompensationCurve.GetRichCurveConst())
		{
			if (Curve->GetNumKeys() > 0)
			{
				Settings.bOverride_AutoExposureBias = true;
				Settings.AutoExposureBias += Curve->Eval(SafeTime);
			}
		}

		// Bloom multiplier
		if (const FRichCurve* Curve = Owner->PPV_BrightnessCompensationCurve.GetRichCurveConst())
		{
			if (Curve->GetNumKeys() > 0)
			{
				Settings.bOverride_BloomIntensity = true;
				Settings.BloomIntensity *= Curve->Eval(SafeTime);
			}
		}

		// White temperature offset (added)
		if (const FRichCurve* Curve = Owner->PPV_WhiteTempCompensationCurve.GetRichCurveConst())
		{
			if (Curve->GetNumKeys() > 0)
			{
				Settings.bOverride_WhiteTemp = true;
				Settings.WhiteTemp += Curve->Eval(SafeTime);
			}
		}

		// Saturation multiplier (RGBA)
		bool bHasColorCompensation = false;
		for (int32 i = 0; i < 4; ++i)
		{
			if (Owner->PPV_ColorGradingCompensationCurve.ColorCurves[i].GetNumKeys() > 0)
			{
				bHasColorCompensation = true;
				break;
			}
		}

		if (bHasColorCompensation)
		{
			const FLinearColor Comp = Owner->PPV_ColorGradingCompensationCurve.GetLinearColorValue(SafeTime);
			Settings.bOverride_ColorSaturation = true;
			Settings.ColorSaturation *= FVector4(Comp.R, Comp.G, Comp.B, Comp.A);
		}
	}
}

TArray<FRuntimeFloatCurve*> FTODCurveEvaluator::GetAllFloatCurves(UTODCurveContainer* CurveData)
{
	if (!CurveData) return {};

	return {
		&CurveData->SunCurves.IntensityCurve,
		&CurveData->SunCurves.SourceAngleCurve,
		&CurveData->SunCurves.SourceSoftAngleCurve,
		&CurveData->SunCurves.IndirectIntensityCurve,

		&CurveData->MoonCurves.IntensityCurve,
		&CurveData->MoonCurves.SourceAngleCurve,
		&CurveData->MoonCurves.SourceSoftAngleCurve,
		&CurveData->MoonCurves.IndirectIntensityCurve,
		&CurveData->MoonCurves.SourceScaleCurve,
		&CurveData->MoonCurves.SourceEmissiveIntensityCurve,
		&CurveData->MoonCurves.GlowScaleCurve,
		&CurveData->MoonCurves.GlowEmissiveIntensityCurve,

		&CurveData->SkyLightCurves.IntensityCurve,
		&CurveData->SkyLightCurves.IndirectIntensityCurve,
		&CurveData->SkyLightCurves.VolumetricScatteringIntensityCurve,
		&CurveData->SkyLightCurves.TextureEmissiveIntensityCurve,
		&CurveData->SkyLightCurves.StarEmissiveIntensityCurve,

		&CurveData->FogCurves.DensityCurve,
		&CurveData->FogCurves.HeightFalloffCurve,

		&CurveData->SkyAtmosphereCurves.MieScatteringScaleCurve,
		&CurveData->SkyAtmosphereCurves.RayleighScatteringScaleCurve,
		&CurveData->SkyAtmosphereCurves.AerialPerspectiveDistanceScaleCurve
	};
}

TArray<FRuntimeCurveLinearColor*> FTODCurveEvaluator::GetAllColorCurves(UTODCurveContainer* CurveData)
{
	if (!CurveData) return {};

	return {
		&CurveData->SunCurves.LightColorCurve, &CurveData->MoonCurves.LightColorCurve, &CurveData->SkyLightCurves.LightColorCurve, &CurveData->FogCurves.InscatteringColorCurve, &CurveData->FogCurves.DirectionalColorCurve,
		&CurveData->SkyAtmosphereCurves.MieScatteringColorCurve, &CurveData->SkyAtmosphereCurves.AbsorptionColorCurve, &CurveData->SkyAtmosphereCurves.SkyLuminanceFactorCurve
	};
}

FTODCurveDataModeSnapshot FTODCurveEvaluator::CaptureInterpModes(UTODCurveContainer* CurveData)
{
	FTODCurveDataModeSnapshot Snapshot;
	if (!CurveData) return Snapshot;

	for (FRuntimeFloatCurve* Curve : GetAllFloatCurves(CurveData))
	{
		FTODSingleCurveModeList List;
		if (const FRichCurve* Rich = Curve->GetRichCurveConst())
		{
			for (auto It = Rich->GetKeyIterator(); It; ++It)
			{
				FTODCurveKeyMode KeyMode;
				KeyMode.Time = It->Time;
				KeyMode.InterpMode = It->InterpMode;
				List.Keys.Add(KeyMode);
			}
		}
		Snapshot.FloatCurveModes.Add(MoveTemp(List));
	}

	for (FRuntimeCurveLinearColor* Curve : GetAllColorCurves(CurveData))
	{
		for (int32 Ch = 0; Ch < 4; ++Ch)
		{
			FTODSingleCurveModeList List;
			const FRichCurve& Rich = Curve->ColorCurves[Ch];
			for (auto It = Rich.GetKeyIterator(); It; ++It)
			{
				FTODCurveKeyMode KeyMode;
				KeyMode.Time = It->Time;
				KeyMode.InterpMode = It->InterpMode;
				List.Keys.Add(KeyMode);
			}
			Snapshot.ColorCurveModes.Add(MoveTemp(List));
		}
	}

	return Snapshot;
}

void FTODCurveEvaluator::RestoreInterpModes(UTODCurveContainer* CurveData, const FTODCurveDataModeSnapshot& Snapshot)
{
	if (!CurveData) return;

	auto ApplyToRichCurve = [](FRichCurve* Rich, const FTODSingleCurveModeList& List)
		{
			if (!Rich) return;
			for (const FTODCurveKeyMode& KeyMode : List.Keys)
			{
				const FKeyHandle Handle = Rich->FindKey(KeyMode.Time, TODBoundaryTolerance);
				if (Rich->IsKeyHandleValid(Handle))
				{
					Rich->SetKeyInterpMode(Handle, KeyMode.InterpMode);
				}
			}
		};

	TArray<FRuntimeFloatCurve*> FloatCurves = GetAllFloatCurves(CurveData);
	for (int32 i = 0; i < FloatCurves.Num() && i < Snapshot.FloatCurveModes.Num(); ++i)
	{
		ApplyToRichCurve(FloatCurves[i]->GetRichCurve(), Snapshot.FloatCurveModes[i]);
	}

	TArray<FRuntimeCurveLinearColor*> ColorCurves = GetAllColorCurves(CurveData);
	int32 ColorListIdx = 0;
	for (FRuntimeCurveLinearColor* Curve : ColorCurves)
	{
		for (int32 Ch = 0; Ch < 4; ++Ch, ++ColorListIdx)
		{
			if (Snapshot.ColorCurveModes.IsValidIndex(ColorListIdx))
			{
				ApplyToRichCurve(&Curve->ColorCurves[Ch], Snapshot.ColorCurveModes[ColorListIdx]);
			}
		}
	}
}

void FTODCurveEvaluator::ApplyPPVBlending(ATODManager* Owner, float CurrentTime)
{
	if (!Owner || !IsValid(Owner->RuntimePPVComponent)) return;

	Owner->CachedPPVBlendData.RemoveAll([](const FTODPPVEntry& Entry) { return !Entry.PPV.IsValid(); });
	const TArray<FTODPPVEntry>& ValidPPVs = Owner->CachedPPVBlendData;

	const int32 Num = ValidPPVs.Num();
	if (Num == 0)
	{
		// No slot has a PPV: reset the runtime post process component
		Owner->RuntimePPVComponent->bEnabled = false;
		Owner->RuntimePPVComponent->BlendWeight = 0.0f;
		Owner->RuntimePPVComponent->Settings = FPostProcessSettings();
		return;
	}

	// Source PPVs are read-only here. Their BlendWeight is zeroed once in RebuildPPVCache (bake),
	// not written every frame.

	// Only one PPV: full copy (keeps every setting), then compensation curves.
	if (Num == 1)
	{
		const APostProcessVolume* OnlyPPV = ValidPPVs[0].PPV.Get();
		if (!OnlyPPV) return;

		Owner->RuntimePPVComponent->bEnabled = true;
		Owner->RuntimePPVComponent->bUnbound = true;
		Owner->RuntimePPVComponent->Priority = 1.0f;
		Owner->RuntimePPVComponent->BlendWeight = 1.0f;
		Owner->RuntimePPVComponent->Settings = OnlyPPV->Settings;

		ApplyPPVCompensation(Owner, CurrentTime);
		return;
	}

	const float SafeTime = NormalizeTODTimeForBake(CurrentTime);

	int32 PrevIndex = Num - 1;
	int32 NextIndex = 0;

	for (int32 i = 0; i < Num; ++i)
	{
		if (SafeTime < ValidPPVs[i].Time)
		{
			NextIndex = i;
			PrevIndex = (i == 0) ? (Num - 1) : (i - 1);
			break;
		}
	}

	if (SafeTime >= ValidPPVs[Num - 1].Time)
	{
		PrevIndex = Num - 1;
		NextIndex = 0;
	}

	// The cache has no 24h entry, so midnight is crossed by wrapping Range/Elapsed below.
	float PrevTime = ValidPPVs[PrevIndex].Time;
	float NextTime = ValidPPVs[NextIndex].Time;

	float Range = NextTime - PrevTime;
	while (Range <= 0.0f) Range += TODHours;

	float Elapsed = SafeTime - PrevTime;
	while (Elapsed < 0.0f) Elapsed += TODHours;

	const float Alpha = FMath::Clamp(Elapsed / Range, 0.0f, 1.0f);

	// Optional ease-in/ease-out of the blend. SmoothStep keeps 0 -> 0, 0.5 -> 0.5 and 1 -> 1, so the
	// slot values and the midpoint switch of non-interpolated settings are unchanged.
	const float BlendAlpha = Owner->bSmoothPostProcessBlend ? FMath::SmoothStep(0.0f, 1.0f, Alpha) : Alpha;

	const APostProcessVolume* PrevPPV = ValidPPVs[PrevIndex].PPV.Get();
	const APostProcessVolume* NextPPV = ValidPPVs[NextIndex].PPV.Get();

	if (!PrevPPV || !NextPPV) return;

	Owner->RuntimePPVComponent->bEnabled = true;
	Owner->RuntimePPVComponent->bUnbound = true;
	Owner->RuntimePPVComponent->Priority = 1.0f;
	Owner->RuntimePPVComponent->BlendWeight = 1.0f;

	// Start from a full copy of the nearer volume so every setting that is not interpolated below
	// (exposure method, LUT, GI/reflection method, bloom method, ...) is kept instead of being reset
	// to engine defaults. Non-interpolated values switch at Alpha = 0.5.
	Owner->RuntimePPVComponent->Settings = (Alpha < 0.5f) ? PrevPPV->Settings : NextPPV->Settings;
	BlendWeightedBlendables(Owner->RuntimePPVComponent->Settings, PrevPPV->Settings, NextPPV->Settings, BlendAlpha);

#define LERP_PPV(Prop) \
	{ \
		const bool bPrevOverride = PrevPPV->Settings.bOverride_##Prop; \
		const bool bNextOverride = NextPPV->Settings.bOverride_##Prop; \
		Owner->RuntimePPVComponent->Settings.bOverride_##Prop = bPrevOverride || bNextOverride; \
		if (bPrevOverride || bNextOverride) \
		{ \
			const auto PrevVal = bPrevOverride ? PrevPPV->Settings.Prop : NextPPV->Settings.Prop; \
			const auto NextVal = bNextOverride ? NextPPV->Settings.Prop : PrevPPV->Settings.Prop; \
			Owner->RuntimePPVComponent->Settings.Prop = FMath::Lerp(PrevVal, NextVal, BlendAlpha); \
		} \
	}

#define LERP_VEC4_PPV(Prop) LERP_PPV(Prop)

#define LERP_COLOR_PPV(Prop) \
	{ \
		const bool bPrevOverride = PrevPPV->Settings.bOverride_##Prop; \
		const bool bNextOverride = NextPPV->Settings.bOverride_##Prop; \
		Owner->RuntimePPVComponent->Settings.bOverride_##Prop = bPrevOverride || bNextOverride; \
		if (bPrevOverride || bNextOverride) \
		{ \
			const auto PrevVal = bPrevOverride ? PrevPPV->Settings.Prop : NextPPV->Settings.Prop; \
			const auto NextVal = bNextOverride ? NextPPV->Settings.Prop : PrevPPV->Settings.Prop; \
			Owner->RuntimePPVComponent->Settings.Prop = FMath::Lerp(PrevVal, NextVal, BlendAlpha); \
		} \
	}

	// Exposure / EV100
	LERP_PPV(AutoExposureMinBrightness);
	LERP_PPV(AutoExposureMaxBrightness);
	LERP_PPV(AutoExposureBias);
	LERP_PPV(AutoExposureSpeedUp);
	LERP_PPV(AutoExposureSpeedDown);

	// Bloom
	LERP_PPV(BloomIntensity);
	LERP_PPV(BloomThreshold);
	LERP_PPV(BloomSizeScale);
	LERP_PPV(BloomConvolutionIntensity);

	// White Balance
	LERP_PPV(WhiteTemp);
	LERP_PPV(WhiteTint);

	// Color Grading
	LERP_VEC4_PPV(ColorSaturation);
	LERP_VEC4_PPV(ColorContrast);
	LERP_VEC4_PPV(ColorGamma);
	LERP_VEC4_PPV(ColorGain);
	LERP_VEC4_PPV(ColorOffset);

	// Shadows
	LERP_VEC4_PPV(ColorSaturationShadows);
	LERP_VEC4_PPV(ColorContrastShadows);
	LERP_VEC4_PPV(ColorGammaShadows);
	LERP_VEC4_PPV(ColorGainShadows);
	LERP_VEC4_PPV(ColorOffsetShadows);

	// Midtones
	LERP_VEC4_PPV(ColorSaturationMidtones);
	LERP_VEC4_PPV(ColorContrastMidtones);
	LERP_VEC4_PPV(ColorGammaMidtones);
	LERP_VEC4_PPV(ColorGainMidtones);
	LERP_VEC4_PPV(ColorOffsetMidtones);

	// Highlights
	LERP_VEC4_PPV(ColorSaturationHighlights);
	LERP_VEC4_PPV(ColorContrastHighlights);
	LERP_VEC4_PPV(ColorGammaHighlights);
	LERP_VEC4_PPV(ColorGainHighlights);
	LERP_VEC4_PPV(ColorOffsetHighlights);

	// Lens & Effects
	LERP_PPV(VignetteIntensity);
	LERP_PPV(FilmGrainIntensity);
	LERP_PPV(FilmGrainTexelSize);
	LERP_PPV(SceneFringeIntensity);
	LERP_PPV(LensFlareIntensity);
	LERP_PPV(AmbientOcclusionIntensity);
	LERP_PPV(IndirectLightingIntensity);
	LERP_PPV(MotionBlurAmount);

	// Indirect Color
	LERP_COLOR_PPV(IndirectLightingColor);

	// Lumen
	LERP_PPV(LumenSceneLightingQuality);
	LERP_PPV(LumenSceneDetail);

	// Depth of Field
	LERP_PPV(DepthOfFieldFocalDistance);
	LERP_PPV(DepthOfFieldFstop);
	LERP_PPV(DepthOfFieldMinFstop);
	LERP_PPV(DepthOfFieldSensorWidth);
	LERP_PPV(DepthOfFieldDepthBlurAmount);
	LERP_PPV(DepthOfFieldDepthBlurRadius);

	// Local Exposure / Film Tonemapper
	LERP_PPV(LocalExposureHighlightContrastScale);
	LERP_PPV(LocalExposureShadowContrastScale);
	LERP_PPV(LocalExposureDetailStrength);
	LERP_PPV(LocalExposureMiddleGreyBias);
	LERP_PPV(FilmSlope);
	LERP_PPV(FilmToe);
	LERP_PPV(FilmShoulder);
	LERP_PPV(FilmBlackClip);
	LERP_PPV(FilmWhiteClip);

	// Lens flare / other lens effects
	LERP_PPV(LensFlareBokehSize);
	LERP_PPV(LensFlareThreshold);
	LERP_COLOR_PPV(LensFlareTint);

	// Film grain (extended)
	LERP_PPV(FilmGrainIntensityShadows);
	LERP_PPV(FilmGrainIntensityMidtones);
	LERP_PPV(FilmGrainIntensityHighlights);
	LERP_PPV(FilmGrainShadowsMax);
	LERP_PPV(FilmGrainHighlightsMin);
	LERP_PPV(FilmGrainHighlightsMax);

	// Scene Color / Chromatic Aberration
	LERP_COLOR_PPV(SceneColorTint);
	LERP_PPV(ChromaticAberrationStartOffset);

	// Color grading ranges / misc
	LERP_PPV(ColorCorrectionShadowsMax);
	LERP_PPV(ColorCorrectionHighlightsMin);
	LERP_PPV(ColorCorrectionHighlightsMax);
	LERP_PPV(BlueCorrection);
	LERP_PPV(ExpandGamut);
	LERP_PPV(ToneCurveAmount);

	// Bloom kernel (Standard method)
	LERP_PPV(Bloom1Size);
	LERP_PPV(Bloom2Size);
	LERP_PPV(Bloom3Size);
	LERP_PPV(Bloom4Size);
	LERP_PPV(Bloom5Size);
	LERP_PPV(Bloom6Size);
	LERP_COLOR_PPV(Bloom1Tint);
	LERP_COLOR_PPV(Bloom2Tint);
	LERP_COLOR_PPV(Bloom3Tint);
	LERP_COLOR_PPV(Bloom4Tint);
	LERP_COLOR_PPV(Bloom5Tint);
	LERP_COLOR_PPV(Bloom6Tint);

	// Ambient occlusion details
	LERP_PPV(AmbientOcclusionRadius);
	LERP_PPV(AmbientOcclusionStaticFraction);
	LERP_PPV(AmbientOcclusionBias);
	LERP_PPV(AmbientOcclusionPower);
	LERP_PPV(AmbientOcclusionFadeDistance);
	LERP_PPV(AmbientOcclusionFadeRadius);

	// Screen Space Reflection
	LERP_PPV(ScreenSpaceReflectionIntensity);

	// Local exposure (extra)
	LERP_PPV(LocalExposureBlurredLuminanceBlend);

	// Motion blur (extra)
	LERP_PPV(MotionBlurMax);

#undef LERP_PPV
#undef LERP_VEC4_PPV
#undef LERP_COLOR_PPV

	ApplyPPVCompensation(Owner, CurrentTime);
}

void FTODCurveEvaluator::RebuildPPVCache(ATODManager* Owner)
{
	if (!Owner) return;

	// No 24h boundary entry here: ApplyPPVBlending wraps around midnight on its own, and a
	// single PPV must take the Num == 1 full-copy path.
	const TArray<FTODMasterData> Canonical = BuildCanonicalTODData(Owner->TOD_DataArray, /*bRequireValidPPV=*/true);

	TArray<FTODPPVEntry> ValidPPVs;
	ValidPPVs.Reserve(Canonical.Num());
	for (const FTODMasterData& Data : Canonical)
	{
		FTODPPVEntry Entry;
		Entry.Time = Data.Time;
		Entry.PPV = Data.PPV.Get();
		ValidPPVs.Add(Entry);
	}

	// Volumes that were used by a slot but no longer are: give them back their default weight
	// (only if they still carry the 0 weight we set), so they do not stay as "dead" volumes.
	for (const FTODPPVEntry& OldEntry : Owner->CachedPPVBlendData)
	{
		APostProcessVolume* OldPPV = OldEntry.PPV.Get();
		if (!OldPPV) continue;

		const bool bStillUsed = ValidPPVs.ContainsByPredicate(
			[OldPPV](const FTODPPVEntry& Entry) { return Entry.PPV.Get() == OldPPV; });
		if (!bStillUsed && OldPPV->BlendWeight == 0.0f)
		{
			SetSourcePPVBlendWeight(OldPPV, 1.0f);
		}
	}

	// Slot volumes are only data sources: the blended result is rendered by RuntimePPVComponent,
	// so the sources must not contribute on their own. Written only when different.
	for (const FTODPPVEntry& Entry : ValidPPVs)
	{
		SetSourcePPVBlendWeight(Entry.PPV.Get(), 0.0f);
	}

	Owner->CachedPPVBlendData = MoveTemp(ValidPPVs);
}

void FTODCurveEvaluator::BakeTODCurves(ATODManager* Owner)
{
	if (!Owner)
	{
		return;
	}

	// Curves are about to change: the next UpdateTOD must re-evaluate even at the same time.
	// (ATODManager::BakeTODCurves() also resets the applied-state cache after this returns.)
	Owner->LastEvaluatedTime = -1.0f;

	if (!Owner->CurveData)
	{
		return;
	}

	Owner->FindComponents();
	RebuildPPVCache(Owner);

	// Curve pointers inside the container (same order as the graph sync bindings)
	TArray<FRuntimeFloatCurve*> FloatCurves = GetAllFloatCurves(Owner->CurveData);
	TArray<FRuntimeCurveLinearColor*> ColorCurves = GetAllColorCurves(Owner->CurveData);

	FTODCurveDataModeSnapshot PreviousModes;
	if (!Owner->bApplyPresetCurveModesOnNextBake)
	{
		PreviousModes = CaptureInterpModes(Owner->CurveData);
	}

	for (FRuntimeFloatCurve* Curve : FloatCurves) { UTODCurveFunctionLibrary::ClearRuntimeFloatCurve(*Curve); }
	for (FRuntimeCurveLinearColor* Curve : ColorCurves) { UTODCurveFunctionLibrary::ClearRuntimeColorCurve(*Curve); }

	if (Owner->TOD_DataArray.Num() == 0) return;

	TArray<FString> DroppedNames;
	TArray<FTODMasterData> SortedCopy =
		BuildCanonicalTODData(Owner->TOD_DataArray, false, &DroppedNames);
	if (SortedCopy.Num() == 0) return;

	// With a 0h slot the day is closed by copying it to 24h (unchanged behaviour).
	// Without one, virtual 0h/24h keys are interpolated across midnight after the slot keys are added.
	const bool bHasZeroHour = HasZeroHourSlot(SortedCopy);
	const float FirstSlotTime = SortedCopy[0].Time;
	const float LastSlotTime = SortedCopy.Last().Time;
	if (bHasZeroHour)
	{
		AddTwentyFourBoundaryFromEarliest(SortedCopy);
	}

	if (DroppedNames.Num() > 0)
	{
		const FText DuplicateMessage = FText::Format(
			FText::FromString(TEXT("Time Slots with a duplicate time were skipped: {0}. Give each slot a different Time.")),
			FText::FromString(FString::Join(DroppedNames, TEXT(", "))));
		UE_LOG(LogFluidTOD, Warning, TEXT("%s (%s)"), *DuplicateMessage.ToString(), *Owner->GetActorNameOrLabel());

#if WITH_EDITOR
		// Only a bake caused by the user's own edit shows a toast; construction, undo, preset load
		// and console bakes only log.
		if (Owner->bNotifyOnNextBake)
		{
			FluidTOD::ShowThrottledNotification(DuplicateMessage, TEXT("FluidTOD.DuplicateSlotTime"), 2.0f, 5.0f);
		}
#endif
	}

	for (const FTODMasterData& Data : SortedCopy)
	{
		float T = Data.Time;

		float FinalSunIntensity = (Data.ActiveLightMode != ETODDirectionalLightType::MoonOnly) ? Data.Sun_Settings.Intensity : 0.0f;
		float FinalMoonIntensity = (Data.ActiveLightMode != ETODDirectionalLightType::SunOnly) ? Data.Moon_Settings.Intensity : 0.0f;

		// Sun
		UTODCurveFunctionLibrary::AddKeyToRuntimeFloatCurve(Owner->CurveData->SunCurves.IntensityCurve, T, FinalSunIntensity);
		UTODCurveFunctionLibrary::AddKeyToRuntimeFloatCurve(Owner->CurveData->SunCurves.SourceAngleCurve, T, Data.Sun_Settings.Source_Angle);
		UTODCurveFunctionLibrary::AddKeyToRuntimeFloatCurve(Owner->CurveData->SunCurves.SourceSoftAngleCurve, T, Data.Sun_Settings.Source_Soft_Angle);
		UTODCurveFunctionLibrary::AddKeyToRuntimeFloatCurve(Owner->CurveData->SunCurves.IndirectIntensityCurve, T, Data.Sun_Settings.Indirect_Light_Intensity);
		UTODCurveFunctionLibrary::AddKeyToRuntimeColorCurve(Owner->CurveData->SunCurves.LightColorCurve, T, Data.Sun_Settings.Light_Color);

		// Moon
		UTODCurveFunctionLibrary::AddKeyToRuntimeFloatCurve(Owner->CurveData->MoonCurves.IntensityCurve, T, FinalMoonIntensity);
		UTODCurveFunctionLibrary::AddKeyToRuntimeFloatCurve(Owner->CurveData->MoonCurves.SourceAngleCurve, T, Data.Moon_Settings.Source_Angle);
		UTODCurveFunctionLibrary::AddKeyToRuntimeFloatCurve(Owner->CurveData->MoonCurves.SourceSoftAngleCurve, T, Data.Moon_Settings.Source_Soft_Angle);
		UTODCurveFunctionLibrary::AddKeyToRuntimeFloatCurve(Owner->CurveData->MoonCurves.IndirectIntensityCurve, T, Data.Moon_Settings.Indirect_Light_Intensity);
		UTODCurveFunctionLibrary::AddKeyToRuntimeColorCurve(Owner->CurveData->MoonCurves.LightColorCurve, T, Data.Moon_Settings.Light_Color);

		float TargetMoonScale = (Data.ActiveLightMode == ETODDirectionalLightType::SunOnly) ? 0.0f : Data.Moon_Settings.Moon_Source_Scale;
		UTODCurveFunctionLibrary::AddKeyToRuntimeFloatCurve(Owner->CurveData->MoonCurves.SourceScaleCurve, T, TargetMoonScale);

		float TargetMoonEmissive = (Data.ActiveLightMode == ETODDirectionalLightType::SunOnly) ? 0.0f : Data.Moon_Settings.Moon_Source_Emissive_Intensity;
		UTODCurveFunctionLibrary::AddKeyToRuntimeFloatCurve(Owner->CurveData->MoonCurves.SourceEmissiveIntensityCurve, T, TargetMoonEmissive);

		float TargetMoonGlowScale = (Data.ActiveLightMode == ETODDirectionalLightType::SunOnly) ? 0.0f : Data.Moon_Settings.Moon_Glow_Scale;
		UTODCurveFunctionLibrary::AddKeyToRuntimeFloatCurve(Owner->CurveData->MoonCurves.GlowScaleCurve, T, TargetMoonGlowScale);

		float TargetMoonGlowEmissive = (Data.ActiveLightMode == ETODDirectionalLightType::SunOnly) ? 0.0f : Data.Moon_Settings.Moon_Glow_Emissive_Intensity;
		UTODCurveFunctionLibrary::AddKeyToRuntimeFloatCurve(Owner->CurveData->MoonCurves.GlowEmissiveIntensityCurve, T, TargetMoonGlowEmissive);

		// SkyLight
		UTODCurveFunctionLibrary::AddKeyToRuntimeFloatCurve(Owner->CurveData->SkyLightCurves.IntensityCurve, T, Data.SkyLight_Settings.Sky_Light_Intensity);
		UTODCurveFunctionLibrary::AddKeyToRuntimeFloatCurve(Owner->CurveData->SkyLightCurves.IndirectIntensityCurve, T, Data.SkyLight_Settings.Sky_Indirect_Lighting_Intensity);
		UTODCurveFunctionLibrary::AddKeyToRuntimeFloatCurve(Owner->CurveData->SkyLightCurves.VolumetricScatteringIntensityCurve, T, Data.SkyLight_Settings.Sky_Volumetric_Scattering_Intensity);
		UTODCurveFunctionLibrary::AddKeyToRuntimeColorCurve(Owner->CurveData->SkyLightCurves.LightColorCurve, T, Data.SkyLight_Settings.Sky_Light_Color);
		UTODCurveFunctionLibrary::AddKeyToRuntimeFloatCurve(Owner->CurveData->SkyLightCurves.TextureEmissiveIntensityCurve, T, Data.SkyLight_Settings.SkyDome_Texture_Emissive_Intensity);
		UTODCurveFunctionLibrary::AddKeyToRuntimeFloatCurve(Owner->CurveData->SkyLightCurves.StarEmissiveIntensityCurve, T, Data.SkyLight_Settings.Star_Emissive_Intensity);

		// Fog
		UTODCurveFunctionLibrary::AddKeyToRuntimeFloatCurve(Owner->CurveData->FogCurves.DensityCurve, T, Data.Fog_Settings.Fog_Density);
		UTODCurveFunctionLibrary::AddKeyToRuntimeFloatCurve(Owner->CurveData->FogCurves.HeightFalloffCurve, T, Data.Fog_Settings.Fog_Height_Falloff);
		UTODCurveFunctionLibrary::AddKeyToRuntimeColorCurve(Owner->CurveData->FogCurves.InscatteringColorCurve, T, Data.Fog_Settings.Fog_Inscattering_Color);
		UTODCurveFunctionLibrary::AddKeyToRuntimeColorCurve(Owner->CurveData->FogCurves.DirectionalColorCurve, T, Data.Fog_Settings.Fog_Directional_Inscattering);

		// SkyAtmosphere
		UTODCurveFunctionLibrary::AddKeyToRuntimeFloatCurve(Owner->CurveData->SkyAtmosphereCurves.MieScatteringScaleCurve, T, Data.SkyAtmosphere_Settings.Mie_Scattering_Scale);
		UTODCurveFunctionLibrary::AddKeyToRuntimeFloatCurve(Owner->CurveData->SkyAtmosphereCurves.RayleighScatteringScaleCurve, T, Data.SkyAtmosphere_Settings.Rayleigh_Scattering_Scale);
		UTODCurveFunctionLibrary::AddKeyToRuntimeFloatCurve(Owner->CurveData->SkyAtmosphereCurves.AerialPerspectiveDistanceScaleCurve, T, Data.SkyAtmosphere_Settings.Aerial_Perspective_Distance_Scale);
		UTODCurveFunctionLibrary::AddKeyToRuntimeColorCurve(Owner->CurveData->SkyAtmosphereCurves.MieScatteringColorCurve, T, Data.SkyAtmosphere_Settings.Mie_Scattering_Color);
		UTODCurveFunctionLibrary::AddKeyToRuntimeColorCurve(Owner->CurveData->SkyAtmosphereCurves.AbsorptionColorCurve, T, Data.SkyAtmosphere_Settings.Absorption_Color);
		UTODCurveFunctionLibrary::AddKeyToRuntimeColorCurve(Owner->CurveData->SkyAtmosphereCurves.SkyLuminanceFactorCurve, T, Data.SkyAtmosphere_Settings.Sky_Luminance_Factor);
	}

	if (!bHasZeroHour)
	{
		for (FRuntimeFloatCurve* Curve : FloatCurves) { AddCircularBoundaryKeys(Curve->GetRichCurve(), FirstSlotTime, LastSlotTime); }
		for (FRuntimeCurveLinearColor* Curve : ColorCurves)
		{
			for (int32 i = 0; i < 4; ++i) { AddCircularBoundaryKeys(&Curve->ColorCurves[i], FirstSlotTime, LastSlotTime); }
		}
	}

	// Restore per-key InterpMode
	if (Owner->bApplyPresetCurveModesOnNextBake && IsValid(Owner->LoadPreset))
	{
		RestoreInterpModes(Owner->CurveData, Owner->LoadPreset->CurveInterpModes);
		Owner->bApplyPresetCurveModesOnNextBake = false;
	}
	else
	{
		RestoreInterpModes(Owner->CurveData, PreviousModes);
	}

	for (FRuntimeFloatCurve* Curve : FloatCurves) { UTODCurveFunctionLibrary::SealTODCurveFor24Hours(*Curve); }
	for (FRuntimeCurveLinearColor* Curve : ColorCurves) { UTODCurveFunctionLibrary::SealColorCurveFor24Hours(*Curve); }

	// Keep the 0h/24h boundary keys on the same InterpMode
	for (FRuntimeFloatCurve* Curve : FloatCurves) { MirrorBoundaryInterpMode(Curve->GetRichCurve()); }
	for (FRuntimeCurveLinearColor* Curve : ColorCurves)
	{
		for (int32 i = 0; i < 4; ++i) { MirrorBoundaryInterpMode(&Curve->ColorCurves[i]); }
	}

	for (FRuntimeFloatCurve* Curve : FloatCurves)
	{
		FixCyclicSeamTangents(Curve->GetRichCurve());
	}
	for (FRuntimeCurveLinearColor* Curve : ColorCurves)
	{
		for (int32 i = 0; i < 4; ++i)
		{
			FixCyclicSeamTangents(&Curve->ColorCurves[i]);
		}
	}
}

void FTODCurveEvaluator::GetTODSettingsAtTime(
	ATODManager* Owner,
	float InTime,
	FTODSunMoonSettings& OutSun,
	FTODMoonSettings& OutMoon,
	FTODSkyLightSettings& OutSkyLight,
	FTODFogSettings& OutFog,
	FTODSkyAtmosphereSettings& OutSkyAtmosphere)
{
	if (!Owner || !Owner->CurveData) return;

	const float SafeTime = NormalizeTODTimeForBake(InTime);
	const UTODCurveContainer& C = *Owner->CurveData;

	// ===== Sun =====
	OutSun.Intensity = EvalCurveOrDefault(C.SunCurves.IntensityCurve, SafeTime, OutSun.Intensity);
	OutSun.Source_Angle = EvalCurveOrDefault(C.SunCurves.SourceAngleCurve, SafeTime, OutSun.Source_Angle);
	OutSun.Source_Soft_Angle = EvalCurveOrDefault(C.SunCurves.SourceSoftAngleCurve, SafeTime, OutSun.Source_Soft_Angle);
	OutSun.Indirect_Light_Intensity = EvalCurveOrDefault(C.SunCurves.IndirectIntensityCurve, SafeTime, OutSun.Indirect_Light_Intensity);
	OutSun.Light_Color = C.SunCurves.LightColorCurve.GetLinearColorValue(SafeTime);

	// ===== Moon =====
	OutMoon.Intensity = EvalCurveOrDefault(C.MoonCurves.IntensityCurve, SafeTime, OutMoon.Intensity);
	OutMoon.Source_Angle = EvalCurveOrDefault(C.MoonCurves.SourceAngleCurve, SafeTime, OutMoon.Source_Angle);
	OutMoon.Source_Soft_Angle = EvalCurveOrDefault(C.MoonCurves.SourceSoftAngleCurve, SafeTime, OutMoon.Source_Soft_Angle);
	OutMoon.Indirect_Light_Intensity = EvalCurveOrDefault(C.MoonCurves.IndirectIntensityCurve, SafeTime, OutMoon.Indirect_Light_Intensity);
	OutMoon.Moon_Source_Scale = EvalCurveOrDefault(C.MoonCurves.SourceScaleCurve, SafeTime, OutMoon.Moon_Source_Scale);
	OutMoon.Moon_Source_Emissive_Intensity = EvalCurveOrDefault(C.MoonCurves.SourceEmissiveIntensityCurve, SafeTime, OutMoon.Moon_Source_Emissive_Intensity);
	OutMoon.Moon_Glow_Scale = EvalCurveOrDefault(C.MoonCurves.GlowScaleCurve, SafeTime, OutMoon.Moon_Glow_Scale);
	OutMoon.Moon_Glow_Emissive_Intensity = EvalCurveOrDefault(C.MoonCurves.GlowEmissiveIntensityCurve, SafeTime, OutMoon.Moon_Glow_Emissive_Intensity);
	OutMoon.Light_Color = C.MoonCurves.LightColorCurve.GetLinearColorValue(SafeTime);

	// ===== SkyLight =====
	OutSkyLight.Sky_Light_Intensity = EvalCurveOrDefault(C.SkyLightCurves.IntensityCurve, SafeTime, OutSkyLight.Sky_Light_Intensity);
	OutSkyLight.Sky_Indirect_Lighting_Intensity = EvalCurveOrDefault(C.SkyLightCurves.IndirectIntensityCurve, SafeTime, OutSkyLight.Sky_Indirect_Lighting_Intensity);
	OutSkyLight.Sky_Volumetric_Scattering_Intensity = EvalCurveOrDefault(C.SkyLightCurves.VolumetricScatteringIntensityCurve, SafeTime, OutSkyLight.Sky_Volumetric_Scattering_Intensity);
	OutSkyLight.SkyDome_Texture_Emissive_Intensity = EvalCurveOrDefault(C.SkyLightCurves.TextureEmissiveIntensityCurve, SafeTime, OutSkyLight.SkyDome_Texture_Emissive_Intensity);
	OutSkyLight.Star_Emissive_Intensity = EvalCurveOrDefault(C.SkyLightCurves.StarEmissiveIntensityCurve, SafeTime, OutSkyLight.Star_Emissive_Intensity);
	OutSkyLight.Sky_Light_Color = C.SkyLightCurves.LightColorCurve.GetLinearColorValue(SafeTime);

	// ===== Fog =====
	OutFog.Fog_Density = EvalCurveOrDefault(C.FogCurves.DensityCurve, SafeTime, OutFog.Fog_Density);
	OutFog.Fog_Height_Falloff = EvalCurveOrDefault(C.FogCurves.HeightFalloffCurve, SafeTime, OutFog.Fog_Height_Falloff);
	OutFog.Fog_Inscattering_Color = C.FogCurves.InscatteringColorCurve.GetLinearColorValue(SafeTime);
	OutFog.Fog_Directional_Inscattering = C.FogCurves.DirectionalColorCurve.GetLinearColorValue(SafeTime);

	// ===== Atmosphere =====
	OutSkyAtmosphere.Mie_Scattering_Scale = EvalCurveOrDefault(C.SkyAtmosphereCurves.MieScatteringScaleCurve, SafeTime, OutSkyAtmosphere.Mie_Scattering_Scale);
	OutSkyAtmosphere.Rayleigh_Scattering_Scale = EvalCurveOrDefault(C.SkyAtmosphereCurves.RayleighScatteringScaleCurve, SafeTime, OutSkyAtmosphere.Rayleigh_Scattering_Scale);
	OutSkyAtmosphere.Aerial_Perspective_Distance_Scale = EvalCurveOrDefault(C.SkyAtmosphereCurves.AerialPerspectiveDistanceScaleCurve, SafeTime, OutSkyAtmosphere.Aerial_Perspective_Distance_Scale);
	OutSkyAtmosphere.Mie_Scattering_Color = C.SkyAtmosphereCurves.MieScatteringColorCurve.GetLinearColorValue(SafeTime);
	OutSkyAtmosphere.Absorption_Color = C.SkyAtmosphereCurves.AbsorptionColorCurve.GetLinearColorValue(SafeTime);
	OutSkyAtmosphere.Sky_Luminance_Factor = C.SkyAtmosphereCurves.SkyLuminanceFactorCurve.GetLinearColorValue(SafeTime);
}

float FTODCurveEvaluator::GetMoonGlowScaleAtTime(const ATODManager* Owner, float InTime)
{
	if (!Owner || !Owner->CurveData) return 0.0f;
	return EvalCurveOrDefault(Owner->CurveData->MoonCurves.GlowScaleCurve, NormalizeTODTimeForBake(InTime), 0.0f);
}

float FTODCurveEvaluator::GetMoonSourceScaleAtTime(const ATODManager* Owner, float InTime)
{
	if (!Owner || !Owner->CurveData) return 0.0f;
	return EvalCurveOrDefault(Owner->CurveData->MoonCurves.SourceScaleCurve, NormalizeTODTimeForBake(InTime), 0.0f);
}

float FTODCurveEvaluator::GetMoonIntensity(const ATODManager* Owner, float InTime)
{
	if (!Owner || !Owner->CurveData) return 0.0f;
	return EvalCurveOrDefault(Owner->CurveData->MoonCurves.IntensityCurve, NormalizeTODTimeForBake(InTime), 0.0f);
}

float FTODCurveEvaluator::GetSunIntensity(const ATODManager* Owner, float InTime)
{
	if (!Owner || !Owner->CurveData) return 0.0f;
	return EvalCurveOrDefault(Owner->CurveData->SunCurves.IntensityCurve, NormalizeTODTimeForBake(InTime), 0.0f);
}

// ============================================================================
// Editor-only code
// ============================================================================

#if WITH_EDITOR

TArray<TPair<float, float>> FTODCurveEvaluator::SnapshotFloatCurve(const FRuntimeFloatCurve& Curve)
{
	TArray<TPair<float, float>> Keys;
	if (const FRichCurve* Rich = Curve.GetRichCurveConst())
	{
		for (auto It = Rich->GetKeyIterator(); It; ++It)
		{
			Keys.Add(TPair<float, float>(It->Time, It->Value));
		}
	}
	return Keys;
}

TArray<TArray<TPair<float, float>>> FTODCurveEvaluator::SnapshotColorCurve(const FRuntimeCurveLinearColor& Curve)
{
	TArray<TArray<TPair<float, float>>> Channels;
	Channels.SetNum(4);
	for (int32 i = 0; i < 4; ++i)
	{
		for (auto It = Curve.ColorCurves[i].GetKeyIterator(); It; ++It)
		{
			Channels[i].Add(TPair<float, float>(It->Time, It->Value));
		}
	}
	return Channels;
}

namespace
{
	using FTODFieldSetter = TFunction<void(FTODMasterData&, float)>;
	using FTODFieldGetter = TFunction<float(const FTODMasterData&)>;

	// Returns true when Bake writes a forced 0 for this (slot, curve) instead of the slot value
	// (e.g. Sun intensity of a MoonOnly slot). Such keys must never be written back to the data.
	using FTODFieldMask = bool(*)(const FTODMasterData&);

	bool NeverMasked(const FTODMasterData&) { return false; }
	bool MaskedWhenMoonOnly(const FTODMasterData& D) { return D.ActiveLightMode == ETODDirectionalLightType::MoonOnly; }
	bool MaskedWhenSunOnly(const FTODMasterData& D) { return D.ActiveLightMode == ETODDirectionalLightType::SunOnly; }

	struct FTODFloatBinding
	{
		FTODFieldSetter Setter;
		FTODFieldGetter Getter;
		FTODFieldMask IsMasked = &NeverMasked;
	};

	using FTODColorSetter = TFunction<void(FTODMasterData&, FLinearColor)>;
	using FTODColorGetter = TFunction<FLinearColor(const FTODMasterData&)>;

	struct FTODColorBinding
	{
		FTODColorSetter Setter;
		FTODColorGetter Getter;
	};

	// Same order as GetAllFloatCurves() (Sun 4, Moon 8, SkyLight 5, Fog 2, SkyAtmosphere 3).
	// IsMasked must mirror the ActiveLightMode masking done in BakeTODCurves.
	const TArray<FTODFloatBinding>& GetFloatBindings()
	{
		static const TArray<FTODFloatBinding> Bindings = {
			// Sun
			{ [](FTODMasterData& D, float V) { D.Sun_Settings.Intensity = V; }, [](const FTODMasterData& D) { return D.Sun_Settings.Intensity; }, &MaskedWhenMoonOnly },
			{ [](FTODMasterData& D, float V) { D.Sun_Settings.Source_Angle = V; }, [](const FTODMasterData& D) { return D.Sun_Settings.Source_Angle; } },
			{ [](FTODMasterData& D, float V) { D.Sun_Settings.Source_Soft_Angle = V; }, [](const FTODMasterData& D) { return D.Sun_Settings.Source_Soft_Angle; } },
			{ [](FTODMasterData& D, float V) { D.Sun_Settings.Indirect_Light_Intensity = V; }, [](const FTODMasterData& D) { return D.Sun_Settings.Indirect_Light_Intensity; } },
			// Moon
			{ [](FTODMasterData& D, float V) { D.Moon_Settings.Intensity = V; }, [](const FTODMasterData& D) { return D.Moon_Settings.Intensity; }, &MaskedWhenSunOnly },
			{ [](FTODMasterData& D, float V) { D.Moon_Settings.Source_Angle = V; }, [](const FTODMasterData& D) { return D.Moon_Settings.Source_Angle; } },
			{ [](FTODMasterData& D, float V) { D.Moon_Settings.Source_Soft_Angle = V; }, [](const FTODMasterData& D) { return D.Moon_Settings.Source_Soft_Angle; } },
			{ [](FTODMasterData& D, float V) { D.Moon_Settings.Indirect_Light_Intensity = V; }, [](const FTODMasterData& D) { return D.Moon_Settings.Indirect_Light_Intensity; } },
			{ [](FTODMasterData& D, float V) { D.Moon_Settings.Moon_Source_Scale = V; }, [](const FTODMasterData& D) { return D.Moon_Settings.Moon_Source_Scale; }, &MaskedWhenSunOnly },
			{ [](FTODMasterData& D, float V) { D.Moon_Settings.Moon_Source_Emissive_Intensity = V; }, [](const FTODMasterData& D) { return D.Moon_Settings.Moon_Source_Emissive_Intensity; }, &MaskedWhenSunOnly },
			{ [](FTODMasterData& D, float V) { D.Moon_Settings.Moon_Glow_Scale = V; }, [](const FTODMasterData& D) { return D.Moon_Settings.Moon_Glow_Scale; }, &MaskedWhenSunOnly },
			{ [](FTODMasterData& D, float V) { D.Moon_Settings.Moon_Glow_Emissive_Intensity = V; }, [](const FTODMasterData& D) { return D.Moon_Settings.Moon_Glow_Emissive_Intensity; }, &MaskedWhenSunOnly },
			// SkyLight
			{ [](FTODMasterData& D, float V) { D.SkyLight_Settings.Sky_Light_Intensity = V; }, [](const FTODMasterData& D) { return D.SkyLight_Settings.Sky_Light_Intensity; } },
			{ [](FTODMasterData& D, float V) { D.SkyLight_Settings.Sky_Indirect_Lighting_Intensity = V; }, [](const FTODMasterData& D) { return D.SkyLight_Settings.Sky_Indirect_Lighting_Intensity; } },
			{ [](FTODMasterData& D, float V) { D.SkyLight_Settings.Sky_Volumetric_Scattering_Intensity = V; }, [](const FTODMasterData& D) { return D.SkyLight_Settings.Sky_Volumetric_Scattering_Intensity; } },
			{ [](FTODMasterData& D, float V) { D.SkyLight_Settings.SkyDome_Texture_Emissive_Intensity = V; }, [](const FTODMasterData& D) { return D.SkyLight_Settings.SkyDome_Texture_Emissive_Intensity; } },
			{ [](FTODMasterData& D, float V) { D.SkyLight_Settings.Star_Emissive_Intensity = V; }, [](const FTODMasterData& D) { return D.SkyLight_Settings.Star_Emissive_Intensity; } },
			// Fog
			{ [](FTODMasterData& D, float V) { D.Fog_Settings.Fog_Density = V; }, [](const FTODMasterData& D) { return D.Fog_Settings.Fog_Density; } },
			{ [](FTODMasterData& D, float V) { D.Fog_Settings.Fog_Height_Falloff = V; }, [](const FTODMasterData& D) { return D.Fog_Settings.Fog_Height_Falloff; } },
			// SkyAtmosphere
			{ [](FTODMasterData& D, float V) { D.SkyAtmosphere_Settings.Mie_Scattering_Scale = V; }, [](const FTODMasterData& D) { return D.SkyAtmosphere_Settings.Mie_Scattering_Scale; } },
			{ [](FTODMasterData& D, float V) { D.SkyAtmosphere_Settings.Rayleigh_Scattering_Scale = V; }, [](const FTODMasterData& D) { return D.SkyAtmosphere_Settings.Rayleigh_Scattering_Scale; } },
			{ [](FTODMasterData& D, float V) { D.SkyAtmosphere_Settings.Aerial_Perspective_Distance_Scale = V; }, [](const FTODMasterData& D) { return D.SkyAtmosphere_Settings.Aerial_Perspective_Distance_Scale; } },
		};
		return Bindings;
	}

	const TArray<FTODColorBinding>& GetColorBindings()
	{
		static const TArray<FTODColorBinding> Bindings = {
			{ [](FTODMasterData& D, FLinearColor C) { D.Sun_Settings.Light_Color = C; }, [](const FTODMasterData& D) { return D.Sun_Settings.Light_Color; } },
			{ [](FTODMasterData& D, FLinearColor C) { D.Moon_Settings.Light_Color = C; }, [](const FTODMasterData& D) { return D.Moon_Settings.Light_Color; } },
			{ [](FTODMasterData& D, FLinearColor C) { D.SkyLight_Settings.Sky_Light_Color = C; }, [](const FTODMasterData& D) { return D.SkyLight_Settings.Sky_Light_Color; } },
			{ [](FTODMasterData& D, FLinearColor C) { D.Fog_Settings.Fog_Inscattering_Color = C; }, [](const FTODMasterData& D) { return D.Fog_Settings.Fog_Inscattering_Color; } },
			{ [](FTODMasterData& D, FLinearColor C) { D.Fog_Settings.Fog_Directional_Inscattering = C; }, [](const FTODMasterData& D) { return D.Fog_Settings.Fog_Directional_Inscattering; } },
			{ [](FTODMasterData& D, FLinearColor C) { D.SkyAtmosphere_Settings.Mie_Scattering_Color = C; }, [](const FTODMasterData& D) { return D.SkyAtmosphere_Settings.Mie_Scattering_Color; } },
			{ [](FTODMasterData& D, FLinearColor C) { D.SkyAtmosphere_Settings.Absorption_Color = C; }, [](const FTODMasterData& D) { return D.SkyAtmosphere_Settings.Absorption_Color; } },
			{ [](FTODMasterData& D, FLinearColor C) { D.SkyAtmosphere_Settings.Sky_Luminance_Factor = C; }, [](const FTODMasterData& D) { return D.SkyAtmosphere_Settings.Sky_Luminance_Factor; } },
		};
		return Bindings;
	}

	// Resolves 0h/24h boundary keys that ended up with different values
	void ResolveBoundaryPair(FRichCurve* Rich, TArray<TPair<float, float>>& CurrentKeys, float OldValue)
	{
		const int32 LastIdx = CurrentKeys.Num() - 1;
		if (LastIdx < 1 || !Rich) return;

		const bool bZeroChanged = !FMath::IsNearlyEqual(CurrentKeys[0].Value, OldValue, TODBoundaryTolerance);
		const float FinalValue = bZeroChanged ? CurrentKeys[0].Value : CurrentKeys[LastIdx].Value;

		CurrentKeys[0].Value = FinalValue;
		CurrentKeys[LastIdx].Value = FinalValue;

		const FKeyHandle FirstHandle = Rich->GetFirstKeyHandle();
		const FKeyHandle LastHandle = Rich->GetLastKeyHandle();
		if (!Rich->IsKeyHandleValid(FirstHandle) || !Rich->IsKeyHandleValid(LastHandle)) return;

		Rich->SetKeyValue(FirstHandle, FinalValue);
		Rich->SetKeyValue(LastHandle, FinalValue);

		const ERichCurveInterpMode FinalMode = bZeroChanged
			? Rich->GetKeyInterpMode(FirstHandle)
			: Rich->GetKeyInterpMode(LastHandle);
		Rich->SetKeyInterpMode(FirstHandle, FinalMode);
		Rich->SetKeyInterpMode(LastHandle, FinalMode);
	}

	bool FindMatchingDataIndex(const TArray<FTODMasterData>& DataArray, float KeyTime, int32& OutIndex)
	{
		const float Target = NormalizeTODTimeForBake(KeyTime);

		for (int32 i = 0; i < DataArray.Num(); ++i)
		{
			if (FMath::IsNearlyEqual(NormalizeTODTimeForBake(DataArray[i].Time), Target, TODBoundaryTolerance))
			{
				OutIndex = i;
				return true;
			}
		}
		return false;
	}
}

void FTODCurveEvaluator::SyncGraphEditToDataArray(ATODManager* Owner, UTODCurveContainer* CurveData)
{
	if (!Owner || !CurveData) return;

	TArray<FTODMasterData> Canonical = BuildCanonicalTODData(Owner->TOD_DataArray, false);
	if (Canonical.Num() == 0) return;

	// The expected key layout must match BakeTODCurves exactly:
	//  - with a 0h slot:    [0h, ..., tLast, 24h (copy of 0h)]
	//  - without a 0h slot: [0h (virtual), tFirst, ..., tLast, 24h (virtual)]
	// Virtual keys have no backing slot: they are never written back and are recomputed from
	// the first/last slot keys, so editing a curve without a 0h slot is no longer rejected.
	const bool bHasZeroHour = HasZeroHourSlot(Canonical);
	const float FirstSlotTime = Canonical[0].Time;
	const float LastSlotTime = Canonical.Last().Time;

	TArray<float> KeyTimes;
	KeyTimes.Reserve(Canonical.Num() + 2);
	if (bHasZeroHour)
	{
		AddTwentyFourBoundaryFromEarliest(Canonical);
		for (const FTODMasterData& Data : Canonical) { KeyTimes.Add(Data.Time); }
	}
	else
	{
		KeyTimes.Add(0.0f);
		for (const FTODMasterData& Data : Canonical) { KeyTimes.Add(Data.Time); }
		KeyTimes.Add(TODHours);
	}

	const int32 NumKeys = KeyTimes.Num();
	auto IsVirtualKey = [bHasZeroHour, NumKeys](int32 KeyIdx)
		{
			return !bHasZeroHour && (KeyIdx == 0 || KeyIdx == NumKeys - 1);
		};

	// Rewrites the virtual 0h/24h keys from the (possibly edited) first/last slot keys.
	auto RefreshVirtualBoundary = [&](FRichCurve& Rich, const TArray<TPair<float, float>>& Keys) -> bool
		{
			if (bHasZeroHour || Keys.Num() < 3) return false;

			const float WrapValue = ComputeMidnightWrapValue(Keys[1].Value, Keys[Keys.Num() - 2].Value, FirstSlotTime, LastSlotTime);
			const FKeyHandle FirstHandle = Rich.GetFirstKeyHandle();
			const FKeyHandle LastHandle = Rich.GetLastKeyHandle();
			if (!Rich.IsKeyHandleValid(FirstHandle) || !Rich.IsKeyHandleValid(LastHandle)) return false;

			bool bChanged = false;
			if (!FMath::IsNearlyEqual(Rich.GetKeyValue(FirstHandle), WrapValue, UE_SMALL_NUMBER))
			{
				Rich.SetKeyValue(FirstHandle, WrapValue);
				bChanged = true;
			}
			if (!FMath::IsNearlyEqual(Rich.GetKeyValue(LastHandle), WrapValue, UE_SMALL_NUMBER))
			{
				Rich.SetKeyValue(LastHandle, WrapValue);
				bChanged = true;
			}
			return bChanged;
		};

	// True when a virtual 0h/24h key no longer holds the value Bake gave it, i.e. the user dragged it.
	// OldFirstValue/OldLastValue are the baked values of the first/last slot keys before this edit.
	auto WasVirtualKeyEdited = [&](const TArray<TPair<float, float>>& Keys, float OldFirstValue, float OldLastValue) -> bool
		{
			if (bHasZeroHour || Keys.Num() < 3) return false;

			const float Expected = ComputeMidnightWrapValue(OldFirstValue, OldLastValue, FirstSlotTime, LastSlotTime);
			const float Tolerance = FMath::Max(1.0e-3f, FMath::Abs(Expected) * 1.0e-3f);
			return FMath::Abs(Keys[0].Value - Expected) > Tolerance
				|| FMath::Abs(Keys[Keys.Num() - 1].Value - Expected) > Tolerance;
		};

	// Slots behind the first and last real keys (only needed without a 0h slot).
	int32 FirstSlotDataIndex = INDEX_NONE;
	int32 LastSlotDataIndex = INDEX_NONE;
	const bool bHasEdgeSlots = !bHasZeroHour && NumKeys >= 3
		&& FindMatchingDataIndex(Owner->TOD_DataArray, KeyTimes[1], FirstSlotDataIndex)
		&& FindMatchingDataIndex(Owner->TOD_DataArray, KeyTimes[NumKeys - 2], LastSlotDataIndex);

	TArray<FRuntimeFloatCurve*> FloatCurves = GetAllFloatCurves(CurveData);
	TArray<FRuntimeCurveLinearColor*> ColorCurves = GetAllColorCurves(CurveData);

	const TArray<FTODFloatBinding>& FloatBindings = GetFloatBindings();
	const TArray<FTODColorBinding>& ColorBindings = GetColorBindings();

	constexpr float FindTolerance = TODBoundaryTolerance;

	bool bDataChanged = false;
	bool bCurveAdjusted = false;
	bool bStructureBroken = false;

	// Why keys were put back (used for one explanatory notification at the end).
	bool bVirtualKeyReverted = false;
	bool bMaskedKeyReverted = false;
	bool bKeyTimeReverted = false;

	// The container was just edited by the user; make sure the key fix-ups below (time snapping,
	// masked keys, virtual boundary keys) are part of the same undo record.
	CurveData->Modify();

	// Record the slot data for undo once, right before the first write-back.
	bool bOwnerModified = false;
	auto ModifyOwnerOnce = [Owner, &bOwnerModified]()
		{
			if (!bOwnerModified)
			{
				Owner->Modify();
				bOwnerModified = true;
			}
		};

	// ===== Float curves =====
	for (int32 CurveIndex = 0; CurveIndex < FloatCurves.Num() && CurveIndex < FloatBindings.Num(); ++CurveIndex)
	{
		FRichCurve* Rich = FloatCurves[CurveIndex]->GetRichCurve();
		if (!Rich) continue;

		const FTODFloatBinding& Binding = FloatBindings[CurveIndex];
		TArray<TPair<float, float>> CurrentKeys = SnapshotFloatCurve(*FloatCurves[CurveIndex]);

		if (CurrentKeys.Num() != NumKeys)
		{
			bStructureBroken = true;
			continue;
		}

		// Sync 0h/24h boundary key value and InterpMode (real 0h slot only)
		if (bHasZeroHour && NumKeys >= 2)
		{
			int32 BoundaryDataIndex = INDEX_NONE;
			if (FindMatchingDataIndex(Owner->TOD_DataArray, 0.0f, BoundaryDataIndex))
			{
				const float OldValue = Binding.Getter(Owner->TOD_DataArray[BoundaryDataIndex]);
				ResolveBoundaryPair(Rich, CurrentKeys, OldValue);
			}
		}

		// Must run before the write-back loop below changes the slot data.
		if (bHasEdgeSlots)
		{
			const FTODMasterData& FirstData = Owner->TOD_DataArray[FirstSlotDataIndex];
			const FTODMasterData& LastData = Owner->TOD_DataArray[LastSlotDataIndex];
			const float OldFirst = Binding.IsMasked(FirstData) ? 0.0f : Binding.Getter(FirstData);
			const float OldLast = Binding.IsMasked(LastData) ? 0.0f : Binding.Getter(LastData);
			bVirtualKeyReverted |= WasVirtualKeyEdited(CurrentKeys, OldFirst, OldLast);
		}

		for (int32 KeyIdx = 0; KeyIdx < NumKeys; ++KeyIdx)
		{
			const float CanonicalTime = KeyTimes[KeyIdx];
			const float CurrentTime = CurrentKeys[KeyIdx].Key;
			const float CurrentValue = CurrentKeys[KeyIdx].Value;

			if (!FMath::IsNearlyEqual(CurrentTime, CanonicalTime, FindTolerance))
			{
				const FKeyHandle Handle = Rich->FindKey(CurrentTime, FindTolerance);
				if (Rich->IsKeyHandleValid(Handle))
				{
					Rich->SetKeyTime(Handle, CanonicalTime);
					bCurveAdjusted = true;
					bKeyTimeReverted = true;
				}
			}

			if (IsVirtualKey(KeyIdx)) continue;

			int32 DataIndex = INDEX_NONE;
			if (!FindMatchingDataIndex(Owner->TOD_DataArray, CanonicalTime, DataIndex)) continue;

			FTODMasterData& Data = Owner->TOD_DataArray[DataIndex];

			// Masked by ActiveLightMode: Bake forces 0 here, the slot keeps its real value.
			// Never write the key back; put the key back to the baked 0 instead.
			if (Binding.IsMasked(Data))
			{
				if (!FMath::IsNearlyZero(CurrentValue))
				{
					const FKeyHandle Handle = Rich->FindKey(CanonicalTime, FindTolerance);
					if (Rich->IsKeyHandleValid(Handle))
					{
						Rich->SetKeyValue(Handle, 0.0f);
						bCurveAdjusted = true;
						bMaskedKeyReverted = true;
					}
					CurrentKeys[KeyIdx].Value = 0.0f;
				}
				continue;
			}

			// Only write back values that were actually edited.
			if (FMath::IsNearlyEqual(Binding.Getter(Data), CurrentValue, UE_SMALL_NUMBER)) continue;

			ModifyOwnerOnce();
			Binding.Setter(Data, CurrentValue);
			bDataChanged = true;
		}

		bCurveAdjusted |= RefreshVirtualBoundary(*Rich, CurrentKeys);
	}

	// ===== Color curves =====
	for (int32 CurveIndex = 0; CurveIndex < ColorCurves.Num() && CurveIndex < ColorBindings.Num(); ++CurveIndex)
	{
		const FTODColorBinding& Binding = ColorBindings[CurveIndex];
		TArray<TArray<TPair<float, float>>> CurrentChannels = SnapshotColorCurve(*ColorCurves[CurveIndex]);

		bool bCountMismatch = false;
		for (int32 Ch = 0; Ch < 4; ++Ch)
		{
			if (CurrentChannels[Ch].Num() != NumKeys)
			{
				bCountMismatch = true;
				break;
			}
		}

		if (bCountMismatch)
		{
			bStructureBroken = true;
			continue;
		}

		// Sync 0h/24h boundary key value and InterpMode (real 0h slot only)
		if (bHasZeroHour && NumKeys >= 2)
		{
			int32 BoundaryDataIndex = INDEX_NONE;
			if (FindMatchingDataIndex(Owner->TOD_DataArray, 0.0f, BoundaryDataIndex))
			{
				const FLinearColor OldColor = Binding.Getter(Owner->TOD_DataArray[BoundaryDataIndex]);
				const float OldVals[4] = { OldColor.R, OldColor.G, OldColor.B, OldColor.A };

				for (int32 Ch = 0; Ch < 4; ++Ch)
				{
					ResolveBoundaryPair(&ColorCurves[CurveIndex]->ColorCurves[Ch], CurrentChannels[Ch], OldVals[Ch]);
				}
			}
		}

		// Must run before the write-back loop below changes the slot data.
		if (bHasEdgeSlots)
		{
			const FLinearColor OldFirst = Binding.Getter(Owner->TOD_DataArray[FirstSlotDataIndex]);
			const FLinearColor OldLast = Binding.Getter(Owner->TOD_DataArray[LastSlotDataIndex]);
			const float OldFirstVals[4] = { OldFirst.R, OldFirst.G, OldFirst.B, OldFirst.A };
			const float OldLastVals[4] = { OldLast.R, OldLast.G, OldLast.B, OldLast.A };

			for (int32 Ch = 0; Ch < 4; ++Ch)
			{
				bVirtualKeyReverted |= WasVirtualKeyEdited(CurrentChannels[Ch], OldFirstVals[Ch], OldLastVals[Ch]);
			}
		}

		for (int32 KeyIdx = 0; KeyIdx < NumKeys; ++KeyIdx)
		{
			const float CanonicalTime = KeyTimes[KeyIdx];

			for (int32 Ch = 0; Ch < 4; ++Ch)
			{
				FRichCurve& Rich = ColorCurves[CurveIndex]->ColorCurves[Ch];
				const float CurrentTime = CurrentChannels[Ch][KeyIdx].Key;

				if (!FMath::IsNearlyEqual(CurrentTime, CanonicalTime, FindTolerance))
				{
					const FKeyHandle Handle = Rich.FindKey(CurrentTime, FindTolerance);
					if (Rich.IsKeyHandleValid(Handle))
					{
						Rich.SetKeyTime(Handle, CanonicalTime);
						bCurveAdjusted = true;
						bKeyTimeReverted = true;
					}
				}
			}

			if (IsVirtualKey(KeyIdx)) continue;

			int32 DataIndex = INDEX_NONE;
			if (!FindMatchingDataIndex(Owner->TOD_DataArray, CanonicalTime, DataIndex)) continue;

			FTODMasterData& Data = Owner->TOD_DataArray[DataIndex];
			const FLinearColor NewColor(
				CurrentChannels[0][KeyIdx].Value,
				CurrentChannels[1][KeyIdx].Value,
				CurrentChannels[2][KeyIdx].Value,
				CurrentChannels[3][KeyIdx].Value
			);

			// Only write back values that were actually edited.
			if (NewColor.Equals(Binding.Getter(Data), UE_SMALL_NUMBER)) continue;

			ModifyOwnerOnce();
			Binding.Setter(Data, NewColor);
			bDataChanged = true;
		}

		for (int32 Ch = 0; Ch < 4; ++Ch)
		{
			bCurveAdjusted |= RefreshVirtualBoundary(ColorCurves[CurveIndex]->ColorCurves[Ch], CurrentChannels[Ch]);
		}
	}

	if (bStructureBroken)
	{
		FluidTOD::ShowThrottledNotification(FText::FromString(TEXT(
			"Keys can't be added or removed in this graph. Add or remove a Time Slot instead (curves were rebuilt from the Time Slots).")),
			TEXT("FluidTOD.GraphStructure"), 2.0f, 4.0f);

		// BakeTODCurves invalidates the evaluation cache itself.
		Owner->BakeTODCurves();
		Owner->UpdateTOD(Owner->GetCurrentTime());
		Owner->UpdateMoonMeshTransform();
		Owner->ForceViewportRedraw();
		return;
	}

	// Explain why a dragged key snapped back (one throttled notification, most specific reason first).
	// The container ignores interactive (mid-drag) events, so this only runs when a drag is committed.
	if (bVirtualKeyReverted || bMaskedKeyReverted || bKeyTimeReverted)
	{
		const TCHAR* Reason = nullptr;
		if (bVirtualKeyReverted)
		{
			Reason = TEXT("Keys at 0:00 and 24:00 are computed from your first and last Time Slots, so they snapped back. "
				"Add a 0:00 Time Slot to edit midnight directly.");
		}
		else if (bMaskedKeyReverted)
		{
			Reason = TEXT("This key is 0 because its Time Slot uses Directional Light Mode 'Sun Only' or 'Moon Only', so it snapped back. "
				"Change the slot's Directional Light Mode to edit it.");
		}
		else
		{
			Reason = TEXT("Keys can only be dragged up or down: each key's time comes from its Time Slot, so it snapped back. "
				"Change the slot's Time instead.");
		}

		UE_LOG(LogFluidTOD, Log, TEXT("%s"), Reason);
		FluidTOD::ShowThrottledNotification(FText::FromString(Reason), TEXT("FluidTOD.GraphKeyReverted"), 2.0f, 5.0f);
	}

	if (bDataChanged || bCurveAdjusted)
	{
		if (bDataChanged)
		{
			Owner->MarkPackageDirty();
			Owner->OnTODDataChanged.Broadcast();
		}

		// Same time as before: force a re-evaluation so the edit shows immediately.
		Owner->LastEvaluatedTime = -1.0f;
		Owner->UpdateTOD(Owner->GetCurrentTime());
		Owner->UpdateMoonMeshTransform();
		Owner->ForceViewportRedraw();
	}
}

#endif // WITH_EDITOR