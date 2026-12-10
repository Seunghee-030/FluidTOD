// Copyright 2026 Seunghee Lee. All Rights Reserved.

#include "Fluid_TOD.h"
#include "EngineUtils.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Misc/CoreDelegates.h"
#include "TODManager.h"
#include "TODRuntimeHUDSubsystem.h"

#if WITH_EDITOR
#include "Editor.h"
#include "ToolMenus.h"
#include "EditorUtilitySubsystem.h"
#include "EditorUtilityWidgetBlueprint.h"
#include "Framework/Notifications/NotificationManager.h"
#include "Widgets/Notifications/SNotificationList.h"
#endif

DEFINE_LOG_CATEGORY(LogFluidTOD);

#define LOCTEXT_NAMESPACE "FFluid_TODModule"

#if WITH_EDITOR
bool FluidTOD::ShowThrottledNotification(const FText& Message, FName ThrottleKey, float ThrottleSeconds, float ExpireDuration)
{
	if (!GIsEditor || IsRunningCommandlet())
	{
		return false;
	}

	if (!ThrottleKey.IsNone())
	{
		static TMap<FName, double> LastShownTimes;

		const double Now = FPlatformTime::Seconds();
		if (const double* LastShown = LastShownTimes.Find(ThrottleKey))
		{
			if (Now - *LastShown < static_cast<double>(ThrottleSeconds))
			{
				return false;
			}
		}
		LastShownTimes.Add(ThrottleKey, Now);
	}

	FNotificationInfo Info(Message);
	Info.ExpireDuration = ExpireDuration;
	FSlateNotificationManager::Get().AddNotification(Info);
	return true;
}
#endif

void FFluid_TODModule::StartupModule()
{
#if WITH_EDITOR
	UToolMenus::RegisterStartupCallback(
		FSimpleMulticastDelegate::FDelegate::CreateRaw(this, &FFluid_TODModule::RegisterMenus));

	// A Default-phase runtime module is loaded before GEngine is created, so bind engine hooks
	// after engine init. If the engine already exists (late load / Live Coding), bind right away.
	if (GEngine)
	{
		OnPostEngineInit();
	}
	else
	{
		PostEngineInitHandle = FCoreDelegates::OnPostEngineInit.AddRaw(this, &FFluid_TODModule::OnPostEngineInit);
	}
#endif
}

void FFluid_TODModule::ShutdownModule()
{
#if WITH_EDITOR
	UToolMenus::UnRegisterStartupCallback(this);
	UToolMenus::UnregisterOwner(this);

	if (PostEngineInitHandle.IsValid())
	{
		FCoreDelegates::OnPostEngineInit.Remove(PostEngineInitHandle);
		PostEngineInitHandle.Reset();
	}

	if (GEngine && LevelActorDeletedHandle.IsValid())
	{
		GEngine->OnLevelActorDeleted().Remove(LevelActorDeletedHandle);
	}
	LevelActorDeletedHandle.Reset();
#endif
}

#if WITH_EDITOR

void FFluid_TODModule::OnPostEngineInit()
{
	if (GEngine && !LevelActorDeletedHandle.IsValid())
	{
		LevelActorDeletedHandle = GEngine->OnLevelActorDeleted().AddRaw(this, &FFluid_TODModule::OnLevelActorDeleted);
	}
}

void FFluid_TODModule::RegisterMenus()
{
	FToolMenuOwnerScoped OwnerScoped(this);

	UToolMenu* WindowMenu = UToolMenus::Get()->ExtendMenu("LevelEditor.MainMenu.Window");
	FToolMenuSection& Section = WindowMenu->FindOrAddSection("FluidTOD");

	Section.AddSubMenu(
		"FluidTODSubMenu",
		LOCTEXT("FluidTODSubMenuLabel", "Fluid TOD"),
		LOCTEXT("FluidTODSubMenuTooltip", "Fluid TOD plugin tools"),
		FNewToolMenuDelegate::CreateRaw(this, &FFluid_TODModule::PopulateFluidTODSubMenu)
	);
}

void FFluid_TODModule::PopulateFluidTODSubMenu(UToolMenu* Menu)
{
	FToolMenuSection& Section = Menu->FindOrAddSection("FluidTODTools");

	Section.AddMenuEntry(
		"OpenFluidTODEUW",
		LOCTEXT("OpenFluidTODEUW", "Control Panel"),
		LOCTEXT("OpenFluidTODEUWTooltip", "Open the Fluid TOD Control Panel to preview time and manage presets."),
		FSlateIcon(),
		FUIAction(FExecuteAction::CreateRaw(this, &FFluid_TODModule::OpenFluidTODEUW))
	);
}

