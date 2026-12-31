# The display

What you see on the screen: tile pages, the alarm model behind the colours, the focus view, day/night
theming, and the status bar.

> Every screenshot in this repository is the **GMC Sierra Duramax** profile — 7 pages, 27 tiles.
> Other vehicles ship fewer and different pages; see [Vehicles](VEHICLES.md).

## Tile inventory

Each vehicle profile defines its own set of pages, with up to four tiles per page; some pages
have an empty cell. GM first, since it's the profile in every screenshot, then BMW, Audi, and
Generic.

### GM Sierra LZ0 — 7 pages, 27 tiles

`PAGES` / `PAGE_NAMES` in `src/vehicles/gm_sierra_lz0.cpp`

| Page | Tile | What it means |
| :--- | :--- | :--- |
| 1 TOWING | Trans | Transmission temperature |
| 1 TOWING | Coolant | Coolant temperature |
| 1 TOWING | OilP | Oil pressure |
| 1 TOWING | Egt | Exhaust gas temperature |
| 2 POWER | Boost | Turbo boost |
| 2 POWER | Hp | Horsepower |
| 2 POWER | Rpm | Engine speed |
| 2 POWER | Load | Engine load |
| 3 REGENERATION | DpfDp | DPF differential pressure |
| 3 REGENERATION | FuelRate | Fuel rate |
| 3 REGENERATION | Nox | NOx |
| 3 REGENERATION | Rail | Fuel rail pressure |
| 4 RANGE | FuelLevel | Fuel level |
| 4 RANGE | DslFill | Diesel fill level |
| 4 RANGE | Def | DEF level |
| 4 RANGE | DefFill | DEF fill level |
| 5 TRIP | MpgInst | Instantaneous MPG |
| 5 TRIP | MpgAvg | Average MPG |
| 5 TRIP | Gal100mi | Gallons per 100 miles |
| 5 TRIP | L100km | Litres per 100 km |
| 6 DIAGNOSTICS | Maf | Mass air flow |
| 6 DIAGNOSTICS | Egr | EGR |
| 6 DIAGNOSTICS | Cac | Charge air cooler temp |
| 6 DIAGNOSTICS | Intake | Intake air temperature |
| 7 MISCELLANEOUS | Speed | Vehicle speed |
| 7 MISCELLANEOUS | Volts | Battery voltage |
| 7 MISCELLANEOUS | Oil | Oil temperature |
| 7 MISCELLANEOUS | *(empty)* | Page 7's fourth cell is unused — this is the empty cell, not a bug |

### BMW F10 535i — 3 pages, 11 tiles

`PAGES` / `PAGE_NAMES` in `src/vehicles/bmw_f10_535i.cpp`

| Page | Tile | What it means |
| :--- | :--- | :--- |
| 1 ENGINE | Coolant | Coolant temperature |
| 1 ENGINE | OilP | Oil pressure |
| 1 ENGINE | Boost | Turbo boost |
| 1 ENGINE | Load | Engine load |
| 2 DRIVE | Rpm | Engine speed |
| 2 DRIVE | Speed | Vehicle speed |
| 2 DRIVE | Intake | Intake air temperature |
| 2 DRIVE | Ambient | Ambient air temperature |
| 3 MISCELLANEOUS | Baro | Barometric pressure |
| 3 MISCELLANEOUS | FuelLevel | Fuel level |
| 3 MISCELLANEOUS | Volts | Battery voltage |
| 3 MISCELLANEOUS | *(empty)* | Page 3's fourth cell is unused — BMW also has an empty cell, 11 tiles not 12 |

### Audi Q5 — 3 pages, 12 tiles

`AUDI_PAGES` / `AUDI_PAGE_NAMES` in `src/vehicles/audi_q5.cpp`

| Page | Tile | What it means |
| :--- | :--- | :--- |
| 1 TEMPERATURES | Trans | Transmission temperature |
| 1 TEMPERATURES | Oil | Oil temperature |
| 1 TEMPERATURES | Coolant | Coolant temperature |
| 1 TEMPERATURES | Boost | Turbo boost |
| 2 DRIVE | Rpm | Engine speed |
| 2 DRIVE | Speed | Vehicle speed |
| 2 DRIVE | Load | Engine load |
| 2 DRIVE | Volts | Battery voltage |
| 3 AIR | Intake | Intake air temperature |
| 3 AIR | Pedal | Accelerator pedal position |
| 3 AIR | Maf | Mass air flow |
| 3 AIR | FuelLevel | Fuel level |

### Generic OBD — 2 pages, 8 tiles

`GEN_PAGES` / `GEN_PAGE_NAMES` in `src/vehicles/generic_obd.cpp`

| Page | Tile | What it means |
| :--- | :--- | :--- |
| 1 ENGINE | Rpm | Engine speed |
| 1 ENGINE | Speed | Vehicle speed |
| 1 ENGINE | Coolant | Coolant temperature |
| 1 ENGINE | Load | Engine load |
| 2 AIR | Intake | Intake air temperature |
| 2 AIR | Pedal | Accelerator pedal position |
| 2 AIR | Maf | Mass air flow |
| 2 AIR | Volts | Battery voltage |

Generic OBD also polls `FuelLevel` (PID `012F`) live, but both of its pages are already full, so
it's scheduled as a helper value rather than shown as its own tile
(`GEN_HELPERS` in `generic_obd.cpp`).

## The alarm model

