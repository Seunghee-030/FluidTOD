// Copyright 2026 Seunghee Lee. All Rights Reserved.

#include "STODRuntimePanel.h"

#include "TODManager.h"
#include "TODHUDSettings.h"
#include "TOD_Types.h"
#include "Fluid_TOD.h"

#include "Engine/World.h"
#include "EngineUtils.h"
#include "Components/PostProcessComponent.h"
#include "Components/SceneComponent.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Modules/ModuleManager.h"

#include "Styling/CoreStyle.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/Layout/SExpandableArea.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SSlider.h"
#include "Widgets/Input/SSpinBox.h"
#include "Widgets/Colors/SColorBlock.h"

#if WITH_EDITOR
#include "Editor.h"
#include "ScopedTransaction.h"
#endif

#define LOCTEXT_NAMESPACE "FluidTODHUD"

namespace FluidTODHUD
{
	static const FLinearColor AccentColor(1.0f, 0.62f, 0.22f, 1.0f);
	static const FLinearColor MutedTextColor(0.62f, 0.62f, 0.66f, 1.0f);
	static const FLinearColor WarningColor(1.0f, 0.45f, 0.35f, 1.0f);

	static FSlateFontInfo Font(const FName Typeface, float Size)
	{
		return FCoreStyle::GetDefaultFontStyle(Typeface, Size);
	}

	static FText HoursToText(const ATODManager* Manager, float Hours)
	{
		return Manager ? FText::FromString(Manager->GetFormattedTimeAsString(Hours)) : FText::GetEmpty();
	}

#if WITH_EDITOR
	// The level (editor world) actor that this PIE actor was duplicated from.
	static ATODManager* FindEditorCounterpart(const ATODManager* PIEActor)
	{
		if (!GEditor || !PIEActor)
		{
			return nullptr;
		}

		UWorld* EditorWorld = GEditor->GetEditorWorldContext().World();
		if (!EditorWorld)
		{
			return nullptr;
		}

		ATODManager* Only = nullptr;
		int32 Count = 0;
		for (TActorIterator<ATODManager> It(EditorWorld); It; ++It)
		{
			// PIE duplicates keep the actor name.
			if (It->GetFName() == PIEActor->GetFName())
			{
				return *It;
			}
			Only = *It;
			++Count;
		}
		return Count == 1 ? Only : nullptr;
	}
#endif
}

using namespace FluidTODHUD;

STODRuntimePanel::STODRuntimePanel()
	: BackgroundBrush(FLinearColor(0.012f, 0.013f, 0.016f, 0.86f), 8.0f)
{
}

// =============================================================================
// Construction
// =============================================================================

void STODRuntimePanel::Construct(const FArguments& InArgs)
{
	World = InArgs._World;
	OnCloseRequested = InArgs._OnCloseRequested;

	FindManager();

	ChildSlot
	[
		SNew(SBox)
		.WidthOverride(360.0f)
		[
			SNew(SBorder)
			.BorderImage(&BackgroundBrush)
			.Padding(FMargin(12.0f, 10.0f))
			[
				SNew(SVerticalBox)

				+ SVerticalBox::Slot().AutoHeight()
				[
					BuildHeader()
				]

				// Shown when the level has no Fluid TOD actor.
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 8.0f)
				[
					SNew(STextBlock)
					.Visibility_Lambda([this]() { return GetManager() ? EVisibility::Collapsed : EVisibility::Visible; })
					.Text(LOCTEXT("NoManager", "No Fluid TOD actor in this level.\nPlace BP_Fluid_TOD_System, then play again."))
					.Font(Font("Regular", 10))
					.ColorAndOpacity(WarningColor)
					.AutoWrapText(true)
				]

				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(SBox)
					.Visibility_Lambda([this]() { return GetManager() ? EVisibility::Visible : EVisibility::Collapsed; })
					[
						BuildTimeControls()
					]
				]

				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 6.0f, 0.0f, 0.0f)
				[
					SNew(SBox)
					.Visibility(this, &STODRuntimePanel::GetExpandedVisibility)
					.MaxDesiredHeight(640.0f)
					[
						SNew(SScrollBox)
						+ SScrollBox::Slot()
						[
							SNew(SVerticalBox)
							+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f) [ BuildSlotSection() ]
							+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f) [ BuildSunPathSection() ]
							+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f) [ BuildSpeedSection() ]
							+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f) [ BuildPresetSection() ]
							+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f) [ BuildLiveValuesSection() ]
							+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f) [ BuildEditorSection() ]
						]
					]
				]

				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 6.0f, 0.0f, 0.0f)
				[
					BuildFooter()
				]
			]
		]
	];

	RebuildSlotButtons();
	RebuildPresetButtons();
}

void STODRuntimePanel::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	SCompoundWidget::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);

	// Re-find the actor if it was destroyed or streamed in later (cheap, twice a second).
	RefindTimer -= InDeltaTime;
	if (!Manager.IsValid() && RefindTimer <= 0.0f)
	{
		RefindTimer = 0.5f;
		FindManager();
	}

	// Rebuild the slot buttons when the Time Slots change (preset applied, Blueprint edit, ...).
	if (const ATODManager* M = GetManager())
	{
		FString Signature;
		for (const FTODMasterData& Slot : M->TOD_DataArray)
		{
			Signature += FString::Printf(TEXT("%s@%.3f|"), *Slot.Name, Slot.Time);
		}
		if (Signature != KnownSlotSignature)
		{
			RebuildSlotButtons();
		}
	}

	if (StatusTimer > 0.0f)
	{
		StatusTimer -= InDeltaTime;
	}
}

// =============================================================================
// Data access
// =============================================================================

ATODManager* STODRuntimePanel::GetManager() const
{
	return Manager.Get();
}

void STODRuntimePanel::FindManager()
{
	Manager.Reset();
	ManagerCount = 0;

	UWorld* W = World.Get();
	if (!W)
	{
		return;
	}

	for (TActorIterator<ATODManager> It(W); It; ++It)
	{
		if (!Manager.IsValid())
		{
			// Same rule as the FluidTOD.* console commands: the first actor is controlled.
			Manager = *It;
		}
		++ManagerCount;
	}

	if (Manager.IsValid())
	{
		KnownSlotSignature.Reset();
	}
}

FTODMasterData* STODRuntimePanel::GetSelectedSlot() const
{
	ATODManager* M = GetManager();
	if (!M || !M->TOD_DataArray.IsValidIndex(SelectedSlot))
	{
		return nullptr;
	}
	return &M->TOD_DataArray[SelectedSlot];
}

