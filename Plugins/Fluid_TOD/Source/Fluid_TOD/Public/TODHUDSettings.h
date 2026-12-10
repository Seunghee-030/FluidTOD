// Copyright 2026 Seunghee Lee. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "InputCoreTypes.h"

#include "TODHUDSettings.generated.h"

/**
 * Project Settings > Plugins > Fluid TOD.
 * Options of the in-game Fluid TOD HUD (the panel that lets you scrub time and tune
 * Time Slots while the game is running).
 */
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "Fluid TOD"))
class FLUID_TOD_API UTODHUDSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UTODHUDSettings();

	/** Lets the Toggle Key show and hide the HUD while the game viewport has focus. */
	UPROPERTY(Config, EditAnywhere, Category = "In-Game HUD", meta = (DisplayName = "Enable Toggle Key"))
	bool bEnableToggleKey = true;

	/** Key that shows/hides the HUD. The console command FluidTOD.HUD does the same. */
	UPROPERTY(Config, EditAnywhere, Category = "In-Game HUD", meta = (EditCondition = "bEnableToggleKey"))
	FKey ToggleKey;

	/** Toggle Key must be pressed with Ctrl. */
	UPROPERTY(Config, EditAnywhere, Category = "In-Game HUD", meta = (DisplayName = "Toggle Key Needs Ctrl", EditCondition = "bEnableToggleKey"))
	bool bToggleKeyCtrl = false;

	/** Toggle Key must be pressed with Shift. */
	UPROPERTY(Config, EditAnywhere, Category = "In-Game HUD", meta = (DisplayName = "Toggle Key Needs Shift", EditCondition = "bEnableToggleKey"))
	bool bToggleKeyShift = false;

	/** Toggle Key must be pressed with Alt. */
	UPROPERTY(Config, EditAnywhere, Category = "In-Game HUD", meta = (DisplayName = "Toggle Key Needs Alt", EditCondition = "bEnableToggleKey"))
	bool bToggleKeyAlt = false;

	/** Opens the HUD automatically when play starts (PIE and development builds). */
	UPROPERTY(Config, EditAnywhere, Category = "In-Game HUD")
	bool bShowOnStart = false;

	/** Shows the mouse cursor while the HUD is open. Hold a mouse button in the viewport to look around. */
	UPROPERTY(Config, EditAnywhere, Category = "In-Game HUD", meta = (DisplayName = "Show Mouse Cursor With HUD"))
	bool bShowMouseCursor = true;

	/** Also allows the Toggle Key and Show On Start in Shipping builds. Off by default so players never see the tool. The Blueprint functions work in every build. */
	UPROPERTY(Config, EditAnywhere, Category = "In-Game HUD", meta = (DisplayName = "Allow in Shipping Builds"))
	bool bAllowInShipping = false;

	/** Text such as "F7" or "Ctrl+Shift+T" for the current toggle shortcut. */
	FText GetToggleShortcutText() const;
};
