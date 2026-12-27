# Roadmap

<!-- SANITISATION RULE — read this before editing.
     This file is public. It must never name an unimplemented protection, an
     unenforced guarantee, or a gap in CI or test coverage. Security work is
     tracked privately; SECURITY.md is the only security-facing document in
     this repo. Features and vehicle support only. -->

Horizons, not dates — this is a spare-time project and dated milestones would
only age badly. Vehicle support moves when a car is available to scan.

## What's coming

### Recently shipped
- **BMW 535i (F10, N55)** — scanned on-car; the profile is in use and running
  without reported errors. Not validated to the depth of the Sierra profile.
  See [`docs/BMW-STATUS.md`](docs/BMW-STATUS.md).
- **Per-task stack headroom on the VERSION card** — the OTA/TLS path's
  remaining stack is now a measured number rather than an estimate.
- **Optional GPS** — clock, time zone, known license plate cameras, and a street
  map you build for your own state. See [`docs/GPS.md`](docs/GPS.md).

### Now
- **Major US pickups are now identified by VIN** — Ford F-150/F-250/F-350,
  Ram 1500/2500/3500, and Chevrolet/GMC 1500 and HD are named on the boot
  splash. They run the Generic profile: identifying a truck and knowing how to
  read its enhanced parameters are different problems.
- **Ford 6.7L Power Stroke** — the enhanced PID map awaits an on-car scan. See
  [`docs/FORD-STATUS.md`](docs/FORD-STATUS.md).

### Next
- **Promote the Audi Q5 and Jeep Wagoneer skeletons** to validated profiles.
  Both need seat time in the car; the PID maps are drafted.

### Later / maybe
- Additional vehicle profiles, driven by which cars are actually reachable.
- Further dash pages for non-diesel platforms, where the ECU reports enough
  to justify one.

### Not planned
- **Location history.** The optional GPS added in 2026-12 sets the clock, the time zone and
  the sunrise/sunset location. It is not a tracker: the device stores **one** location, replaced
  when you have moved about 25 miles, never a trail. Positions are not written to the SD log or
  the serial console, and none is ever sent anywhere. The camera list is downloaded whole, so
  the request does not reveal a location. Earlier versions of this page said a GPS
  was not planned at all, for that reason. The limits above are what changed our mind, and they
  are meant to stay.

## How to help

| Area | Good first issue? | Where to start |
| :--- | :--- | :--- |
| Add or extend a vehicle profile | **Yes** | [`docs/VEHICLES.md`](docs/VEHICLES.md), then a `docs/<MAKE>-STATUS.md` |
| Scan a car we have no data for | **Yes** — needs the car, not deep code | `tools/obd_scan/` |
| Hardware-in-the-loop test rig | No — needs the board | `tools/hil/` |
| Documentation and READMEs | **Yes** | Anything in [`docs/`](docs/) |

The most useful contribution is **data from a car we cannot reach.** A profile
is mostly a PID map, and the map comes from a scan.