EVisibility STODRuntimePanel::GetSunRowsVisibility() const
{
	const FTODMasterData* Slot = GetSelectedSlot();
	return (Slot && Slot->ActiveLightMode != ETODDirectionalLightType::MoonOnly) ? EVisibility::Visible : EVisibility::Collapsed;
}

EVisibility STODRuntimePanel::GetMoonRowsVisibility() const
{
	const FTODMasterData* Slot = GetSelectedSlot();
	return (Slot && Slot->ActiveLightMode != ETODDirectionalLightType::SunOnly) ? EVisibility::Visible : EVisibility::Collapsed;
}

EVisibility STODRuntimePanel::GetExpandedVisibility() const
{
	return (!bCompact && GetManager()) ? EVisibility::Visible : EVisibility::Collapsed;
}

void STODRuntimePanel::SetStatus(const FText& InText)
{
	StatusText = InText;
	StatusTimer = 5.0f;
}

// =============================================================================
// Actions
// =============================================================================

void STODRuntimePanel::JumpTo(float Hour)
{
	if (ATODManager* M = GetManager())
	{
		// SetCurrentTime wraps into 0-24 and re-applies sun/moon rotation and lighting.
		M->SetCurrentTime(Hour);
	}
}

void STODRuntimePanel::JumpBy(float Hours)
{
	if (ATODManager* M = GetManager())
	{
		M->SetCurrentTime(M->GetCurrentTime() + Hours);
	}
}

void STODRuntimePanel::SelectSlot(int32 SlotIndex)
{
	ATODManager* M = GetManager();
	if (!M || !M->TOD_DataArray.IsValidIndex(SlotIndex))
	{
		SelectedSlot = INDEX_NONE;
		return;
	}

	SelectedSlot = SlotIndex;

	// Edit what you see: stop the clock exactly on the slot's hour.
	M->SetTimePaused(true);
	JumpTo(M->TOD_DataArray[SlotIndex].Time);
}

void STODRuntimePanel::OnSlotValueChanged()
{
	if (ATODManager* M = GetManager())
	{
		// Rebake also invalidates the evaluation cache, so the same hour is re-applied.
		M->BakeTODCurves();
		M->SetCurrentTime(M->GetCurrentTime());
		bHasRuntimeEdits = true;
	}
}

void STODRuntimePanel::OnSunPathChanged()
{
	if (ATODManager* M = GetManager())
	{
		M->UpdateSunTimes();
		// Re-apply the orbit tilt (sunrise direction). Done directly rather than through
		// SetSunAzimuthOffset, which also marks the level package dirty.
		if (IsValid(M->PivotOrbitTiltComponent))
		{
			M->PivotOrbitTiltComponent->SetRelativeRotation(FRotator(0.0f, M->SunAzimuthOffset, 0.0f));
		}
		M->InvalidateEvaluationCache();
		M->SetCurrentTime(M->GetCurrentTime());
		bHasRuntimeEdits = true;
	}
}

void STODRuntimePanel::ApplyPreset(const FAssetData& PresetAsset)
{
	ATODManager* M = GetManager();
	UTODPresetData* Preset = Cast<UTODPresetData>(PresetAsset.GetAsset());
	if (!M || !Preset)
	{
		return;
	}

	M->LoadPreset = Preset;
	// Replaces the Time Slots (PPV links are kept for slots at the same hour) and rebakes.
	M->LoadSelectedPreset();
	M->InvalidateEvaluationCache();
	M->SetCurrentTime(M->GetCurrentTime());

	SelectedSlot = INDEX_NONE;
	bHasRuntimeEdits = true;
	RebuildSlotButtons();
	SetStatus(FText::Format(LOCTEXT("PresetApplied", "Preset '{0}' applied."), FText::FromName(PresetAsset.AssetName)));
}

void STODRuntimePanel::KeepChangesInLevel(bool bOnlyStartTime)
{
#if WITH_EDITOR
	ATODManager* Source = GetManager();
	ATODManager* Target = FindEditorCounterpart(Source);
	if (!Source || !Target)
	{
		SetStatus(LOCTEXT("KeepNoTarget", "Could not find the matching Fluid TOD actor in the level."));
		return;
	}

	FScopedTransaction Transaction(bOnlyStartTime
		? LOCTEXT("KeepStartTime", "Set Fluid TOD Start Time from HUD")
		: LOCTEXT("KeepChanges", "Keep Fluid TOD HUD Changes"));
	Target->Modify();

	if (bOnlyStartTime)
	{
		Target->SetStartTime(Source->GetCurrentTime());
		Target->StartTimeDisplay = Target->GetFormattedTimeAsString(Target->StartTime);
		SetStatus(FText::Format(LOCTEXT("StartTimeKept", "Level Start Time set to {0}."), HoursToText(Target, Target->StartTime)));
		return;
	}

	Target->Latitude = Source->Latitude;
	Target->Longitude = Source->Longitude;
	Target->Season = Source->Season;
	Target->SunAzimuthOffset = Source->SunAzimuthOffset;
	Target->DayCycleDuration = Source->DayCycleDuration;
	Target->IdleDaySpeed = Source->IdleDaySpeed;
	Target->ActiveDaySpeed = Source->ActiveDaySpeed;

	if (Target->LoadPreset != Source->LoadPreset && Source->LoadPreset)
	{
		Target->LoadPreset = Source->LoadPreset;
		// Records its own (nested) undo step and keeps the level's PPV links by hour.
		Target->LoadSelectedPreset();
	}

	// Copy Time Slot values by hour. The level actor keeps its own Post Process Volume links
	// (the PIE slots point at PIE copies of the volumes).
	int32 CopiedSlots = 0;
	for (FTODMasterData& Dst : Target->TOD_DataArray)
	{
		for (const FTODMasterData& Src : Source->TOD_DataArray)
		{
			if (FMath::IsNearlyEqual(Dst.Time, Src.Time, 0.001f))
			{
				TObjectPtr<APostProcessVolume> LevelPPV = Dst.PPV;
				Dst = Src;
				Dst.PPV = LevelPPV;
				++CopiedSlots;
				break;
			}
		}
	}

	Target->UpdateSunTimes();
	Target->SetSunAzimuthOffset(Target->SunAzimuthOffset);
	Target->BakeTODCurves();
	Target->UpdatePivotRotation(Target->StartTime);
	Target->UpdateTOD(Target->StartTime);
	Target->ForceViewportRedraw();
	Target->OnTODDataChanged.Broadcast();

	bHasRuntimeEdits = false;
	SetStatus(FText::Format(LOCTEXT("ChangesKept", "Kept in level: sun path, speed and {0} Time Slot(s). Save the level to keep them."),
		FText::AsNumber(CopiedSlots)));
#endif
}

