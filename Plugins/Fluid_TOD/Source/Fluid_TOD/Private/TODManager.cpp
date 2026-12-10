// Copyright 2026 Seunghee Lee. All Rights Reserved.

#include "TODManager.h"

#include "Fluid_TOD.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/SceneComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/PostProcessComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Engine/PostProcessVolume.h"
#include "Curves/RichCurve.h"
#include "TimerManager.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "LevelSequenceActor.h"
#include "LevelSequencePlayer.h"
#include "EngineUtils.h"
#include "Engine/StaticMesh.h"

#include "TODCurveEvaluator.h"
#include "Materials/MaterialInstanceDynamic.h"

#if WITH_EDITOR
#include "Editor.h"
#include "LevelEditorViewport.h"
#include "UObject/ObjectSaveContext.h"
#include "Framework/Notifications/NotificationManager.h"
#include "Widgets/Notifications/SNotificationList.h"
#endif


ATODManager::ATODManager()
{
	PrimaryActorTick.bCanEverTick = true;
	// Update the anchor after camera/sequencer evaluation so it is aligned without a frame of lag.
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;

	RuntimePPVComponent = CreateDefaultSubobject<UPostProcessComponent>(TEXT("RuntimePPVComponent"));

	if (RootComponent) RuntimePPVComponent->SetupAttachment(RootComponent);
	else RootComponent = RuntimePPVComponent;

	RuntimePPVComponent->bUnbound = true;
	RuntimePPVComponent->Priority = 1;

	CurveData = CreateDefaultSubobject<UTODCurveContainer>(TEXT("CurveData"));

	// Default gameplay states follow the default sunrise (5:00) and sunset (17:00).
	FTODTimePoint DawnPoint; DawnPoint.State = ETODState::Dawn; DawnPoint.StartTime = 4.0f; TOD_State.Add(DawnPoint);
	FTODTimePoint SunrisePoint; SunrisePoint.State = ETODState::Sunrise; SunrisePoint.StartTime = 5.0f; TOD_State.Add(SunrisePoint);
	FTODTimePoint DayPoint; DayPoint.State = ETODState::Day; DayPoint.StartTime = 7.0f; TOD_State.Add(DayPoint);
	FTODTimePoint SunsetPoint; SunsetPoint.State = ETODState::Sunset; SunsetPoint.StartTime = 16.0f; TOD_State.Add(SunsetPoint);
	FTODTimePoint DuskPoint; DuskPoint.State = ETODState::Dusk; DuskPoint.StartTime = 17.0f; TOD_State.Add(DuskPoint);
	FTODTimePoint NightPoint; NightPoint.State = ETODState::Night; NightPoint.StartTime = 18.5f; TOD_State.Add(NightPoint);

	// Flat 1.0 speed curve by default. Without keys the curve would evaluate to 0 and stop time in packaged builds.
	if (FRichCurve* SpeedCurve = CycleSpeedCurve.GetRichCurve())
	{
		SpeedCurve->AddKey(0.0f, 1.0f);
		SpeedCurve->AddKey(24.0f, 1.0f);
		SpeedCurve->PreInfinityExtrap = RCCE_Cycle;
		SpeedCurve->PostInfinityExtrap = RCCE_Cycle;
	}
}

// ======= System =========

// Game start
void ATODManager::BeginPlay()
{
	Super::BeginPlay();

	for (FTODCinematicSetting& Setting : TargetCinematics)
	{
		if (IsValid(Setting.SequenceActor))
		{
			if (ULevelSequencePlayer* SeqPlayer = Setting.SequenceActor->GetSequencePlayer())
			{
				// Re-evaluate the cinematic state whenever a sequence plays, stops or pauses.
				SeqPlayer->OnPlay.AddUniqueDynamic(this, &ATODManager::EvaluateCinematicState);
				SeqPlayer->OnStop.AddUniqueDynamic(this, &ATODManager::EvaluateCinematicState);
				SeqPlayer->OnPause.AddUniqueDynamic(this, &ATODManager::EvaluateCinematicState);
			}
		}
	}

	// A sequence may already be playing (auto play ran before this BeginPlay), so evaluate once now.
	EvaluateCinematicState();

	// FindComponents() is called inside BakeTODCurves(), so it is not called again here.
	UpdateSunTimes();
	SortTODDataArray();

	BakeTODCurves();
	ReportMissingComponents();
	UpdateTOD(StartTime);
	ApplyStaticSunMoonOffsets();
	UpdatePivotRotation(StartTime);

	// Start aligned from the very first frame.
	UpdateSkyAnchorPosition();
	UpdateMoonMeshTransform();

	if (bEnableDebugPrint) GetWorldTimerManager().SetTimer(DebugTimerHandle, this, &ATODManager::PrintTODDebugInfo, DebugPrintInterval, true);
}

void ATODManager::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	for (FTODCinematicSetting& Setting : TargetCinematics)
	{
		if (!IsValid(Setting.SequenceActor))
		{
			continue;
		}

		if (ULevelSequencePlayer* SeqPlayer = Setting.SequenceActor->GetSequencePlayer())
		{
			SeqPlayer->OnPlay.RemoveDynamic(this, &ATODManager::EvaluateCinematicState);
			SeqPlayer->OnStop.RemoveDynamic(this, &ATODManager::EvaluateCinematicState);
			SeqPlayer->OnPause.RemoveDynamic(this, &ATODManager::EvaluateCinematicState);
		}
	}

	GetWorldTimerManager().ClearTimer(DebugTimerHandle);

	Super::EndPlay(EndPlayReason);
}

