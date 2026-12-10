// Copyright 2026 Seunghee Lee. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Curves/CurveFloat.h"
#include "Curves/CurveLinearColor.h"
#include "Components/StaticMeshComponent.h"

#include "TOD_Types.h"
#include "TODCurveContainer.h"
#include "TODCurveEvaluator.h"
#include "TODEditor.h"
#include "TODSystem.h"

#if WITH_EDITOR
#include "UObject/ObjectSaveContext.h"
#endif

#include "TODManager.generated.h"

class UMaterialInstanceDynamic;

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnTODDataChangedSignature);

/** How the TOD actor reacts while a specific Level Sequence is playing. */
USTRUCT(BlueprintType)
struct FTODCinematicSetting
{
    GENERATED_BODY()

    /** Level Sequence actor to watch. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sequencer")
    TObjectPtr<class ALevelSequenceActor> SequenceActor;

    /** Pauses time of day progression while this sequence is playing. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sequencer")
    bool bPauseTime = true;

    /** Stops Fluid TOD lighting updates while this sequence is playing, so the sequence can animate the lights itself. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sequencer", meta = (DisplayName = "Override Visuals"))
    bool bOverrideVisuals = true;
};

/**
 * Base class of the Fluid TOD actor. It does nothing on its own:
 * place BP_Fluid_TOD_System, or a Blueprint child whose components carry the
 * Sun, Moon, SkyDome, MoonMesh, MoonGlow, PivotOrbitTilt, PivotSunMoon and MeshPivot tags.
 * The actor always sits at the world origin; the sky follows the camera automatically, so you don't need to move it.
 */
UCLASS(Abstract, BlueprintType, Blueprintable,
    meta = (DisplayName = "Fluid TOD Manager (Base)",
        ShortTooltip = "Base class. Place BP_Fluid_TOD_System instead.",
        HideFunctions = "SetStartTime"))
class FLUID_TOD_API ATODManager : public AActor
{
    GENERATED_BODY()

public:
    ATODManager();

    // =========================================================================
    // Events / Delegates
    // =========================================================================

    /** Broadcast after Time Slots or Gameplay States are edited in the Details panel. */
    UPROPERTY(BlueprintAssignable, Category = "Fluid TOD|Events")
    FOnTODDataChangedSignature OnTODDataChanged;

    /** Called after the lighting is updated for a new time. Use it to drive your own materials. */
    UFUNCTION(BlueprintImplementableEvent, Category = "Fluid TOD|Events")
    void OnUpdateCustomMaterials(float CurrentTime);

    // =========================================================================
    // Properties: Time
    // =========================================================================
public:
    /** Start Time shown as HH:MM. */
    UPROPERTY(VisibleAnywhere, Category = "Fluid TOD|Time",
        meta = (DisplayName = "Start Time (HH:MM)", DisplayPriority = "1"))
    FString StartTimeDisplay = TEXT("12:00");

    /** Time of day (hours, 0-24) when the game starts. Also the time previewed in the editor viewport. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Fluid TOD|Time",
        meta = (DisplayName = "Start Time (Game & Editor Preview)", UIMin = "0.0", UIMax = "24.0", ForceUnits = "Hours",
            DisplayPriority = "2", NonInterp))
    float StartTime = 12.0f;

    /** Real-time minutes for one 24h cycle at speed multiplier 1.0. Actual speed = this x Speed Multiplier (Idle/Moving) x Speed Over Day. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Fluid TOD|Time",
        meta = (DisplayName = "Day Length (Minutes)", ClampMin = "0.1", ClampMax = "360.0", UIMin = "1.0", UIMax = "120.0", ForceUnits = "Minutes"))
    float DayCycleDuration = 20.0f;

    /** Time speed multiplier while the player character is idle. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Fluid TOD|Time",
        meta = (DisplayName = "Speed Multiplier (Player Idle)", ClampMin = "0.0", ClampMax = "50.0", UIMin = "0.0", UIMax = "10.0"))
    float IdleDaySpeed = 1.0f;

    /** Time speed multiplier while the player character is moving. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Fluid TOD|Time",
        meta = (DisplayName = "Speed Multiplier (Player Moving)", ClampMin = "0.1", ClampMax = "50.0", UIMin = "0.1", UIMax = "10.0"))
    float ActiveDaySpeed = 1.0f;

    /** How quickly the speed blends between the Idle and Moving multipliers. Higher = faster switch, lower = smoother. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, AdvancedDisplay, Category = "Fluid TOD|Time",
        meta = (DisplayName = "Speed Blend Rate", ClampMin = "0.01", UIMin = "0.1", UIMax = "10.0"))
    float InterpSpeed = 2.0f;

    /** Speed multiplier over the day. X: hour (0-24), Y: multiplier. An empty curve counts as 1.0. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, AdvancedDisplay, Category = "Fluid TOD|Time",
        meta = (DisplayName = "Speed Over Day"))
    FRuntimeFloatCurve CycleSpeedCurve;

    /** 1 = time flows forward, -1 = time flows backward. */
    UPROPERTY(BlueprintReadWrite, Category = "Fluid TOD|Time")
    float TimeDirection = 1.0f;

protected:
    /** Player character used to choose between the Idle and Moving speed multipliers. */
    UPROPERTY(BlueprintReadWrite, Category = "Fluid TOD|Time", meta = (AllowPrivateAccess = "true"))
    TObjectPtr<class ACharacter> PlayerRef;