// =============================================================================
// Dynamic lists
// =============================================================================

void STODRuntimePanel::RebuildSlotButtons()
{
	if (!SlotButtonBox.IsValid())
	{
		return;
	}

	SlotButtonBox->ClearChildren();
	KnownSlotSignature.Reset();

	ATODManager* M = GetManager();
	if (!M)
	{
		return;
	}

	if (!M->TOD_DataArray.IsValidIndex(SelectedSlot))
	{
		SelectedSlot = INDEX_NONE;
	}

	for (int32 i = 0; i < M->TOD_DataArray.Num(); ++i)
	{
		const FTODMasterData& Slot = M->TOD_DataArray[i];
		KnownSlotSignature += FString::Printf(TEXT("%s@%.3f|"), *Slot.Name, Slot.Time);

		const FText Label = FText::Format(LOCTEXT("SlotButton", "{0}  {1}"),
			FText::FromString(Slot.Name), HoursToText(M, Slot.Time));

		SlotButtonBox->AddSlot()
		.Padding(2.0f)
		[
			MakeButton(Label,
				LOCTEXT("SlotButtonTip", "Pause and jump to this Time Slot to edit it."),
				[this, i]() { SelectSlot(i); },
				TAttribute<FSlateColor>::CreateLambda([this, i]()
				{
					return FSlateColor(SelectedSlot == i ? AccentColor : FLinearColor::White);
				}))
		];
	}
}

void STODRuntimePanel::RebuildPresetButtons()
{
	if (!PresetButtonBox.IsValid())
	{
		return;
	}

	PresetButtonBox->ClearChildren();

	FAssetRegistryModule& AssetRegistryModule = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));
	TArray<FAssetData> Presets;
	AssetRegistryModule.Get().GetAssetsByClass(UTODPresetData::StaticClass()->GetClassPathName(), Presets, true);
	Presets.Sort([](const FAssetData& A, const FAssetData& B) { return A.AssetName.LexicalLess(B.AssetName); });

	if (Presets.Num() == 0)
	{
		PresetButtonBox->AddSlot()
		[
			SNew(STextBlock)
			.Text(LOCTEXT("NoPresets", "No preset assets found. In packaged builds only cooked presets are listed."))
			.Font(Font("Regular", 9))
			.ColorAndOpacity(MutedTextColor)
			.AutoWrapText(true)
		];
		return;
	}

	for (const FAssetData& Asset : Presets)
	{
		const FSoftObjectPath AssetPath = Asset.GetSoftObjectPath();

		PresetButtonBox->AddSlot()
		.Padding(2.0f)
		[
			MakeButton(FText::FromName(Asset.AssetName),
				LOCTEXT("PresetTip", "Apply this preset (replaces all Time Slots of the running actor)."),
				[this, Asset]() { ApplyPreset(Asset); },
				TAttribute<FSlateColor>::CreateLambda([this, AssetPath]()
				{
					const ATODManager* M = GetManager();
					const bool bActive = M && M->LoadPreset && FSoftObjectPath(M->LoadPreset.Get()) == AssetPath;
					return FSlateColor(bActive ? AccentColor : FLinearColor::White);
				}))
		];
	}
}

// =============================================================================
// Widget helpers
// =============================================================================

TSharedRef<SWidget> STODRuntimePanel::MakeSection(const FText& Title, TSharedRef<SWidget> Body, bool bInitiallyCollapsed) const
{
	return SNew(SExpandableArea)
		.InitiallyCollapsed(bInitiallyCollapsed)
		.BorderBackgroundColor(FLinearColor(1.0f, 1.0f, 1.0f, 0.06f))
		.AreaTitle(Title)
		.AreaTitleFont(Font("Bold", 10))
		.BodyContent()
		[
			SNew(SBox)
			.Padding(FMargin(6.0f, 4.0f, 4.0f, 8.0f))
			[
				Body
			]
		];
}

TSharedRef<SWidget> STODRuntimePanel::MakeButton(const FText& Label, const FText& ToolTip, TFunction<void()> OnClick,
	TAttribute<FSlateColor> Color) const
{
	return SNew(SButton)
		// Not focusable: keyboard focus stays on the game viewport, so movement keys keep working.
		.IsFocusable(false)
		.ToolTipText(ToolTip)
		.ContentPadding(FMargin(6.0f, 2.0f))
		.ButtonColorAndOpacity(Color.IsSet() ? Color : TAttribute<FSlateColor>(FSlateColor(FLinearColor::White)))
		.OnClicked_Lambda([OnClick]()
		{
			OnClick();
			return FReply::Handled();
		})
		[
			SNew(STextBlock)
			.Text(Label)
			.Font(Font("Regular", 9))
		];
}

TSharedRef<SWidget> STODRuntimePanel::MakeFloatRow(const FText& Label, const FText& ToolTip,
	TFunction<float()> Getter, TFunction<void(float)> Setter,
	float MinValue, float MaxValue, float SliderMin, float SliderMax,
	float SliderExponent, int32 Decimals, TAttribute<EVisibility> RowVisibility) const
{
	return SNew(SHorizontalBox)
		.Visibility(RowVisibility.IsSet() ? RowVisibility : TAttribute<EVisibility>(EVisibility::Visible))
		.ToolTipText(ToolTip)

		+ SHorizontalBox::Slot()
		.FillWidth(0.48f)
		.VAlign(VAlign_Center)
		.Padding(0.0f, 1.0f, 6.0f, 1.0f)
		[
			SNew(STextBlock)
			.Text(Label)
			.Font(Font("Regular", 9))
			.ColorAndOpacity(MutedTextColor)
		]

		+ SHorizontalBox::Slot()
		.FillWidth(0.52f)
		.Padding(0.0f, 1.0f)
		[
			SNew(SSpinBox<float>)
			.Font(Font("Regular", 9))
			.MinValue(MinValue)
			.MaxValue(MaxValue)
			.MinSliderValue(SliderMin)
			.MaxSliderValue(SliderMax)
			.SliderExponent(SliderExponent)
			.MinFractionalDigits(Decimals)
			.MaxFractionalDigits(Decimals)
			.Value_Lambda([Getter]() { return Getter(); })
			.OnValueChanged_Lambda([Setter](float NewValue) { Setter(NewValue); })
			.OnValueCommitted_Lambda([Setter](float NewValue, ETextCommit::Type) { Setter(NewValue); })
		];
}