void ATODManager::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	const UWorld* World = GetWorld();
	if (!World) return;

	// A dedicated server renders nothing, so view tracking, mesh transforms and other
	// visual-only updates are skipped there.
	const bool bIsDedicatedServer = World->GetNetMode() == NM_DedicatedServer;

	// The anchor always follows the view, regardless of pause/cinematic/editor state (except on servers).
	const bool bAnchorMoved = !bIsDedicatedServer && UpdateSkyAnchorPosition();

	if (!World->IsGameWorld())
	{
		// Editor viewport: time does not advance; only apply the anchor movement to the meshes.
		if (bAnchorMoved)
		{
			UpdateMoonMeshTransform();
		}
		return;
	}

	if (IsTimePaused())
	{
		if (bAnchorMoved)
		{
			UpdateMoonMeshTransform();
		}
		return;
	}

	UpdateSpeedBlend(DeltaSeconds);
	const float Speed = CalculateCycleSpeed(CurrentSystemTime) * TimeDirection;

	float NewTime = CurrentSystemTime + Speed * DeltaSeconds;
	NewTime = FMath::Fmod(NewTime, 24.0f);
	if (NewTime < 0.0f)
	{
		NewTime += 24.0f;
	}

	// While a sequence overrides the visuals, it owns the sun/moon, so the pivot is left alone too.
	if (!bIsDedicatedServer && !IsVisualOverridden())
	{
		UpdatePivotRotation(NewTime);
	}

	// CurrentSystemTime (used by gameplay queries such as GetCurrentTODState) is always updated.
	// Visual work (curve evaluation, light setters) is skipped inside UpdateTOD on servers.
	UpdateTOD(NewTime);

	if (!bIsDedicatedServer)
	{
		UpdateMoonMeshTransform();
	}
}

void ATODManager::SetMaterialScalarByName(
	FName ParameterName,
	float Value,
	bool bSkyDome)
{
	UMaterialInstanceDynamic* MID =
		bSkyDome
		? SkyMaterialInstance
		: MoonMaterialInstance;

	if (!IsValid(MID))
	{
		return;
	}

	MID->SetScalarParameterValue(ParameterName, Value);
}

void ATODManager::SetMaterialVectorByName(
	FName ParameterName,
	FLinearColor Value,
	bool bSkyDome)
{
	UMaterialInstanceDynamic* MID =
		bSkyDome
		? SkyMaterialInstance
		: MoonMaterialInstance;

	if (!IsValid(MID))
	{
		return;
	}

	MID->SetVectorParameterValue(ParameterName, Value);
}

// Decides, from the playing Target Cinematics, whether time is paused and visuals are overridden.
void ATODManager::EvaluateCinematicState()
{
	// Only the cinematic flags are reset here; the user pause (bUserPaused) is never touched.
	bCinematicPaused = false;
	bIsVisualOverridden = false;

	// Check which sequences are playing.
	for (const FTODCinematicSetting& Setting : TargetCinematics)
	{
		if (!IsValid(Setting.SequenceActor))
		{
			continue;
		}

		ULevelSequencePlayer* SeqPlayer = Setting.SequenceActor->GetSequencePlayer();
		if (!IsValid(SeqPlayer) || !SeqPlayer->IsPlaying())
		{
			continue;
		}

		if (Setting.bPauseTime) bCinematicPaused = true;
		if (Setting.bOverrideVisuals) bIsVisualOverridden = true;
	}
}

float ATODManager::GetStartTime() const
{
	return StartTime;
}

void ATODManager::SetStartTime(float NewTime)
{
	StartTime = WrapStartTime(NewTime);
	CurrentSystemTime = StartTime;

	SortTODDataArray();
	UpdatePivotRotation(StartTime);
	UpdateTOD(StartTime);
	UpdateMoonMeshTransform();

#if WITH_EDITOR
	ForceViewportRedraw();
#endif
}

float ATODManager::GetCurrentTime() const
{
	return CurrentSystemTime;
}

void ATODManager::SetCurrentTime(float NewTime)
{
	CurrentSystemTime = WrapStartTime(NewTime);

	UpdatePivotRotation(CurrentSystemTime);
	UpdateTOD(CurrentSystemTime);
	UpdateMoonMeshTransform();

#if WITH_EDITOR
	ForceViewportRedraw();
#endif
}

void ATODManager::UpdateSpeedBlend(float DeltaSeconds)
{
	if (IsValid(PlayerRef) && PlayerRef->GetVelocity().SizeSquared() > 0.0)
	{
		TargetSpeed = ActiveDaySpeed;
	}
	else
	{
		TargetSpeed = IdleDaySpeed;
	}

	CurrentSpeed = FMath::FInterpTo(CurrentSpeed, TargetSpeed, DeltaSeconds, InterpSpeed);
}

float ATODManager::CalculateCycleSpeed(float InTime) const
{
	if (IsTimePaused())
	{
		return 0.0f;
	}

	float SafeTime = FMath::Fmod(InTime, 24.0f);
	if (SafeTime < 0.0f) SafeTime += 24.0f;

	const float BaseMultiplier = (DayCycleDuration > 0.0f) ? (24.0f / (DayCycleDuration * 60.0f)) : 0.0f;

	// A curve without keys evaluates to 0, which would stop time; treat it as a flat 1.0.
	float CurveValue = 1.0f;
	const FRichCurve* EvalCurve = CycleSpeedCurve.GetRichCurveConst();
	if (EvalCurve && EvalCurve->GetNumKeys() > 0)
	{
		CurveValue = EvalCurve->Eval(SafeTime);
	}

	return CurrentSpeed * BaseMultiplier * CurveValue;
}

ETODState ATODManager::GetCurrentTODState(float InTime) const
{
	if (TOD_State.IsEmpty())
	{
		return ETODState::Day;
	}

	const float SafeTime = WrapStartTime(InTime);

	// Independent of array order: the entry with the latest StartTime <= SafeTime wins.
	// Before the earliest entry, the latest entry of the previous day is still active.
	int32 BestIndex = INDEX_NONE;
	int32 LatestIndex = 0;
	for (int32 i = 0; i < TOD_State.Num(); ++i)
	{
		const float Start = TOD_State[i].StartTime;
		if (Start <= SafeTime && (BestIndex == INDEX_NONE || Start >= TOD_State[BestIndex].StartTime))
		{
			BestIndex = i;
		}
		if (Start >= TOD_State[LatestIndex].StartTime)
		{
			LatestIndex = i;
		}
	}

	return TOD_State[BestIndex != INDEX_NONE ? BestIndex : LatestIndex].State;
}

bool ATODManager::IsTimeInState(float InTime, ETODState TargetState) const
{
	return GetCurrentTODState(InTime) == TargetState;
}

