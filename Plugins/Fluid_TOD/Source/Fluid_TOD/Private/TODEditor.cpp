// Copyright 2026 Seunghee Lee. All Rights Reserved.

#include "TODEditor.h"
#include "TODManager.h"
#include "Fluid_TOD.h"
#include "Engine/World.h"

#if WITH_EDITOR
#include "AssetToolsModule.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Framework/Notifications/NotificationManager.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "ContentBrowserModule.h"
#include "IContentBrowserSingleton.h"
#include "Editor.h"
#include "Editor/EditorEngine.h"
#include "ScopedTransaction.h"
#include "TODCurveEvaluator.h"
#endif

#define LOCTEXT_NAMESPACE "FluidTOD"

#if WITH_EDITOR
namespace FluidTODEditorPrivate
{
	// Undo is only recorded for edits made in the editor world (never in PIE or packaged games).
	static bool ShouldTransact(const ATODManager* Owner)
	{
		const UWorld* World = Owner ? Owner->GetWorld() : nullptr;
		return GIsEditor && GEditor && World && !World->IsGameWorld();
	}

	static void Notify(const FText& Message, SNotificationItem::ECompletionState State, float Duration = 4.0f, UObject* AssetToShow = nullptr)
	{
		FNotificationInfo Info(Message);
		Info.ExpireDuration = Duration;

		if (AssetToShow)
		{
			TWeakObjectPtr<UObject> WeakAsset(AssetToShow);
			Info.HyperlinkText = LOCTEXT("ShowInContentBrowser", "Show in Content Browser");
			Info.Hyperlink = FSimpleDelegate::CreateLambda([WeakAsset]()
				{
					if (GEditor && WeakAsset.IsValid())
					{
						TArray<UObject*> Objects;
						Objects.Add(WeakAsset.Get());
						GEditor->SyncBrowserToObjects(Objects);
					}
				});
		}

		TSharedPtr<SNotificationItem> Item = FSlateNotificationManager::Get().AddNotification(Info);
		if (Item.IsValid())
		{
			Item->SetCompletionState(State);
		}
	}
}
#endif

void FTODEditor::SaveNewPreset(ATODManager* Owner)
{
#if WITH_EDITOR
	if (!Owner) return;

	FString Timestamp = FDateTime::Now().ToString(TEXT("%Y%m%d_%H%M%S"));
	FString DefaultAssetName = FString::Printf(TEXT("TOD_Preset_%s"), *Timestamp);
	FString DefaultPath = TEXT("/Game/TOD_Presets");

	FSaveAssetDialogConfig SaveAssetDialogConfig;
	SaveAssetDialogConfig.DialogTitleOverride = LOCTEXT("SavePresetDialogTitle", "Save TOD Preset");
	SaveAssetDialogConfig.DefaultPath = DefaultPath;
	SaveAssetDialogConfig.DefaultAssetName = DefaultAssetName;
	SaveAssetDialogConfig.ExistingAssetPolicy = ESaveAssetDialogExistingAssetPolicy::AllowButWarn;

	FContentBrowserModule& ContentBrowserModule =
		FModuleManager::LoadModuleChecked<FContentBrowserModule>("ContentBrowser");

	FString SaveObjectPath =
		ContentBrowserModule.Get().CreateModalSaveAssetDialog(SaveAssetDialogConfig);

	if (!SaveObjectPath.IsEmpty())
	{
		FString PackagePath = FPaths::GetPath(SaveObjectPath);
		FString AssetName = FPaths::GetBaseFilename(SaveObjectPath);

		IAssetTools& AssetTools =
			FModuleManager::GetModuleChecked<FAssetToolsModule>("AssetTools").Get();

		UTODPresetData* NewAsset = Cast<UTODPresetData>(
			AssetTools.CreateAsset(
				AssetName,
				PackagePath,
				UTODPresetData::StaticClass(),
				nullptr));

		if (NewAsset)
		{
			NewAsset->TOD_DataArray = Owner->TOD_DataArray;

			for (FTODMasterData& Data : NewAsset->TOD_DataArray)
			{
				Data.PPV = nullptr;
			}

			// Save the curve interpolation modes
			NewAsset->CurveInterpModes = FTODCurveEvaluator::CaptureInterpModes(Owner->CurveData);

			NewAsset->MarkPackageDirty();
			FAssetRegistryModule::AssetCreated(NewAsset);

			{
				FScopedTransaction Transaction(LOCTEXT("LinkNewPresetTransaction", "Link New TOD Preset"),
					FluidTODEditorPrivate::ShouldTransact(Owner));
				Owner->Modify();
				Owner->LoadPreset = NewAsset;
			}

			UE_LOG(LogFluidTOD, Log, TEXT("Created preset '%s' in %s."), *AssetName, *PackagePath);

			FluidTODEditorPrivate::Notify(
				FText::Format(LOCTEXT("PresetCreated", "Created preset '{0}'. Press Ctrl+S to save it to disk."), FText::FromString(AssetName)),
				SNotificationItem::CS_Success, 4.0f, NewAsset);
		}
		else
		{
			UE_LOG(LogFluidTOD, Warning, TEXT("Could not create preset '%s' in %s."), *AssetName, *PackagePath);
			FluidTODEditorPrivate::Notify(
				FText::Format(LOCTEXT("PresetCreateFailed", "Could not create preset '{0}'."), FText::FromString(AssetName)),
				SNotificationItem::CS_Fail);
		}
	}
#endif
}