TSharedRef<SWidget> STODRuntimePanel::MakeSlotFloatRow(const FText& Label, TFunction<float&(FTODMasterData&)> Access,
	float SliderMax, float SliderExponent, int32 Decimals, TAttribute<EVisibility> RowVisibility)
{
	STODRuntimePanel* Self = this;

	return MakeFloatRow(Label, FText::GetEmpty(),
		[Self, Access]()
		{
			FTODMasterData* Slot = Self->GetSelectedSlot();
			return Slot ? Access(*Slot) : 0.0f;
		},
		[Self, Access](float NewValue)
		{
			if (FTODMasterData* Slot = Self->GetSelectedSlot())
			{
				if (Access(*Slot) != NewValue)
				{
					Access(*Slot) = NewValue;
					Self->OnSlotValueChanged();
				}
			}
		},
		0.0f, TNumericLimits<float>::Max(), 0.0f, SliderMax, SliderExponent, Decimals, RowVisibility);
}

TSharedRef<SWidget> STODRuntimePanel::MakeColorRow(const FText& Label, TFunction<FLinearColor*()> Accessor,
	TAttribute<EVisibility> RowVisibility)
{
	STODRuntimePanel* Self = this;

	auto MakeChannel = [Self, Accessor](int32 Channel) -> TSharedRef<SWidget>
	{
		return SNew(SSpinBox<float>)
			.Font(Font("Regular", 8))
			.MinValue(0.0f)
			.MinSliderValue(0.0f)
			.MaxSliderValue(1.0f)
			.MinFractionalDigits(2)
			.MaxFractionalDigits(2)
			.ToolTipText(Channel == 0 ? LOCTEXT("R", "Red (linear)") : Channel == 1 ? LOCTEXT("G", "Green (linear)") : LOCTEXT("B", "Blue (linear)"))
			.Value_Lambda([Accessor, Channel]()
			{
				const FLinearColor* Color = Accessor();
				return Color ? Color->Component(Channel) : 0.0f;
			})
			.OnValueChanged_Lambda([Self, Accessor, Channel](float NewValue)
			{
				if (FLinearColor* Color = Accessor())
				{
					if (Color->Component(Channel) != NewValue)
					{
						Color->Component(Channel) = NewValue;
						Self->OnSlotValueChanged();
					}
				}
			});
	};

	return SNew(SHorizontalBox)
		.Visibility(RowVisibility.IsSet() ? RowVisibility : TAttribute<EVisibility>(EVisibility::Visible))

		+ SHorizontalBox::Slot()
		.FillWidth(0.40f)
		.VAlign(VAlign_Center)
		.Padding(0.0f, 1.0f, 4.0f, 1.0f)
		[
			SNew(STextBlock)
			.Text(Label)
			.Font(Font("Regular", 9))
			.ColorAndOpacity(MutedTextColor)
		]

		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(0.0f, 1.0f, 4.0f, 1.0f)
		[
			SNew(SBox)
			.WidthOverride(16.0f)
			.HeightOverride(16.0f)
			[
				SNew(SColorBlock)
				.Color_Lambda([Accessor]()
				{
					const FLinearColor* Color = Accessor();
					return Color ? Color->CopyWithNewOpacity(1.0f) : FLinearColor::Black;
				})
			]
		]

		+ SHorizontalBox::Slot().FillWidth(0.2f).Padding(1.0f) [ MakeChannel(0) ]
		+ SHorizontalBox::Slot().FillWidth(0.2f).Padding(1.0f) [ MakeChannel(1) ]
		+ SHorizontalBox::Slot().FillWidth(0.2f).Padding(1.0f) [ MakeChannel(2) ];
}

TSharedRef<SWidget> STODRuntimePanel::MakeReadoutRow(const FText& Label, TAttribute<FText> Value) const
{
	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.FillWidth(0.55f)
		[
			SNew(STextBlock)
			.Text(Label)
			.Font(Font("Regular", 9))
			.ColorAndOpacity(MutedTextColor)
		]
		+ SHorizontalBox::Slot()
		.FillWidth(0.45f)
		[
			SNew(STextBlock)
			.Text(Value)
			.Font(Font("Regular", 9))
		];
}

// =============================================================================
// Sections
// =============================================================================

TSharedRef<SWidget> STODRuntimePanel::BuildHeader()
{
	return SNew(SHorizontalBox)

		+ SHorizontalBox::Slot()
		.FillWidth(1.0f)
		.VAlign(VAlign_Center)
		[
			SNew(STextBlock)
			.Text_Lambda([this]()
			{
				if (ManagerCount > 1)
				{
					return FText::Format(LOCTEXT("TitleMany", "FLUID TOD  ·  {0} actors, controlling the first"), FText::AsNumber(ManagerCount));
				}
				return LOCTEXT("Title", "FLUID TOD");
			})
			.Font(Font("Bold", 9))
			.ColorAndOpacity(MutedTextColor)
		]

		+ SHorizontalBox::Slot()
		.AutoWidth()
		.Padding(2.0f, 0.0f)
		[
			SNew(SButton)
			.IsFocusable(false)
			.ContentPadding(FMargin(6.0f, 0.0f))
			.ToolTipText(LOCTEXT("CompactTip", "Collapse to the clock and time bar only, or expand again."))
			.OnClicked_Lambda([this]()
			{
				bCompact = !bCompact;
				return FReply::Handled();
			})
			[
				SNew(STextBlock)
				.Text_Lambda([this]() { return bCompact ? LOCTEXT("Expand", "Expand") : LOCTEXT("Compact", "Compact"); })
				.Font(Font("Regular", 8))
			]
		]

		+ SHorizontalBox::Slot()
		.AutoWidth()
		[
			SNew(SButton)
			.IsFocusable(false)
			.ContentPadding(FMargin(6.0f, 0.0f))
			.ToolTipText(FText::Format(LOCTEXT("CloseTip", "Hide the HUD ({0})"), GetDefault<UTODHUDSettings>()->GetToggleShortcutText()))
			.OnClicked_Lambda([this]()
			{
				OnCloseRequested.ExecuteIfBound();
				return FReply::Handled();
			})
			[
				SNew(STextBlock)
				.Text(LOCTEXT("Close", "X"))
				.Font(Font("Bold", 8))
			]
		];
}