    // =========================================================================
    // Properties: Time Slots
    // =========================================================================
public:
    /** Lighting values per hour. Values between slots are interpolated. A slot at 0:00 is recommended. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Fluid TOD|Time Slots",
        meta = (DisplayName = "Time Slots", DisplayPriority = "3", TitleProperty = "{Name} ({Time}h)"))
    TArray<FTODMasterData> TOD_DataArray;

    /** Generated from Time Slots. You can drag existing keys up/down; to add a key, add a Time Slot. Keys at 0:00/24:00 without a 0:00 slot, and keys forced to 0 by Directional Light Mode, snap back. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Instanced, Category = "Fluid TOD|Time Slots",
        meta = (DisplayName = "Baked Curves (auto-generated)"))
    TObjectPtr<UTODCurveContainer> CurveData;

    /** Cached PPV blend data for runtime evaluation. */
    TArray<FTODPPVEntry> CachedPPVBlendData;

    // =========================================================================
    // Properties: Presets
    // =========================================================================

    /** Preset linked to this TOD. Choosing one REPLACES all Time Slots (Ctrl+Z to undo). PPV links are kept only for slots at the same hour. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Fluid TOD|Presets",
        meta = (DisplayName = "Active Preset"))
    TObjectPtr<UTODPresetData> LoadPreset;

    bool bApplyPresetCurveModesOnNextBake = false;

    // =========================================================================
    // Properties: Sun & Moon Path
    // =========================================================================

    /** Controls sunrise/sunset timing and sun altitude. Artistic setting, not physically accurate. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Fluid TOD|Sun & Moon Path",
        meta = (ClampMin = "-90.0", ClampMax = "90.0", UIMin = "-60.0", UIMax = "60.0", ForceUnits = "Degrees"))
    float Latitude = 45.0f;

    /** Shifts local solar time (1 degree = 4 minutes). Moves solar noon without changing the length of the day. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Fluid TOD|Sun & Moon Path",
        meta = (ClampMin = "-180.0", ClampMax = "180.0", UIMin = "-180.0", UIMax = "180.0", ForceUnits = "Degrees"))
    float Longitude = 15.0f;

    /** Sets the sun's declination (Spring/Autumn = 0 deg, Summer = +23.45 deg, Winter = -23.45 deg), affecting sunrise/sunset times and sun altitude. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Fluid TOD|Sun & Moon Path")
    ETODSeason Season = ETODSeason::Spring;

    /** Compass direction (degrees) the sun and moon rise from. Artistic offset; does not change sunrise/sunset hours. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Fluid TOD|Sun & Moon Path",
        meta = (DisplayName = "Sunrise Direction", ClampMin = "-360.0", ClampMax = "360.0", UIMin = "-180.0", UIMax = "180.0", ForceUnits = "Degrees"))
    float SunAzimuthOffset = -90.0f;

    /** Sets Sunrise Direction and applies it immediately. */
    UFUNCTION(BlueprintCallable, Category = "Fluid TOD", meta = (DisplayName = "Set Sunrise Direction"))
    void SetSunAzimuthOffset(float InAzimuthOffset);

