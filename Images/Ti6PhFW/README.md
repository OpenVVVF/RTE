# TI six-phase F28379D base image

This is a separate RTE base image for the six-phase control board in the supplied
schematic crop. It does not modify or replace `Images/Gen6FW`.

## Build

From the repository root:

```bash
Tools/build_flash_graph.sh --base-src Images/Ti6PhFW --no-flash
```

The workflow builds the RTE host tools if needed, emits `baseline_graph.json`,
provisions TI C2000 CGT 25.11.1.LTS and the pinned C2000Ware F2837xD files into
the repository's ignored `.tools/` cache, and produces:

- `build/ti6phfw-fw/Ti6PhFW.out`
- `build/ti6phfw-fw/Ti6PhFW.bin`

Provisioning requires Linux x86_64, `curl`, `git`, `sha256sum`, and `flock`. The
compiler installer is SHA-256 checked. C2000Ware is restricted to the required
F2837xD directories and pinned to commit
`699b8c6aa190cf7430a36bdcf7f5b1ea2e928063`. Subsequent builds reuse the cache.
In NodeGUI, select **TI 6-phase — TMS320F28379D** under Preferences → Build.

## Implemented board mapping

| Function | MCU resource |
|---|---|
| Phase A..F | ePWM1A..ePWM6A; complementary ePWM1B..ePWM6B, synchronized, 20 kHz, 500 ns deadband |
| Phase currents | Ias=A5, Ibs=C5, Ics=B5, Ids=C4, Ies=A15 |
| Voltage sense | Vab=C3, Vbc=A3, Vdc=B3 |
| Fault A..E | GPIO58, GPIO124, GPIO59, GPIO61, GPIO123 |
| Relays | Precharge=GPIO29, Vout=GPIO125, Vin-=GPIO16, Vin+=GPIO24 |
| Fault LEDs 0..2 | GPIO63, GPIO64, GPIO26 |
| DAC A/B | DACOUTA/DACOUTB, initialized to 0 V |

All PWM outputs are software-forced low at boot. Duty updates do not enable them;
generated code must explicitly call `platform_pwm_set_enabled(true)`. A platform
fault immediately forces all twelve outputs low. The sixth phase current is
reconstructed as the negative sum of the five measured currents.

## Before power or closed-loop control

The schematic crop does not provide all information needed for safe power
operation:

- Set the analog scale/offset constants in `Inc/board_config.h`. Zero scaling
  intentionally makes engineering-unit sensor reads unavailable; raw counts and
  ADC-pin volts remain available.
- The on-target build is configured for the measured 10 MHz crystal and a 200 MHz
  system clock in `Inc/board_config.h`; confirm this if the oscillator changes.
- Confirm fault polarity and the unlabeled GPIO for Fault F, ID2, and ID3 before
  adding them or enabling hardware trip-zone routing. The current image reads
  Fault A..E only and does not infer trip polarity.
- Relay output states and deadband must be checked against the gate/relay
  circuitry before enabling outputs.
- UART/telemetry and nonvolatile configuration are not implemented because no
  communication or storage pins were shown. Configuration is RAM-only.

`cl2000` supports C++03, not the modern C++ used by many existing STM32 node
templates. The baseline and simple C++03-compatible nodes build through RTE.
Existing graphs using Au units, class-based nodes, or other modern C++ features
require a separate codegen/node compatibility effort; they are not claimed to be
portable to this target unchanged. C28x also has no exact-width `uint8_t` because
its smallest addressable unit is 16 bits.

## Flash

With an XDS debug probe and TI UniFlash DSLite available:

```bash
Tools/build_flash_graph.sh --base-src Images/Ti6PhFW
```

The TI flash adapter uses the provisioned `TMS320F28379D.ccxml`, flashes and
verifies the `.out` image, then starts CPU1. If no system DSLite is found, the first flash
automatically downloads and checksum-verifies UniFlash 9.7.2 (about 372 MiB)
into `.tools/`; later flashes reuse it. `UNIFLASH_ROOT` or `dslite.sh` on `PATH`
can select an existing installation instead. For a command preview without hardware:

```bash
bash Images/Ti6PhFW/tools/flash.sh --image build/ti6phfw-fw/Ti6PhFW.out --dry-run
```
