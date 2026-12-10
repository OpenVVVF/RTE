# Agent guidance for RTE

This repository includes an MCP server in `Source/RTECLI/src/Main.cpp` (`rte mcp`),
backed by RTE Studio's live session in `Source/NodeGUI/src/runtime/LocalSessionServer.cpp`.
Read `MCP_AGENT_SETUP.md` before configuring or using it. Build the current `rte`
and `RTEStudio` binaries before testing changes; an old installed binary can hide
source changes.

## Keep firmware and MCP compatible

When changing inverter or coprocessor firmware, check its host-facing contract
before calling the change done. The generic `rte_device_command` and
`rte_device_command_response` tools send arbitrary command text. The
`rte_device_commands` catalog is discovered from the running main firmware's
`help` output, so new registered commands need no new MCP tool **if the help
format stays compatible**. Numeric and string telemetry are discovered from
received frames; generated Gen7 firmware also announces a graph and signal
manifest. New signal names can be requested without adding a host tool.

For motor operation, `control start` is the main RTE graph motor control.
`foc start <iq_a> [id_a]` invokes the base image's native FOC diagnostic for
internal testing. Keep this distinction explicit in firmware help, Studio
console responses, MCP guidance, and documentation.

The following behavior is coupled to firmware and needs a coordinated host
change and test when its contract changes:

- Command names, argument semantics, and `help` line format: command registry
  and `CommandManager::printHelp()` in the main image; MCP command discovery
  and its parser in `Source/RTECLI/src/Main.cpp`.
- Telemetry frame IDs, encoding, framing, or UART mode: `Lib/InverterProtocol`,
  the main image, the coprocessor bridge, and the Studio receive path.
- Build manifest format and control/fault signal names: generated build info,
  main firmware publishers, Studio's catalog/status endpoint, and MCP clients.
- FOC signal names: Studio's FOC plot and snapshot preset, plus the MCP trend
  tool's default FOC selection. Explicit signal lists continue to use runtime
  names.
- Generated control lifecycle: the TIM1 ISR remains active for measurement and
  telemetry while generated actuation is idle or faulted. Firmware publishes
  `tim_isr_running` and `control_outputs_enabled` separately from
  `control_state`; Studio uses ISR state with the
  manifest's `tim_isr` domain to distinguish live monitoring from an actually
  stopped ISR. Legacy FOC publishes `foc_running` at transitions; keep these
  publishers and Studio's reporting mapping aligned.
- `spikes` command or capture text: the main recorder and the MCP
  `rte_spike_capture` parser, including its assumed sample count and rate.
- Bridge control commands, USB port identity, bootloader entry, or flash
  settings: coprocessor firmware and `Source/RTEAutomation` flashing/mode code.

For those changes, update the matching host code, `MCP_AGENT_SETUP.md` and
`docs/automation-backend.md` as needed, and the relevant integration tests.
Build the host tools and run
`ctest --test-dir build --output-on-failure -R 'RTECLI_mcp_flash_integration|RteCli|RTEStudio_session_stale'`.
Check `rte_device_commands`, `rte_signal_info`, `rte_build_info`, and the
affected specialized tool against a connected device when hardware is
available. The simulated-port tests do not prove compatibility with a newly
flashed image. Document which main or coprocessor image must be reflashed.

The MCP server and Studio CLI expose the same host actions; keep manual
routes in Studio available when adding an MCP action.

## Keep agent responses bounded

Prefer exact signal lists, filters, snapshots, and `rte_device_trends` before
requesting raw telemetry histories. Keep telemetry, catalog, graph, console,
and raw-history pagination and limits intact when their contracts change.
Large raw datasets belong in `rte_device_history_export` CSV files for local
numeric analysis. MCP responses above 32 KiB are intentionally withheld; do
not bypass that guard or repeat a completed hardware action to obtain discarded
details. If a new host or firmware feature can return an unbounded collection,
add compact defaults, server-side filtering or pagination, an equivalent
manual `rte tool` route, and integration coverage.


## Hardware state changes are human-only

Never make irreversible hardware changes without explicit human confirmation:
STM32 option bytes (Readout Protection/RDP, WRP, PCROP, BOOT options), fuses,
one-time-programmable memory, and bootloader lifecycle states. RDP level 2 in
particular permanently disables debug access and cannot be undone — it has
already cost this project one board. Firmware flashing through `rte flash` /
`Flasher` is normal work; writing option bytes is never agent work. The
Flasher refuses option-byte arguments by design — do not bypass it by invoking
STM32_Programmer_CLI (or any other programmer) directly.
