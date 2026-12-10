// Copyright 2026 Seunghee Lee. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"

#include "TODRuntimeHUDSubsystem.generated.h"

class SWidget;
class STODRuntimePanel;
class FTODHUDInputProcessor;
class UGameViewportClient;

/**
 * Owns the in-game Fluid TOD HUD of one game world (PIE or packaged game).
 * The HUD is plain Slate drawn on the game viewport, so it needs no widget asset and
 * no editor module. Toggle it with the key set in Project Settings > Plugins > Fluid TOD
 * (F7 by default), the console command FluidTOD.HUD, or the Blueprint functions below.
 */
UCLASS()
class FLUID_TOD_API UTODRuntimeHUDSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

	/** Shows the Fluid TOD HUD on the game viewport. Does nothing on a dedicated server. */
	UFUNCTION(BlueprintCallable, Category = "Fluid TOD|HUD", meta = (DisplayName = "Show Fluid TOD HUD"))
	void ShowHUD();

	/** Hides the Fluid TOD HUD. */
	UFUNCTION(BlueprintCallable, Category = "Fluid TOD|HUD", meta = (DisplayName = "Hide Fluid TOD HUD"))
	void HideHUD();

	/** Shows the HUD if it is hidden, hides it otherwise. */
	UFUNCTION(BlueprintCallable, Category = "Fluid TOD|HUD", meta = (DisplayName = "Toggle Fluid TOD HUD"))
	void ToggleHUD();

	/** True while the HUD is on screen. */
	UFUNCTION(BlueprintPure, Category = "Fluid TOD|HUD", meta = (DisplayName = "Is Fluid TOD HUD Visible"))
	bool IsHUDVisible() const;

	/** True if this world's game viewport (or a widget inside it, such as the HUD) has keyboard focus. */
	bool IsGameViewportFocused() const;

	/** False in Shipping builds unless 'Allow in Shipping Builds' is set. */
	static bool AreDeveloperShortcutsAllowed();

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	void RemoveHUDWidget();
	void SetCursorForHUD(bool bHUDVisible);

	TSharedPtr<SWidget> HUDRoot;
	TSharedPtr<STODRuntimePanel> Panel;
	TWeakObjectPtr<UGameViewportClient> HUDViewport;
	TSharedPtr<FTODHUDInputProcessor> InputProcessor;

	// The cursor/input mode is only restored if the HUD changed it.
	bool bHUDChangedCursor = false;
};