TSharedRef<SWidget> STODRuntimePanel::BuildTimeControls()
{
	return SNew(SVerticalBox)

		// Clock + state
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.0f, 4.0f, 0.0f, 0.0f)
		[
			SNew(SHorizontalBox)

			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Bottom)
			[
				SNew(STextBlock)
				.Text_Lambda([this]()
				{
					const ATODManager* M = GetManager();
					return M ? HoursToText(M, M->GetCurrentTime()) : FText::GetEmpty();
				})
				.Font(Font("Bold", 26))
			]

			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			.VAlign(VAlign_Bottom)
			.Padding(10.0f, 0.0f, 0.0f, 5.0f)
			[
				SNew(STextBlock)
				.Text_Lambda([this]()
				{
					const ATODManager* M = GetManager();
					if (!M)
					{
						return FText::GetEmpty();
					}

					const FText State = StaticEnum<ETODState>()->GetDisplayNameTextByValue(
						static_cast<int64>(M->GetCurrentTODState(M->GetCurrentTime())));

					FText Flags = FText::GetEmpty();
					if (M->IsVisualOverridden())
					{
						Flags = LOCTEXT("FlagSequence", "  ·  Sequencer owns lighting");
					}
					else if (M->IsTimePaused())
					{
						Flags = LOCTEXT("FlagPaused", "  ·  Paused");
					}
					else if (M->TimeDirection < 0.0f)
					{
						Flags = LOCTEXT("FlagReverse", "  ·  Reverse");
					}

					return FText::Format(LOCTEXT("StateLine", "{0}{1}\nSunrise {2}  ·  Sunset {3}"),
						State, Flags, FText::FromString(M->SunriseTime), FText::FromString(M->SunsetTime));
				})
				.Font(Font("Regular", 9))
				.ColorAndOpacity(MutedTextColor)
			]
		]

		// Time bar
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.0f, 4.0f)
		[
			SNew(SSlider)
			.IsFocusable(false)
			.MinValue(0.0f)
			.MaxValue(24.0f)
			.ToolTipText(LOCTEXT("ScrubTip", "Drag to scrub the time of day. Time is held while you drag."))
			.Value_Lambda([this]()
			{
				const ATODManager* M = GetManager();
				return M ? M->GetCurrentTime() : 0.0f;
			})
			.OnMouseCaptureBegin_Lambda([this]()
			{
				if (ATODManager* M = GetManager())
				{
					bScrubbing = true;
					bPausedBeforeScrub = M->IsTimePaused();
					M->SetTimePaused(true);
				}
			})
			.OnMouseCaptureEnd_Lambda([this]()
			{
				if (ATODManager* M = GetManager())
				{
					if (bScrubbing)
					{
						M->SetTimePaused(bPausedBeforeScrub);
					}
				}
				bScrubbing = false;
			})
			.OnValueChanged_Lambda([this](float NewValue) { JumpTo(NewValue); })
		]

		// Transport
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SNew(SWrapBox)
			.UseAllottedSize(true)

			+ SWrapBox::Slot().Padding(2.0f)
			[
				SNew(SButton)
				.IsFocusable(false)
				.ContentPadding(FMargin(8.0f, 2.0f))
				.ToolTipText(LOCTEXT("PlayTip", "Play or pause the time of day."))
				.OnClicked_Lambda([this]()
				{
					if (ATODManager* M = GetManager())
					{
						M->ToggleTimePause();
					}
					return FReply::Handled();
				})
				[
					SNew(STextBlock)
					.Font(Font("Bold", 9))
					.Text_Lambda([this]()
					{
						const ATODManager* M = GetManager();
						return (M && M->IsTimePaused()) ? LOCTEXT("Play", "Play") : LOCTEXT("Pause", "Pause");
					})
				]
			]

			+ SWrapBox::Slot().Padding(2.0f)
			[
				MakeButton(LOCTEXT("Reverse", "Reverse"), LOCTEXT("ReverseTip", "Toggle the direction in which time flows."),
					[this]() { if (ATODManager* M = GetManager()) { M->ToggleTimeDirection(); } },
					TAttribute<FSlateColor>::CreateLambda([this]()
					{
						const ATODManager* M = GetManager();
						return FSlateColor((M && M->TimeDirection < 0.0f) ? AccentColor : FLinearColor::White);
					}))
			]
			+ SWrapBox::Slot().Padding(2.0f) [ MakeButton(LOCTEXT("Minus1h", "-1h"), LOCTEXT("Minus1hTip", "One hour back."), [this]() { JumpBy(-1.0f); }) ]
			+ SWrapBox::Slot().Padding(2.0f) [ MakeButton(LOCTEXT("Minus10m", "-10m"), LOCTEXT("Minus10mTip", "Ten minutes back."), [this]() { JumpBy(-1.0f / 6.0f); }) ]
			+ SWrapBox::Slot().Padding(2.0f) [ MakeButton(LOCTEXT("Plus10m", "+10m"), LOCTEXT("Plus10mTip", "Ten minutes forward."), [this]() { JumpBy(1.0f / 6.0f); }) ]
			+ SWrapBox::Slot().Padding(2.0f) [ MakeButton(LOCTEXT("Plus1h", "+1h"), LOCTEXT("Plus1hTip", "One hour forward."), [this]() { JumpBy(1.0f); }) ]
		]

		// Key moments
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SNew(SWrapBox)
			.UseAllottedSize(true)
			+ SWrapBox::Slot().Padding(2.0f)
			[
				MakeButton(LOCTEXT("Sunrise", "Sunrise"), LOCTEXT("SunriseTip", "Jump to the calculated sunrise."),
					[this]() { if (const ATODManager* M = GetManager()) { JumpTo(M->CalculatedSunriseTime); } })
			]
			+ SWrapBox::Slot().Padding(2.0f) [ MakeButton(LOCTEXT("Noon", "Noon"), LOCTEXT("NoonTip", "Jump to 12:00."), [this]() { JumpTo(12.0f); }) ]
			+ SWrapBox::Slot().Padding(2.0f)
			[
				MakeButton(LOCTEXT("Sunset", "Sunset"), LOCTEXT("SunsetTip", "Jump to the calculated sunset."),
					[this]() { if (const ATODManager* M = GetManager()) { JumpTo(M->CalculatedSunsetTime); } })
			]
			+ SWrapBox::Slot().Padding(2.0f) [ MakeButton(LOCTEXT("Midnight", "Midnight"), LOCTEXT("MidnightTip", "Jump to 0:00."), [this]() { JumpTo(0.0f); }) ]
		];
}