    /** Sunrise hour (0-24) calculated from Latitude, Longitude and Season. */
    UPROPERTY(BlueprintReadOnly, Category = "Fluid TOD|Sun & Moon Path", meta = (DisplayName = "Sunrise Hour"))
    float CalculatedSunriseTime = 5.0f;

    /** Sunset hour (0-24) calculated from Latitude, Longitude and Season. */
    UPROPERTY(BlueprintReadOnly, Category = "Fluid TOD|Sun & Moon Path", meta = (DisplayName = "Sunset Hour"))
    float CalculatedSunsetTime = 17.0f;

    /** Sunrise time calculated from Latitude, Longitude and Season. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Fluid TOD|Sun & Moon Path",
        meta = (DisplayName = "Sunrise (HH:MM)"))
    FString SunriseTime = TEXT("05:00");

    /** Sunset time calculated from Latitude, Longitude and Season. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Fluid TOD|Sun & Moon Path",
        meta = (DisplayName = "Sunset (HH:MM)"))
    FString SunsetTime = TEXT("17:00");

    FRotator MoonLocalRotationOffset = FRotator(0.0f, 180.0f, 0.0f);

    // =========================================================================
    // Properties: Moon
    // =========================================================================

    /** Uses one fixed moon size instead of the per-slot Moon Source Scale. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Fluid TOD|Moon",
        meta = (DisplayName = "Use Constant Moon Size", InlineEditConditionToggle))
    bool bOverrideMoonSourceScale = true;

    /** When enabled, uses this fixed moon size and ignores 'Moon Source Scale' in every Time Slot. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Fluid TOD|Moon",
        meta = (DisplayName = "Constant Moon Size", EditCondition = "bOverrideMoonSourceScale",
            ClampMin = "0.0", UIMin = "0.0", UIMax = "10.0"))
    float OverriddenMoonSourceScale = 0.5f;

    /** Distance of the moon mesh from the sky center. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Fluid TOD|Moon",
        meta = (ClampMin = "0.0", UIMin = "1000.0", UIMax = "200000.0", ForceUnits = "Centimeters"))
    float MoonDistance = 50000.0f;

    /** Not functional in this version; kept for compatibility. */
    UPROPERTY(BlueprintReadWrite, Category = "Fluid TOD|Advanced")
    bool bAutoScaleMoonDistanceByMeshSize = true;

    /** Not functional in this version; kept for compatibility. */
    UPROPERTY(BlueprintReadWrite, Category = "Fluid TOD|Advanced", meta = (ClampMin = "1.0"))
    float MoonMeshReferenceRadius = 100.0f;

    /** Moon mesh scale for the given hour (includes the Constant Moon Size override and distance). */
    UFUNCTION(BlueprintPure, Category = "Fluid TOD|Advanced")
    float GetCalculatedMoonScale(float InTime) const;

    /** Places and scales the moon and moon glow meshes for the current time. */
    void UpdateMoonMeshTransform();

private:
    float GetScaledMoonDistance() const;

    // =========================================================================
    // Properties: Post Process
    // =========================================================================
public:
    /**
     * Eases the cross-fade between two Time Slot Post Process Volumes (slow at both ends, faster in
     * the middle) so grading follows the lighting curves more naturally. The start and end values are
     * unchanged; off = linear blend.
     */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, AdvancedDisplay, Category = "Fluid TOD|Post Process",
        meta = (DisplayName = "Smooth Post Process Blend"))
    bool bSmoothPostProcessBlend = true;

