# Changelog

All notable changes to the Fluid TOD System plugin are listed here.

## [1.0] - Unreleased

First public release on Fab (Unreal Engine 5.8, Win64).

### Added
- Time Slot based Time of Day: sun, moon, sky light, height fog and sky atmosphere blended between slots.
- Post Process Volume blending per Time Slot, with exposure, bloom, white temperature and saturation correction curves.
- Presets (`TODPresetData`): apply, save as new, save to linked preset.
- Fluid TOD Control Panel (Window > Fluid TOD).
- `FluidTOD.*` console commands (non-Shipping builds).
- In-game HUD (F7 or `FluidTOD.HUD`): scrub and play the time, jump to sunrise/sunset or any Time Slot,
  tune Time Slot values, sun path, speed and presets while the game runs, then keep the changes in the level
  (editor). Plain Slate, so it also works in packaged Development builds. Options in Project Settings > Plugins > Fluid TOD.
- Blueprint API, gameplay states and Sequencer pause/override options.
- Demo map `L_FluidTOD` and Quick Start guide (`Docs/QuickStart.md`).
- **Smooth Post Process Blend** (`bSmoothPostProcessBlend`, Fluid TOD|Post Process, advanced, on by default):
  eases the post process cross-fade between slots. Values at each slot's hour and the midpoint switch are unchanged;
  turn it off for the previous linear blend.
- Editor notifications that explain why a dragged curve key snapped back (0:00/24:00 keys without a 0:00 slot,
  keys masked by Directional Light Mode, sideways drags), that a preset was applied (Ctrl+Z to undo), and that the
  actor was moved back to the world origin.

### Changed
- Details panel reorganized under `Fluid TOD|...` categories with English tooltips, display names, units and slider ranges.
- Post process blending starts from a full copy of the nearer volume, so LUTs, method settings and other
  non-interpolated settings are kept (they switch at the midpoint). Post process materials cross-fade.
- Assigned Post Process Volumes are no longer written every frame; only their Blend Weight is set to 0 when the curves are rebuilt.
- Without a 0:00 slot, the curves now interpolate across midnight between the last and the first slot.
- Defaults: Speed Multiplier (Player Moving) 1.0 (was 2.0); default Gameplay States follow sunrise 5:00 / sunset 17:00;
  a new Time Slot starts as a copy of its neighbour.
- Console commands renamed to `FluidTOD.*` and compiled out of Shipping builds. The short `Tod`, `Tod.Jump`,
  `Tod.Pause`, `Tod.Reverse` and `Tod.Bake` aliases are kept throughout 1.x.
- Log messages use the `LogFluidTOD` category.
- **Format Time (HH:MM)** now returns `18:30` instead of `18 : 30` (also the Start Time, Sunrise and Sunset displays).
- Duplicate-time warnings from rebuilding the curves are shown as a notification only after your own Details edit;
  rebuilds caused by loading, undo, preset apply or the console only write to the Output Log (`LogFluidTOD`).
  Repeated editor notifications are throttled (at most one of each kind every 2 seconds).
- Moving the actor in the editor rebuilds the curves once when the move is finished, not on every drag step.
- Internal helper functions are no longer exposed to Blueprint; editor helper nodes moved to `Fluid TOD|Advanced`.

### Fixed
- Editing slot values, applying a preset, undo/redo and graph edits now always refresh the lighting at the same time of day.
- Curve-graph edits on data without a 0:00 slot are no longer rejected.
- Graph edits no longer overwrite masked values (for example the sun intensity of a Moon Only slot) with 0.
- Applying or saving a preset, and editing values in the curve graph, can be undone with Ctrl+Z.
- Deleting a Post Process Volume used by a slot can no longer leave a dangling pointer.
- A single Post Process Volume keeps all its settings (LUT, post process materials, ...).
- Time no longer stops in packaged builds when the Speed Over Day curve is empty.
- A pause set by the user is no longer cleared when a Target Cinematics sequence starts or stops.
- Sun and moon lights no longer re-create their render state every frame.
- Moonrise and moonset fades no longer step at low moon intensities (finer change threshold for the moon light).
- The Control Panel tab is focused instead of duplicated, and a missing panel asset is reported.