void FTODEditor::SaveCurrentPreset(ATODManager* Owner)
{
#if WITH_EDITOR
	if (!Owner) return;

	if (!Owner->LoadPreset)
	{
		UE_LOG(LogFluidTOD, Warning, TEXT("Save to Linked Preset: no preset linked. Use 'Save As New Preset...' first."));
		FluidTODEditorPrivate::Notify(
			LOCTEXT("NoPresetLinked", "No preset linked. Use 'Save As New Preset...' first."),
			SNotificationItem::CS_Fail);
		return;
	}

	{
		// Recorded so that Ctrl+Z restores the preset asset's previous contents.
		FScopedTransaction Transaction(LOCTEXT("SavePresetTransaction", "Save to Linked TOD Preset"),
			FluidTODEditorPrivate::ShouldTransact(Owner));
		Owner->LoadPreset->Modify();

		Owner->LoadPreset->TOD_DataArray = Owner->TOD_DataArray;

		for (FTODMasterData& Data : Owner->LoadPreset->TOD_DataArray)
		{
			Data.PPV = nullptr;
		}

		Owner->LoadPreset->CurveInterpModes = FTODCurveEvaluator::CaptureInterpModes(Owner->CurveData);

		Owner->LoadPreset->MarkPackageDirty();
	}

	UE_LOG(LogFluidTOD, Log, TEXT("Updated preset '%s' (not yet saved to disk)."), *Owner->LoadPreset->GetName());

	FluidTODEditorPrivate::Notify(
		FText::Format(LOCTEXT("PresetUpdated", "Updated preset '{0}'. Press Ctrl+S to save it to disk."), FText::FromString(Owner->LoadPreset->GetName())),
		SNotificationItem::CS_Success, 4.0f, Owner->LoadPreset);
#endif
}

void FTODEditor::OpenPresetDialog(ATODManager* Owner)
{
#if WITH_EDITOR
	if (!Owner) return;

	FOpenAssetDialogConfig OpenAssetDialogConfig;
	OpenAssetDialogConfig.DialogTitleOverride = LOCTEXT("LoadPresetDialogTitle", "Load TOD Preset");

	OpenAssetDialogConfig.DefaultPath = TEXT("/Game/TOD_Presets");
	OpenAssetDialogConfig.bAllowMultipleSelection = false;

	OpenAssetDialogConfig.AssetClassNames.Add(
		UTODPresetData::StaticClass()->GetClassPathName());

	FContentBrowserModule& ContentBrowserModule =
		FModuleManager::LoadModuleChecked<FContentBrowserModule>("ContentBrowser");

	TArray<FAssetData> SelectedAssets =
		ContentBrowserModule.Get().CreateModalOpenAssetDialog(OpenAssetDialogConfig);

	if (SelectedAssets.Num() > 0)
	{
		UTODPresetData* SelectedPreset =
			Cast<UTODPresetData>(SelectedAssets[0].GetAsset());

		if (SelectedPreset)
		{
			// One undo step for "link preset + replace Time Slots + rebake".
			FScopedTransaction Transaction(LOCTEXT("ApplyPresetTransaction", "Apply TOD Preset"),
				FluidTODEditorPrivate::ShouldTransact(Owner));
			Owner->Modify();
			Owner->LoadPreset = SelectedPreset;

			LoadSelectedPreset(Owner);

			// BakeTODCurves also invalidates the evaluation cache, so UpdateTOD re-applies everything.
			Owner->BakeTODCurves();
			Owner->UpdateTOD(Owner->StartTime);
		}
	}
#endif
}

