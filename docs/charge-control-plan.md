# Charge control plan: UK Leaf ZE1 on a granny charger

Working notes for this fork. Goal: start and stop charging, and see the charge level, in Home Assistant, on a UK right-hand-drive 2018-on Leaf (ZE1) with the 7 inch sat nav screen, charged from a granny lead.

## What we know

- **NissanConnect is gone.** The app stopped working for pre-May 2019 Leafs on 30 March 2026, so the TCU (the module behind the glovebox that the app talked to) is spare.
- **The OBD port is little use on a ZE1.** It sits under the steering column behind a small cover, but a CAN gateway stands between it and the car. It only answers diagnostic requests while the car is READY, and nothing while it is parked and charging ([OVMS #1540](https://github.com/openvehicles/Open-Vehicle-Monitoring-System-3/issues/1540)).
- **The TCU connector is the place to be.** Its 40-pin connector carries IT-CAN (#6/#7), which has the charge level, charging state and the TCU command frames, and AV-CAN (#26/#27), the head unit's bus.
- **Charge start is known.** Wake with `0x68C 00` every 15 ms until `0x601` appears, then send `0x56E 66 08 00 00` 20 times at 100 ms intervals, then `0x56E 86 00 00 00` 8 times. This overrides the charge timer. simppeliTCU implements it.
- **Charge stop is not known** ([#28](https://github.com/fkorhone/simppeliTCU/issues/28)). NissanConnect never had it. The idea to test: set the car's charge timer over CAN so it ends now.
- **Fallback stop:** a metering relay rated for 16 A continuous (e.g. Shelly 1PM Gen3) on the granny lead's socket. A cheap plug-in smart plug will overheat at 10 A for hours.

## Hardware

| Part | Role |
|------|------|
| Waveshare ESP32-S3-RS485-CAN | Permanent unit running simppeliTCU on IT-CAN. Takes the car's 12 V directly. One CAN port. |
| ESP32-C6 Super Mini + 2 x SN65HVD230 | Recorder for IT-CAN and AV-CAN at once (the C6 has two CAN controllers). Powered from a USB power bank during sessions. |
| 16 A metering relay | Charge stop until #28 is solved, and energy per session. |

If charge stop turns out to need AV-CAN, the permanent unit needs a second bus. Options then: an MCP2515 board on the Waveshare's spare pins (simppeliTCU already drives one on the LilyGO; check pin availability and 3.3 V compatibility first), or port simppeliTCU to the C6.

## Wiring

The car is a test car, so the harness is spliced with 3-way Wagos rather than the reversible 16-pin adapter in [INSTALLATION.md](INSTALLATION.md). Each Wago joins car side, TCU side and our board.

| TCU pin | Wire | Signal | Notes |
|---------|------|--------|-------|
| #1 | White | +12 V | Waveshare `DC +` via a 2 A inline fuse |
| #28 | Black | Ground | Waveshare `DC -`, and ground for any recorder |
| #6 | Sky blue | IT-CAN H | |
| #7 | Violet | IT-CAN L | |
| #26 | Sky blue | AV-CAN H | Same colour as #6: label them before cutting |
| #27 | Light green | AV-CAN L | |

- Keep the untwisted length at each splice short, and the run from Wago to board under about 30 cm, twisted.
- The buses are already terminated. Disable any 120 ohm termination on our boards. With the car asleep, H to L should read about 60 ohm with and without our board.
- Pulling the TCU's leg out of the IT-CAN Wagos takes the original TCU off the bus, which is needed before we transmit.

## Phase 1: Waveshare

1. **Bench check.** Flash [canSniffer](../tools/canSniffer/README.md) (`BUS_NAME "itcan"`), confirm it joins WiFi and streams on port 2323.
2. **Wire it in.** Power from #1/#28, CAN to #6/#7, original TCU still connected.
3. **Record IT-CAN** (listen only), marking each step:
   - car asleep, 5 minutes
   - plug in and charge, 10 minutes
   - change the charge timer on the screen: on, off, end time moved by 10 minutes. The gateway may pass timer frames to IT-CAN, which would make #28 a one-bus job.
   - charge finishing or unplugging
4. **Relay test.** Cut and restore power to the granny lead mid-charge, with the car's timer off. Does charging resume by itself?
5. **simppeliTCU, passive.** Flash simppeliTCU with the original TCU still on the bus, connect MQTT, check charge level and charging state appear in Home Assistant. Send no commands while the original TCU is connected.
6. **simppeliTCU, active.** Take the original TCU off IT-CAN, test charge start from Home Assistant with a timer set. Check the 12 V battery voltage each morning for the first few nights.

At the end of phase 1 we have charge level and start in Home Assistant, and stop via the relay.

## Phase 2: ESP32-C6, the charge timer

1. Flash canSniffer with `BOARD ESP32_C6_DUAL`, record IT-CAN and AV-CAN together while repeating the timer changes, one change per marker.
2. Compare against quiet stretches to find the frames that follow each change.
3. Replay "timer ends now" while charging and see if charging stops, then check normal timer use still works.
4. Implement charge stop in simppeliTCU and offer it upstream for #28.
