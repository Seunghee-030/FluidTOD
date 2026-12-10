# Fluid TOD System – Quick Start

Version 1.0 · Unreal Engine 5.8 · Win64

Fluid TOD is a Time of Day system for Unreal Engine. You define a handful of **Time Slots**
(for example *Dawn 6:00*, *Noon 12:00*, *Dusk 18:00*, *Night 0:00*), and Fluid TOD blends the
sun, moon, sky light, height fog, sky atmosphere and post process smoothly between them as time passes.

In this guide, property names appear as they are shown in the Details panel. The C++ property name
follows in brackets where it helps, for example **Start Time** [`StartTime`]. All Fluid TOD settings
are under the **Fluid TOD** category of the actor's Details panel.

---

## Contents

1. [Requirements](#1-requirements)
2. [Get started in 5 minutes](#2-get-started-in-5-minutes)
3. [The demo map](#3-the-demo-map)
4. [Time Slots](#4-time-slots)
5. [Presets](#5-presets)
6. [Post process blending](#6-post-process-blending)
7. [Blueprint API](#7-blueprint-api)
8. [Sequencer](#8-sequencer)
9. [Console commands](#9-console-commands)
10. [Customizing the Blueprint (component tags)](#10-customizing-the-blueprint-component-tags)
11. [Glossary](#11-glossary)
12. [FAQ and known limitations](#12-faq-and-known-limitations)

---

## 1. Requirements

| Item | Requirement |
|---|---|
| Engine | Unreal Engine 5.8 |
| Platform | Win64 (Editor and packaged builds) |
| Actors per level | One Fluid TOD actor per level |
| Networking | Time of day runs locally on each client. Multiplayer time sync is not included in 1.0. |
| Sequencer | Time changes through **event tracks** only. Keying the time of day directly on a Sequencer track is not supported in 1.0. |

---

## 2. Get started in 5 minutes

1. **Enable the plugin.** Go to **Edit > Plugins**, search for *Fluid TOD*, tick it, and restart the editor.
2. **Show plugin content.** In the Content Browser, open **Settings** and turn on **Show Plugin Content**.
   The plugin's assets appear under **Fluid_TOD Content**.
   *(screenshot: Content Browser Settings menu with "Show Plugin Content" checked)*
3. **Place the system.** Drag `Fluid_TOD Content/TOD/BP/BP_Fluid_TOD_System` into your level.
   Then **delete** the level's existing *Directional Light*, *Sky Light*, *Sky Atmosphere*,
   *Exponential Height Fog* and any *unbound* Post Process Volume. Fluid TOD brings its own versions of these,
   and duplicates make the scene look wrong (for example, two suns).
   *(screenshot: Outliner before/after, with the default lighting actors deleted and BP_Fluid_TOD_System added)*
4. **Open the Control Panel.** Go to **Window > Fluid TOD > Control Panel**. Use it to preview the
   time of day and to apply or save presets.
   *(screenshot: Window menu > Fluid TOD submenu, and the Control Panel docked next to the viewport)*
5. **Try it in play mode.** Press **Play**, press the `~` key to open the console, and type:

   ```
   FluidTOD.SetTime 18
   ```

   The world jumps to 18:00 (6 PM). Try `FluidTOD.SetTime 6` for sunrise or `FluidTOD.SetTime 0` for midnight.

That's it. Time now runs on its own. By default a full day lasts **20 minutes** of real time; change this with
**Day Length (Minutes)** [`DayCycleDuration`] under **Fluid TOD|Time**.

---

## 3. The demo map

Open `Fluid_TOD Content/TOD/L_FluidTOD` to see a ready-made setup: a placed `BP_Fluid_TOD_System`,
several Time Slots, and a Post Process Volume per slot.

Things to try in the demo map:

- Select the **BP_Fluid_TOD_System** actor and drag **Start Time** in the Details panel. The viewport previews that hour.
- Open the Control Panel (**Window > Fluid TOD > Control Panel**) and scrub the time slider.
- Press **Play** and use the console commands in [section 9](#9-console-commands).

*(screenshot: demo map at golden hour with the Details panel showing the Time Slots array)*

---

## 4. Time Slots

A **Time Slot** is a snapshot of the whole sky setup at one hour of the day. Fluid TOD bakes the slots into
curves and blends between the two slots on either side of the current time.

Time Slots are in **Fluid TOD|Time Slots** > **Time Slots** [`TOD_DataArray`]. Each slot has:

| Field | What it does |
|---|---|
| **Slot Name** [`Name`] | A label for you, for example "Golden Hour". Shown with the hour as the array element title. |
| **Time (h)** [`Time`] | Hour of the day, from 0 to 24 (decimal: 6.5 = 6:30). 0 and 24 are the same time. Two slots can't share the same time: if you type a time that is already used, your input is reverted and you are notified. A newly added slot starts as a copy of its neighbour and is placed 0.1 h after it. |
| **Directional Light Mode** [`ActiveLightMode`] | **Sun Only**, **Moon Only** or **Sun + Moon (Blend)**. In *Sun Only* the moon intensity, moon disc scale/emissive and glow are 0 for this slot; in *Moon Only* the sun intensity is 0. Colors and angles of the inactive light still blend toward neighbouring slots. |
| **Sun** / **Moon** | Intensity, source angle, soft angle, indirect intensity, light color. The moon also has its disc scale, emissive intensity and glow. |
| **Sky Light** | Intensity, color, indirect and volumetric scattering intensity, sky dome texture and star brightness. |
| **Height Fog** | Density, height falloff, inscattering color, directional inscattering color. |
| **Sky Atmosphere** | Mie and Rayleigh scattering, absorption (ozone) color, aerial perspective, sky luminance factor. |
| **Post Process Volume** [`PPV`] | Optional. A Post Process Volume in the level whose settings are used for this hour. See [section 6](#6-post-process-blending). |

**Tips**

- **Add a slot at 0:00 (midnight).** It gives you direct control over the night look and makes the blend
  across midnight predictable. Without one, the 0:00 value is calculated from the last and the first slot.
- The order of slots in the array doesn't matter: they are sorted by time when the curves are built.
- To change the look at a given hour, edit the slot's values. The viewport updates immediately.
- The baked curves (**Baked Curves (auto-generated)** [`CurveData`] under **Fluid TOD|Time Slots**) are generated from the slots.
  You can drag existing keys in the curve editor and the change is written back to the matching slot,
  but you can't add new keys there. To add a key, add a Time Slot.
  Some keys snap back when you drag them, by design: keys at 0:00 and 24:00 when there is no 0:00 slot
  (they are calculated from the neighbouring slots; add a 0:00 slot to control them), keys whose time you
  drag sideways (the hour comes from the slot's *Time (h)*), and keys forced to 0 by **Directional Light Mode**
  (for example the sun intensity of a *Moon Only* slot; the slot keeps its own value).
  When a key snaps back, a short notification in the editor tells you which of these cases applies.
- **Intensity is in lux** for both the sun and the moon, so the slider covers sun values (up to 150000).
  For the moon, type the value directly (typical moonlight: 0.1–10 lux).

**Gameplay states.** **Fluid TOD|Gameplay States** [`TOD_State`] maps hours to named states
(Day, Night, Dawn, Sunrise, Dusk, Sunset). Use them from Blueprint with **Get Current TOD State** and
**Is Time In State** (see [section 7](#7-blueprint-api)). Each state can be used once.

**Sun and moon path.** **Fluid TOD|Sun & Moon Path** controls where the sun travels:
*Latitude* and *Season* change sunrise/sunset hours and sun height, *Longitude* shifts solar noon,
and *Sunrise Direction* [`SunAzimuthOffset`] rotates the compass direction the sun and moon rise from
(artistic only; it does not change sunrise/sunset hours). The calculated sunrise and sunset hours are shown read-only.

*(screenshot: one Time Slot expanded in the Details panel)*

---

## 5. Presets

A **preset** is a Data Asset (`TODPresetData`) that stores a full set of Time Slots. Use presets to reuse a look
across levels or to keep alternatives (for example "Clear Day" and "Moonlit Night").

Presets are under **Fluid TOD|Presets** in the Details panel and in the Control Panel.

| Action | How | What happens |
|---|---|---|
| **Apply** | Pick a preset in **Active Preset** [`LoadPreset`] | **Replaces all Time Slots** with the preset's slots. Post Process Volume links are kept only for slots at the same hour. |
| **Save As New Preset...** | Button in Details or Control Panel | Opens a Save dialog (default folder `/Game/TOD_Presets`) and saves the current slots as a new preset asset. |
| **Save to Linked Preset** | Button in Details or Control Panel | Overwrites the preset in **Active Preset** with the current slots. The asset is marked as modified; press **Ctrl+S** (or File > Save All) to write it to disk. If no preset is linked, use *Save As New Preset...* first. |
| **Undo** | **Ctrl+Z** | Applying a preset can be undone with Ctrl+Z, from both the Details panel and the Control Panel. The viewport updates to the restored slots. |

Notes:

- Presets do not store Post Process Volume references, because volumes are level actors. After applying a preset
  in a new level, assign your volumes to the slots again.
- Presets store Time Slots only. Day length, speed, sun path, post process correction curves and gameplay
  states stay on the level's actor.

*(screenshot: Fluid TOD|Presets category with Active Preset and the two save buttons)*

---

## 6. Post process blending

Each Time Slot can point to a **Post Process Volume** in the level. Fluid TOD reads those volumes as data
sources and writes the blended result into its own internal post process component.

**What Fluid TOD does to the volumes you assign:** when the curves are rebuilt it sets their **Blend Weight to 0**
(only if it is not 0 already; recorded for Ctrl+Z in the editor). Nothing else on the volume is changed. Blend Weight 0
means the volume itself no longer affects the image; only the blended result from Fluid TOD does. If you remove a
volume from all slots during the same editor session, its Blend Weight is set back to 1. If the level was closed in
between, set it back to 1 yourself.

**How the blend works between two slots:** Fluid TOD starts from a full copy of the settings of the **nearer**
volume (the previous slot's volume for the first half of the transition, the next slot's volume for the second
half), then smoothly interpolates the numeric settings listed below.

By default the blend eases in and out (slow near each slot's hour, faster in between) so post process changes
follow the lighting curves. The values at each slot's hour are unchanged. To get a linear blend instead, turn off
**Smooth Post Process Blend** [`bSmoothPostProcessBlend`] under **Fluid TOD|Post Process** (advanced options).

| Blended smoothly | Switches at the midpoint between slots | Not supported |
|---|---|---|
| Exposure: min/max brightness, exposure bias (compensation), speed up/down | Color grading LUT | Settings of volumes not assigned to any slot |
| Bloom: intensity, threshold, size scale, convolution intensity, Bloom 1–6 sizes and tints | All method and mode enums (exposure method, bloom method, tonemapper options, etc.) | |
| White balance: temperature, tint | Textures (bloom dirt mask, lens flare bokeh shape, film grain texture, etc.) | |
| Color grading: saturation, contrast, gamma, gain, offset (global, shadows, midtones, highlights), shadows/highlights ranges, blue correction, expand gamut, tone curve amount, scene color tint | Booleans and any setting not listed in the left column | |
| Film: slope, toe, shoulder, black clip, white clip | | |
| Local exposure: highlight/shadow contrast, detail strength, middle grey bias | | |
| Lens: vignette, film grain (all intensity bands), chromatic aberration, lens flare intensity/tint/threshold/bokeh size | | |
| Lighting: ambient occlusion (intensity, radius, bias, power, fade), indirect lighting intensity and color, motion blur amount/max, screen space reflection intensity | | |
| Post Process Materials (Blendables): cross-faded by weight (the previous volume's materials fade out while the next volume's fade in) | | |
| Lumen: scene lighting quality, scene detail | | |
| Depth of field: focal distance, f-stop, min f-stop, sensor width, depth blur amount/radius | | |

A setting is blended only if it is enabled (its override checkbox is ticked) in at least one of the two volumes.
If only one volume enables it, the other volume uses the same value, so it holds steady.

If only one slot has a volume, its settings are used as-is all day (the correction curves below still apply).

**Tip: avoid pops.** Keep the settings in the middle column the same in every volume you assign
(same exposure method, same LUT or none, same Lumen/reflection method). Use the left-column settings to change
the look over the day. A different LUT or exposure method between two slots switches in one frame at the midpoint.

**Post process correction curves.** Under **Fluid TOD|Post Process**, four curves adjust the blended result over
the day: *Exposure Offset (EV)* (added to exposure bias), *Bloom Multiplier*, *White Temp Offset* (Kelvin, added)
and *Saturation Multiplier*.

*(screenshot: a Time Slot with a Post Process Volume assigned, and that volume's Details showing Blend Weight 0)*

---

## 7. Blueprint API

Get the Fluid TOD actor with **Get Actor Of Class** (class `BP_Fluid_TOD_System`), then call the nodes below.
All public nodes are in the **Fluid TOD** category of the Blueprint action menu. The C++ function name is in
brackets; you can search for either name.

| Node | Purpose |
|---|---|
| **Set Time of Day (Hours)** [`SetCurrentTime`] | Jump to an hour (0–24). Values outside the range wrap around (25 becomes 1). |
| **Get Time of Day (Hours)** [`GetCurrentTime`] | Current hour as a float (0–24). |
| **Get Current TOD State** [`GetCurrentTODState`] | Gameplay state (Day, Night, Dawn, ...) at a given hour. Pass *Get Time of Day* as the input for "now". |
| **Is Time In State** [`IsTimeInState`] | True if the given hour falls in the given state. |
| **Toggle Time Pause** [`ToggleTimePause`] | Pauses or resumes the passing of time. |
| **Set Time Paused** [`SetTimePaused`] | Pauses (true) or resumes (false) time. A pause from *Target Cinematics* is separate and is not affected. |
| **Format Time (HH:MM)** [`GetFormattedTimeAsString`] | Converts an hour such as 18.5 to the text `18:30`. |

Also available:

- **On TOD Data Changed** [`OnTODDataChanged`]: event dispatcher fired when the slot data changes.
- **On Update Custom Materials** [`OnUpdateCustomMaterials`]: implementable event called with the current time,
  for driving your own material parameters.
- **Get Sun Intensity** / **Get Moon Intensity** at a given hour (in **Fluid TOD|Advanced**), and
  **Set Material Scalar/Vector By Name** (in **Fluid TOD|Material**) for the sky dome or moon material.

Nodes in **Fluid TOD|Advanced** (for example *Find Components*, *Update TOD*, *Get Final Speed*) are used by the
shipped Blueprints. You normally don't need to call them.

```
Event BeginPlay
  -> Get Actor Of Class (BP_Fluid_TOD_System)
  -> Set Time of Day (New Time = 21.0)
```

*(screenshot: small Blueprint graph using Get Actor Of Class, Set Time of Day and Get Current TOD State)*

---

## 8. Sequencer

In 1.0, Sequencer controls Fluid TOD in two ways:

1. **Pause or freeze the sky while a sequence plays.** In **Fluid TOD|Sequencer** > **Target Cinematics**, add an
   entry and pick the *Level Sequence Actor*:
   - **Pause Time** [`bPauseTime`]: the clock stops while the sequence plays and resumes after. A pause you set
     yourself (console or *Set Time Paused*) is kept when the sequence ends.
   - **Override Visuals** [`bOverrideVisuals`]: Fluid TOD stops updating the lights and sky while the sequence
     plays, so you can animate the lights yourself in the sequence.
2. **Jump to a time with an event track.** Add an *Event Track* to your sequence, add a key, and in the event
   Blueprint call **Set Time of Day** on the Fluid TOD actor (see [section 7](#7-blueprint-api)).

Keying the time of day as a continuous Sequencer track is **not supported in 1.0**. To show time passing in a
cinematic, use several event keys, or let the clock run with *Pause Time* off.

*(screenshot: Level Sequence with an Event Track key, and the event graph calling Set Time of Day)*

---

## 9. Console commands

Type these in the console (`~` key) while playing in the editor or in a Development build.
They are not available in Shipping builds. They act on the Fluid TOD actor in the current level.

| Command | Example | What it does |
|---|---|---|
| `FluidTOD.SetTime <hour>` | `FluidTOD.SetTime 18` | Jumps to the given hour (0–24). |
| `FluidTOD.Jump <hours>` | `FluidTOD.Jump -3` | Moves the time forward (or backward with a negative value). Wraps around midnight. |
| `FluidTOD.Pause [0\|1]` | `FluidTOD.Pause 1` | `1` pauses, `0` resumes, no argument toggles. |
| `FluidTOD.Reverse` | `FluidTOD.Reverse` | Toggles whether time runs forward or backward. |
| `FluidTOD.Bake` | `FluidTOD.Bake` | Rebuilds the curves from the Time Slots and refreshes the sky. Rarely needed. |
| `FluidTOD.HUD [0\|1]` | `FluidTOD.HUD` | Shows or hides the in-game HUD (see below). `1` shows, `0` hides, no argument toggles. |

The short aliases `Tod`, `Tod.Jump`, `Tod.Pause`, `Tod.Reverse` and `Tod.Bake` do the same as the commands above
(for example `Tod 18`) and are kept throughout the 1.x versions.

### In-game HUD

Press **F7** while playing (PIE or a Development build) to open the Fluid TOD HUD in the top-right corner
of the game viewport. Press F7 again, or **X** on the panel, to close it. The mouse cursor appears while the
HUD is open; hold a mouse button in the viewport to look around as usual.

| Part | What you can do |
|---|---|
| Clock and time bar | See the time, gameplay state, sunrise and sunset. Drag the bar to scrub (time is held while you drag). **Play/Pause**, **Reverse**, ±10 min, ±1 h, and jumps to **Sunrise**, **Noon**, **Sunset**, **Midnight**. |
| Time Slots | Click a slot to pause on its hour, then tune its sun, moon, sky light, sky dome, fog and atmosphere values and light colors live. |
| Sun & Moon Path | Season, Latitude, Longitude and Sunrise Direction. |
| Speed | Day Length and the Idle/Moving speed multipliers. |
| Presets | Apply any preset asset to the running actor. |
| Live Values | The values applied right now (sun/moon lux, sky light, fog, exposure compensation, white temperature, moon alignment). |
| Keep Changes (editor) | Changes made while playing are lost when play stops. **Keep Changes in Level** copies Time Slot values, sun path, speed and the applied preset to the actor in the level (Ctrl+Z works, the level's Post Process Volume links are kept). **Use Current Time as Start Time** sets the level's Start Time to the clock. Save the level afterwards. |

**Compact** shrinks the panel to the clock and time bar, so it stays out of the way while you look at the scene.

Settings are in **Project Settings > Plugins > Fluid TOD**: the toggle key and modifiers, open on start,
show the mouse cursor, and whether the toggle key works in Shipping builds (off by default). From Blueprint,
use **Get World Subsystem (TOD Runtime HUD Subsystem)** with **Show / Hide / Toggle Fluid TOD HUD**.
In packaged builds the Presets list only shows presets that were cooked.

---

## 10. Customizing the Blueprint (component tags)

Fluid TOD finds the parts of its Blueprint by **component tag** (and, for a few, by component class).
If you duplicate `BP_Fluid_TOD_System` or build your own Blueprint on the Fluid TOD Manager class, keep these
tags on the matching components. Add tags in the component's Details panel under **Tags > Component Tags**.

| Tag | Component type | Role | If missing |
|---|---|---|---|
| `Sun` | Directional Light | The sun light. | The sun doesn't move or change. |
| `Moon` | Directional Light | The moon light. | The moon light doesn't move or change. |
| `PivotOrbitTilt` | Scene Component | Tilts the sun/moon orbit (latitude, season, sunrise direction). | The orbit isn't tilted. |
| `PivotSunMoon` | Scene Component | Rotates through the day; the sun and moon lights are attached below it. | The sun and moon don't travel across the sky. |
| `MeshPivot` | Scene Component | Parent of the moon mesh and glow, kept aligned with the moon light. | The moon disc doesn't follow the moon light. |
| `SkyDome` | Static Mesh | Sky dome mesh (stars, sky texture). Material slot 0 gets a dynamic material instance. | Star and sky texture brightness don't change. |
| `MoonMesh` | Static Mesh | Visible moon disc. | No visible moon disc updates. |
| `MoonGlow` | Static Mesh | Glow around the moon. | No moon glow updates. |
| *(no tag)* | Sky Light | Found by class. Keep only one. | Sky light doesn't change. |
| *(no tag)* | Exponential Height Fog | Found by class. Keep only one. | Fog doesn't change. |
| *(no tag)* | Sky Atmosphere | Found by class. Keep only one. | Atmosphere doesn't change. |

Type the tags exactly as shown (spelling matters; spaces are not allowed). If a tag is missing, a warning naming the missing
tags is written to the **Output Log** (category `LogFluidTOD`), and in the editor a notification is shown.

*(screenshot: BP_Fluid_TOD_System component hierarchy with the Component Tags field visible)*

---

## 11. Glossary

| Term | Meaning |
|---|---|
| **Time Slot** | One entry in *Time Slots*: the full sky setup (sun, moon, sky light, fog, atmosphere, post process) at one hour. |
| **State** | A named period of the day (Day, Night, Dawn, Sunrise, Dusk, Sunset) set in *Gameplay States*, for gameplay logic. States don't change the look. |
| **Bake** | Converting Time Slots into curves that are evaluated every frame. Happens automatically when slots change. |
| **Preset** | A `TODPresetData` asset that stores a set of Time Slots for reuse. |
| **Sky Anchor** | Fluid TOD keeps the sun/moon rig centered on the active camera so the moon disc lines up with the moon light at any distance. Controlled by *Keep Sky Centered on Camera* [`bSkyFollowsActiveView`]. |
| **PPV Compensation** | The four post process correction curves (exposure, bloom, white temperature, saturation) applied on top of the blended post process. |
| **Start Time** | The hour the game starts at. In the editor it also previews that hour. |

---

## 12. FAQ and known limitations

**Nothing changes when I change the time.**
Check that the Blueprint components have the tags in [section 10](#10-customizing-the-blueprint-component-tags),
that there is only one Fluid TOD actor in the level, and that the level's own Directional Light / Sky Light /
Sky Atmosphere / Height Fog were deleted. Check the Output Log for `LogFluidTOD` warnings.

**The day passes too fast (or too slow).**
Set **Day Length (Minutes)** [`DayCycleDuration`]. The two speed multipliers [`IdleDaySpeed`, `ActiveDaySpeed`]
scale this while the player is standing still or moving; both default to 1.0. *Speed Over Day* [`CycleSpeedCurve`]
can make some hours pass faster than others.

**The actor jumps back to the world origin when I move it.**
This is intended. Fluid TOD always sits at the world origin. The sky follows the camera automatically,
so you don't need to move it. The editor shows a notification the first time this happens.

**The level is marked as modified (unsaved) after I only previewed a time.**
Dragging **Start Time** in the editor previews that hour, and the value is saved with the level as the game's start
hour. Set it back to the hour you want the game to start at before saving.

**A post process effect pops during a transition.**
LUTs, textures and method settings can't be blended, so they switch at the midpoint
between slots. See the table in [section 6](#6-post-process-blending).

**My Post Process Volume stopped working on its own.**
Volumes assigned to Time Slots get Blend Weight 0 because Fluid TOD uses them as data sources.
See [section 6](#6-post-process-blending).

**Does it work in multiplayer?**
Time of day runs locally on each client. Every client simulates its own clock from the same settings, so clients can
drift apart over time. Multiplayer time sync is not included in 1.0.

**Known limitations in 1.0**

- One Fluid TOD actor per level.
- Win64 only.
- No multiplayer time synchronization (client-local time).
- Sequencer: event tracks only; time of day can't be keyed as a continuous track.
- Presets store Time Slots only (not Post Process Volume links, sun path, speed or correction curves).
- The curve editor can move existing keys but can't add keys; add a Time Slot instead.
- Non-numeric post process settings switch at the midpoint instead of blending. In particular, a different
  color grading LUT or exposure method (for example Manual vs. Auto Exposure Histogram) between two slots changes
  in one frame at the midpoint. Use the same LUT and exposure method in every assigned volume.
- The sun and moon share one Intensity slider range (up to 150000 lux, sized for the sun). Moon values
  (0.1–10 lux) are easiest to type directly.
- Time of day can't be keyed on a Sequencer track; drive it with event tracks or Blueprint (see [section 8](#8-sequencer)).
- Selecting a preset in **Active Preset** applies it immediately (there is no separate Apply button). Press Ctrl+Z to undo.

**Support**
Contact: https://linktr.ee/SeungheeLee