    /** Exposure offset (EV) over the day, added to the blended Post Process Exposure Compensation. X: hour (0-24). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Fluid TOD|Post Process",
        meta = (DisplayName = "Exposure Offset (EV)"))
    FRuntimeFloatCurve PPV_ExposureCompensationCurve;

    /** Multiplier over the day applied to the blended Post Process Bloom Intensity. X: hour (0-24). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Fluid TOD|Post Process",
        meta = (DisplayName = "Bloom Multiplier"))
    FRuntimeFloatCurve PPV_BrightnessCompensationCurve;

    /** White temperature offset (Kelvin) over the day, added to the blended Post Process White Temp. X: hour (0-24). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Fluid TOD|Post Process",
        meta = (DisplayName = "White Temp Offset (K, added)"))
    FRuntimeFloatCurve PPV_WhiteTempCompensationCurve;

    /** RGBA multiplier over the day applied to the blended Post Process Color Saturation. X: hour (0-24). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Fluid TOD|Post Process",
        meta = (DisplayName = "Saturation Multiplier"))
    FRuntimeCurveLinearColor PPV_ColorGradingCompensationCurve;

    // =========================================================================
    // Properties: Gameplay States
    // =========================================================================

    /** Hours at which each gameplay state begins. Each state can be used once (max 6). Used by Get Current TOD State. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Fluid TOD|Gameplay States",
        meta = (DisplayName = "Gameplay States", TitleProperty = "State", NonInterp))
    TArray<FTODTimePoint> TOD_State;

    // =========================================================================
    // Properties: Sequencer
    // =========================================================================
protected:
    /** Level Sequences that pause time and/or override lighting while they play. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Fluid TOD|Sequencer",
        meta = (TitleProperty = "SequenceActor"))
    TArray<FTODCinematicSetting> TargetCinematics;

    // Paused by the user (console, Blueprint). Kept separate so sequence play/stop never unpauses it.
    bool bUserPaused = false;
    // Paused by a playing sequence in TargetCinematics.
    bool bCinematicPaused = false;
    bool bIsVisualOverridden = false;

public:
    /** Re-evaluates which Target Cinematics are playing. Bound to sequence play/stop/pause events. */
    UFUNCTION()
    void EvaluateCinematicState();

    bool IsVisualOverridden() const { return bIsVisualOverridden; }

    /** True if time is paused by the user or by a playing sequence. */
    bool IsTimePaused() const { return bUserPaused || bCinematicPaused; }

    // =========================================================================
    // Properties: Advanced
    // =========================================================================

    /** Recommended ON. Keeps the sun/moon rig centered on the active camera so the moon stays aligned with its light direction when the camera moves far. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Fluid TOD|Advanced",
        meta = (DisplayName = "Keep Sky Centered on Camera"))
    bool bSkyFollowsActiveView = true;

    /** Also follow the active level editor viewport camera outside of PIE. Only one viewport can be correct at a time. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Fluid TOD|Advanced",
        meta = (DisplayName = "Also Follow Editor Viewport", EditCondition = "bSkyFollowsActiveView"))
    bool bFollowEditorViewport = true;

    /** Moves the sky rig to the active view. Returns true if it moved. */
    UFUNCTION(BlueprintCallable, Category = "Fluid TOD|Advanced")
    bool UpdateSkyAnchorPosition();

    /** Location of the active view: the player camera in game (includes Camera Cuts and Movie Render Queue), the active level viewport in the editor. */
    UFUNCTION(BlueprintPure, Category = "Fluid TOD|Advanced")
    bool GetActiveViewLocation(FVector& OutViewLocation) const;

    /** Angle (degrees) between the moon light direction and the moon mesh as seen from the active view. 0 = perfectly aligned. Debug helper. */
    UFUNCTION(BlueprintPure, Category = "Fluid TOD|Advanced")
    float GetMoonAlignmentErrorDeg() const;

private:
    void ResetSkyAnchorToActorOrigin();

    // =========================================================================
    // Components (found by tag in FindComponents)
    // =========================================================================
public:
    /** Post process component that receives the blended Time Slot post process settings. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, AdvancedDisplay, Category = "Fluid TOD|Advanced",
        meta = (DisplayName = "Runtime PPV", AllowPrivateAccess = "true"))
    TObjectPtr<class UPostProcessComponent> RuntimePPVComponent;

    UPROPERTY()
    TObjectPtr<class UDirectionalLightComponent> SunLightComponent;

    UPROPERTY()
    TObjectPtr<class UDirectionalLightComponent> MoonLightComponent;

    UPROPERTY()
    TObjectPtr<class USkyLightComponent> SkyLightComponent;

    UPROPERTY()
    TObjectPtr<class UExponentialHeightFogComponent> FogComponent;

    UPROPERTY()
    TObjectPtr<class USkyAtmosphereComponent> SkyAtmosphereComponent;

    UPROPERTY()
    TObjectPtr<class USceneComponent> PivotOrbitTiltComponent;

    UPROPERTY()
    TObjectPtr<class USceneComponent> PivotSunMoonComponent;

    UPROPERTY()
    TObjectPtr<class USceneComponent> MeshPivotComponent;

    /** Sky dome mesh (component tagged 'SkyDome'). */
    UPROPERTY(BlueprintReadOnly, Category = "Fluid TOD|Material")
    TObjectPtr<UStaticMeshComponent> SkyDomeMesh;