void ATODManager::PrintTODDebugInfo()
{
	if (!bEnableDebugPrint || !GEngine) return;

	FTODSunMoonSettings Sun;
	FTODMoonSettings Moon;
	FTODSkyLightSettings Sky;
	FTODFogSettings Fog;
	FTODSkyAtmosphereSettings Atmos;
	GetTODSettingsAtTime(CurrentSystemTime, Sun, Moon, Sky, Fog, Atmos);

	float ActualSkyEmissive = 0.f;
	float ActualMoonEmissive = 0.f;
	float ActualMoonScale =
		bOverrideMoonSourceScale
		? OverriddenMoonSourceScale
		: Moon.Moon_Source_Scale;
	float ActualMoonGlowEmissive = 0.f;
	float ActualMoonGlowScale = Moon.Moon_Glow_Scale;

	if (IsValid(SkyMaterialInstance))
	{
		SkyMaterialInstance->GetScalarParameterValue(
			FMaterialParameterInfo(TEXT("SkyTextureEmissiveIntensity")),
			ActualSkyEmissive
		);
	}

	if (IsValid(MoonMaterialInstance))
	{
		MoonMaterialInstance->GetScalarParameterValue(
			FMaterialParameterInfo(TEXT("MoonSourceEmissiveIntensity")),
			ActualMoonEmissive
		);
	}

	if (IsValid(MoonGlowMaterialInstance))
	{
		MoonGlowMaterialInstance->GetScalarParameterValue(
			FMaterialParameterInfo(TEXT("MoonGlowEmissiveIntensity")),
			ActualMoonGlowEmissive
		);
	}

	float CurrentBloom = 0.0f;
	float CurrentExpMin = 0.0f;
	float CurrentExpMax = 0.0f;
	float CurrentTemp = 6500.0f;
	FVector4 CurrentSaturation = FVector4(1.0f, 1.0f, 1.0f, 1.0f);

	if (IsValid(RuntimePPVComponent))
	{
		CurrentBloom = RuntimePPVComponent->Settings.BloomIntensity;
		CurrentExpMin = RuntimePPVComponent->Settings.AutoExposureMinBrightness;
		CurrentExpMax = RuntimePPVComponent->Settings.AutoExposureMaxBrightness;
		CurrentTemp = RuntimePPVComponent->Settings.WhiteTemp;
		CurrentSaturation = RuntimePPVComponent->Settings.ColorSaturation;
	}

	FString StateStr = StaticEnum<ETODState>()->GetNameStringByValue(static_cast<int64>(GetCurrentTODState(CurrentSystemTime)));

	FString DebugMsg = FString::Printf(TEXT(
		"=========== TOD System Debug ===========\n"
		"\tTime   %s\t\t\t\t\t[%s]\n"
		"--------------------------------------------------\n"
		"[Sun] Intensity %.2f | Angle %.1f\n"
		"[SunIndirect] Intensity %.2f\n"
		"\n"
		"[Moon] Intensity %.2f | Angle %.1f \n"
		"[MoonIndirect] Intensity %.2f\n"
		"[MoonSource] Scale %.1f | Emissive Intensity %.1f\n"
		"[MoonGlow] Scale %.1f | Emissive Intensity %.1f\n"
		"[MoonAlign] View Alignment Error %.3f deg\n"
		"\n"
		"[SkyLight] Intensity %.2f | Indirect Intensity %.1f\n"
		"[SkyDome] Sky Emissive Intensity %.2f\n"
		"[Stars] Emissive Intensity %.2f\n"
		"\n"
		"[Fog] Density %.5f | Height Falloff %.5f\n"
		"[Atmos] Mie Scattering Scale %.5f\n"
		"--------------------------------------------------\n"
		"[PPV] Bloom: %.2f\n"
		"[PPV] Min EV100: % .2f | Max EV100: % .2f\n"
		"[PPV] White Temp: %.0fK\n"
		"[PPV] Saturation: (R:%.2f, G:%.2f, B:%.2f)\n"
		"--------------------------------------------------"
	),
		*GetFormattedTimeAsString(CurrentSystemTime),
		*StateStr,
		Sun.Intensity, Sun.Source_Angle,
		Sun.Indirect_Light_Intensity,
		Moon.Intensity, Moon.Source_Angle,
		Moon.Indirect_Light_Intensity,
		ActualMoonScale, ActualMoonEmissive,
		ActualMoonGlowScale, ActualMoonGlowEmissive,
		GetMoonAlignmentErrorDeg(),
		Sky.Sky_Light_Intensity, Sky.Sky_Indirect_Lighting_Intensity,
		ActualSkyEmissive,
		Sky.Star_Emissive_Intensity,
		Fog.Fog_Density, Fog.Fog_Height_Falloff,
		Atmos.Mie_Scattering_Scale,
		CurrentBloom,
		CurrentExpMin, CurrentExpMax,
		CurrentTemp,
		CurrentSaturation.X, CurrentSaturation.Y, CurrentSaturation.Z
	);

	// Print on screen.
	GEngine->AddOnScreenDebugMessage(1357, DebugPrintInterval + 0.1f, FColor::Yellow, DebugMsg);
}

FString ATODManager::GetFormattedTimeAsString(float InTime) const
{
	// Wrap to 0-24.
	float SafeTime = FMath::Fmod(InTime, 24.0f);
	if (SafeTime < 0.0f) SafeTime += 24.0f;
	if (FMath::IsNearlyEqual(SafeTime, 24.0f, 0.001f)) SafeTime = 0.0f;

	int32 Hours = FMath::FloorToInt(SafeTime);
	int32 Minutes = FMath::FloorToInt((SafeTime - Hours) * 60.0f);

	return FString::Printf(TEXT("%02d:%02d"), Hours, Minutes);
}

// Sort Time Slots by time.
void ATODManager::SortTODDataArray()
{
	if (TOD_DataArray.Num() < 2) return;
	TOD_DataArray.StableSort([](const FTODMasterData& A, const FTODMasterData& B) { return A.Time < B.Time; });
}

float ATODManager::GetCalculatedMoonScale(float InTime) const
{
	float TargetScale = bOverrideMoonSourceScale ? OverriddenMoonSourceScale : GetMoonSourceScaleAtTime(InTime);

	TargetScale = FMath::Max(TargetScale, 0.001f);

	const float ReferenceDistance = 10000.0f;
	float DistanceRatio = GetScaledMoonDistance() / ReferenceDistance;

	return TargetScale * DistanceRatio;
}