TSharedRef<SWidget> STODRuntimePanel::BuildSlotSection()
{
	auto SunVis = TAttribute<EVisibility>::CreateSP(this, &STODRuntimePanel::GetSunRowsVisibility);
	auto MoonVis = TAttribute<EVisibility>::CreateSP(this, &STODRuntimePanel::GetMoonRowsVisibility);
	auto AnyVis = TAttribute<EVisibility>::CreateLambda([this]() { return GetSelectedSlot() ? EVisibility::Visible : EVisibility::Collapsed; });

	auto SubHeader = [AnyVis](const FText& Text, TAttribute<EVisibility> Vis = TAttribute<EVisibility>()) -> TSharedRef<SWidget>
	{
		return SNew(STextBlock)
			.Visibility(Vis.IsSet() ? Vis : AnyVis)
			.Text(Text)
			.Font(Font("Bold", 9))
			.Margin(FMargin(0.0f, 6.0f, 0.0f, 1.0f));
	};

	TSharedRef<SVerticalBox> Body = SNew(SVerticalBox)

		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SAssignNew(SlotButtonBox, SWrapBox)
			.UseAllottedSize(true)
		]

		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.0f, 4.0f)
		[
			SNew(STextBlock)
			.Font(Font("Regular", 9))
			.AutoWrapText(true)
			.Text_Lambda([this]()
			{
				const FTODMasterData* Slot = GetSelectedSlot();
				if (!Slot)
				{
					return LOCTEXT("PickSlot", "Pick a Time Slot to pause on its hour and tune it live.");
				}
				const FText Mode = StaticEnum<ETODDirectionalLightType>()->GetDisplayNameTextByValue(static_cast<int64>(Slot->ActiveLightMode));
				return FText::Format(LOCTEXT("EditingSlot", "Editing '{0}' ({1})  ·  {2}"),
					FText::FromString(Slot->Name), HoursToText(GetManager(), Slot->Time), Mode);
			})
		];

	auto AddRow = [&Body](TSharedRef<SWidget> Row)
	{
		Body->AddSlot().AutoHeight()[Row];
	};

	// Sun
	AddRow(SubHeader(LOCTEXT("HdrSun", "Sun"), SunVis));
	AddRow(MakeSlotFloatRow(LOCTEXT("SunIntensity", "Intensity (lux)"),
		[](FTODMasterData& D) -> float& { return D.Sun_Settings.Intensity; }, 150000.0f, 4.0f, 0, SunVis));
	AddRow(MakeSlotFloatRow(LOCTEXT("SunIndirect", "Indirect Intensity"),
		[](FTODMasterData& D) -> float& { return D.Sun_Settings.Indirect_Light_Intensity; }, 10.0f, 1.0f, 2, SunVis));
	AddRow(MakeSlotFloatRow(LOCTEXT("SunAngle", "Source Angle"),
		[](FTODMasterData& D) -> float& { return D.Sun_Settings.Source_Angle; }, 20.0f, 1.0f, 2, SunVis));
	AddRow(MakeColorRow(LOCTEXT("SunColor", "Light Color"),
		[this]() -> FLinearColor* { FTODMasterData* S = GetSelectedSlot(); return S ? &S->Sun_Settings.Light_Color : nullptr; }, SunVis));

	// Moon
	AddRow(SubHeader(LOCTEXT("HdrMoon", "Moon"), MoonVis));
	AddRow(MakeSlotFloatRow(LOCTEXT("MoonIntensity", "Intensity (lux)"),
		[](FTODMasterData& D) -> float& { return D.Moon_Settings.Intensity; }, 20.0f, 2.0f, 3, MoonVis));
	AddRow(MakeSlotFloatRow(LOCTEXT("MoonIndirect", "Indirect Intensity"),
		[](FTODMasterData& D) -> float& { return D.Moon_Settings.Indirect_Light_Intensity; }, 10.0f, 1.0f, 2, MoonVis));
	AddRow(MakeSlotFloatRow(LOCTEXT("MoonEmissive", "Moon Emissive"),
		[](FTODMasterData& D) -> float& { return D.Moon_Settings.Moon_Source_Emissive_Intensity; }, 100.0f, 2.0f, 2, MoonVis));
	AddRow(MakeColorRow(LOCTEXT("MoonColor", "Light Color"),
		[this]() -> FLinearColor* { FTODMasterData* S = GetSelectedSlot(); return S ? &S->Moon_Settings.Light_Color : nullptr; }, MoonVis));

	// Sky
	AddRow(SubHeader(LOCTEXT("HdrSky", "Sky Light & Sky Dome")));
	AddRow(MakeSlotFloatRow(LOCTEXT("SkyIntensity", "Sky Light Intensity"),
		[](FTODMasterData& D) -> float& { return D.SkyLight_Settings.Sky_Light_Intensity; }, 10.0f, 1.0f, 2, AnyVis));
	AddRow(MakeSlotFloatRow(LOCTEXT("SkyIndirect", "Sky Indirect Intensity"),
		[](FTODMasterData& D) -> float& { return D.SkyLight_Settings.Sky_Indirect_Lighting_Intensity; }, 10.0f, 1.0f, 2, AnyVis));
	AddRow(MakeColorRow(LOCTEXT("SkyColor", "Sky Light Color"),
		[this]() -> FLinearColor* { FTODMasterData* S = GetSelectedSlot(); return S ? &S->SkyLight_Settings.Sky_Light_Color : nullptr; }, AnyVis));
	AddRow(MakeSlotFloatRow(LOCTEXT("DomeEmissive", "Sky Dome Emissive"),
		[](FTODMasterData& D) -> float& { return D.SkyLight_Settings.SkyDome_Texture_Emissive_Intensity; }, 100.0f, 2.0f, 2, AnyVis));
	AddRow(MakeSlotFloatRow(LOCTEXT("Stars", "Stars Emissive"),
		[](FTODMasterData& D) -> float& { return D.SkyLight_Settings.Star_Emissive_Intensity; }, 100.0f, 2.0f, 2, AnyVis));

	// Fog
	AddRow(SubHeader(LOCTEXT("HdrFog", "Height Fog")));
	AddRow(MakeSlotFloatRow(LOCTEXT("FogDensity", "Density"),
		[](FTODMasterData& D) -> float& { return D.Fog_Settings.Fog_Density; }, 0.1f, 2.0f, 4, AnyVis));
	AddRow(MakeSlotFloatRow(LOCTEXT("FogFalloff", "Height Falloff"),
		[](FTODMasterData& D) -> float& { return D.Fog_Settings.Fog_Height_Falloff; }, 2.0f, 1.0f, 3, AnyVis));
	AddRow(MakeColorRow(LOCTEXT("FogColor", "Inscattering Color"),
		[this]() -> FLinearColor* { FTODMasterData* S = GetSelectedSlot(); return S ? &S->Fog_Settings.Fog_Inscattering_Color : nullptr; }, AnyVis));

	// Atmosphere
	AddRow(SubHeader(LOCTEXT("HdrAtmos", "Sky Atmosphere")));
	AddRow(MakeSlotFloatRow(LOCTEXT("Mie", "Mie Scattering Scale"),
		[](FTODMasterData& D) -> float& { return D.SkyAtmosphere_Settings.Mie_Scattering_Scale; }, 0.1f, 3.0f, 4, AnyVis));
	AddRow(MakeSlotFloatRow(LOCTEXT("Rayleigh", "Rayleigh Scattering Scale"),
		[](FTODMasterData& D) -> float& { return D.SkyAtmosphere_Settings.Rayleigh_Scattering_Scale; }, 0.1f, 3.0f, 4, AnyVis));
	AddRow(MakeSlotFloatRow(LOCTEXT("Aerial", "Aerial Perspective Scale"),
		[](FTODMasterData& D) -> float& { return D.SkyAtmosphere_Settings.Aerial_Perspective_Distance_Scale; }, 3.0f, 1.0f, 2, AnyVis));

	Body->AddSlot()
	.AutoHeight()
	.Padding(0.0f, 6.0f, 0.0f, 0.0f)
	[
		SNew(STextBlock)
		.Visibility(AnyVis)
		.Text(LOCTEXT("SlotNote", "Other slot values (PPV, moon/glow scale, atmosphere colors) are edited in the Details panel."))
		.Font(Font("Italic", 8))
		.ColorAndOpacity(MutedTextColor)
		.AutoWrapText(true)
	];

	return MakeSection(LOCTEXT("SectionSlots", "Time Slots"), Body, false);
}

