// Copyright 2026 Seunghee Lee. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/DataAsset.h"
#include "Curves/CurveFloat.h"
#include "Curves/CurveLinearColor.h"
#include "TOD_Types.generated.h"

/** Gameplay time-of-day state, returned by Get Current TOD State. */
UENUM(BlueprintType)
enum class ETODState : uint8
{
	Day         UMETA(DisplayName = "Day"),
	Night       UMETA(DisplayName = "Night"),
	Dawn        UMETA(DisplayName = "Dawn"),
	Sunrise     UMETA(DisplayName = "Sunrise"),
	Dusk        UMETA(DisplayName = "Dusk"),
	Sunset      UMETA(DisplayName = "Sunset"),
};

/** Season. Sets the sun declination, which changes sunrise/sunset hours and the sun's maximum altitude. */
UENUM(BlueprintType)
enum class ETODSeason : uint8
{
	Spring   UMETA(DisplayName = "Spring"),
	Summer   UMETA(DisplayName = "Summer"),
	Autumn   UMETA(DisplayName = "Autumn"),
	Winter   UMETA(DisplayName = "Winter"),
};

/** Which directional lights are active in a Time Slot. */
UENUM(BlueprintType)
enum class ETODDirectionalLightType : uint8
{
	SunOnly     UMETA(DisplayName = "Sun Only"),
	MoonOnly    UMETA(DisplayName = "Moon Only"),
	Transition  UMETA(DisplayName = "Sun + Moon (Blend)")
};

/** Component filter used by the Fluid TOD Control Panel. */
UENUM(BlueprintType)
enum class ETODComponentCategory : uint8
{
	All                   UMETA(DisplayName = "All"),
	Sun                   UMETA(DisplayName = "Sun"),
	Moon                  UMETA(DisplayName = "Moon"),
	SkyLight              UMETA(DisplayName = "Sky Light"),
	ExponentialHeightFog  UMETA(DisplayName = "Height Fog"),
	SkyAtmosphere         UMETA(DisplayName = "Sky Atmosphere"),
	PostProcessVolume     UMETA(DisplayName = "Post Process Volume")
};

/** Hour at which a gameplay state begins. A state lasts until the next entry's start time. */
USTRUCT(BlueprintType)
struct FTODTimePoint
{
	GENERATED_BODY()

	/** Gameplay state that begins at Start Time. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TOD")
	ETODState State = ETODState::Day;

	/** Hour (0-24) at which this state begins. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TOD",
		meta = (ClampMin = "0.0", ClampMax = "24.0", UIMin = "0.0", UIMax = "24.0", ForceUnits = "Hours"))
	float StartTime = 0.0f;
};

/** Directional light settings for the sun (also the base of the moon settings). */
USTRUCT(BlueprintType)
struct FTODSunMoonSettings
{
	GENERATED_BODY()

	/** Directional light intensity in lux. Typical sun: 10000-120000. Typical moon: 0.1-10 (type moon values directly; the slider range is sized for the sun). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TOD",
		meta = (DisplayPriority = "1", ClampMin = "0.0", UIMin = "0.0", UIMax = "150000.0", SliderExponent = "4.0", ForceUnits = "Lux"))
	float Intensity = 8000.0f;

	/** Angular diameter of the light source (degrees). Larger values give softer shadows. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TOD",
		meta = (DisplayName = "Source Angle", DisplayPriority = "2", ClampMin = "0.0", UIMin = "0.0", UIMax = "20.0", ForceUnits = "Degrees"))
	float Source_Angle = 1.0f;

	/** Additional soft angle of the light source (degrees). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TOD",
		meta = (DisplayName = "Source Soft Angle", DisplayPriority = "3", ClampMin = "0.0", UIMin = "0.0", UIMax = "20.0", ForceUnits = "Degrees"))
	float Source_Soft_Angle = 0.0f;

	/** Multiplier for the indirect (bounced) lighting from this light. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TOD",
		meta = (DisplayName = "Indirect Light Intensity", DisplayPriority = "4", ClampMin = "0.0", UIMin = "0.0", UIMax = "10.0"))
	float Indirect_Light_Intensity = 1.0f;

	/** Light color. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TOD", meta = (DisplayName = "Light Color", DisplayPriority = "5"))
	FLinearColor Light_Color = FLinearColor::White;
};

/** Directional light and mesh settings for the moon. */
USTRUCT(BlueprintType)
struct FTODMoonSettings : public FTODSunMoonSettings
{
	GENERATED_BODY()

	FTODMoonSettings()
	{
		Intensity = 100.0f;
	}

