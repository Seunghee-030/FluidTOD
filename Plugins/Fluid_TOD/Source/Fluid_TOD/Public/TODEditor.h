// Copyright 2026 Seunghee Lee. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

class ATODManager;

// Editor-side preset helpers for ATODManager. Every function is a no-op in packaged builds,
// except LoadSelectedPreset which also works at runtime. Internal to this module (not exported).
class FTODEditor
{
public:
    static void SaveNewPreset(ATODManager* Owner);
    static void SaveCurrentPreset(ATODManager* Owner);
    static void OpenPresetDialog(ATODManager* Owner);
    static void LoadSelectedPreset(ATODManager* Owner);

    static void ForceViewportRedraw(ATODManager* Owner);
};