Warn and critical bands are **per-stat and per-vehicle** — they come from each profile's
`Thresholds` struct (warn/crit high and low), not from a single global table
(`zoneFor()` in `src/gauge_model.h`).

An alarm only fires after the stat has been continuously non-Green for **4000 ms**; it resets
back to armed the moment the stat returns to Green. This hold-off is tracked per stat index, so
one tile's alarm state doesn't affect another's (`AlarmHoldoff::confirmed` in `src/alarm_holdoff.cpp`).

**Oil pressure gets special arming logic.** The low-pressure alarm only arms once RPM has been
**≥ 400** for a sustained **20 000 ms** of confirmed engine-running, and it disarms instantly if
RPM drops, goes invalid, or the OBD link drops (`LOWARM_MS` / `LOWARM_RPM` in `src/gauge_model.h`, applied by `lowArmTick`
in `gauge_model.cpp`). RPM has to be fresh within the last **4000 ms** to count toward that —
a held/stale value doesn't arm it (`LOWARM_RPM_FRESH_MS` in `src/gauge_model.h`).

This exists because gating the same logic on fuel flow instead of RPM failed on the actual truck:
FUEL is a slow-tier PID (~35 s cadence), so its last-good value stayed stale through exactly the
transitions that mattered. A 2026-07-17 log replay of that gating produced **11 false fires** at
auto-stop shutdowns and key-on windows. RPM is fast-tier (~2 s), so arming on sustained RPM
instead removed all of them (the arming rationale recorded above `lowArmTick` in `gauge_model.cpp`).

Stale values — a held value from a PID that's stopped responding — are shown in grey and are
excluded from alarming entirely (the stale branch of `render()` in `src/ui.cpp`).

### When a tile has no number

A tile shows text instead of a value in two cases, and the distinction matters:

| Tile reads | Meaning | What to do |
| :--- | :--- | :--- |
| `--` (grey) | The vehicle has never answered this PID | Nothing — the parameter is not available on this vehicle |
| `SET UP` (accent) | The reading needs a **setting** you have not entered yet | Open the settings menu and enter it |

`SET UP` exists so a missing setting cannot be mistaken for missing data — or, worse, silently
turned into a plausible number. Only the FILL tiles use it today: DIESEL FILL converts a
fuel-level percentage into gallons, so with no tank capacity it would otherwise read a
confident `0.0 gal` ("tank full") at any real fuel level. See
[step 7 of the install guide](INSTALL.md#7-set-the-fuel-tank-size-only-if-diesel-fill-says-set-up).

## Focus view

Press the knob, or tap a tile, to zoom into it. Focus view shows a rolling trend graph for that stat, with each
sample coloured by the alarm zone it was in when it was recorded.

The trend window is **5 minutes**: a 300-sample ring at 1 Hz (`HISTORY_LEN` in `src/history.h`).

## Touch

| | Gauge pages | Settings | An alarm |
| :--- | :--- | :--- | :--- |
| No knob | Touch | Touch | Tap |
| Knob, **Touch** set to *settings only* (default) | Knob | Knob or touch | Press or tap |
| Knob, **Touch** set to *all pages* | Knob or touch | Knob or touch | Press or tap |

The **Touch** row is in the settings when a knob is connected.

| Screen | Gesture | Does |
| :--- | :--- | :--- |
| Pages | Swipe left / right | Next / previous page. With a GPS, Cameras comes after the last one |
| Pages | Tap a tile | Focus view |
| Focus view | Swipe left / right | Next / previous tile |
| Focus view | Tap | Back to the page |
| Pages, focus view, Cameras | Press and hold | Settings |
| Any | Tap while an alarm shows | Dismisses the alarm, and nothing else |

In the settings, tap a row to use it, and swipe or use the arrows for more rows. Reset trip and Forget
adapter ask first. **Pick vehicle** only marks a row until you tap **Select + restart**.

Only what you can see can be pressed. While "Connecting to OBD..." covers the gauges, press and hold
still opens the settings.

## Alarm screen

An alarm that lasts 4 seconds takes over the whole screen: amber for a warning, red for critical. It
shows the value, and a bar with the limits marked, so you can see how far past them it is. With
several alarms the worst one gets the screen and the others are listed below it. Press or tap to
dismiss it; it stays away until every alarm has cleared.

| Warning | Critical | Night |
| :---: | :---: | :---: |
| ![Warning](images/alarm_warning.png) | ![Critical](images/alarm_critical.png) | ![Critical at night](images/alarm_night.png) |

The on-board buzzer can sound with it. It is off until you pick a sound:

| Alarm | Sound |
| :--- | :--- |
| Warning | Once, when the screen appears |
| Critical | Every 3 seconds, until you dismiss it or the value recovers |

**Alarm sound** in the settings steps through *low beep*, *high beep*, *two-tone*, *siren*, *rapid*
and *OFF*, and plays each one: the warning first, then the critical. The buzzer has no volume
control, so pick the one you hear best.

## Theming

The display switches between day and night themes based on solar position combined with the
on-board clock. Brightness and imperial/metric units are also configurable.

## Status bar

| Element | States |
| :--- | :--- |
| Bluetooth icon | Blue (connected) / grey (not connected) |
| Clock | Current time |
| Page indicator | Shows which of the profile's pages is active |
| Log status | Green `LOG` (logging normally) · red `LOG` (write error) · grey `LOG` (logging off) · grey `No SD Card` (no card present) |

## Rearranging tiles

Tile layout and page assignment are configurable — see
[Customizing the views](CUSTOMIZING-VIEWS.md).