	/** Size of the moon mesh. Ignored while 'Use Constant Moon Size' is on (Fluid TOD > Moon). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TOD",
		meta = (DisplayName = "Moon Source Scale", DisplayPriority = "10", ClampMin = "0.0", UIMin = "0.0", UIMax = "10.0"))
	float Moon_Source_Scale = 1.0f;

	/** Emissive brightness of the moon mesh. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TOD",
		meta = (DisplayName = "Moon Source Emissive Intensity", DisplayPriority = "11", ClampMin = "0.0", UIMin = "0.0", UIMax = "100.0", SliderExponent = "2.0"))
	float Moon_Source_Emissive_Intensity = 1.0f;

	/** Size of the moon glow (halo) mesh. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TOD",
		meta = (DisplayName = "Moon Glow Scale", DisplayPriority = "10", ClampMin = "0.0", UIMin = "0.0", UIMax = "500.0"))
	float Moon_Glow_Scale = 0.0f;

	/** Emissive brightness of the moon glow (halo) mesh. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TOD",
		meta = (DisplayName = "Moon Glow Emissive Intensity", DisplayPriority = "12", ClampMin = "0.0", UIMin = "0.0", UIMax = "100.0", SliderExponent = "2.0"))
	float Moon_Glow_Emissive_Intensity = 1.0f;
};

/** Sky light and sky dome settings. */
USTRUCT(BlueprintType)
struct FTODSkyLightSettings
{
	GENERATED_BODY()

	/** Sky light intensity multiplier. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TOD",
		meta = (DisplayName = "Sky Light Intensity", ClampMin = "0.0", UIMin = "0.0", UIMax = "10.0"))
	float Sky_Light_Intensity = 1.0f;

	/** Sky light color. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TOD", meta = (DisplayName = "Sky Light Color"))
	FLinearColor Sky_Light_Color = FLinearColor::White;

	/** Multiplier for the sky light's indirect (bounced) lighting. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TOD",
		meta = (DisplayName = "Sky Indirect Lighting Intensity", ClampMin = "0.0", UIMin = "0.0", UIMax = "10.0"))
	float Sky_Indirect_Lighting_Intensity = 1.0f;

	/** Multiplier for the sky light's contribution to volumetric fog. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TOD",
		meta = (DisplayName = "Sky Volumetric Scattering Intensity", ClampMin = "0.0", UIMin = "0.0", UIMax = "10.0"))
	float Sky_Volumetric_Scattering_Intensity = 1.0f;

	/** Emissive brightness of the sky dome texture. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TOD",
		meta = (DisplayName = "Sky Dome Texture Emissive Intensity", ClampMin = "0.0", UIMin = "0.0", UIMax = "100.0", SliderExponent = "2.0"))
	float SkyDome_Texture_Emissive_Intensity = 0.0f;

	/** Emissive brightness of the stars on the sky dome. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TOD",
		meta = (DisplayName = "Star Emissive Intensity", ClampMin = "0.0", UIMin = "0.0", UIMax = "100.0", SliderExponent = "2.0"))
	float Star_Emissive_Intensity = 1.0f;
};

/** Exponential height fog settings. */
USTRUCT(BlueprintType)
struct FTODFogSettings
{
	GENERATED_BODY()

	/** Global fog density. Typical range 0-0.1. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TOD",
		meta = (DisplayName = "Fog Density", ClampMin = "0.0", UIMin = "0.0", UIMax = "0.1", SliderExponent = "2.0"))
	float Fog_Density = 0.02f;

	/** How quickly the fog density decreases with height. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TOD",
		meta = (DisplayName = "Fog Height Falloff", ClampMin = "0.0", UIMin = "0.0", UIMax = "2.0"))
	float Fog_Height_Falloff = 0.2f;

	/** Fog inscattering color. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TOD", meta = (DisplayName = "Fog Inscattering Color"))
	FLinearColor Fog_Inscattering_Color = FLinearColor::White;

	/** Directional inscattering color (light scattered towards the viewer around the sun). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TOD", meta = (DisplayName = "Fog Directional Inscattering Color"))
	FLinearColor Fog_Directional_Inscattering = FLinearColor::Black;
};

/** Sky atmosphere settings. */
USTRUCT(BlueprintType)
struct FTODSkyAtmosphereSettings
{
	GENERATED_BODY()

