# Fluid TOD System for Unreal Engine 5.8

Creator: Seunghee Lee

Fluid TOD is a Time of Day plugin for Unreal Engine 5.8 (Win64) that blends sun, moon, sky light,
height fog, sky atmosphere and post process volumes between artist-defined Time Slots, built on
physically based lighting.

Fluid TOD는 UE 5.8(Win64)용 Time of Day 플러그인입니다. 아티스트가 정한 Time Slot 사이에서
태양, 달, 스카이 라이트, 하이트 포그, 스카이 애트머스피어, 포스트 프로세스를 부드럽게 블렌딩합니다.

## Repository layout

| Path | Contents |
|---|---|
| `Plugins/Fluid_TOD/` | The plugin (this is what ships on Fab). Start with its [README](Plugins/Fluid_TOD/README.md). |
| `Plugins/Fluid_TOD/Docs/QuickStart.md` | Full user guide: [Quick Start](Plugins/Fluid_TOD/Docs/QuickStart.md) |
| `PluginEX.uproject`, `Content/`, `Config/`, `Source/` | Host project used to develop and test the plugin (not shipped). |

## Getting started

Open `PluginEX.uproject` with Unreal Engine 5.8, then open the demo map
`Fluid_TOD Content/TOD/L_FluidTOD` (enable **Show Plugin Content** in the Content Browser settings).
See the [plugin README](Plugins/Fluid_TOD/README.md) for the 5-minute setup.

## License

The plugin is distributed on Fab under the Fab Standard License (EULA). See `LICENSE.md` for this repository.
