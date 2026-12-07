# Charge control plan: UK Leaf ZE1 on a granny charger

Working notes for this fork. Goal: start and stop charging, and see the charge level, in Home Assistant, on a UK right-hand-drive 2018-on Leaf (ZE1) with the 7 inch sat nav screen, charged from a granny lead.

## What we know

- **NissanConnect is gone.** The app stopped working for pre-May 2019 Leafs on 30 March 2026, so the TCU (the module behind the glovebox that the app talked to) is spare.
- **The OBD port is little use on a ZE1.** It sits under the steering column behind a small cover, but a CAN gateway stands between it and the car. It only answers diagnostic requests while the car is READY, and nothing while it is parked and charging ([OVMS #1540](https://github.com/openvehicles/Open-Vehicle-Monitoring-System-3/issues/1540)).
- **The TCU connector is the place to be.** Its 40-pin connector carries IT-CAN (#6/#7), which has the charge level, charging state and the TCU command frames, and AV-CAN (#26/#27), the head unit's bus.
- **Charge start is known.** Wake with `0x68C 00` every 15 ms until `0x601` appears, then send `0x56E 66 08 00 00` 20 times at 100 ms intervals, then `0x56E 86 00 00 00` 8 times. This overrides the charge timer. simppeliTCU implements it.
- **Charge stop over CAN is not known** ([#28](https://github.com/fkorhone/simppeliTCU/issues/28)). NissanConnect never had it. Switching the supply to the granny lead is ruled out.
- **Stop routes, in order of trying:**
  1. CAN on the Waveshare: look for charge timer frames on IT-CAN and set the timer to end now (phase 1).
  2. The control pilot: break the pilot wire behind the car's charge inlet with a relay (phase 2, see [Charge stop via the control pilot](#charge-stop-via-the-control-pilot)).
  3. CAN with AV-CAN too, recorded on the ESP32-C6 (phase 3).

## Hardware

| Part | Role |
|------|------|
| Waveshare ESP32-S3-RS485-CAN | Permanent unit running simppeliTCU on IT-CAN. Takes the car's 12 V directly. One CAN port. |
| ESP32-C6 Super Mini + 2 x SN65HVD230 | Recorder for IT-CAN and AV-CAN at once (the C6 has two CAN controllers). Powered from a USB power bank during sessions. |
| Normally closed signal relay + driver | Breaks the control pilot to stop charging. Fails safe: no power means stock charging. |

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
4. **simppeliTCU, passive.** Flash simppeliTCU with the original TCU still on the bus, connect MQTT, check charge level and charging state appear in Home Assistant. Send no commands while the original TCU is connected.
5. **simppeliTCU, active.** Take the original TCU off IT-CAN, test charge start from Home Assistant with a timer set. Check the 12 V battery voltage each morning for the first few nights.
6. **Charge stop over IT-CAN.** If step 3 found frames that follow the timer changes, work them out and replay "timer ends now" while charging. If charging stops and normal timer use still works, implement it in simppeliTCU and offer it upstream for #28.

At the end of phase 1 we have charge level and start in Home Assistant, and either charge stop or a clear answer that IT-CAN alone does not give it.

## Phase 2: charge stop via the control pilot

The charger (EVSE) and the car talk over one low-voltage wire, the control pilot (CP), referenced to protective earth (IEC 61851):

| Pilot (top of the wave) | Meaning |
|-------------------------|---------|
| +12 V, steady | No car (state A) |
| +9 V, 1 kHz PWM | Car plugged in, not charging (state B) |
| +6 V, 1 kHz PWM | Car charging (state C) |

The bottom of the wave is -12 V. The duty cycle is the current the charger offers: amps = duty % x 0.6 (10 % to 85 %).

Opening the pilot wire between the inlet and the car's electronics looks to the charger like an unplug: it opens its own contactor and the car stops. Closing it again is like plugging back in: charging restarts unless the car's timer holds it, and simppeliTCU's charge start overrides the timer. Proximity (PP) is a separate wire, so the car still knows the plug is in and keeps the connector locked. The break goes behind the inlet rather than in the granny lead, so it works with any charger and the cable stays stock.

### Steps

1. **Find the wire.** Under the bonnet, behind the charge port in the nose. Plug in with the car's timer holding it (state B), and look on the scope, against chassis, for the wire with a 1 kHz square wave from +9 V to -12 V. Work on the harness only with the charger unplugged: the inlet's power pins are live while charging.
2. **Switch test.** Put a temporary switch in the wire. While charging, open it, then close it after 10 seconds, 10 minutes and an hour. For each, note:
   - whether charging resumes on its own
   - any message on the dash or screen, and the charger's lights
   - whether the connector stays locked
   - whether the car logs a fault

   Record IT-CAN through the test, with markers. If the car only resumes after a real replug, try a short open-close (a fake replug) after the long pause.
3. **Build.**
   - A normally closed relay, rated for low-level signals, in the pilot wire near the inlet. Drive it from an ESP32 GPIO through a transistor or a relay module.
   - Optionally, sense the pilot: a high-impedance divider with an offset (200 kohm or more in total, so it barely loads the pilot), clamped into an ADC. That reads the top of the wave (state) and the duty cycle (offered current), independently of CAN.
4. **Where the controller goes.** The Waveshare is behind the glovebox and the inlet is in the nose. Either run the relay's two control wires through the bulkhead from the Waveshare, or put a second small ESP32 at the inlet. Decide once we have seen the space.
5. **Software.** Add to simppeliTCU an MQTT switch "charging allowed" (relay), and pilot state and offered current sensors if sensing is fitted.

## Phase 3: ESP32-C6, the charge timer with AV-CAN

1. Flash canSniffer with `BOARD ESP32_C6_DUAL`, record IT-CAN and AV-CAN together while repeating the timer changes, one change per marker.
2. Compare against quiet stretches to find the frames that follow each change.
3. Replay "timer ends now" while charging and see if charging stops, then check normal timer use still works.
4. Implement charge stop in simppeliTCU and offer it upstream for #28.
