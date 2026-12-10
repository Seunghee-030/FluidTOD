// Copyright 2026 Seunghee Lee. All Rights Reserved.

#include "TODCurveContainer.h"

#if WITH_EDITOR
#include "TODManager.h"
#include "TODCurveEvaluator.h"

void UTODCurveContainer::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	// Ignore interactive (mid-drag) events; only react to the final commit when the mouse is released.
	if (PropertyChangedEvent.ChangeType & EPropertyChangeType::Interactive)
	{
		return;
	}

	ATODManager* Owner = GetTypedOuter<ATODManager>();
	if (!Owner) return;

	FTODCurveEvaluator::SyncGraphEditToDataArray(Owner, this);
}
#endif