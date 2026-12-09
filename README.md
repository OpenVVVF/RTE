# RTE

> **Simulation status:** HostSim and HostSIL are not correctly implemented at
> this time. Their results are unreliable and use is not advised for control
> tuning, firmware validation, or hardware decisions.

RTE is an open-source model-based development toolchain for motor drives:
design control as a node graph, and the toolchain turns the graph into
flashable firmware. It ships with the base image for our OpenVVVF
STM32H723 inverter, but it is not tied to our hardware — **any platform
can be targeted by writing your own base image**: the HAL/driver layer,
plus the small `platform_api` contract the generated code calls.

This repo holds the STM32H723 base firmware image, the node-graph
libraries, the RTE Studio editor, and the tools that turn a graph into a
flashable firmware binary. Two currently unreliable host simulator
implementations are included: **HostSim** (`Images/HostSim/`) builds a
graph into a host executable — `rte sim --graph G [--scenario S] [--live]`
does emit, build, and run in one step — against a PMSM plant (discrete ODE
by default, with an experimental [ngspice](https://ngspice.sourceforge.io/)
backend), and publishes live telemetry over TCP that RTE Studio attaches
to. **HostSIL** (`Images/HostSIL/`) runs the unmodified Gen6FW application
code against the same plant (software-in-the-loop). See
[docs/simulation.md](docs/simulation.md).

Hardware designs and safety documentation live in
[OpenVVVF/Hardware](https://github.com/OpenVVVF/Hardware).

> **A note on the name:** *VVVF* stands for Variable Voltage Variable Frequency — it describes the output, not the control strategy. This platform is **not** limited to scalar V/Hz control; it supports vector control (FOC), arbitrary modulation schemes, and any control scheme you can express through the node graph.

## Layout

```
RTE/
├── Assets/
│   ├── Examples/           # Example NodeAPI graphs
│   └── NodeTemplates/      # Reusable node types for GUI + codegen
├── Images/
│   ├── Gen6FW/             # STM32H7 base firmware image (HAL, startup, linker)
│   ├── C2000/F28379D/      # TI C2000 LaunchPad base image (CPU1, driverlib, XDS100v2)
│   ├── HostSim/            # Host simulator base image (graphs run on a PMSM plant)
│   └── HostSIL/            # SIL: unmodified Gen6FW app code vs the HostSim plant
├── Lib/
│   ├── NodeAPI/            # Graph/node serialization and timing validation
│   ├── InverterCodegen/    # Graph -> C++ code generation engine
│   ├── RTELogger/          # Shared logging used by the host tools
│   └── InverterProtocol/   # Shared host/device telemetry + command protocol
└── Source/
    ├── NodeGUI/            # RTE Studio (Qt6 + QtNodes; source path kept stable)
    ├── RTEAutomation/      # Portable generation/build/flash/session library
    ├── RTECLI/             # Unified `rte` automation and MCP executable
    ├── RTECodeEmitter/     # Inserts generated code into a base firmware tree
    └── RTEFirmwareBuilder/ # Builds the STM32 firmware from a firmware tree
```

- `Assets/` holds graphs and node-type templates shared by NodeGUI and codegen.
- `Images/` contains the base images that the emitter copies and modifies:
  the Gen6 firmware image, plus the HostSim/HostSIL host simulators
  (see [docs/simulation.md](docs/simulation.md)).
- `Lib/` contains reusable CMake libraries used by the host tools, GUI, and device firmware.
- `Source/` contains end-user executables.

## Porting to your platform

A base image is a normal firmware tree (HAL, startup, linker, drivers) with
three additions: `// RTE_EMIT:` markers at the timing-domain dispatch points,
an `AppState` global for the generated domain state, and an implementation
of `Images/Gen6FW/Inc/Inverter/platform_api.h` — the only contract between
generated code and hardware (PWM out, sensor reads, faults, config,
telemetry, time). `RTECodeEmitter --base-src <your-tree>` then produces a
flashable image from any graph. `Images/Gen6FW` is the reference
implementation.

## Build host tools

Requires CMake 3.24+, a C++20 compiler, Ninja, and Qt 6 (for RTE Studio).
Clone with
`--recurse-submodules` (or run `git submodule update --init --recursive`) so the
QtNodes dependency under `Source/NodeGUI/third_party` is present.

```bash
cmake -B build -G Ninja
cmake --build build -j8
```

For legacy Gen6 hardware using MCP2221A GPIO, install the included udev rule
once and reconnect the adapter. Gen7 flashing uses the OpenVVVF USB UART bridge
and its control port instead:

```bash
sudo install -m 0644 packaging/udev/60-rte-mcp2221.rules /etc/udev/rules.d/
sudo udevadm control --reload-rules
```

Host executables are always placed in `build/bin`; static libraries are placed
in `build/lib`. Firmware generated from a graph defaults to the platform user
cache, not to a nested directory in this checkout.

### RTE Studio

```bash
cmake --build build --target RTEStudio -j8
./build/bin/RTEStudio Assets/Examples/foc_demo.json
```

On Windows, pass your Qt prefix to CMake (e.g. `-DCMAKE_PREFIX_PATH=C:/Qt/6.7.3/mingw_64`).

## Test

```bash
ctest --test-dir build --output-on-failure
```

## InverterProtocol

`Lib/InverterProtocol` is a portable C/C++ library that encodes and decodes the
shared telemetry/command packet format used by the host tools and the inverter
firmware. It is split into two parts:

- `InverterProtocolCore` — HAL-free C code (constants, header, CRC16-CCITT,
  COBS, packet builders/parsers). It can be compiled into both host tools and
  bare-metal STM32 firmware.
- `InverterProtocol` — host-only C++ layer with a cross-platform serial port and
  a callback-based client (`ivp::InverterClient`).

The packet format is transport-agnostic; the UART adapter adds COBS framing and
`0x00` delimiters. Future CAN/CAN-FD adapters can reuse the same packet builders
and parsers by adding their own segmentation/reassembly.

### Protocol quick reference

- Magic: `0x544C4D31` (`TLM1`), version `1`
- Header (16 bytes, little-endian): `magic, version, msg_type, payload_len, seq, time_us`
- CRC16-CCITT (`0x1021`, init `0xFFFF`) over header + payload
- UART framing: COBS + `0x00` delimiter

Message types include the existing telemetry frames (`TELEMETRY_DATA`,
`TELEMETRY_DEFINE`) and reserved values for binary commands
(`COMMAND_REQ`, `COMMAND_RSP`, `ACK`, `NACK`).

### Running only the protocol tests

```bash
cmake --build build --target InverterProtocol_tests
./build/bin/InverterProtocol_tests
```

## Build the STM32 firmware

The unified `rte` CLI handles validation, generation, CMake configuration,
ARM toolchain detection, building, flashing, live Studio access, and MCP. The
older `RTECodeEmitter` and `RTEFirmwareBuilder` commands remain compatibility
wrappers for one release.
If you do not have `arm-none-eabi-gcc/g++` installed, run the bundled installer
first:

```bash
./Tools/install_stm32_toolchain.sh
```

Then build the baseline firmware:

```bash
./build/bin/rte build \
    --graph     Images/Gen6FW/baseline_graph.json \
    --base-source Images/Gen6FW
```

After a successful default build, the CLI prints the artifact path and writes a
manifest under the user cache (`~/.cache/rte/projects/...` on Linux,
`~/Library/Caches/RTE/...` on macOS, and Local AppData on Windows). Override
`--source-output` and `--build-dir` when a fixed workspace is required.

## Build the TI C2000 firmware

The initial C2000 target is CPU1 on the LAUNCHXL-F28379D. It provides
`C2000.AdcIn`, `C2000.DacOut`, `C2000.EpwmOut`, `C2000.GpioIn`,
`C2000.GpioOut`, and `C2000.TraceCapture` templates, a 20 kHz ePWM-synchronous
`tim_isr` domain, a 1 kHz `app_loop`, and 100 Hz External Mode telemetry. The
USB UART uses a 921600-baud host setting; the C2000 divider produces about
892.9 kBd, a measured-working 3.1% mismatch on the XDS100v2 link.

Install the pinned compiler and C2000Ware into the project-local `.tools/`
directory (Linux x64 and macOS x64/arm64):

```bash
Tools/install_c2000_toolchain.sh
```

On Windows x64, run `Tools/install_c2000_toolchain.ps1` with PowerShell. RTE
auto-detects both installations; no system-wide compiler installation or PATH
change is required. Flashing additionally requires TI UniFlash/DSLite.

```bash
./build/bin/rte build \
    --graph Assets/Examples/c2000_f28379d_launchpad.json \
    --base-source Images/C2000/F28379D \
    --templates Assets/NodeTemplates
./build/bin/rte flash --target c2000 --firmware <printed-artifact-dir>/F28379D.out
```

Open the graph in Studio normally. Its persistent target selects the base image,
IVP protocol, baud, and unique XDS100 serial port automatically. **Build →
Target** changes this selection; **Generate and Flash (F5)** builds the `.out`,
stages the `.ccxml`, and flashes through DSLite.

```bash
./build/bin/RTEStudio Assets/Examples/c2000_f28379d_launchpad.json
```

Runtime auto-applies the C2000 plot layout and subscribes only to visible
signals. Graph identity is verified from the running manifest. PWM starts idle;
use the C2000 Start/Stop buttons or the Runtime console. Useful console commands:

```text
control start|stop|status|reset
var list
var set Duty 0.5
var get Duty
scope all|none|list
trace arm
trace trigger
trace status
trace read 0 8
```

The trace stores 256 pre-trigger samples of four channels at 20 kHz and freezes
on trigger or fault. Runtime tuning updates `Values.Var` state without rebuilding.

The build stages the matching XDS100v2 `.ccxml` beside the `.out`; use
`--connection FILE` or `RTE_DSLITE` for custom installations. GPIO0–23 are
reserved for ePWM, GPIO42/43 for USB SCI, and GPIO31/34 are the LaunchPad LEDs.
The TI compiler is C++03-only: use the C2000 blockset and scalar math templates;
Au unit checking and unit-dependent templates are not yet available on C2000.

## Tools

- `RTEStudio` — lightweight editor and owner of live device/telemetry state.
- `rte` — portable automation backend and MCP stdio server (`rte mcp`).
- `InverterCodegen` — generates C++ domain files from a NodeAPI graph JSON.
- `RTECodeEmitter` — takes a base firmware source tree and a graph, copies the
  firmware, generates domain code, and inserts it at `// RTE_EMIT:` markers.
- `RTEFirmwareBuilder` — wraps CMake, auto-detects the ARM toolchain, optionally
  runs code generation, and builds the STM32 firmware (compatibility command).

See [Automation backend](docs/automation-backend.md) for component boundaries,
the cache layout, CLI examples, MCP setup, and the external-write security gate.
For an AI agent setting up the MCP server, use
[MCP_AGENT_SETUP.md](MCP_AGENT_SETUP.md); it starts by rebuilding the current code.
Agents changing firmware should also follow [AGENTS.md](AGENTS.md) so MCP and
RTE Studio remain compatible with the flashed image.

## Calibration

The `cal` command runs hierarchical calibration routines; results persist to
the FRAM KV store under `Motor.*` and are consumed by graph config nodes at
boot:

- `cal list` — routine tree + stored values
- `cal all` — full profile in dependency order (poles+encoder, resistance,
  PMSM inductance/flux)
- `cal Motor.Poles`, `cal Motor.Encoder.SinCos`, `cal Motor.Resistance`,
  `cal Motor.PMSM[.Inductance|.FluxLinkage]`, `cal stop`, `cal status`

Flux linkage is measured two ways: a FOC back-EMF sweep with a joint
least-squares fit for (psi_m, V_off) — V_off captures inverter deadtime/IGBT
drop — and stores to `Motor.PMSM.FluxLinkage.Wb`, which enables the
flying-start feature (resume-into-spin with a back-EMF-matched pre-seed;
without a flux value, live starts are refused).

## Voltage sensing

`hw.phase_voltages` exposes all MAX22530 channels as graph outputs
(`V_U`, `V_V`, `V_W`, `V_Dc`, filtered reads) in the `vsense` timing domain.
Telemetered as `cg_vu_v`, `cg_vv_v`, `cg_vw_v` in the demo graph.

## Temperature, throttle, and user IO

The base-image `ApplicationSensors` driver samples all slow analog inputs
with zero CPU involvement: TIM3 TRGO at 100 Hz triggers an ADC1 regular
scan (board temps 1..3 on INP19/17/16, throttle A/B on INP15/18) into
circular DMA, and ADC3 free-runs on the motor temp channel (INP9). The CPU
never blocks on an ADC — `update()` only harvests finished conversions.

- `hw.temperatures` (motor + 3 board channels, °C; NAN when a channel is
  disabled or open/short). Per-channel KV config: `Hw.Temp.Bx.*` /
  `Motor.Temp.*` (`En`, `Type`, `R25`, `Beta`, `RSer`, `Orient`, `CritC`;
  types via `temp types`). Board channels default disabled (not populated).
  Open/short sustained 500 ms raises a Warning; over-`CritC` raises Critical.
- `hw.throttle` (dual channels normalized 0..1 via `Hw.ThrA/B.MinV/MaxV` +
  `Valid`). |A−B| > 0.10 sustained 100 ms raises Critical and zeroes both.
- `hw.digital_in` (USER_DIN_1..8) / `hw.digital_out` (USER_DOUT_1..4, pins
  5/6 = green/orange debug LEDs), pin selected by node parameter.
- Shell: `temp` (live V/ohm/°C + throttle), `temp types`, `temp reload`,
  `temp debug`. `config set/get` also reach raw KV keys (driver config).
- Rate telemetry (`hz_app_loop`, `hz_vsense`, `hz_tim_isr`, `hz_adc_isr`)
  is always on as a throughput canary.

## CAN bus

Two FDCANs (FDCAN1 "A" on PA11/PA12, FDCAN2 "B" on PB12/PB6, classic
frames; transceiver rail on PC8). Per-bus KV enables (`Can.A.En`/`Can.B.En`),
KV bit rate (`Can.BitRate`, default 500 kbit/s).

- **Graph nodes**: `hw.can_tx` (Bus/Id/Ext/Dlc/Rate + D0..D7 bytes),
  `hw.can_rx` (Bus/Id mailbox, `Fresh` on new frame). `can` shell command:
  status/send/rxdump, bus-off auto-recovery.
- **Session protocol** (KV `Can.Proto.*`, master `Can.Proto.En`): a host
  attaches (HELLO), the device answers with its info and the KV allow mask,
  the host requests capabilities (telemetry / commands / flash-reserved),
  and keeps the session alive with heartbeats (timeout drops it — fail-safe
  on host loss). Telemetry streams to the session only while granted
  (decimated, `Can.Proto.TelemDiv`); shell commands ride the same transport
  into the shared `CommandManager` only when explicitly enabled with
  `Can.Proto.AllowCmd=1` (default off while authentication is not implemented).
  Packets use the shared
  `Lib/InverterProtocol` format segmented over classic CAN frames; AUTH
  message IDs are reserved for a future password gate. IDs default
  0x700/0x701 (`Can.Proto.IdBase`).
- `Tools/can_session_client.py` — dependency-free socketcan test client
  that runs the full attach/capability/telemetry/command dance.
- **High-rate trace is supplemental**: the existing telemetry and session
  protocol remain the control plane. Add `Debug.Trace8` to a `tim_isr` graph
  for eight continuously sampled signals; add `Debug.TraceEvent` in
  `app_loop` for setpoints/constants that should emit one initial snapshot and
  then only emit when their applied value changes. The ISR path only copies a
  fixed sample into an SPSC ring. Foreground code quantizes three samples into
  each 64-byte CAN-FD frame, and low-priority FDCAN IT1 drains transmission.
  Sequence numbers and status frames expose all sample/frame loss.
  See [CAN_TRACE.md](CAN_TRACE.md) for the short setup and capture guide.
- Trace is disabled by default. Configure `Can.Trace.En=1`,
  `Can.Trace.Bus=1|2`, `Can.Trace.DataKBaud=3000`, and optionally
  `Can.Trace.IdBase=1664` / `Can.Trace.AutoStart=1`, then reboot. The selected
  controller accepts classic traffic and FD+BRS; trace IDs use `IdBase` through
  `IdBase+3`. Prefer a dedicated bus at 500 kbit/s nominal / 3 Mbit/s data.
  Shell controls are `trace status|start|stop`.
- CLI capture: `rte trace record --interface can0 --output run.rtecap
  --seconds 10`, followed by `rte trace export --input run.rtecap --output
  run.csv`. Live capture uses Linux SocketCAN; the binary capture format and
  CSV export are portable. `--seconds 0` records until Ctrl-C.
- Flashing over CAN: not pursued on this board. The H723 ROM FDCAN
  bootloader listens on PD0/PD1, which is not where Gen6 routes CAN; the
  planned dual-MCU hardware will let the MCUs reflash each other instead.

## Roadmap

Done recently:

- Host simulators for closed-loop testing before hardware: **HostSim**
  (`rte sim` emits, builds, and runs a graph against a PMSM plant; ODE
  default, experimental ngspice backend; live telemetry over TCP for the
  RTE Studio Runtime tab) and **HostSIL** (unmodified Gen6FW application
  code vs the plant; see [docs/simulation.md](docs/simulation.md))
- Calibration suite restored (hierarchical `cal`, results in the `Motor.*`
  KV namespace; flux via LS fit with V_off; flying start)
- Phase voltage sensing (`hw.phase_voltages`, `vsense` domain, snapshot reads)
- Implicit unit extraction (dimensionless inputs accept voltage/current;
  ToDim converters deleted)
- Config node persistence (FRAM KV store, `config set/save/list/delete`)
- PI voltage limit is now the true SVPWM linear limit (`Vdc/sqrt(3) * 0.95`)
- Temperature sensing, dual throttle with plausibility check, and user
  digital IO (`hw.temperatures`, `hw.throttle`, `hw.digital_in/out`)
- Graph-owned variables (`var.bool/var.float/var.current` + `var` shell),
  parameter-as-input, default node instance names
- Encoder/control timebase sync + angle extrapolation: killed the
  speed-dependent commutation "crackle" (encoder and FOC ran on independent
  clocks; the consumed angle stalled then caught up in speed-proportional
  steps). On-target instruments that found it are permanent: spike event
  recorder (`spikes`), encoder linearity trace (`enc_trace`), per-domain
  rate telemetry (`hz_*`)
- Bench builds default to Release — at `-O0` the CPU cannot service the
  control ISR load (`hz_app_loop` collapses to <100 Hz)
- DC-microgrid converters, first step: HostSim `dcdc` plant mode runs one
  3-phase power stage as three independent phase→DC-bus converters
  (`scenarios/dcdc_3bus.json`) or with all legs paralleled into one shared
  bus (`dcdc_parallel.json`), via averaged ngspice netlists behind the
  `IPlant` seam. Still open: switched (non-averaged) netlists, a fast ODE
  DC-bus plant for `--live` speed, and 2+1 split topologies
- Multi-converter simulation, first step: concurrent `host_sim` instances
  exchange CAN frames over a shared simulated bus (localhost TCP bridge,
  `--can-bridge-listen` / `--can-bridge-connect`), demonstrated by the
  one-graph two-role `Assets/Examples/can_bus_demo.json`. Still open: coupled
  multi-instance plants and Windows support for the bridge

Next up, roughly in priority order:

- Current-loop tuning from measured motor parameters: run the R/L
  calibrators, compute PI gains for a target bandwidth, slew-limit the
  current references (the `control.slew` node exists, unwired)
- ngspice plant backend beyond the experimental RL/PMSM/dcdc netlists: switched
  device models, Gen6-oriented netlist templates
- Coupled multi-instance plants: several converters acting on one electrical
  model — a 5-phase motor driven by two 3-phase inverters, or a microgrid
  AFE -> DC/DC -> output chain; plus a Windows port of the CAN bridge
- 5-phase (and N-phase) machine model behind the same plant seam
- Sensorless (observer-based) angle path for high-speed operation
- Zip-based project format: a library that packages project assets (node
  templates as folders with `index.json` + separate `.cpp`/`.h` files, no
  inline code) into a renamed zip
- Node library expansion: CAN bus (CAN1/CAN2)
- NodeGUI: node create/delete palette, emit/flash actions, live telemetry
- Safety: compare against HARA/TARA/SWAD, verify base-image safety subsystems,
  then bring the docs in line
- Full dyno validation
