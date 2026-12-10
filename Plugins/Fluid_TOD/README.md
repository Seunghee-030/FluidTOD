# Fluid TOD System

A Time of Day system for Unreal Engine 5.8 (Win64). Set up a few **Time Slots** (dawn, noon, dusk, night...)
and Fluid TOD blends the sun, moon, sky light, height fog, sky atmosphere and post process volumes smoothly
between them. Presets let you reuse a look across levels, and a Control Panel lets you preview any hour in the editor.

## 5-minute start

1. **Edit > Plugins**: enable **Fluid TOD System** and restart the editor.
2. Content Browser > **Settings** > turn on **Show Plugin Content**.
3. Drag `Fluid_TOD Content/TOD/BP/BP_Fluid_TOD_System` into your level, then delete the level's existing
   Directional Light, Sky Light, Sky Atmosphere, Exponential Height Fog and unbound Post Process Volume.
4. **Window > Fluid TOD > Control Panel** to preview the time and manage presets.
5. Press **Play**, then **F7** to open the in-game HUD: scrub the time and tune the Time Slots while you watch.

Demo map: `Fluid_TOD Content/TOD/L_FluidTOD`.

## Documentation

Full guide (Time Slots, presets, post process blending, Blueprint API, Sequencer, console commands,
in-game HUD, component tags, FAQ): [Docs/QuickStart.md](Docs/QuickStart.md)

## Limitations (1.0)

Win64 only · one Fluid TOD actor per level · time runs locally on each client (no multiplayer sync) ·
Sequencer control through event tracks only.

## License and support

Licensed under the Fab Standard License (EULA).

Copyright 2026 Seunghee Lee. Support: https://linktr.ee/SeungheeLee
