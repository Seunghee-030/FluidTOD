// Copyright 2026 Seunghee Lee. All Rights Reserved.

#include "TODEditor.h"
#include "TODManager.h"

#if WITH_EDITOR
#include "AssetToolsModule.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Framework/Notifications/NotificationManager.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "ContentBrowserModule.h"
#include "IContentBrowserSingleton.h"
#include "Editor/EditorEngine.h"
#include "TODCurveEvaluator.h"
#endif

void FTODEditor::SaveNewPreset(ATODManager* Owner)
{
#if WITH_EDITOR
	if (!Owner) return;

	FString Timestamp = FDateTime::Now().ToString(TEXT("%Y%m%d_%H%M%S"));
	FString DefaultAssetName = FString::Printf(TEXT("TOD_Preset_%s"), *Timestamp);
	FString DefaultPath = TEXT("/Game/TOD_Presets");

	FSaveAssetDialogConfig SaveAssetDialogConfig;
	SaveAssetDialogConfig.DialogTitleOverride = FText::FromString(TEXT("Save TOD Preset"));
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

			Owner->LoadPreset = NewAsset;

			FNotificationInfo Info(
				FText::Format(
					FText::FromString(TEXT("Saved: {0}")),
					FText::FromString(AssetName)));

			Info.ExpireDuration = 3.0f;
			FSlateNotificationManager::Get().AddNotification(Info);
		}
	}
#endif
}

void FTODEditor::SaveCurrentPreset(ATODManager* Owner)
{
#if WITH_EDITOR
	if (!Owner || !Owner->LoadPreset) return;

	Owner->LoadPreset->TOD_DataArray = Owner->TOD_DataArray;

	for (FTODMasterData& Data : Owner->LoadPreset->TOD_DataArray)
	{
		Data.PPV = nullptr;
	}

	Owner->LoadPreset->CurveInterpModes = FTODCurveEvaluator::CaptureInterpModes(Owner->CurveData);

	Owner->LoadPreset->MarkPackageDirty();

	FNotificationInfo Info(
		FText::Format(
			FText::FromString(TEXT("Overwrote: {0}")),
			FText::FromString(Owner->LoadPreset->GetName())));

	Info.ExpireDuration = 3.0f;
	FSlateNotificationManager::Get().AddNotification(Info);
#endif
}

void FTODEditor::OpenPresetDialog(ATODManager* Owner)
{
#if WITH_EDITOR
	if (!Owner) return;

	FOpenAssetDialogConfig OpenAssetDialogConfig;
	OpenAssetDialogConfig.DialogTitleOverride =
		FText::FromString(TEXT("Load TOD Preset"));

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
			Owner->LoadPreset = SelectedPreset;

			LoadSelectedPreset(Owner);

			Owner->BakeTODCurves();
			Owner->UpdateTOD(Owner->StartTime);
		}
	}
#endif
}

void FTODEditor::LoadSelectedPreset(ATODManager* Owner)
{
	if (!Owner || !Owner->LoadPreset) return;
	if (Owner->LoadPreset->TOD_DataArray.Num() == 0) return;

	struct FExistingPPVEntry
	{
		float Time = 0.0f;
		TObjectPtr<APostProcessVolume> PPV = nullptr;
	};

	auto NormalizeForMatch = [](float Time)
		{
			return FMath::IsNearlyEqual(Time, 24.0f, KINDA_SMALL_NUMBER) ? 0.0f : Time;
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

			if (FMath::IsNearlyEqual(ExistingPPVs[i].Time, NewTime, KINDA_SMALL_NUMBER))
			{
				NewData.PPV = ExistingPPVs[i].PPV;
				bConsumed[i] = true;
				break;
			}
		}
	}

	Owner->MarkPackageDirty();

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
		FNotificationInfo Info(FText::Format(
			FText::FromString(TEXT(
				"Preset loaded. Previously assigned PPV at time {0} could not be re-linked "
				"(no slot with the exact same time exists in the loaded preset). Please reassign if needed.")),
			FText::FromString(FString::Join(OrphanedTimes, TEXT(", ")))));
		Info.ExpireDuration = 6.0f;
		FSlateNotificationManager::Get().AddNotification(Info);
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