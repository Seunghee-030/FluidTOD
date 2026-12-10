// Copyright 2026 Seunghee Lee. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"

/** Log category for every Fluid TOD message. Filter the Output Log with "LogFluidTOD". */
FLUID_TOD_API DECLARE_LOG_CATEGORY_EXTERN(LogFluidTOD, Log, All);

#if WITH_EDITOR
namespace FluidTOD
{
	/**
	 * Shows an editor notification (toast), unless a notification with the same ThrottleKey was
	 * shown less than ThrottleSeconds ago. Does nothing outside the interactive editor (commandlets,
	 * -game). Pass NAME_None as the key to never throttle. Game thread only.
	 * Returns true if the notification was shown.
	 */
	FLUID_TOD_API bool ShowThrottledNotification(const FText& Message, FName ThrottleKey, float ThrottleSeconds = 2.0f, float ExpireDuration = 4.0f);
}
#endif

class UToolMenu;
class AActor;

class FFluid_TODModule : public IModuleInterface
{
public:

	/** IModuleInterface implementation */
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

#if WITH_EDITOR
private:
	// Builds the Window > Fluid TOD sub menu.
	void RegisterMenus();
	void PopulateFluidTODSubMenu(UToolMenu* Menu);

	// Opens the Control Panel (Editor Utility Widget) as a tab, or focuses it if it is already open.
	void OpenFluidTODEUW();

	// GEngine does not exist yet when a Default-phase module starts, so engine hooks are bound here.
	void OnPostEngineInit();

	// Closes the Control Panel tab when the last TOD actor is deleted from the level.
	void OnLevelActorDeleted(AActor* Actor);

	FName SpawnedTabID;
	FDelegateHandle LevelActorDeletedHandle;
	FDelegateHandle PostEngineInitHandle;
#endif
};