TSharedRef<SWidget> STODRuntimePanel::BuildSunPathSection()
{
	TSharedRef<SWrapBox> SeasonBox = SNew(SWrapBox).UseAllottedSize(true);

	const UEnum* SeasonEnum = StaticEnum<ETODSeason>();
	for (int32 i = 0; i < SeasonEnum->NumEnums() - 1; ++i) // last entry is _MAX
	{
		const ETODSeason Season = static_cast<ETODSeason>(SeasonEnum->GetValueByIndex(i));
		SeasonBox->AddSlot()
		.Padding(2.0f)
		[
			MakeButton(SeasonEnum->GetDisplayNameTextByIndex(i),
				LOCTEXT("SeasonTip", "Season: changes sunrise/sunset hours and the sun's maximum altitude."),
				[this, Season]()
				{
					if (ATODManager* M = GetManager())
					{
						M->Season = Season;
						OnSunPathChanged();
					}
				},
				TAttribute<FSlateColor>::CreateLambda([this, Season]()
				{
					const ATODManager* M = GetManager();
					return FSlateColor((M && M->Season == Season) ? AccentColor : FLinearColor::White);
				}))
		];
	}

	TSharedRef<SWidget> Body = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight() [ SeasonBox ]
		+ SVerticalBox::Slot().AutoHeight()
		[
			MakeFloatRow(LOCTEXT("Latitude", "Latitude"),
				LOCTEXT("LatitudeTip", "Sunrise/sunset timing and sun altitude. Artistic, not physically accurate."),
				[this]() { const ATODManager* M = GetManager(); return M ? M->Latitude : 0.0f; },
				[this](float V) { if (ATODManager* M = GetManager()) { if (M->Latitude != V) { M->Latitude = V; OnSunPathChanged(); } } },
				-90.0f, 90.0f, -60.0f, 60.0f, 1.0f, 1)
		]
		+ SVerticalBox::Slot().AutoHeight()
		[
			MakeFloatRow(LOCTEXT("Longitude", "Longitude"),
				LOCTEXT("LongitudeTip", "Shifts solar noon (1 degree = 4 minutes)."),
				[this]() { const ATODManager* M = GetManager(); return M ? M->Longitude : 0.0f; },
				[this](float V) { if (ATODManager* M = GetManager()) { if (M->Longitude != V) { M->Longitude = V; OnSunPathChanged(); } } },
				-180.0f, 180.0f, -180.0f, 180.0f, 1.0f, 1)
		]
		+ SVerticalBox::Slot().AutoHeight()
		[
			MakeFloatRow(LOCTEXT("SunriseDir", "Sunrise Direction"),
				LOCTEXT("SunriseDirTip", "Compass direction the sun and moon rise from."),
				[this]() { const ATODManager* M = GetManager(); return M ? M->SunAzimuthOffset : 0.0f; },
				[this](float V) { if (ATODManager* M = GetManager()) { if (M->SunAzimuthOffset != V) { M->SunAzimuthOffset = V; OnSunPathChanged(); } } },
				-360.0f, 360.0f, -180.0f, 180.0f, 1.0f, 0)
		];

	return MakeSection(LOCTEXT("SectionSunPath", "Sun & Moon Path"), Body, true);
}

TSharedRef<SWidget> STODRuntimePanel::BuildSpeedSection()
{
	TSharedRef<SWidget> Body = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			MakeFloatRow(LOCTEXT("DayLength", "Day Length (min)"),
				LOCTEXT("DayLengthTip", "Real-time minutes for one 24h cycle at speed multiplier 1.0."),
				[this]() { const ATODManager* M = GetManager(); return M ? M->DayCycleDuration : 0.0f; },
				[this](float V) { if (ATODManager* M = GetManager()) { M->DayCycleDuration = V; bHasRuntimeEdits = true; } },
				0.1f, 360.0f, 0.5f, 120.0f, 2.0f, 1)
		]
		+ SVerticalBox::Slot().AutoHeight()
		[
			MakeFloatRow(LOCTEXT("IdleSpeed", "Speed x (Player Idle)"),
				LOCTEXT("IdleSpeedTip", "Time speed multiplier while the player character is idle."),
				[this]() { const ATODManager* M = GetManager(); return M ? M->IdleDaySpeed : 0.0f; },
				[this](float V) { if (ATODManager* M = GetManager()) { M->IdleDaySpeed = V; bHasRuntimeEdits = true; } },
				0.0f, 50.0f, 0.0f, 10.0f, 1.0f, 2)
		]
		+ SVerticalBox::Slot().AutoHeight()
		[
			MakeFloatRow(LOCTEXT("MovingSpeed", "Speed x (Player Moving)"),
				LOCTEXT("MovingSpeedTip", "Time speed multiplier while the player character is moving."),
				[this]() { const ATODManager* M = GetManager(); return M ? M->ActiveDaySpeed : 0.0f; },
				[this](float V) { if (ATODManager* M = GetManager()) { M->ActiveDaySpeed = V; bHasRuntimeEdits = true; } },
				0.1f, 50.0f, 0.1f, 10.0f, 1.0f, 2)
		];

	return MakeSection(LOCTEXT("SectionSpeed", "Speed"), Body, true);
}