void FTODEditor::LoadSelectedPreset(ATODManager* Owner)
{
	if (!Owner || !Owner->LoadPreset) return;
	if (Owner->LoadPreset->TOD_DataArray.Num() == 0)
	{
		UE_LOG(LogFluidTOD, Warning, TEXT("Preset '%s' has no Time Slots; nothing was applied."), *Owner->LoadPreset->GetName());
		return;
	}

#if WITH_EDITOR
	// Applying a preset replaces every Time Slot, so record it for Ctrl+Z. When called from the
	// Details panel this nests into the property-edit transaction that is already open.
	FScopedTransaction Transaction(LOCTEXT("LoadPresetTransaction", "Apply TOD Preset"),
		FluidTODEditorPrivate::ShouldTransact(Owner));
	Owner->Modify();
	if (Owner->CurveData)
	{
		Owner->CurveData->Modify();
	}
#endif

	struct FExistingPPVEntry
	{
		float Time = 0.0f;
		TObjectPtr<APostProcessVolume> PPV = nullptr;
	};

	auto NormalizeForMatch = [](float Time)
		{
			return FMath::IsNearlyEqual(Time, 24.0f, UE_KINDA_SMALL_NUMBER) ? 0.0f : Time;
		};

	TArray<FExistingPPVEntry> ExistingPPVs;
	for (const FTODMasterData& OldData : Owner->TOD_DataArray)
	{
		if (IsValid(OldData.PPV))
		{
			ExistingPPVs.Add({ NormalizeForMatch(OldData.Time), OldData.PPV });
		}
	}

	Owner->TOD_DataArray = Owner->LoadPreset->TOD_DataArray;
	Owner->bApplyPresetCurveModesOnNextBake = true;

	TArray<bool> bConsumed;
	bConsumed.SetNumZeroed(ExistingPPVs.Num());

	for (FTODMasterData& NewData : Owner->TOD_DataArray)
	{
		const float NewTime = NormalizeForMatch(NewData.Time);

		for (int32 i = 0; i < ExistingPPVs.Num(); ++i)
		{
			if (bConsumed[i]) continue;

			if (FMath::IsNearlyEqual(ExistingPPVs[i].Time, NewTime, UE_KINDA_SMALL_NUMBER))
			{
				NewData.PPV = ExistingPPVs[i].PPV;
				bConsumed[i] = true;
				break;
			}
		}
	}

	Owner->MarkPackageDirty();

	// The Time Slots changed: the next UpdateTOD must re-apply everything even at the same time.
	Owner->InvalidateEvaluationCache();

	UE_LOG(LogFluidTOD, Log, TEXT("Applied preset '%s' (%d Time Slots)."), *Owner->LoadPreset->GetName(), Owner->TOD_DataArray.Num());

#if WITH_EDITOR
	TArray<FString> OrphanedTimes;
	for (int32 i = 0; i < ExistingPPVs.Num(); ++i)
	{
		if (!bConsumed[i])
		{
			OrphanedTimes.Add(FString::Printf(TEXT("%.2f"), ExistingPPVs[i].Time));
		}
	}

	if (OrphanedTimes.Num() > 0)
	{
		const FText Message = FText::Format(
			LOCTEXT("PresetOrphanedPPV",
				"Preset applied. The Post Process Volume previously assigned at {0}h could not be re-linked "
				"(the preset has no slot at that exact hour). Reassign it if needed, or press Ctrl+Z to undo."),
			FText::FromString(FString::Join(OrphanedTimes, TEXT(", "))));

		UE_LOG(LogFluidTOD, Warning, TEXT("%s"), *Message.ToString());
		FluidTODEditorPrivate::Notify(Message, SNotificationItem::CS_None, 6.0f);
	}
	else if (FluidTODEditorPrivate::ShouldTransact(Owner))
	{
		// Only in the editor world, where the transaction above makes the apply undoable.
		// Throttled because the Control Panel may apply the same preset twice in one click
		// (property change + explicit Load call).
		FluidTOD::ShowThrottledNotification(
			FText::Format(LOCTEXT("PresetApplied", "Applied preset '{0}'. Press Ctrl+Z to undo."),
				FText::FromString(Owner->LoadPreset->GetName())),
			TEXT("FluidTOD.PresetApplied"), 2.0f, 3.0f);
	}
#endif
}

void FTODEditor::ForceViewportRedraw(ATODManager* Owner)
{
#if WITH_EDITOR
	if (GEditor)
	{
		GEditor->RedrawLevelEditingViewports();
	}
#endif
}

#undef LOCTEXT_NAMESPACE