void FFluid_TODModule::OpenFluidTODEUW()
{
	static const TCHAR* EUWAssetPath = TEXT("/Fluid_TOD/TOD/Widget/EUW_FluidTOD_Panel.EUW_FluidTOD_Panel");

	if (!GEditor) return;

	UEditorUtilitySubsystem* EditorUtilitySubsystem = GEditor->GetEditorSubsystem<UEditorUtilitySubsystem>();
	if (!EditorUtilitySubsystem) return;

	// Already open: bring the existing tab to front instead of spawning a duplicate.
	if (!SpawnedTabID.IsNone() && EditorUtilitySubsystem->DoesTabExist(SpawnedTabID))
	{
		// Invokes the registered tab through the Level Editor tab manager (TryInvokeTab), which focuses it.
		EditorUtilitySubsystem->SpawnRegisteredTabByID(SpawnedTabID);
		return;
	}

	UEditorUtilityWidgetBlueprint* EUWBlueprint = LoadObject<UEditorUtilityWidgetBlueprint>(nullptr, EUWAssetPath);
	if (!EUWBlueprint)
	{
		UE_LOG(LogFluidTOD, Error, TEXT("Control Panel asset not found at path: %s. Reinstall the plugin."), EUWAssetPath);

		FNotificationInfo Info(LOCTEXT("EUWMissing", "Fluid TOD Control Panel asset is missing. Reinstall the plugin."));
		Info.ExpireDuration = 6.0f;
		TSharedPtr<SNotificationItem> Item = FSlateNotificationManager::Get().AddNotification(Info);
		if (Item.IsValid())
		{
			Item->SetCompletionState(SNotificationItem::CS_Fail);
		}
		return;
	}

	EditorUtilitySubsystem->SpawnAndRegisterTabAndGetID(EUWBlueprint, SpawnedTabID);
}

void FFluid_TODModule::OnLevelActorDeleted(AActor* Actor)
{
	if (!Actor || !Actor->IsA<ATODManager>()) return;
	if (SpawnedTabID.IsNone()) return;

	UWorld* World = Actor->GetWorld();
	if (!World) return;

	for (TActorIterator<ATODManager> It(World); It; ++It)
	{
		if (*It != Actor)
		{
			return;
		}
	}

	if (!GEditor) return;

	UEditorUtilitySubsystem* EditorUtilitySubsystem = GEditor->GetEditorSubsystem<UEditorUtilitySubsystem>();
	if (EditorUtilitySubsystem && EditorUtilitySubsystem->DoesTabExist(SpawnedTabID))
	{
		EditorUtilitySubsystem->CloseTabByID(SpawnedTabID);
	}

	SpawnedTabID = NAME_None;
}

#endif // WITH_EDITOR

// =========================================================================
// Console commands (development builds only)
//   FluidTOD.SetTime <0-24>, FluidTOD.Jump <hours>, FluidTOD.Reverse,
//   FluidTOD.Pause [0|1], FluidTOD.Bake, FluidTOD.HUD [0|1]
// The short Tod.* aliases are kept for the whole 1.x series (art team request).
// =========================================================================
#if !UE_BUILD_SHIPPING

namespace FluidTODConsole
{
	// Commands control the first Fluid TOD actor found in the world.
	static ATODManager* FindManager(UWorld* World)
	{
		if (!World)
		{
			return nullptr;
		}

		TActorIterator<ATODManager> It(World);
		if (It)
		{
			return *It;
		}

		UE_LOG(LogFluidTOD, Warning, TEXT("No Fluid TOD actor in this world."));
		return nullptr;
	}

	static bool ParseHours(const TArray<FString>& Args, float& OutValue)
	{
		if (Args.Num() == 0 || !Args[0].IsNumeric())
		{
			return false;
		}

		OutValue = FCString::Atof(*Args[0]);
		return true;
	}

	static void SetTime(const TArray<FString>& Args, UWorld* World)
	{
		float NewTime = 0.0f;
		if (!ParseHours(Args, NewTime))
		{
			UE_LOG(LogFluidTOD, Display, TEXT("Usage: FluidTOD.SetTime 18.5  (hours, 0-24)"));
			return;
		}

		if (ATODManager* Manager = FindManager(World))
		{
			Manager->SetCurrentTime(NewTime);
			UE_LOG(LogFluidTOD, Display, TEXT("Time set to %s"), *Manager->GetFormattedTimeAsString(Manager->GetCurrentTime()));
		}
	}

	static void Jump(const TArray<FString>& Args, UWorld* World)
	{
		float Delta = 0.0f;
		if (!ParseHours(Args, Delta))
		{
			UE_LOG(LogFluidTOD, Display, TEXT("Usage: FluidTOD.Jump 3  (hours relative to the current time, negative values allowed)"));
			return;
		}

		if (ATODManager* Manager = FindManager(World))
		{
			// SetCurrentTime wraps the result into 0-24.
			Manager->SetCurrentTime(Manager->GetCurrentTime() + Delta);
			UE_LOG(LogFluidTOD, Display, TEXT("Time set to %s"), *Manager->GetFormattedTimeAsString(Manager->GetCurrentTime()));
		}
	}

	static void Reverse(UWorld* World)
	{
		if (ATODManager* Manager = FindManager(World))
		{
			Manager->ToggleTimeDirection();
			UE_LOG(LogFluidTOD, Display, TEXT("Time direction = %s"),
				Manager->TimeDirection >= 0.0f ? TEXT("forward") : TEXT("reverse"));
		}
	}