	/** Mie scattering scale (haze). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TOD",
		meta = (DisplayName = "Mie Scattering Scale", ClampMin = "0.0", UIMin = "0.0", UIMax = "0.1", SliderExponent = "3.0"))
	float Mie_Scattering_Scale = 0.003996f;

	/** Mie scattering color. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TOD", meta = (DisplayName = "Mie Scattering Color"))
	FLinearColor Mie_Scattering_Color = FLinearColor(1.0f, 1.0f, 1.0f, 1.0f);

	/** Ozone absorption color (Sky Atmosphere > Absorption). Only RGB is used; alpha has no effect. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TOD", meta = (DisplayName = "Absorption Color"))
	FLinearColor Absorption_Color = FLinearColor(0.345561f, 1.000000f, 0.045189f, 1.0f);

	/** Rayleigh scattering scale (blue sky scattering). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TOD",
		meta = (DisplayName = "Rayleigh Scattering Scale", ClampMin = "0.0", UIMin = "0.0", UIMax = "0.1", SliderExponent = "3.0"))
	float Rayleigh_Scattering_Scale = 0.0331f;

	/** Scales the distance used for aerial perspective. Higher values make distant objects hazier. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TOD",
		meta = (DisplayName = "Aerial Perspective Distance Scale", ClampMin = "0.0", UIMin = "0.0", UIMax = "3.0"))
	float Aerial_Perspective_Distance_Scale = 1.0f;

	/** Multiplier applied to the sky luminance. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TOD", meta = (DisplayName = "Sky Luminance Factor"))
	FLinearColor Sky_Luminance_Factor = FLinearColor::White;
};

// =========================================================
// Time Slot
// =========================================================

/** One Time Slot: every lighting value at a given hour. Values are interpolated between slots. */
USTRUCT(BlueprintType)
struct FTODMasterData
{
	GENERATED_BODY()

	/** Display name of this slot (shown as the array element title). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TOD", meta = (DisplayName = "Slot Name"))
	FString Name = TEXT("New Time Slot");

	/** Hour (0-24) this slot applies to. A slot at 0:00 is recommended. 0 and 24 are the same time and cannot both exist. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TOD",
		meta = (DisplayName = "Time (h)", ClampMin = "0.0", ClampMax = "24.0",
			UIMin = "0.0", UIMax = "24.0", ForceUnits = "Hours"))
	float Time = 0.0f;

	/** Optional. Post Process Volume whose settings are used at this hour (Fluid TOD sets its Blend Weight to 0). Numeric settings blend over time; LUTs, textures and method settings switch at the midpoint between slots. Leave empty to skip post process for this slot. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TOD", meta = (DisplayName = "Post Process Volume"))
	TObjectPtr<APostProcessVolume> PPV = nullptr;

	/** Sun Only: moon intensity is 0 for this slot. Moon Only: sun intensity is 0. Colors and angles of the inactive light still blend toward neighbouring slots. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TOD", meta = (DisplayName = "Directional Light Mode"))
	ETODDirectionalLightType ActiveLightMode = ETODDirectionalLightType::Transition;

	/** Sun light settings. Greyed out in Moon Only slots (sun intensity is 0 there); the other values still blend toward neighbouring slots. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TOD", meta = (DisplayName = "Sun", EditCondition = "ActiveLightMode == ETODDirectionalLightType::SunOnly || ActiveLightMode == ETODDirectionalLightType::Transition"))
	FTODSunMoonSettings Sun_Settings;

	/** Moon light and mesh settings. Greyed out in Sun Only slots (moon intensity, disc and glow are 0 there); the other values still blend toward neighbouring slots. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TOD", meta = (DisplayName = "Moon", EditCondition = "ActiveLightMode == ETODDirectionalLightType::MoonOnly || ActiveLightMode == ETODDirectionalLightType::Transition"))
	FTODMoonSettings Moon_Settings;

	/** Sky light and sky dome settings. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TOD", meta = (DisplayName = "Sky Light"))
	FTODSkyLightSettings SkyLight_Settings;

	/** Exponential height fog settings. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TOD", meta = (DisplayName = "Height Fog"))
	FTODFogSettings Fog_Settings;

	/** Sky atmosphere settings. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TOD", meta = (DisplayName = "Sky Atmosphere"))
	FTODSkyAtmosphereSettings SkyAtmosphere_Settings;
};

// =========================================================
// Baked curves (generated from the Time Slots)
// =========================================================

/** Baked sun curves (X = hour 0-24). */
USTRUCT(BlueprintType)
struct FTODSunCurveData
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sun Curves") FRuntimeFloatCurve IntensityCurve;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sun Curves") FRuntimeFloatCurve SourceAngleCurve;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sun Curves") FRuntimeFloatCurve SourceSoftAngleCurve;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sun Curves") FRuntimeFloatCurve IndirectIntensityCurve;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sun Curves") FRuntimeCurveLinearColor LightColorCurve;
};

/** Baked moon curves (X = hour 0-24). */
USTRUCT(BlueprintType)
struct FTODMoonCurveData
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Moon Curves") FRuntimeFloatCurve IntensityCurve;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Moon Curves") FRuntimeFloatCurve SourceAngleCurve;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Moon Curves") FRuntimeFloatCurve SourceSoftAngleCurve;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Moon Curves") FRuntimeFloatCurve IndirectIntensityCurve;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Moon Curves") FRuntimeCurveLinearColor LightColorCurve;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Moon Curves") FRuntimeFloatCurve SourceScaleCurve;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Moon Curves") FRuntimeFloatCurve SourceEmissiveIntensityCurve;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Moon Curves") FRuntimeFloatCurve GlowScaleCurve;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Moon Curves") FRuntimeFloatCurve GlowEmissiveIntensityCurve;
};