float ATODManager::GetScaledMoonDistance() const
{
	if (!bAutoScaleMoonDistanceByMeshSize || !IsValid(MoonMesh))
	{
		return MoonDistance;
	}

	UStaticMesh* Mesh = MoonMesh->GetStaticMesh();
	if (!Mesh)
	{
		return MoonDistance;
	}

	if (CachedMoonMeshRadius <= UE_KINDA_SMALL_NUMBER || MoonMeshReferenceRadius <= UE_KINDA_SMALL_NUMBER)
	{
		return MoonDistance;
	}

	return MoonDistance * (CachedMoonMeshRadius / MoonMeshReferenceRadius);
}

void ATODManager::UpdateMoonMeshTransform()
{
	if (!IsValid(MoonMesh))
	{
		return;
	}

	if (IsValid(MeshPivotComponent))
	{
		MeshPivotComponent->SetRelativeRotation(MoonLocalRotationOffset);
	}

	const float ActualDistance = GetScaledMoonDistance();
	MoonMesh->SetRelativeLocation(FVector(-ActualDistance, 0.0f, 0.0f));

	const float BaseScale = FMath::Max(bOverrideMoonSourceScale ? OverriddenMoonSourceScale : GetMoonSourceScaleAtTime(CurrentSystemTime), 0.001f);
	MoonMesh->SetRelativeScale3D(FVector((BaseScale * (ActualDistance / 100000.0f)))); // Moon size.

	if (IsValid(MoonGlowMesh) && IsValid(MeshPivotComponent))
	{
		const float GlowScale = FMath::Max(GetMoonGlowScaleAtTime(CurrentSystemTime), 0.001f);
		MoonGlowMesh->SetRelativeScale3D(FVector((GlowScale * (ActualDistance / 100000.0f)))); // Moon glow size.
	}
}

// ======== Curve Evaluation =========
void ATODManager::BakeTODCurves()
{
	FTODCurveEvaluator::BakeTODCurves(this);

	// Curves changed: make sure the next UpdateTOD re-applies everything even at the same time.
	InvalidateEvaluationCache();

	// The user-edit notification request is consumed by exactly one bake.
	bNotifyOnNextBake = false;
}

void ATODManager::InvalidateEvaluationCache()
{
	LastEvaluatedTime = -1.0f;
	TODSystem.InvalidateEvaluationCache();
}

void ATODManager::ReportMissingComponents()
{
	TArray<FString> Missing;
	if (!IsValid(SunLightComponent)) Missing.Add(TEXT("Sun (Directional Light)"));
	if (!IsValid(MoonLightComponent)) Missing.Add(TEXT("Moon (Directional Light)"));
	if (!IsValid(SkyDomeMesh)) Missing.Add(TEXT("SkyDome (Static Mesh)"));
	if (!IsValid(MoonMesh)) Missing.Add(TEXT("MoonMesh (Static Mesh)"));
	if (!IsValid(MoonGlowMesh)) Missing.Add(TEXT("MoonGlow (Static Mesh)"));
	if (!IsValid(PivotOrbitTiltComponent)) Missing.Add(TEXT("PivotOrbitTilt"));
	if (!IsValid(PivotSunMoonComponent)) Missing.Add(TEXT("PivotSunMoon"));
	if (!IsValid(MeshPivotComponent)) Missing.Add(TEXT("MeshPivot"));

	const FString MissingList = FString::Join(Missing, TEXT(", "));

	// Report each distinct problem only once per actor.
	if (MissingList == LastReportedMissingComponents)
	{
		return;
	}
	LastReportedMissingComponents = MissingList;

	if (Missing.Num() == 0)
	{
		return;
	}

	const UWorld* World = GetWorld();
	if (!World || (World->WorldType != EWorldType::Editor && !World->IsGameWorld()))
	{
		// Skip Blueprint editor previews and other transient worlds.
		return;
	}

	UE_LOG(LogFluidTOD, Warning,
		TEXT("Fluid TOD: no component tagged %s on %s. Those parts of the sky will not update. Add the component tags (see the documentation)."),
		*MissingList, *GetActorNameOrLabel());

#if WITH_EDITOR
	if (World->WorldType == EWorldType::Editor)
	{
		FNotificationInfo Info(FText::Format(
			NSLOCTEXT("FluidTOD", "MissingComponentTags", "Fluid TOD: no component tagged {0} on {1}. Those parts of the sky will not update. See Quick Start, section 10 (component tags)."),
			FText::FromString(MissingList),
			FText::FromString(GetActorNameOrLabel())));
		Info.ExpireDuration = 8.0f;
		TSharedPtr<SNotificationItem> Item = FSlateNotificationManager::Get().AddNotification(Info);
		if (Item.IsValid())
		{
			Item->SetCompletionState(SNotificationItem::CS_Fail);
		}
	}
#endif
}

void ATODManager::ApplyPPVBlending(float CurrentTime)
{
	FTODCurveEvaluator::ApplyPPVBlending(this, CurrentTime);
}

void ATODManager::GetTODSettingsAtTime(
	float InTime,
	FTODSunMoonSettings& OutSun,
	FTODMoonSettings& OutMoon,
	FTODSkyLightSettings& OutSkyLight,
	FTODFogSettings& OutFog,
	FTODSkyAtmosphereSettings& OutSkyAtmosphere)
{
	FTODCurveEvaluator::GetTODSettingsAtTime(
		this,
		InTime,
		OutSun,
		OutMoon,
		OutSkyLight,
		OutFog,
		OutSkyAtmosphere
	);
}

// =========================================================
// Sky Anchor: follow the active view
// =========================================================

bool ATODManager::GetActiveViewLocation(FVector& OutViewLocation) const
{
	const UWorld* World = GetWorld();
	if (!World) return false;

	if (World->IsGameWorld())
	{
		// Camera Cut tracks, CineCameras and Movie Render Queue all go through the local
		// player's view target, so the PlayerCameraManager covers every case.
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			APlayerController* PC = It->Get();
			if (!PC || !PC->IsLocalPlayerController())
			{
				continue;
			}

			if (const APlayerCameraManager* CamMgr = PC->PlayerCameraManager)
			{
				OutViewLocation = CamMgr->GetCameraLocation();
				return true;
			}

			FVector ViewLoc = FVector::ZeroVector;
			FRotator ViewRot = FRotator::ZeroRotator;
			PC->GetPlayerViewPoint(ViewLoc, ViewRot);
			OutViewLocation = ViewLoc;
			return true;
		}

		return false;
	}

