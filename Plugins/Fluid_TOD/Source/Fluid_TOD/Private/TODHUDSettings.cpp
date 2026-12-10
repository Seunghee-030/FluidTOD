// Copyright 2026 Seunghee Lee. All Rights Reserved.

#include "TODHUDSettings.h"

UTODHUDSettings::UTODHUDSettings()
{
	CategoryName = TEXT("Plugins");
	SectionName = TEXT("Fluid TOD");

	// F7 has no default binding in the game viewport (F1-F5 view modes, F8 eject, F9 screenshot, F11 fullscreen).
	ToggleKey = EKeys::F7;
}

FText UTODHUDSettings::GetToggleShortcutText() const
{
	if (!bEnableToggleKey || !ToggleKey.IsValid())
	{
		return FText::FromString(TEXT("FluidTOD.HUD"));
	}

	FString Shortcut;
	if (bToggleKeyCtrl)  { Shortcut += TEXT("Ctrl+"); }
	if (bToggleKeyShift) { Shortcut += TEXT("Shift+"); }
	if (bToggleKeyAlt)   { Shortcut += TEXT("Alt+"); }
	Shortcut += ToggleKey.GetDisplayName().ToString();
	return FText::FromString(Shortcut);
}