/** Baked sky light curves (X = hour 0-24). */
USTRUCT(BlueprintType)
struct FTODSkyLightCurveData
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SkyLight Curves") FRuntimeFloatCurve IntensityCurve;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SkyLight Curves") FRuntimeFloatCurve IndirectIntensityCurve;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SkyLight Curves") FRuntimeFloatCurve VolumetricScatteringIntensityCurve;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SkyLight Curves") FRuntimeCurveLinearColor LightColorCurve;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SkyLight Curves") FRuntimeFloatCurve TextureEmissiveIntensityCurve;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SkyLight Curves") FRuntimeFloatCurve StarEmissiveIntensityCurve;
};

/** Baked height fog curves (X = hour 0-24). */
USTRUCT(BlueprintType)
struct FTODFogCurveData
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Fog Curves") FRuntimeFloatCurve DensityCurve;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Fog Curves") FRuntimeFloatCurve HeightFalloffCurve;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Fog Curves") FRuntimeCurveLinearColor InscatteringColorCurve;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Fog Curves") FRuntimeCurveLinearColor DirectionalColorCurve;
};

/** Baked sky atmosphere curves (X = hour 0-24). */
USTRUCT(BlueprintType)
struct FTODSkyAtmosphereCurveData
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SkyAtmosphere Curves") FRuntimeFloatCurve MieScatteringScaleCurve;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SkyAtmosphere Curves") FRuntimeFloatCurve RayleighScatteringScaleCurve;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SkyAtmosphere Curves") FRuntimeFloatCurve AerialPerspectiveDistanceScaleCurve;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SkyAtmosphere Curves") FRuntimeCurveLinearColor MieScatteringColorCurve;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SkyAtmosphere Curves") FRuntimeCurveLinearColor AbsorptionColorCurve;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SkyAtmosphere Curves") FRuntimeCurveLinearColor SkyLuminanceFactorCurve;
};

// =========================================================
// Curve interpolation mode snapshot (stored in presets and kept across rebakes; not shown in the UI)
// =========================================================

/** Interpolation mode of one curve key. */
USTRUCT()
struct FTODCurveKeyMode
{
	GENERATED_BODY()

	UPROPERTY()
	float Time = 0.0f;

	UPROPERTY()
	TEnumAsByte<ERichCurveInterpMode> InterpMode = RCIM_Linear;
};

/** Interpolation modes of all keys of one curve. */
USTRUCT()
struct FTODSingleCurveModeList
{
	GENERATED_BODY()

	UPROPERTY()
	TArray<FTODCurveKeyMode> Keys;
};

/** Interpolation modes of every baked curve. */
USTRUCT()
struct FTODCurveDataModeSnapshot
{
	GENERATED_BODY()

	UPROPERTY()
	TArray<FTODSingleCurveModeList> FloatCurveModes;

	UPROPERTY()
	TArray<FTODSingleCurveModeList> ColorCurveModes;
};

/** Saved Fluid TOD Time Slot preset. Assign it to 'Active Preset' on the TOD actor. */
UCLASS(BlueprintType)
class FLUID_TOD_API UTODPresetData : public UDataAsset
{
	GENERATED_BODY()

public:
	/** Time Slots stored in this preset (Post Process Volume references are not stored). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Fluid TOD", meta = (DisplayName = "Time Slots", TitleProperty = "{Name} ({Time}h)"))
	TArray<FTODMasterData> TOD_DataArray;

	UPROPERTY()
	FTODCurveDataModeSnapshot CurveInterpModes;
};
