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
- Blueprint API, gameplay states and Sequencer pause/override options.
- Demo map `L_FluidTOD` and Quick Start guide (`Docs/QuickStart.md`).

### Changed
- TODO (head dev): fill in pre-release changes, for example:
- ...

### Fixed
- TODO (head dev): fill in fixes, for example:
- ...

### Deprecated
- `Tod`, `Tod.Jump`, `Tod.Pause`, `Tod.Reverse`, `Tod.Bake` console commands. Use `FluidTOD.*` instead.
