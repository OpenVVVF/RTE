# Gen7 OpenVVVF Inverter — Security Review

Date: 2026-11-08
Scope: static source review of this workspace (Gen7 main + coprocessor firmware,
InverterProtocol, RTEAutomation/RTECLI/MCP host tooling, codegen). Gen6 shares
most of the relevant design. No dynamic fuzzing was performed and hardware was
offline. Findings assume default configuration.

## System overview and trust boundaries

```
Host PC (rte / RTE Studio / any app)
   │ USB
   ├─ CDC port 0 "bridge"  ── raw bytes ──► USART3 ──► H7 command shell
   ├─ CDC port 1 "control" ── text cmds ──► G4 coprocessor
   │                                          │ BOOTSEL/RESET pins, PWR1/PWR2
   │                                          ▼
   │                                     STM32H723 main MCU (motor control)
   │                                          │
   └─ (also) SWD / ROM bootloader              ├─ CAN bus 1/2 (IVP protocol)
      (unsigned flash R/W)                     └─ I2C sensors, FRAM config store
```

Attack surfaces: physical USB access (or a compromised host PC), the CAN bus,
anyone who can supply a graph file to the codegen/build pipeline, and anyone
who can run `rte mcp`-consuming agents.

## Findings

### V1 — Unauthenticated USB control port allows arbitrary firmware flash (Critical)

`Images/Gen7FW/CoProcessor/USB_Device/App/usbd_cdc_if.c:78` accepts the
plain-text commands `BOOTLOADER`, `APP`, `RESET`, `STATUS` on the control CDC
port with no authentication.

- `BOOTLOADER` reconfigures USART3 to 460800 8E1 and drives BOOTSEL high while
  pulsing reset (`reset_main`, `usbd_cdc_if.c:316`), putting the H7 in its ROM
  UART bootloader.
- The host can then write arbitrary firmware to flash over the same USB bridge —
  exactly what `Source/RTEAutomation/src/Flasher.cpp` does with
  `STM32_Programmer_CLI -c port=<bridge> br=460800 -d fw.bin 0x08000000`.
- The G4 coprocessor itself is flashable over USB DFU (system bootloader,
  `Flasher.cpp` `port=usb1`) — also unsigned.

There is no firmware signature, secure boot, or anti-rollback anywhere in the
chain. One USB plug-in = full device takeover, including malicious motor-control
firmware on a high-voltage drive.

### V2 — Unauthenticated command console with physical actuation (Critical)

Everything on the bridge port reaches `CommandShell` → `CommandManager`
(`Images/Gen7FW/MainProcessor/Src/Inverter/Control/CommandShell.cpp`) with zero
authentication or arming requirement. Notable commands:

- `control start/stop` — main motor control (graph actuation); `foc start <iq>`
  — raw current injection test mode.
- `gatepwr` / `gaterst` — literally documented "FAULT INJECTION: gate-driver
  power rail … bypasses fault manager" (`SystemCommands.cpp:181-198`).
- `reboot` — remote reset mid-operation.
- `config set/get/save/delete…` — arbitrary FRAM writes (see V7).
- `can send` — arbitrary CAN frame injection (`CanCommands.cpp`).
- Calibration writes, encoder bounds, motor config, fault clearing
  (`fault clear` re-arms gate power after a trip).

The shell parser itself is memory-safe (bounded line/token buffers, argument
range checks, overflow discards) — this is purely an auth/authorization gap.

### V3 — CAN session: unauthenticated, hijackable, auth not implemented (High)

`Images/Gen7FW/MainProcessor/Src/Inverter/Drivers/CAN/CanSession.cpp`:

- Any CAN node can send `IVP_MSG_HELLO` and attach; `IVP_MSG_CAP_REQ` grants are
  gated only by KV config flags (`Can.Proto.AllowCmd`, default 0).
- The protocol reserves `IVP_MSG_AUTH_REQ/RSP` ("future password gate",
  `Lib/InverterProtocol/include/inverter_protocol/protocol.h:47`) but it is not
  implemented; `grantAllowed()` says "the future password/token check plugs in
  here. v1: KV allow mask is the whole policy."
- Session hijack: a second `HELLO` from any node resets `m_grants` and takes
  over the session (or `DETACH` kicks the legitimate host) — trivial DoS or
  man-in-the-middle of the command channel.
- Once `Can.Proto.AllowCmd` is enabled, any bus node gets the full V2 command
  set remotely (motor start, config writes…). No per-node identity is checked;
  packets are validated only by CRC16 (integrity against noise, not
  authenticity).

### V4 — Firmware update paths accept any image (High)

- Both update paths (H7 ROM UART bootloader, G4 USB DFU) accept any image —
  an attacker with USB access can flash malicious firmware (same as V1).

### V5 — Safety status frames are spoofable (Medium)

G474 safety reports (`!SF1…`, 20-byte line, CRC8) travel over the *same* USART3
that carries host command bytes. `CoprocessorFaults::consumeLine` runs before
command dispatch (`CommandShell.cpp:156`), so anyone with bridge access can
inject frames (`Lib/SafetyFaultLink/src/safety_fault_wire.c`). The CRC8 is
unkeyed — trivially recomputed.

