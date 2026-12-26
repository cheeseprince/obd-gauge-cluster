---
title: "Nissan Frontier (2022–26, 3.8L V6) — Support Status"
subtitle: "Preliminary: built from published recordings, not yet run on a truck by us"
date: "2026-12-26"
---

# Short version

A **preliminary** profile ships (`src/vehicles/nissan_frontier.cpp`), selected by VIN. Unlike the
others, it was **not** built from our own scan. It uses replies recorded on real trucks and
published by the [OBDb project](https://github.com/OBDb/Nissan-Frontier) (CC BY-SA 4.0, read
2026-12-26). That includes a 2026 truck; the recordings do not say which trim.

**If you have a Frontier, a scan would settle everything marked open below.** See
[`tools/obd_scan`](../tools/obd_scan/README.md), `--vehicle nissan`.

# What the gauge shows

| Reading | Request | 2026 | Also recorded | Note |
| :--- | :--- | :--- | :--- | :--- |
| Coolant, intake air | `0105`, `010F` | ✅ | 2022–25 | |
| RPM, speed, load, throttle | `010C`, `010D`, `0104`, `0111` | ✅ | 2022–25 | |
| Air flow, barometer, battery volts, fuel level | `0110`, `0133`, `0142`, `012F` | ✅ | 2022–25 | |
| Outside air | `0146` | ✅ on `7DF` | 2022–25 | On the 2026 only recorded on the broadcast address |
| Torque, reference torque → horsepower | `0162`, `0163` | ✅ | 2022–25 | Reference is 424 N·m on every recording |
| Fuel rail pressure | `016D` | ✅ | 2022–25 | The older `0123` is absent |
| Fuel rate → MPG | `019D` | ✅ | 2022–25 | The older `015E` is absent. Moving values recorded on 2023 and 2025. Assumes 0.745 kg/L fuel |
| **Oil temperature** | `22111F` @ `7E0` | **unknown** | 2023, 2025 | Nissan calls it valve-timing oil. A − 50 °C |

The transmission controller also answers broadcast requests with its own copies of several of
these, so the profile asks the engine directly at `7E0`.

# What it does not show

| Reading | Finding |
| :--- | :--- |
| **Transmission temperature** | `7E1` refused the known request (`2101`) on 2023, 2025 and 2026 trucks, and 43 Mode-22 requests on the 2025 |
| Gear, oil pressure, 4WD mode | No request known |
| Tire pressures | **They answer** (`743` → `763`, `220E25`–`220E28`, byte ÷ 4 = psi). The firmware has no tire tiles yet |

# Alarms

Coolant and battery volts only, with the same limits as Standard+. The owner's manual gives no
numeric limits for coolant, oil or transmission temperature.

# Open questions for a scan

1. Does a 2026 answer `22111F`?
2. Does anything at `7E1` give transmission temperature or gear?
3. Is MPG close to the truck's own display over a tank?
