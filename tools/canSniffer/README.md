# canSniffer

Listen-only CAN recorder (see the [charge control plan](../../docs/charge-control-plan.md)), for working out new commands such as charge stop ([#28](https://github.com/fkorhone/simppeliTCU/issues/28)). It records every frame on one bus (two on an ESP32-C6) and streams it over WiFi and USB in `candump` log format. It never transmits, so it cannot upset the car.

## Build

Copy `config.example.h` to `config.h` and set WiFi, host name and bus label. Then:

```bash
arduino-cli compile --fqbn esp32:esp32:esp32s3:CDCOnBoot=cdc tools/canSniffer
arduino-cli upload -p <PORT> --fqbn esp32:esp32:esp32s3:CDCOnBoot=cdc tools/canSniffer
```

The default board is the Waveshare ESP32-S3-RS485-CAN. For a LilyGO T-2CAN (built-in port only) or a plain ESP32 with an SN65HVD230, set `BOARD` in `config.h`; a plain ESP32 builds with `--fqbn esp32:esp32:esp32`.

### ESP32-C6: two buses

The C6 has two CAN controllers, so one board (e.g. a C6 Super Mini) with two SN65HVD230 transceivers records both buses. Set `#define BOARD ESP32_C6_DUAL` in `config.h` and build with `--fqbn esp32:esp32:esp32c6:CDCOnBoot=cdc`.

| Transceiver | CTX | CRX | 3V3 | GND |
|-------------|-----|-----|-----|-----|
| 1 (`BUS_NAME`, IT-CAN) | GPIO4 | GPIO5 | 3V3 | GND |
| 2 (`BUS2_NAME`, AV-CAN) | GPIO6 | GPIO7 | 3V3 | GND |

The marker button is BOOT (GPIO9). Most SN65HVD230 boards carry a 120 ohm resistor (marked `121`, often R2): remove it.

## Connect

Behind the glovebox, on the TCU connector:

| Bus | CAN-H | CAN-L |
|-----|-------|-------|
| IT-CAN (TCU commands, charging, SOC) | #6 | #7 |
| AV-CAN (head unit, likely charge timer) | #26 | #27 |

Ground is #28. Back-probe the pins with the connector still plugged into the TCU, or use the reversible adapter with loopback jumpers from [INSTALLATION.md](../../docs/INSTALLATION.md). The bus is already terminated: if the board has a 120 ohm termination jumper, remove it. With the car asleep, CAN-H to CAN-L should read about 60 ohm both with and without the board connected.

To record two buses at once, use an ESP32-C6, or two boards with different `HOSTNAME` and `BUS_NAME`.

## Record

```bash
nc can-sniffer.local 2323 | tee itcan-$(date +%Y%m%d-%H%M%S).log
```

Type a line and press Enter to drop a marker into the log (`# MARK ... timer on`). The BOOT button also drops a marker. `# STAT` lines every 10 s show frame count and any loss.

Frame lines are standard `candump -l` format, so `canplayer`, SavvyCAN and `cantools` read them once the `#` lines are filtered out.
