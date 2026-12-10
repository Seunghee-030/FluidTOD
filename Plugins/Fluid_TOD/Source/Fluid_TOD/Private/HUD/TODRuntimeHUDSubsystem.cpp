// Copyright 2026 Seunghee Lee. All Rights Reserved.

#include "TODRuntimeHUDSubsystem.h"

#include "Fluid_TOD.h"
#include "TODHUDSettings.h"
#include "STODRuntimePanel.h"

#include "Engine/World.h"
#include "Engine/GameViewportClient.h"
#include "GameFramework/PlayerController.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Application/IInputProcessor.h"
#include "Widgets/SViewport.h"
#include "Widgets/Layout/SBox.h"

// Catches the toggle key before the game sees it, so it works with any input setup
// (Enhanced Input, legacy input, UI-only input mode) and does not need a project binding.
class FTODHUDInputProcessor : public IInputProcessor
{
public:
	explicit FTODHUDInputProcessor(UTODRuntimeHUDSubsystem* InOwner)
		: Owner(InOwner)
	{
	}

	virtual void Tick(const float DeltaTime, FSlateApplication& SlateApp, TSharedRef<ICursor> Cursor) override
	{
	}

	virtual bool HandleKeyDownEvent(FSlateApplication& SlateApp, const FKeyEvent& InKeyEvent) override
	{
		UTODRuntimeHUDSubsystem* Subsystem = Owner.Get();
		if (!Subsystem || InKeyEvent.IsRepeat())
		{
			return false;
		}

		const UTODHUDSettings* Settings = GetDefault<UTODHUDSettings>();
		if (!Settings->bEnableToggleKey || !Settings->ToggleKey.IsValid() || InKeyEvent.GetKey() != Settings->ToggleKey)
		{
			return false;
		}

		if (InKeyEvent.IsControlDown() != Settings->bToggleKeyCtrl ||
			InKeyEvent.IsShiftDown() != Settings->bToggleKeyShift ||
			InKeyEvent.IsAltDown() != Settings->bToggleKeyAlt)
		{
			return false;
		}

		// In the editor the key must not fire while another panel (Blueprint editor, Details, ...) has focus.
		if (!Subsystem->IsGameViewportFocused())
		{
			return false;
		}

		Subsystem->ToggleHUD();
		return true;
	}

private:
	TWeakObjectPtr<UTODRuntimeHUDSubsystem> Owner;
};

bool UTODRuntimeHUDSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	// Game worlds only: never the editor world, editor previews or inactive worlds.
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

bool UTODRuntimeHUDSubsystem::AreDeveloperShortcutsAllowed()
{
#if UE_BUILD_SHIPPING
	return GetDefault<UTODHUDSettings>()->bAllowInShipping;
#else
	return true;
#endif
}

void UTODRuntimeHUDSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);

	if (InWorld.GetNetMode() == NM_DedicatedServer || !FSlateApplication::IsInitialized())
	{
		return;
	}

	if (!AreDeveloperShortcutsAllowed())
	{
		return;
	}

	InputProcessor = MakeShared<FTODHUDInputProcessor>(this);
	FSlateApplication::Get().RegisterInputPreProcessor(InputProcessor);

	if (GetDefault<UTODHUDSettings>()->bShowOnStart)
	{
		ShowHUD();
	}
}

void UTODRuntimeHUDSubsystem::Deinitialize()
{
	if (InputProcessor.IsValid() && FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().UnregisterInputPreProcessor(InputProcessor);
	}
	InputProcessor.Reset();

	// The player controller may already be gone; only take the widget off the viewport.
	RemoveHUDWidget();
	bHUDChangedCursor = false;

	Super::Deinitialize();
}

bool UTODRuntimeHUDSubsystem::IsHUDVisible() const
{
	return HUDRoot.IsValid();
}

bool UTODRuntimeHUDSubsystem::IsGameViewportFocused() const
{
	const UWorld* ThisWorld = GetWorld();
	UGameViewportClient* ViewportClient = ThisWorld ? ThisWorld->GetGameViewport() : nullptr;
	if (!ViewportClient)
	{
		return false;
	}

	TSharedPtr<SViewport> ViewportWidget = ViewportClient->GetGameViewportWidget();
	return ViewportWidget.IsValid() && ViewportWidget->HasAnyUserFocusOrFocusedDescendants();
}

void UTODRuntimeHUDSubsystem::ShowHUD()
{
	if (IsHUDVisible())
	{
		return;
	}

	UWorld* ThisWorld = GetWorld();
	if (!ThisWorld || ThisWorld->GetNetMode() == NM_DedicatedServer)
	{
		return;
	}

	UGameViewportClient* ViewportClient = ThisWorld->GetGameViewport();
	if (!ViewportClient)
	{
		UE_LOG(LogFluidTOD, Warning, TEXT("Fluid TOD HUD: this world has no game viewport."));
		return;
	}

	SAssignNew(Panel, STODRuntimePanel)
		.World(ThisWorld)
		.OnCloseRequested(FSimpleDelegate::CreateUObject(this, &UTODRuntimeHUDSubsystem::HideHUD));

	// Full-viewport container that is invisible to clicks itself, so the viewport keeps
	// receiving mouse input everywhere outside the panel.
	HUDRoot = SNew(SBox)
		.Visibility(EVisibility::SelfHitTestInvisible)
		.HAlign(HAlign_Right)
		.VAlign(VAlign_Top)
		.Padding(FMargin(16.0f))
		[
			Panel.ToSharedRef()
		];

	ViewportClient->AddViewportWidgetContent(HUDRoot.ToSharedRef(), 1000);
	HUDViewport = ViewportClient;

	SetCursorForHUD(true);
}

void UTODRuntimeHUDSubsystem::HideHUD()
{
	if (!IsHUDVisible())
	{
		return;
	}

	RemoveHUDWidget();
	SetCursorForHUD(false);
}

void UTODRuntimeHUDSubsystem::ToggleHUD()
{
	if (IsHUDVisible())
	{
		HideHUD();
	}
	else
	{
		ShowHUD();
	}
}

void UTODRuntimeHUDSubsystem::RemoveHUDWidget()
{
	if (HUDRoot.IsValid())
	{
		if (UGameViewportClient* ViewportClient = HUDViewport.Get())
		{
			ViewportClient->RemoveViewportWidgetContent(HUDRoot.ToSharedRef());
		}
	}

	HUDRoot.Reset();
	Panel.Reset();
	HUDViewport.Reset();
}

void UTODRuntimeHUDSubsystem::SetCursorForHUD(bool bHUDVisible)
{
	UWorld* ThisWorld = GetWorld();
	APlayerController* PC = ThisWorld ? ThisWorld->GetFirstPlayerController() : nullptr;

	if (bHUDVisible)
	{
		// A game that already shows the cursor (menus, top-down games) is left alone.
		if (!GetDefault<UTODHUDSettings>()->bShowMouseCursor || !PC || PC->ShouldShowMouseCursor())
		{
			return;
		}

		PC->SetShowMouseCursor(true);

		// Game and UI: the panel is clickable, and holding a mouse button in the viewport
		// still captures the mouse for camera look.
		FInputModeGameAndUI InputMode;
		InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		InputMode.SetHideCursorDuringCapture(false);
		PC->SetInputMode(InputMode);

		bHUDChangedCursor = true;
	}
	else if (bHUDChangedCursor)
	{
		if (PC)
		{
			PC->SetShowMouseCursor(false);
			PC->SetInputMode(FInputModeGameOnly());
		}
		bHUDChangedCursor = false;
	}
}
