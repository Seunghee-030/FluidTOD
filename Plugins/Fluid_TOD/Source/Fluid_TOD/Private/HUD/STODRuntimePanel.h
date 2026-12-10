// Copyright 2026 Seunghee Lee. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "Brushes/SlateRoundedBoxBrush.h"

class ATODManager;
class SWrapBox;
class SVerticalBox;
class UWorld;
struct FTODMasterData;

/**
 * In-game Fluid TOD panel (pure Slate, runtime safe).
 *
 * Lets an artist scrub and play the time of day, jump to sunrise/sunset or any Time Slot,
 * change the sun path, switch presets and tune the main values of a Time Slot while
 * looking at the running game. Changes made here live on the PIE actor; in the editor,
 * 'Keep Changes' copies them back to the level actor.
 */
class STODRuntimePanel : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(STODRuntimePanel) {}
		SLATE_ARGUMENT(TWeakObjectPtr<UWorld>, World)
		SLATE_EVENT(FSimpleDelegate, OnCloseRequested)
	SLATE_END_ARGS()

	STODRuntimePanel();

	void Construct(const FArguments& InArgs);

	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;

private:
	// ---- Data access -------------------------------------------------------
	ATODManager* GetManager() const;
	void FindManager();
	FTODMasterData* GetSelectedSlot() const;

	// ---- Actions -----------------------------------------------------------
	void JumpTo(float Hour);
	void JumpBy(float Hours);
	void SelectSlot(int32 SlotIndex);
	void OnSlotValueChanged();
	void OnSunPathChanged();
	void ApplyPreset(const struct FAssetData& PresetAsset);

	// Editor (PIE) only: copies the runtime changes, or only the current time as Start Time,
	// to the matching actor in the editor level with undo support. No-op in packaged builds.
	void KeepChangesInLevel(bool bOnlyStartTime);

	void SetStatus(const FText& InText);

	// ---- Dynamic lists -----------------------------------------------------
	void RebuildSlotButtons();
	void RebuildPresetButtons();

	// ---- Widget builders ---------------------------------------------------
	TSharedRef<SWidget> BuildHeader();
	TSharedRef<SWidget> BuildTimeControls();
	TSharedRef<SWidget> BuildSpeedSection();
	TSharedRef<SWidget> BuildSunPathSection();
	TSharedRef<SWidget> BuildSlotSection();
	TSharedRef<SWidget> BuildPresetSection();
	TSharedRef<SWidget> BuildLiveValuesSection();
	TSharedRef<SWidget> BuildEditorSection();
	TSharedRef<SWidget> BuildFooter();

	TSharedRef<SWidget> MakeSection(const FText& Title, TSharedRef<SWidget> Body, bool bInitiallyCollapsed) const;
	TSharedRef<SWidget> MakeButton(const FText& Label, const FText& ToolTip, TFunction<void()> OnClick,
		TAttribute<FSlateColor> Color = TAttribute<FSlateColor>()) const;
	TSharedRef<SWidget> MakeFloatRow(const FText& Label, const FText& ToolTip,
		TFunction<float()> Getter, TFunction<void(float)> Setter,
		float MinValue, float MaxValue, float SliderMin, float SliderMax,
		float SliderExponent, int32 Decimals,
		TAttribute<EVisibility> RowVisibility = TAttribute<EVisibility>()) const;
	TSharedRef<SWidget> MakeColorRow(const FText& Label, TFunction<FLinearColor*()> Accessor,
		TAttribute<EVisibility> RowVisibility);
	TSharedRef<SWidget> MakeReadoutRow(const FText& Label, TAttribute<FText> Value) const;

	// Slot value row: reads/writes one float of the selected Time Slot and rebakes.
	TSharedRef<SWidget> MakeSlotFloatRow(const FText& Label, TFunction<float&(FTODMasterData&)> Access,
		float SliderMax, float SliderExponent, int32 Decimals, TAttribute<EVisibility> RowVisibility);

	EVisibility GetSunRowsVisibility() const;
	EVisibility GetMoonRowsVisibility() const;
	EVisibility GetExpandedVisibility() const;

	// ---- State -------------------------------------------------------------
	TWeakObjectPtr<UWorld> World;
	TWeakObjectPtr<ATODManager> Manager;
	int32 ManagerCount = 0;
	float RefindTimer = 0.0f;

	FSimpleDelegate OnCloseRequested;

	bool bCompact = false;

	// True after a runtime edit that has not been copied to the level actor yet.
	bool bHasRuntimeEdits = false;

	FText StatusText;
	float StatusTimer = 0.0f;

	bool bScrubbing = false;
	bool bPausedBeforeScrub = false;

	int32 SelectedSlot = INDEX_NONE;
	int32 KnownSlotCount = -1;
	FString KnownSlotSignature;

	TSharedPtr<SWrapBox> SlotButtonBox;
	TSharedPtr<SWrapBox> PresetButtonBox;

	FSlateRoundedBoxBrush BackgroundBrush;
};