#if WITH_EDITOR
	if (!bFollowEditorViewport || !GEditor)
	{
		return false;
	}

	// During Sequencer preview the level viewport is locked to the cine camera,
	// so the viewport client's ViewLocation is the cine camera location.
	const FLevelEditorViewportClient* Client = GCurrentLevelEditingViewportClient;

	if (!Client || !Client->IsPerspective() || Client->GetWorld() != World)
	{
		Client = nullptr;

		for (const FLevelEditorViewportClient* Candidate : GEditor->GetLevelViewportClients())
		{
			if (Candidate &&
				Candidate->IsPerspective() &&
				Candidate->IsVisible() &&
				Candidate->GetWorld() == World)
			{
				Client = Candidate;
				break;
			}
		}
	}

	if (Client)
	{
		OutViewLocation = Client->GetViewLocation();
		return true;
	}
#endif

	return false;
}

void ATODManager::ResetSkyAnchorToActorOrigin()
{
	if (!IsValid(PivotOrbitTiltComponent))
	{
		return;
	}

	const FVector ActorLocation = GetActorLocation();
	if (PivotOrbitTiltComponent->GetComponentLocation().Equals(ActorLocation, 0.01f))
	{
		return;
	}

	PivotOrbitTiltComponent->SetWorldLocation(ActorLocation, false, nullptr, ETeleportType::TeleportPhysics);
}

bool ATODManager::UpdateSkyAnchorPosition()
{
	if (!IsValid(PivotOrbitTiltComponent))
	{
		return false;
	}

#if WITH_EDITOR
	// Touching transforms during Undo/Redo would corrupt the transaction.
	if (GIsTransacting)
	{
		return false;
	}
#endif

	if (!bSkyFollowsActiveView)
	{
		ResetSkyAnchorToActorOrigin();
		return false;
	}

	FVector ViewLocation = FVector::ZeroVector;
	if (!GetActiveViewLocation(ViewLocation))
	{
		return false;
	}

	if (PivotOrbitTiltComponent->GetComponentLocation().Equals(ViewLocation, 0.01f))
	{
		return false;
	}

	PivotOrbitTiltComponent->SetWorldLocation(ViewLocation, false, nullptr, ETeleportType::TeleportPhysics);
	return true;
}

float ATODManager::GetMoonAlignmentErrorDeg() const
{
	if (!IsValid(MoonMesh) || !IsValid(MoonLightComponent))
	{
		return 0.0f;
	}

	FVector ViewLocation = FVector::ZeroVector;
	if (!GetActiveViewLocation(ViewLocation))
	{
		return 0.0f;
	}

	const FVector ToMoon = (MoonMesh->GetComponentLocation() - ViewLocation).GetSafeNormal();
	const FVector ToMoonFromLight = -MoonLightComponent->GetForwardVector();

	if (ToMoon.IsNearlyZero())
	{
		return 0.0f;
	}

	const float Dot = FMath::Clamp(FVector::DotProduct(ToMoon, ToMoonFromLight), -1.0f, 1.0f);
	return FMath::RadiansToDegrees(FMath::Acos(Dot));
}

float ATODManager::GetMoonSourceScaleAtTime(float InTime) const
{
	return FTODCurveEvaluator::GetMoonSourceScaleAtTime(this, InTime);
}

float ATODManager::GetMoonGlowScaleAtTime(float InTime) const
{
	return FTODCurveEvaluator::GetMoonGlowScaleAtTime(this, InTime);
}

float ATODManager::GetMoonIntensity(float InTime) const
{
	return FTODCurveEvaluator::GetMoonIntensity(this, InTime);
}

float ATODManager::GetSunIntensity(float InTime) const
{
	return FTODCurveEvaluator::GetSunIntensity(this, InTime);
}

float ATODManager::GetFinalSpeed(float InTime)
{
	// Side-effect free: the speed blend is advanced only in Tick (UpdateSpeedBlend).
	// The x50 scale is kept for the Blueprint display that consumes this value.
	return CalculateCycleSpeed(CurrentSystemTime) * 50.0f;
}

void ATODManager::UpdatePivotRotation(float InTime)
{
	if (!IsValid(PivotSunMoonComponent))
	{
		return;
	}

	PivotSunMoonComponent->SetRelativeRotation(
		CalculatePivotRotation(InTime)
	);
}

FQuat ATODManager::CalculatePivotRotation(float InTime) const
{
	return TODSystem.CalculatePivotRotation(this, InTime);
}

float ATODManager::WrapStartTime(float InTime)
{
	float Wrapped = FMath::Fmod(InTime, 24.0f);
	if (Wrapped < 0.0f)
	{
		Wrapped += 24.0f;
	}
	if (FMath::IsNearlyEqual(Wrapped, 24.0f, 0.001f)) return 0.0f;
	return Wrapped;
}

void ATODManager::ApplyStaticSunMoonOffsets()
{
	if (IsValid(PivotOrbitTiltComponent))
	{
		const FRotator OrbitTiltRotation(0.0f, SunAzimuthOffset, 0.0f);

		PivotOrbitTiltComponent->SetRelativeRotation(OrbitTiltRotation);
	}

	if (IsValid(MoonLightComponent))
	{
		MoonLightComponent->SetRelativeRotation(MoonLocalRotationOffset);
	}

	//UpdateMoonMeshTransform();
}

// Sunrise direction (azimuth) setter
void ATODManager::SetSunAzimuthOffset(float InAzimuthOffset)
{
	SunAzimuthOffset = InAzimuthOffset;
	ApplyStaticSunMoonOffsets();
	MarkPackageDirty();
}

// ======= Presets: Editor =========
void ATODManager::SaveNewPreset()
{
	FTODEditor::SaveNewPreset(this);
}

void ATODManager::SaveCurrentPreset()
{
	FTODEditor::SaveCurrentPreset(this);
}

void ATODManager::OpenPresetDialog()
{
	FTODEditor::OpenPresetDialog(this);
}

void ATODManager::LoadSelectedPreset()
{
	FTODEditor::LoadSelectedPreset(this);
	BakeTODCurves();
	UpdateTOD(CurrentSystemTime);
}

void ATODManager::ForceViewportRedraw()
{
	FTODEditor::ForceViewportRedraw(this);
}