TSharedRef<SWidget> STODRuntimePanel::BuildPresetSection()
{
	TSharedRef<SWidget> Body = SNew(SVerticalBox)
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SAssignNew(PresetButtonBox, SWrapBox)
			.UseAllottedSize(true)
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.0f, 4.0f, 0.0f, 0.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			.VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("PresetNote", "Applying a preset replaces every Time Slot of the running actor."))
				.Font(Font("Italic", 8))
				.ColorAndOpacity(MutedTextColor)
				.AutoWrapText(true)
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			[
				MakeButton(LOCTEXT("Refresh", "Refresh"), LOCTEXT("RefreshTip", "Search the preset assets again."),
					[this]() { RebuildPresetButtons(); })
			]
		];

	return MakeSection(LOCTEXT("SectionPresets", "Presets"), Body, true);
}

TSharedRef<SWidget> STODRuntimePanel::BuildLiveValuesSection()
{
	auto Value = [this](TFunction<FText(const ATODManager&)> Format) -> TAttribute<FText>
	{
		return TAttribute<FText>::CreateLambda([this, Format]()
		{
			const ATODManager* M = GetManager();
			return M ? Format(*M) : FText::GetEmpty();
		});
	};

	auto Number = [](float V, int32 Decimals)
	{
		FNumberFormattingOptions Options;
		Options.SetMinimumFractionalDigits(Decimals).SetMaximumFractionalDigits(Decimals);
		return FText::AsNumber(V, &Options);
	};

	TSharedRef<SWidget> Body = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight() [ MakeReadoutRow(LOCTEXT("RSun", "Sun (lux)"), Value([Number](const ATODManager& M) { return Number(M.CachedSun.Intensity, 1); })) ]
		+ SVerticalBox::Slot().AutoHeight() [ MakeReadoutRow(LOCTEXT("RMoon", "Moon (lux)"), Value([Number](const ATODManager& M) { return Number(M.CachedMoon.Intensity, 3); })) ]
		+ SVerticalBox::Slot().AutoHeight() [ MakeReadoutRow(LOCTEXT("RSky", "Sky Light"), Value([Number](const ATODManager& M) { return Number(M.CachedSky.Sky_Light_Intensity, 2); })) ]
		+ SVerticalBox::Slot().AutoHeight() [ MakeReadoutRow(LOCTEXT("RFog", "Fog Density"), Value([Number](const ATODManager& M) { return Number(M.CachedFog.Fog_Density, 4); })) ]
		+ SVerticalBox::Slot().AutoHeight() [ MakeReadoutRow(LOCTEXT("RMie", "Mie Scattering"), Value([Number](const ATODManager& M) { return Number(M.CachedAtmos.Mie_Scattering_Scale, 4); })) ]
		+ SVerticalBox::Slot().AutoHeight()
		[
			MakeReadoutRow(LOCTEXT("RExposure", "PPV Exposure Comp. (EV)"), Value([Number](const ATODManager& M)
			{
				return IsValid(M.RuntimePPVComponent) ? Number(M.RuntimePPVComponent->Settings.AutoExposureBias, 2) : FText::FromString(TEXT("-"));
			}))
		]
		+ SVerticalBox::Slot().AutoHeight()
		[
			MakeReadoutRow(LOCTEXT("RWhiteTemp", "PPV White Temp (K)"), Value([Number](const ATODManager& M)
			{
				return IsValid(M.RuntimePPVComponent) ? Number(M.RuntimePPVComponent->Settings.WhiteTemp, 0) : FText::FromString(TEXT("-"));
			}))
		]
		+ SVerticalBox::Slot().AutoHeight()
		[
			MakeReadoutRow(LOCTEXT("RMoonAlign", "Moon Alignment Error"), Value([Number](const ATODManager& M)
			{
				return FText::Format(LOCTEXT("Deg", "{0} deg"), Number(M.GetMoonAlignmentErrorDeg(), 2));
			}))
		];

	return MakeSection(LOCTEXT("SectionLive", "Live Values"), Body, true);
}

TSharedRef<SWidget> STODRuntimePanel::BuildEditorSection()
{
#if WITH_EDITOR
	const UWorld* W = World.Get();
	if (!W || W->WorldType != EWorldType::PIE)
	{
		return SNullWidget::NullWidget;
	}

	TSharedRef<SWidget> Body = SNew(SVerticalBox)
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SNew(STextBlock)
			.Text(LOCTEXT("EditorNote", "Changes made here are lost when play stops. Copy them to the actor in the level first (Ctrl+Z works in the editor)."))
			.Font(Font("Regular", 9))
			.ColorAndOpacity(MutedTextColor)
			.AutoWrapText(true)
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.0f, 4.0f, 0.0f, 0.0f)
		[
			SNew(SWrapBox)
			.UseAllottedSize(true)
			+ SWrapBox::Slot().Padding(2.0f)
			[
				MakeButton(LOCTEXT("Keep", "Keep Changes in Level"),
					LOCTEXT("KeepTip", "Copy Time Slot values, sun path, speed and the applied preset to the level actor. Its Post Process Volume links are kept."),
					[this]() { KeepChangesInLevel(false); },
					TAttribute<FSlateColor>::CreateLambda([this]()
					{
						return FSlateColor(bHasRuntimeEdits ? AccentColor : FLinearColor::White);
					}))
			]
			+ SWrapBox::Slot().Padding(2.0f)
			[
				MakeButton(LOCTEXT("KeepStart", "Use Current Time as Start Time"),
					LOCTEXT("KeepStartTip", "Set the level actor's Start Time to the time shown on the clock."),
					[this]() { KeepChangesInLevel(true); })
			]
		];

	return MakeSection(LOCTEXT("SectionEditor", "Keep Changes (Editor)"), Body, false);
#else
	return SNullWidget::NullWidget;
#endif
}

TSharedRef<SWidget> STODRuntimePanel::BuildFooter()
{
	return SNew(STextBlock)
		.Font(Font("Regular", 8))
		.AutoWrapText(true)
		.ColorAndOpacity_Lambda([this]()
		{
			return FSlateColor(StatusTimer > 0.0f ? AccentColor : MutedTextColor);
		})
		.Text_Lambda([this]()
		{
			if (StatusTimer > 0.0f)
			{
				return StatusText;
			}
			return FText::Format(LOCTEXT("Footer", "{0} show/hide  ·  hold a mouse button in the viewport to look around"),
				GetDefault<UTODHUDSettings>()->GetToggleShortcutText());
		});
}

#undef LOCTEXT_NAMESPACE