Impact is limited by design: the header states "the G474 remains the authority
for its own latch and gate-power switch" (`CoprocessorFaults.h`), so this
spoofing cannot directly re-enable tripped hardware power. But it does control
the H7's view of safety state: telemetry, `fresh()` gating, and the decision to
run the power-recovery sequence in `fault clear` (`FaultCommands.cpp:274`).
A spoofed "faults=none, state=ARMED" frame is accepted. Defense-in-depth gap in
a safety chain.

### V6 — Codegen C++ injection via unescaped string parameters (Medium)

`Lib/InverterCodegen/src/CodeGenerator.cpp:288`:

```cpp
return "\"" + value + "\"";
```

String parameters from graph JSON are emitted into generated C++ without
escaping. A string containing `"`, `\`, or a newline breaks out of the literal
and injects arbitrary C++ into the built firmware. (Config-node keys reject
quotes — `ConfigNodeKey` — but general string parameters do not.) A malicious
or malformed `.json` graph is thus a firmware code-injection vector; graphs
should be treated as trusted code today, and escaping added regardless.

### V7 — Persistent config tampering via FRAM KV writes (Medium)

`config set` falls back to the raw KV store for any key not in the generated
registries and flushes to FRAM immediately (`ControlCommands.cpp:181-201`).
An attacker with one-time console access can persist across reboots:

- `Can.Proto.En=1`, `Can.Proto.AllowCmd=1` — turn the device into a remotely
  commandable node on the CAN bus (combines with V3).
- `Hw.Thr*` thermal thresholds, `Motor.*` type/phase-swap, calibration keys.

No allowlist, no unlock command, no distinction between "tuning" and
"security-relevant" keys.

### V8 — Denial of service (Low–Medium)

- USB `RESET`/`APP` — remote reboot at any time, including mid-run.
- `gatepwr 0` — kills the gate-driver rail bypassing the fault manager.
- CAN `HELLO`/`DETACH` spam — repeated session takeover; garbage packet floods
  (counters only; parser is safe but the session can be permanently disrupted).

### V9 — Information disclosure (Low)

`STATUS` (USB control port) reports safety state, fault latches, trip inputs,
power status; telemetry and `build_info` expose the full calibration/control
state and graph manifest. Relevant if the device sits on a shared bus or the
host is untrusted.

## Gen6 note

Gen6 uses an MCP2221A USB-GPIO adapter to drive BOOT/RESET — any local process
that can open the adapter can do the same as V1 (README installs a udev rule;
group membership is the only gate). Same unsigned-flash conclusion applies.

## What is done well

- Firmware parsers are careful: IVP packet parser bounds-checks every walk,
  CRC16 verified; safety wire decode is strict, length-validated.
- Shell input handling is overflow-safe with truncation rejection; argument
  values are range-checked; no format-string sinks found.
- Host tooling uses exec with argument vectors (no shell injection); firmware
  paths are handled as files.
- RTE Studio's session server binds `QHostAddress::LocalHost` only.
- The coprocessor keeps real safety authority (PWR2 switch, heartbeat,
  hardware DESAT/BREAK), independent of H7 firmware state.

## Recommended remediation (priority order)

1. **Authentication on command channels.** Implement the reserved
   `AUTH_REQ/AUTH_RSP` challenge-response (shared secret / per-device token)
   and require it before `IVP_CAP_COMMANDS` and before the USB console executes
   motor/power/config commands. At minimum, split "monitor" from "actuate" and
   require an explicit arm/unlock for the latter.
2. **Update authentication, keys stay yours (optional).** Verify update
   images with a signature you control (e.g. a first-stage HMAC check) on both
   the H7 and G4 paths. This stops attacker-flashed malware without putting any
   lock on the chip. No Readout Protection — declined by the owner on anti-DRM
   principle; firmware stays fully readable and reflashable.
3. **Safety channel integrity.** Move `!SF1` frames to a dedicated UART pair,
   or add a keyed MAC (the G4 has an RNG; a per-device key suffices) so bridge
   access cannot fabricate safety state.
4. **Escape codegen strings** (and reject control characters) in
   `ParameterValueToCpp`; add a regression test with a quote/backslash string
   parameter.
5. **Gate fault-injection commands** (`gatepwr`, `gaterst`, `foc`) behind a
   compile-time debug flag or a separate lab image.
6. **Config write policy:** allowlist security-relevant keys
   (`Can.Proto.*`, `Hw.Thr*`, `Motor.*`) behind the same unlock; add audit
   logging of config changes.
7. **CAN session hardening:** bind sessions to a claimed node ID, don't let a
   new `HELLO` displace an active session, rate-limit.

## Note on readout protection (declined)

Owner's explicit position: no Readout Protection or flash locks on this device,
on anti-DRM principle. It is an open-source drive; the firmware must stay
readable and reflashable by its owner. This review respects that decision: the
firmware-extraction risk is accepted, and every remediation here is limited to
tamper-evidence and access control that never locks the owner out of the
hardware.

## Threat-model caveat

USB findings need physical access (or a compromised host PC); CAN findings need
bus access. For a lab bench that is acceptable risk to document and accept; for
a deployed drive (robot, vehicle, industrial line) V1–V4 are practical attack
paths with physical-safety consequences and should be treated as release
blockers.