// ========= System ===========
void ATODManager::UpdateTOD(float CurrentTime)
{
	TODSystem.UpdateTOD(this, CurrentTime);
}

void ATODManager::FindComponents()
{
	TODSystem.FindComponents(this);
}

void ATODManager::UpdateSunTimes()
{
	TODSystem.UpdateSunTimes(this);
}

// =========================================================
// Editor-only features (compiled out of packaged builds)
// =========================================================

#if WITH_EDITOR
void ATODManager::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);

	if (GetWorld() &&
		GetWorld()->WorldType == EWorldType::Editor)
	{
		const bool bWasMoved =
			!GetActorLocation().IsNearlyZero() ||
			!GetActorRotation().IsNearlyZero() ||
			!GetActorScale3D().Equals(FVector::OneVector);

		if (bWasMoved && !bOriginSnapNotified)
		{
			// Tell the user once per actor why the actor jumped back, instead of snapping silently.
			bOriginSnapNotified = true;
			const FText Message = FText::FromString(TEXT(
				"Fluid TOD always sits at the world origin, so it was moved there. "
				"The sky follows the camera automatically; you don't need to move it."));
			UE_LOG(LogFluidTOD, Log, TEXT("%s (%s)"), *Message.ToString(), *GetActorNameOrLabel());
			FluidTOD::ShowThrottledNotification(Message, TEXT("FluidTOD.OriginSnap"), 2.0f, 5.0f);
		}

		SetActorLocation(FVector::ZeroVector);
		SetActorRotation(FRotator::ZeroRotator);
		SetActorScale3D(FVector::OneVector);
	}

	// Keep the read-only HH:MM display in step with Start Time (older levels may hold another format).
	StartTimeDisplay = GetFormattedTimeAsString(StartTime);

	RequestDeferredRebake();

}

void ATODManager::RequestDeferredRebake()
{
	if (bRebakeRequested)
	{
		return;
	}

	bRebakeRequested = true;

	if (GEditor)
	{
		TWeakObjectPtr<ATODManager> WeakThis(this);

		GEditor->GetTimerManager()->SetTimerForNextTick(
			[WeakThis]()
			{
				if (!WeakThis.IsValid())
				{
					return;
				}

				ATODManager* Manager = WeakThis.Get();

				Manager->bRebakeRequested = false;
				Manager->BakeTODCurves();
				Manager->ReportMissingComponents();
				Manager->UpdateTOD(Manager->StartTime);
				Manager->ApplyStaticSunMoonOffsets();
				Manager->UpdatePivotRotation(Manager->StartTime);
				Manager->UpdateSkyAnchorPosition();
				Manager->UpdateMoonMeshTransform();
				Manager->ForceViewportRedraw();
			});

		return;
	}

	bRebakeRequested = false;

	BakeTODCurves();
	ReportMissingComponents();
	UpdateTOD(StartTime);
	ApplyStaticSunMoonOffsets();
	UpdatePivotRotation(StartTime);
	UpdateSkyAnchorPosition();
	UpdateMoonMeshTransform();
	ForceViewportRedraw();
}

void ATODManager::PostInitProperties()
{
	Super::PostInitProperties();

	if (!HasAnyFlags(RF_ClassDefaultObject))
	{
		PropertyChangeDelegateHandle =
			FCoreUObjectDelegates::OnObjectPropertyChanged.AddUObject(
				this,
				&ATODManager::OnExternalPropertyChanged
			);

		PreSaveWorldHandle =
			FEditorDelegates::PreSaveWorldWithContext.AddUObject(
				this,
				&ATODManager::OnPreSaveWorld
			);

		PostSaveWorldHandle =
			FEditorDelegates::PostSaveWorldWithContext.AddUObject(
				this,
				&ATODManager::OnPostSaveWorld
			);
	}
}

void ATODManager::BeginDestroy()
{
	if (PropertyChangeDelegateHandle.IsValid())
	{
		FCoreUObjectDelegates::OnObjectPropertyChanged.Remove(
			PropertyChangeDelegateHandle
		);
	}

	if (PreSaveWorldHandle.IsValid())
	{
		FEditorDelegates::PreSaveWorldWithContext.Remove(PreSaveWorldHandle);
	}

	if (PostSaveWorldHandle.IsValid())
	{
		FEditorDelegates::PostSaveWorldWithContext.Remove(PostSaveWorldHandle);
	}

	Super::BeginDestroy();
}

// Before saving: move the anchor back to the origin so the view-follow offset is not serialized into the level.
void ATODManager::OnPreSaveWorld(UWorld* InWorld, FObjectPreSaveContext InContext)
{
	if (InWorld != GetWorld())
	{
		return;
	}

	ResetSkyAnchorToActorOrigin();
}

void ATODManager::OnPostSaveWorld(UWorld* InWorld, FObjectPostSaveContext InContext)
{
	if (InWorld != GetWorld())
	{
		return;
	}

	if (UpdateSkyAnchorPosition())
	{
		UpdateMoonMeshTransform();
	}
}

#endif

#if WITH_EDITOR
void ATODManager::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	const FName PropertyName = PropertyChangedEvent.Property
		? PropertyChangedEvent.Property->GetFName()
		: NAME_None;

	const bool bIsInteractive =
		!!(PropertyChangedEvent.ChangeType & EPropertyChangeType::Interactive);

	if (PropertyName == GET_MEMBER_NAME_CHECKED(ATODManager, LoadPreset))
	{
		LoadSelectedPreset(); // Already runs BakeTODCurves() internally.

		// RequestDeferredRebake() would run BakeTODCurves() a second time (component search +
		// full curve rebuild), duplicating the work above, so only the remaining steps are called here.
		UpdateMoonMeshTransform();
		ApplyStaticSunMoonOffsets();
		UpdatePivotRotation(CurrentSystemTime);
		ForceViewportRedraw();
		return;
	}

	if (PropertyName == GET_MEMBER_NAME_CHECKED(ATODManager, bSkyFollowsActiveView) ||
		PropertyName == GET_MEMBER_NAME_CHECKED(ATODManager, bFollowEditorViewport))
	{
		UpdateSkyAnchorPosition();
		UpdateMoonMeshTransform();
		ForceViewportRedraw();
		return;
	}

	if (PropertyName == GET_MEMBER_NAME_CHECKED(ATODManager, StartTime))
	{
		// Wrap the Start Time slider.
		StartTime = WrapStartTime(StartTime);
		CurrentSystemTime = StartTime;

		StartTimeDisplay = GetFormattedTimeAsString(StartTime);
		if (!bIsInteractive)
		{
			SortTODDataArray();
		}
		UpdatePivotRotation(StartTime);
		UpdateTOD(StartTime);
		ForceViewportRedraw();
		return;
	}

	// =========================================================================
	//  Latitude / Longitude / Season changed: recalculate sunrise/sunset and refresh the viewport
	// =========================================================================
	if (
		PropertyName == GET_MEMBER_NAME_CHECKED(ATODManager, Latitude) ||
		PropertyName == GET_MEMBER_NAME_CHECKED(ATODManager, Longitude) ||
		PropertyName == GET_MEMBER_NAME_CHECKED(ATODManager, Season))
	{
		UpdateSunTimes();
		ApplyStaticSunMoonOffsets();
		UpdatePivotRotation(CurrentSystemTime);
		ForceViewportRedraw();
		return;
	}

	if (bIsInteractive)
	{
		return;
	}

	// A committed Details edit: the resulting bake may show notifications about the data.
	bNotifyOnNextBake = true;
	RequestDeferredRebake();
}