    /** Moon mesh (component tagged 'MoonMesh'). */
    UPROPERTY(BlueprintReadOnly, Category = "Fluid TOD|Material")
    TObjectPtr<UStaticMeshComponent> MoonMesh;

    /** Dynamic material instance of the moon mesh. */
    UPROPERTY(BlueprintReadWrite, Category = "Fluid TOD|Material")
    TObjectPtr<UMaterialInstanceDynamic> MoonMaterialInstance;

    /** Moon glow (halo) mesh (component tagged 'MoonGlow'). */
    UPROPERTY(BlueprintReadOnly, Category = "Fluid TOD|Material")
    TObjectPtr<UStaticMeshComponent> MoonGlowMesh;

    /** Dynamic material instance of the moon glow mesh. */
    UPROPERTY(BlueprintReadWrite, Category = "Fluid TOD|Material")
    TObjectPtr<UMaterialInstanceDynamic> MoonGlowMaterialInstance;

    /** Dynamic material instance of the sky dome mesh. */
    UPROPERTY(BlueprintReadWrite, Category = "Fluid TOD|Material")
    TObjectPtr<UMaterialInstanceDynamic> SkyMaterialInstance;

    /** Sets a scalar parameter on the sky dome material (bSkyDome = true) or the moon material (bSkyDome = false). */
    UFUNCTION(BlueprintCallable, Category = "Fluid TOD|Material")
    void SetMaterialScalarByName(FName ParameterName, float Value, bool bSkyDome);

    /** Sets a vector parameter on the sky dome material (bSkyDome = true) or the moon material (bSkyDome = false). */
    UFUNCTION(BlueprintCallable, Category = "Fluid TOD|Material")
    void SetMaterialVectorByName(FName ParameterName, FLinearColor Value, bool bSkyDome);

    // =========================================================================
    // Time API
    // =========================================================================
public:
    float CurrentSystemTime = 0.0f;

    /** Returns Start Time (hours, 0-24). */
    UFUNCTION(BlueprintPure, Category = "Fluid TOD")
    float GetStartTime() const;

    /** Sets Start Time (wrapped to 0-24) and jumps to it. */
    UFUNCTION(BlueprintCallable, Category = "Fluid TOD")
    void SetStartTime(float NewTime);

    /** Returns the current time of day in hours (0-24). */
    UFUNCTION(BlueprintPure, Category = "Fluid TOD",
        meta = (DisplayName = "Get Time of Day (Hours)", Keywords = "time hour clock get tod current"))
    float GetCurrentTime() const;

    /** Jumps to the given time of day in hours. Values outside 0-24 are wrapped (25 = 1:00, -1 = 23:00). */
    UFUNCTION(BlueprintCallable, Category = "Fluid TOD",
        meta = (DisplayName = "Set Time of Day (Hours)", Keywords = "time hour clock set tod current"))
    void SetCurrentTime(float NewTime);

    /** Time speed (hours per second) at the given hour, using the current Idle/Moving speed blend. Returns 0 while paused. */
    float CalculateCycleSpeed(float InTime) const;

    /** Returns the gameplay state at the given hour (pass Get Time of Day for the current state). */
    UFUNCTION(BlueprintPure, Category = "Fluid TOD",
        meta = (DisplayName = "Get Current TOD State", Keywords = "state day night dawn dusk sunrise sunset"))
    ETODState GetCurrentTODState(float InTime) const;

    /** True if the gameplay state at the given hour is TargetState. */
    UFUNCTION(BlueprintPure, Category = "Fluid TOD", meta = (Keywords = "state day night dawn dusk sunrise sunset"))
    bool IsTimeInState(float InTime, ETODState TargetState) const;

    /** Reverses the direction in which time flows. */
    UFUNCTION(BlueprintCallable, Category = "Fluid TOD", meta = (Keywords = "reverse rewind backward forward direction time"))
    void ToggleTimeDirection() { TimeDirection *= -1.0f; }

    /** Toggles the user pause. Pauses caused by Target Cinematics are not affected. */
    UFUNCTION(BlueprintCallable, Category = "Fluid TOD", meta = (Keywords = "pause resume stop time"))
    void ToggleTimePause() { bUserPaused = !bUserPaused; }