	static void Pause(const TArray<FString>& Args, UWorld* World)
	{
		ATODManager* Manager = FindManager(World);
		if (!Manager)
		{
			return;
		}

		if (Args.Num() == 0)
		{
			Manager->ToggleTimePause();
		}
		else if (Args[0].IsNumeric())
		{
			Manager->SetTimePaused(FCString::Atoi(*Args[0]) != 0);
		}
		else
		{
			UE_LOG(LogFluidTOD, Display, TEXT("Usage: FluidTOD.Pause [0|1]  (no argument = toggle, 1 = pause, 0 = resume)"));
			return;
		}

		UE_LOG(LogFluidTOD, Display, TEXT("Time paused = %s"), Manager->IsTimePaused() ? TEXT("true") : TEXT("false"));
	}

	static void Rebake(UWorld* World)
	{
		if (ATODManager* Manager = FindManager(World))
		{
			Manager->BakeTODCurves();
			Manager->UpdateTOD(Manager->GetCurrentTime());
			UE_LOG(LogFluidTOD, Display, TEXT("Curves rebaked."));
		}
	}

	static void ToggleHUD(const TArray<FString>& Args, UWorld* World)
	{
		UTODRuntimeHUDSubsystem* HUD = World ? World->GetSubsystem<UTODRuntimeHUDSubsystem>() : nullptr;
		if (!HUD)
		{
			UE_LOG(LogFluidTOD, Warning, TEXT("FluidTOD.HUD only works in a running game (PIE or a game build)."));
			return;
		}

		if (Args.Num() > 0 && Args[0].IsNumeric())
		{
			if (FCString::Atoi(*Args[0]) != 0)
			{
				HUD->ShowHUD();
			}
			else
			{
				HUD->HideHUD();
			}
		}
		else
		{
			HUD->ToggleHUD();
		}
	}
}

static FAutoConsoleCommandWithWorldAndArgs GFluidTODCmd_HUD(
	TEXT("FluidTOD.HUD"),
	TEXT("Shows or hides the in-game Fluid TOD HUD. No argument = toggle, 1 = show, 0 = hide."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&FluidTODConsole::ToggleHUD));

static FAutoConsoleCommandWithWorldAndArgs GFluidTODCmd_SetTime(
	TEXT("FluidTOD.SetTime"),
	TEXT("Sets the current time of day in hours (0-24). Example: FluidTOD.SetTime 18.5"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&FluidTODConsole::SetTime));

static FAutoConsoleCommandWithWorldAndArgs GFluidTODCmd_Jump(
	TEXT("FluidTOD.Jump"),
	TEXT("Moves the time of day by the given hours (negative allowed, wraps at 24). Example: FluidTOD.Jump 3"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&FluidTODConsole::Jump));

static FAutoConsoleCommandWithWorld GFluidTODCmd_Reverse(
	TEXT("FluidTOD.Reverse"),
	TEXT("Toggles the direction in which time flows."),
	FConsoleCommandWithWorldDelegate::CreateStatic(&FluidTODConsole::Reverse));

static FAutoConsoleCommandWithWorldAndArgs GFluidTODCmd_Pause(
	TEXT("FluidTOD.Pause"),
	TEXT("Pauses or resumes time. No argument = toggle, 1 = pause, 0 = resume. Example: FluidTOD.Pause 1"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&FluidTODConsole::Pause));

static FAutoConsoleCommandWithWorld GFluidTODCmd_Rebake(
	TEXT("FluidTOD.Bake"),
	TEXT("Rebuilds the curves from the Time Slots and re-applies the current time."),
	FConsoleCommandWithWorldDelegate::CreateStatic(&FluidTODConsole::Rebake));

// Short aliases (kept for the whole 1.x series).
static FAutoConsoleCommandWithWorldAndArgs GFluidTODCmd_Legacy_SetTime(
	TEXT("Tod"),
	TEXT("Short alias of FluidTOD.SetTime. Example: Tod 18.5"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&FluidTODConsole::SetTime));

static FAutoConsoleCommandWithWorldAndArgs GFluidTODCmd_Legacy_Jump(
	TEXT("Tod.Jump"),
	TEXT("Short alias of FluidTOD.Jump."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&FluidTODConsole::Jump));

static FAutoConsoleCommandWithWorld GFluidTODCmd_Legacy_Reverse(
	TEXT("Tod.Reverse"),
	TEXT("Short alias of FluidTOD.Reverse."),
	FConsoleCommandWithWorldDelegate::CreateStatic(&FluidTODConsole::Reverse));

static FAutoConsoleCommandWithWorldAndArgs GFluidTODCmd_Legacy_Pause(
	TEXT("Tod.Pause"),
	TEXT("Short alias of FluidTOD.Pause."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&FluidTODConsole::Pause));

static FAutoConsoleCommandWithWorld GFluidTODCmd_Legacy_Bake(
	TEXT("Tod.Bake"),
	TEXT("Short alias of FluidTOD.Bake."),
	FConsoleCommandWithWorldDelegate::CreateStatic(&FluidTODConsole::Rebake));

#endif // !UE_BUILD_SHIPPING

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FFluid_TODModule, Fluid_TOD)