void ATODManager::PreEditChange(FProperty* PropertyAboutToChange)
{
	Super::PreEditChange(PropertyAboutToChange);

	if (PropertyAboutToChange &&
		PropertyAboutToChange->GetFName() == GET_MEMBER_NAME_CHECKED(ATODManager, TOD_DataArray))
	{
		PreEditTOD_DataArray = TOD_DataArray;
	}
}

void ATODManager::PostEditChangeChainProperty(FPropertyChangedChainEvent& PropertyChangedEvent)
{
	Super::PostEditChangeChainProperty(PropertyChangedEvent);

	if (PropertyChangedEvent.PropertyChain.GetActiveMemberNode())
	{
		const FName ActiveMemberName =
			PropertyChangedEvent.PropertyChain
			.GetActiveMemberNode()
			->GetValue()
			->GetFName();

		// True while dragging a slider.
		const bool bIsInteractive =
			!!(PropertyChangedEvent.ChangeType & EPropertyChangeType::Interactive);

		if (ActiveMemberName == GET_MEMBER_NAME_CHECKED(ATODManager, TOD_DataArray))
		{
			const EPropertyChangeType::Type ChangeType =
				PropertyChangedEvent.ChangeType;

			const bool bArrayChanged =
				(ChangeType & EPropertyChangeType::ArrayAdd) ||
				(ChangeType & EPropertyChangeType::ArrayRemove) ||
				(ChangeType & EPropertyChangeType::ArrayClear) ||
				(ChangeType & EPropertyChangeType::Duplicate);

			// Array changed: make sure no two slots share the same time.
			if (bArrayChanged)
			{
				const int32 ChangedIndex = PropertyChangedEvent.GetArrayIndex(
					GET_MEMBER_NAME_CHECKED(ATODManager, TOD_DataArray).ToString());

				// AD-07: a slot added with "+" or Insert starts as a copy of its neighbour (the previous
				// slot, or the next one when inserted at index 0) instead of hard-coded daytime defaults,
				// so adding a slot does not flash noon lighting. The time is then nudged past the
				// neighbour by the collision loop below. Duplicate already copies, so it is skipped.
				if ((ChangeType & EPropertyChangeType::ArrayAdd) &&
					TOD_DataArray.IsValidIndex(ChangedIndex) &&
					TOD_DataArray.Num() > 1)
				{
					const int32 SourceIndex = (ChangedIndex > 0) ? ChangedIndex - 1 : ChangedIndex + 1;
					if (TOD_DataArray.IsValidIndex(SourceIndex))
					{
						FTODMasterData NewSlot = TOD_DataArray[SourceIndex];
						NewSlot.Name = FTODMasterData().Name;
						NewSlot.PPV = nullptr; // Avoid binding one PPV to two slots by accident.
						TOD_DataArray[ChangedIndex] = NewSlot;
					}
				}

				if (TOD_DataArray.IsValidIndex(ChangedIndex))
				{
					const float BoundaryTolerance = 0.001f;
					bool bCollision = true;

					// Limit the attempts to TOD_DataArray.Num(): if the time is stuck at 24.0 and cannot
					// move forward any more, an unbounded loop would never end.
					int32 SafetyCounter = TOD_DataArray.Num();

					while (bCollision && SafetyCounter-- > 0)
					{
						bCollision = false;
						for (int32 i = 0; i < TOD_DataArray.Num(); ++i)
						{
							if (i == ChangedIndex) continue;

							if (FMath::IsNearlyEqual(TOD_DataArray[i].Time, TOD_DataArray[ChangedIndex].Time, BoundaryTolerance))
							{
								TOD_DataArray[ChangedIndex].Time =
									FMath::Min(TOD_DataArray[ChangedIndex].Time + 0.1f, 24.0f);
								bCollision = true;
								break;
							}
						}
					}
				}
			}
			else if (
				!bIsInteractive &&   // Only validate committed values.
				PropertyChangedEvent.Property &&
				PropertyChangedEvent.Property->GetFName() == GET_MEMBER_NAME_CHECKED(FTODMasterData, Time))
			{
				const int32 ChangedIndex = PropertyChangedEvent.GetArrayIndex(
					GET_MEMBER_NAME_CHECKED(ATODManager, TOD_DataArray).ToString());

				if (TOD_DataArray.IsValidIndex(ChangedIndex))
				{
					const float BoundaryTolerance = 0.001f;
					const float NewTime = TOD_DataArray[ChangedIndex].Time;

					const bool bIsZero = FMath::IsNearlyEqual(NewTime, 0.0f, BoundaryTolerance);
					const bool bIsTwentyFour = FMath::IsNearlyEqual(NewTime, 24.0f, BoundaryTolerance);

					if (bIsZero || bIsTwentyFour)
					{
						const float OppositeBoundary = bIsZero ? 24.0f : 0.0f;

						bool bConflict = false;
						for (int32 i = 0; i < TOD_DataArray.Num(); ++i)
						{
							if (i == ChangedIndex) continue;

							if (FMath::IsNearlyEqual(TOD_DataArray[i].Time, OppositeBoundary, BoundaryTolerance))
							{
								bConflict = true;
								break;
							}
						}

						if (bConflict)
						{
							if (PreEditTOD_DataArray.IsValidIndex(ChangedIndex))
							{
								TOD_DataArray[ChangedIndex].Time = PreEditTOD_DataArray[ChangedIndex].Time;
							}
							else
							{
								TOD_DataArray[ChangedIndex].Time = bIsZero ? 0.01f : 23.99f;
							}

							const FText Message = FText::FromString(TEXT(
								"0:00 and 24:00 are the same time, and another slot already uses it. "
								"Time was reverted; choose a different hour."));
							UE_LOG(LogFluidTOD, Warning, TEXT("%s"), *Message.ToString());
							FluidTOD::ShowThrottledNotification(Message, TEXT("FluidTOD.SlotTimeReverted"), 2.0f, 4.0f);
						}
					}
					else
					{
						// Duplicate-time check between regular slots (not the 0/24 boundary).
						bool bConflict = false;
						for (int32 i = 0; i < TOD_DataArray.Num(); ++i)
						{
							if (i == ChangedIndex) continue;

							if (FMath::IsNearlyEqual(TOD_DataArray[i].Time, NewTime, BoundaryTolerance))
							{
								bConflict = true;
								break;
							}
						}

						if (bConflict)
						{
							if (PreEditTOD_DataArray.IsValidIndex(ChangedIndex))
							{
								TOD_DataArray[ChangedIndex].Time = PreEditTOD_DataArray[ChangedIndex].Time;
							}
							else
							{
								TOD_DataArray[ChangedIndex].Time = FMath::Clamp(NewTime + 0.1f, 0.0f, 24.0f);
							}

							const FText Message = FText::FromString(TEXT(
								"Another Time Slot already uses this time. "
								"Time was reverted; choose a different hour."));
							UE_LOG(LogFluidTOD, Warning, TEXT("%s"), *Message.ToString());
							FluidTOD::ShowThrottledNotification(Message, TEXT("FluidTOD.SlotTimeReverted"), 2.0f, 4.0f);
						}
					}
				}

			}

			if (!bIsInteractive)
			{
				bNotifyOnNextBake = true;
			}
			RequestDeferredRebake();
		}
		else if (ActiveMemberName == GET_MEMBER_NAME_CHECKED(ATODManager, TOD_State))
		{
			const int32 MaxStates = 6;

			if (TOD_State.Num() > MaxStates)
			{
				TOD_State.SetNum(MaxStates);
			}

			const int32 ChangedIndex = PropertyChangedEvent.GetArrayIndex(GET_MEMBER_NAME_CHECKED(ATODManager, TOD_State).ToString());
			TSet<ETODState> UsedStates;

			for (int32 i = 0; i < TOD_State.Num(); ++i)
			{
				if (i == ChangedIndex)
				{
					continue;
				}

				if (UsedStates.Contains(TOD_State[i].State))
				{
					ETODState AlternativeState = TOD_State[i].State;
					for (uint8 StateIdx = 0; StateIdx < MaxStates; ++StateIdx)
					{
						ETODState TestState = static_cast<ETODState>(StateIdx);
						if (!UsedStates.Contains(TestState))
						{
							AlternativeState = TestState;
							break;
						}
					}
					TOD_State[i].State = AlternativeState;
				}
				UsedStates.Add(TOD_State[i].State);
			}

			if (TOD_State.IsValidIndex(ChangedIndex))
			{
				if (UsedStates.Contains(TOD_State[ChangedIndex].State))
				{
					ETODState AlternativeState = TOD_State[ChangedIndex].State;
					for (uint8 StateIdx = 0; StateIdx < MaxStates; ++StateIdx)
					{
						ETODState TestState = static_cast<ETODState>(StateIdx);
						if (!UsedStates.Contains(TestState))
						{
							AlternativeState = TestState;
							break;
						}
					}
					TOD_State[ChangedIndex].State = AlternativeState;
				}
			}

			TOD_State.Sort([](const FTODTimePoint& A, const FTODTimePoint& B) {
				return A.StartTime < B.StartTime;
				});

			for (int32 i = 1; i < TOD_State.Num(); ++i)
			{
				if (TOD_State[i].StartTime <= TOD_State[i - 1].StartTime)
				{
					TOD_State[i].StartTime = FMath::Min(TOD_State[i - 1].StartTime + 0.1f, 24.0f);
				}
			}
		}
	}

	OnTODDataChanged.Broadcast();
}