    /** Pauses or resumes time. Pauses caused by Target Cinematics are not affected. */
    UFUNCTION(BlueprintCallable, Category = "Fluid TOD", meta = (Keywords = "pause resume stop time"))
    void SetTimePaused(bool bPaused) { bUserPaused = bPaused; }

    /** Formats an hour value as HH:MM. */
    UFUNCTION(BlueprintPure, Category = "Fluid TOD", meta = (DisplayName = "Format Time (HH:MM)", Keywords = "time hour clock string text format display"))
    FString GetFormattedTimeAsString(float InTime) const;

private:
    float TargetSpeed = 0.0f;
    float CurrentSpeed = 1.0f;

    // Advances the Idle/Moving speed blend. Called once per Tick only.
    void UpdateSpeedBlend(float DeltaSeconds);

    // =========================================================================
    // Runtime Cache
    // =========================================================================
public:
    float LastEvaluatedTime = -1.0f;

    // Set by a user edit in the Details panel; the next bake may then show editor notifications
    // about the data (e.g. duplicate times). Bakes from construction, undo, preset load or the
    // console only write to LogFluidTOD. Reset at the end of every bake. Not serialized.
    bool bNotifyOnNextBake = false;
    float CachedMoonMeshRadius = -1.0f;
    FTODSunMoonSettings CachedSun;
    FTODMoonSettings CachedMoon;
    FTODSkyLightSettings CachedSky;
    FTODFogSettings CachedFog;
    FTODSkyAtmosphereSettings CachedAtmos;

    /** Forces the next UpdateTOD to re-apply every value, even if the time did not change. Call after any data change. */
    void InvalidateEvaluationCache();

    // =========================================================================
    // Properties: Debug
    // =========================================================================

    /** Shows the current lighting values on screen during PIE (enable before pressing Play). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Fluid TOD|Debug",
        meta = (DisplayName = "Show Debug Info (PIE)"))
    bool bEnableDebugPrint = false;

    /** Interval between debug updates. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Fluid TOD|Debug",
        meta = (EditCondition = "bEnableDebugPrint", ClampMin = "0.1", UIMin = "0.1", UIMax = "10.0", ForceUnits = "Seconds"))
    float DebugPrintInterval = 1.0f;

    // =========================================================================
    // Functions: System
    // =========================================================================

    /** Rebuilds the curves from the Time Slots. */
    UFUNCTION(BlueprintCallable, Category = "Fluid TOD|Advanced")
    void BakeTODCurves();

    /** Applies the lighting for the given hour. */
    UFUNCTION(BlueprintCallable, Category = "Fluid TOD|Advanced")
    void UpdateTOD(float CurrentTime);

    void GetTODSettingsAtTime(
        float InTime,
        FTODSunMoonSettings& OutSun,
        FTODMoonSettings& OutMoon,
        FTODSkyLightSettings& OutSkyLight,
        FTODFogSettings& OutFog,
        FTODSkyAtmosphereSettings& OutSkyAtmosphere);

    /** Moon Source Scale from the baked curves at the given hour. */
    UFUNCTION(BlueprintPure, Category = "Fluid TOD|Advanced")
    float GetMoonSourceScaleAtTime(float InTime) const;

    /** Moon Glow Scale from the baked curves at the given hour. */
    UFUNCTION(BlueprintPure, Category = "Fluid TOD|Advanced")
    float GetMoonGlowScaleAtTime(float InTime) const;

    /** Moon light intensity from the baked curves at the given hour. */
    UFUNCTION(BlueprintPure, Category = "Fluid TOD|Advanced")
    float GetMoonIntensity(float InTime) const;

    /** Sun light intensity from the baked curves at the given hour. */
    UFUNCTION(BlueprintPure, Category = "Fluid TOD|Advanced")
    float GetSunIntensity(float InTime) const;

    /** Current time speed scaled by 50 for display. InTime is ignored (the current time is used). Has no side effects. */
    UFUNCTION(BlueprintPure, Category = "Fluid TOD|Advanced")
    float GetFinalSpeed(float InTime);

    /** Rotates the sun/moon pivot for the given hour. */
    void UpdatePivotRotation(float InTime);

    void ApplyPPVBlending(float CurrentTime);