void ATODManager::OnExternalPropertyChanged(
	UObject* Object,
	FPropertyChangedEvent& PropertyChangedEvent)
{
	if (!Object || !Object->IsA<APostProcessVolume>())
	{
		return;
	}

	bool bIsRelevant = false;
	for (const FTODMasterData& Data : TOD_DataArray)
	{
		if (Data.PPV == Object)
		{
			bIsRelevant = true;
			break;
		}
	}

	if (!bIsRelevant || bPendingPPVUpdate)
	{
		return;
	}

	if (!GEditor)
	{
		return;
	}

	bPendingPPVUpdate = true;

	TWeakObjectPtr<ATODManager> WeakThis(this);
	GEditor->GetTimerManager()->SetTimerForNextTick([WeakThis]()
		{
			if (!WeakThis.IsValid())
			{
				return;
			}

			WeakThis->bPendingPPVUpdate = false;
			WeakThis->InvalidateEvaluationCache();
			WeakThis->UpdateTOD(WeakThis->CurrentSystemTime);
			WeakThis->ForceViewportRedraw();
		});
}

void ATODManager::PostEditMove(bool bFinished)
{
	Super::PostEditMove(bFinished);

	// Only rebake once the drag is finished; intermediate move events would rebake every frame.
	if (bFinished)
	{
		RequestDeferredRebake();
	}
}

void ATODManager::PostEditUndo()
{
	Super::PostEditUndo();

	// Undo/Redo restored TOD_DataArray / CurveData. Rebuild the curves and force a full re-apply,
	// otherwise the evaluation cache keeps showing the pre-undo lighting.
	// Deferred to the next editor tick so nothing is modified while the transaction is being applied.
	if (!IsValidChecked(this) || IsActorBeingDestroyed())
	{
		return;
	}

	InvalidateEvaluationCache();
	RequestDeferredRebake();
}

#endif