    /** Finds the tagged components (Sun, Moon, SkyDome, MoonMesh, MoonGlow, PivotOrbitTilt, PivotSunMoon, MeshPivot). */
    UFUNCTION(BlueprintCallable, Category = "Fluid TOD|Advanced")
    void FindComponents();

    void SortTODDataArray();

    // =========================================================================
    // Functions: Geography
    // =========================================================================

    /** Recalculates sunrise/sunset from Latitude, Longitude and Season. */
    void UpdateSunTimes();

    /** Sun/moon pivot rotation for the given hour. */
    FQuat CalculatePivotRotation(float InTime) const;

    // =========================================================================
    // Functions: Preset (editor only; do nothing in packaged games)
    // =========================================================================

    /** Create a new preset asset from the current Time Slots (Post Process Volume references are not stored). */
    UFUNCTION(BlueprintCallable, CallInEditor, Category = "Fluid TOD|Presets",
        meta = (DisplayName = "Save As New Preset..."))
    void SaveNewPreset();

    /** Overwrite the preset assigned in 'Active Preset' with the current Time Slots. Press Ctrl+S afterwards to save it to disk. */
    UFUNCTION(BlueprintCallable, CallInEditor, Category = "Fluid TOD|Presets",
        meta = (DisplayName = "Save to Linked Preset"))
    void SaveCurrentPreset();

    /** Opens a dialog to choose a preset, then applies it (replaces all Time Slots; Ctrl+Z to undo). */
    UFUNCTION(BlueprintCallable, Category = "Fluid TOD|Presets")
    void OpenPresetDialog();

    /** Applies 'Active Preset' (replaces all Time Slots; Ctrl+Z to undo). */
    UFUNCTION(BlueprintCallable, Category = "Fluid TOD|Presets")
    void LoadSelectedPreset();

    // =========================================================================
    // Functions: Editor & Helper
    // =========================================================================

    /** Redraws the level editor viewports (editor only). */
    UFUNCTION(BlueprintCallable, Category = "Fluid TOD|Advanced")
    void ForceViewportRedraw();

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
    virtual void Tick(float DeltaSeconds) override;

    // Tick in editor viewports too (LEVELTICK_ViewportsOnly) so the sky anchor follows the editor camera.
    virtual bool ShouldTickIfViewportsOnly() const override { return true; }

private:
    FTODSystem TODSystem;
    FTimerHandle DebugTimerHandle;

    void ApplyStaticSunMoonOffsets();

    UFUNCTION()
    void PrintTODDebugInfo();

    // Wraps any hour value into [0, 24).
    static float WrapStartTime(float InTime);

    // Logs (and in the editor, notifies) once per change which tagged components are missing.
    void ReportMissingComponents();
    FString LastReportedMissingComponents;

private:
    bool bRebakeRequested = false;
    void RequestDeferredRebake();

#if WITH_EDITOR
protected:
    virtual void PostInitProperties() override;
    virtual void BeginDestroy() override;
    virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
    virtual void PreEditChange(FProperty* PropertyAboutToChange) override;
    virtual void PostEditChangeChainProperty(FPropertyChangedChainEvent& PropertyChangedEvent) override;
    virtual void OnConstruction(const FTransform& Transform) override;
    virtual void PostEditMove(bool bFinished) override;
    virtual void PostEditUndo() override;

private:
    void OnExternalPropertyChanged(UObject* Object, FPropertyChangedEvent& PropertyChangedEvent);
    FDelegateHandle PropertyChangeDelegateHandle;

    // Moves the sky anchor back to the actor origin before saving (and restores it after),
    // so the view-follow offset is never serialized into the level.
    void OnPreSaveWorld(class UWorld* InWorld, FObjectPreSaveContext InContext);
    void OnPostSaveWorld(class UWorld* InWorld, FObjectPostSaveContext InContext);
    FDelegateHandle PreSaveWorldHandle;
    FDelegateHandle PostSaveWorldHandle;

    bool bPendingPPVUpdate = false;

    // Snapshot of TOD_DataArray taken right before a Time Slot edit (used to revert invalid times).
    TArray<FTODMasterData> PreEditTOD_DataArray;

    // True once the "actor is kept at the world origin" notice was shown for this actor.
    bool bOriginSnapNotified = false;
#endif
};
