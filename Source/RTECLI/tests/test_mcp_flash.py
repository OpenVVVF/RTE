#!/usr/bin/env python3
"""Exercise MCP discovery and Gen7 flash control without attached hardware."""

import json
import binascii
import math
import random
import os
import pathlib
import pty
import socketserver
import struct
import subprocess
import sys
import tempfile
import threading
import time


def request(server, ident, method, params=None):
    message = {"jsonrpc": "2.0", "id": ident, "method": method}
    if params is not None:
        message["params"] = params
    server.stdin.write(json.dumps(message) + "\n")
    server.stdin.flush()
    answer = json.loads(server.stdout.readline())
    assert answer["id"] == ident, answer
    assert "error" not in answer, answer
    return answer["result"]


def main():
    executable = pathlib.Path(sys.argv[1]).resolve()
    workspace = pathlib.Path(sys.argv[2]).resolve()
    with tempfile.TemporaryDirectory() as directory:
        root = pathlib.Path(directory)
        by_id = root / "by-id"
        by_id.mkdir()
        bridge_master, bridge_slave = pty.openpty()
        control_master, control_slave = pty.openpty()
        bridge = by_id / "usb-OpenVVVF_Test-if00"
        control = by_id / "usb-OpenVVVF_Test-if02"
        bridge.symlink_to(os.ttyname(bridge_slave))
        control.symlink_to(os.ttyname(control_slave))
        received = []
        bridge_mode = ["APP_8N1"]
        stop = threading.Event()

        def control_worker():
            pending = b""
            while not stop.is_set():
                try:
                    chunk = os.read(control_master, 256)
                except OSError:
                    continue
                pending += chunk
                while b"\n" in pending:
                    line, pending = pending.split(b"\n", 1)
                    command = line.strip().decode("ascii")
                    received.append(command)
                    if command == "STATUS":
                        response = ("STATUS BOOTSEL=0 RESET=1 UART_MODE="
                                    + bridge_mode[0]
                                    + (" UART_BAUD=460800" if bridge_mode[0] == "BOOT_8E1"
                                       else " UART_BAUD=921600")
                                    + " UART_ERRORS=0 RX_DROPPED=0 TX_DROPPED=0\r\n")
                    else:
                        if command == "BOOTLOADER":
                            bridge_mode[0] = "BOOT_8E1"
                        elif command == "APP":
                            bridge_mode[0] = "APP_8N1"
                        response = command + " OK\r\n"
                    os.write(control_master, response.encode("ascii"))

        worker = threading.Thread(target=control_worker, daemon=True)
        worker.start()
        firmware = root / "main.bin"
        firmware.write_bytes((0x20010000).to_bytes(4, "little")
                             + (0x08001235).to_bytes(4, "little") + b"\xff" * 8)
        failing_firmware = root / "fail.bin"
        failing_firmware.write_bytes(firmware.read_bytes())
        c2000_firmware = root / "F28379D.out"
        c2000_firmware.write_bytes(b"test-c2000-image")
        c2000_connection = root / "F28379D.ccxml"
        c2000_connection.write_text("<configurations/>\n")
        log = root / "programmer.jsonl"
        programmer = root / "STM32_Programmer_CLI"
        programmer.write_text("#!/usr/bin/env python3\n"
                              "import json, os, sys\n"
                              "with open(os.environ['RTE_TEST_PROGRAMMER_LOG'], 'a') as f:\n"
                              "    f.write(json.dumps(sys.argv[1:]) + '\\n')\n"
                              "if '-d' in sys.argv:\n"
                              "    for percent in range(101):\n"
                              "        print(f'{percent}% ' + 'A5' * 1024)\n"
                              "if any('fail.bin' in arg for arg in sys.argv):\n"
                              "    print('Error: simulated programmer failure ' + 'E7' * 4096)\n"
                              "    print('cleanup complete')\n"
                              "    sys.exit(1)\n"
                              "print('verified 100%')\n"
                              "sys.exit(0)\n")
        programmer.chmod(0o755)
        env = dict(os.environ, RTE_SERIAL_BY_ID_DIR=str(by_id),
                   RTE_TEST_PROGRAMMER_LOG=str(log))

        class SessionHandler(socketserver.StreamRequestHandler):
            def handle(self):
                message = json.loads(self.rfile.readline())
                assert message["token"] == "test-token"
                method = message["method"]
                if method == "device.telemetry":
                    if not self.server.freeze_frames:
                        self.server.good_frames += 10
                    bulk = {f"zz_bulk_{index:03d}": float(index) for index in range(120)}
                    bulk_status = {name: {"state": "live", "fresh": True, "age_s": 0.1}
                                   for name in bulk}
                    value = {"signals": {"phase_current_a": 1.25, "dc_bus_v": 48.0,
                                         "stopped_current_a": None, **bulk},
                             "strings": {"state": "idle"}, "rx_hz": 200.0,
                             "good_frames": self.server.good_frames,
                             "signal_status": {
                                 "phase_current_a": {"state": "live", "fresh": True,
                                                     "age_s": 0.1},
                                 "dc_bus_v": {"state": "live", "fresh": True,
                                              "age_s": 0.1},
                                 "state": {"state": "live", "fresh": True,
                                           "age_s": 0.1},
                                 "stopped_current_a": {"state": "stopped_reporting",
                                                       "fresh": False, "age_s": 3.0},
                                 **bulk_status},
                             "groups": {"current_sensor": {"phase_current_a": 1.25},
                                        "bulk": bulk},
                             "stopped_signals": ["stopped_current_a"],
                             "last_known_values": {"stopped_current_a": 4.5}}
                elif method == "device.build_info":
                    value = {"available": True, "source": "running firmware telemetry",
                             "reason": "", "manifest": {
                                 "verified": True, "graph": "foc_demo",
                                 "graph_hash": "deadbeef",
                                 "nodes": [{"id": "foc", "type": "Control.FOC"}],
                                 "signals": [{"name": "phase_current_a"}]}}
                elif method == "device.catalog":
                    requested = message["params"].get("signal", "")
                    catalog = [{"name": "phase_current_a", "state": "live", "unit": "A",
                                "source_node": "current_sensor"}]
                    catalog += [{"name": f"zz_bulk_{index:03d}", "state": "live",
                                 "unit": "", "source_node": "bulk"}
                                for index in range(120)]
                    if requested:
                        catalog = [entry for entry in catalog if entry["name"] == requested]
                    filter_text = message["params"].get("filter", "").lower()
                    if filter_text:
                        catalog = [entry for entry in catalog
                                   if filter_text in json.dumps(entry).lower()]
                    value = {"build_verified": True,
                             "signals": catalog,
                             "state": "not_in_build" if requested == "missing_signal" else "live"}
                elif method == "device.control_status":
                    value = {"fresh": True, "state": "idle", "fault_names": "none",
                             "pwm_moe": 0, "gate_ready": 1}
                elif method == "device.snapshot":
                    value = {"bundle": "foc", "values": {"phase_current_a": {
                        "value": 1.25, "kind": "number", "fresh": True, "age_s": 0.1}},
                        "missing": [], "frame_age_s": 0.1}
                elif method == "device.histories":
                    def history_for(key):
                        if key == "analysis_ramp":
                            return [{"time_s": i / 80, "value": 1 + 2 * i / 80}
                                    for i in range(401)]
                        if key == "analysis_ramp_copy":
                            return [{"time_s": i / 80, "value": 2 + 4 * i / 80}
                                    for i in range(401)]
                        if key == "analysis_osc":
                            return [{"time_s": i / 80,
                                     "value": 3 * math.sin(4 * math.pi * i / 80)}
                                    for i in range(401)]
                        if key == "analysis_spike":
                            return [{"time_s": i / 80, "value": 20 if i == 200 else 0}
                                    for i in range(401)]
                        if key == "analysis_step":
                            return [{"time_s": i / 80, "value": 0 if i < 200 else 10}
                                    for i in range(401)]
                        if key == "analysis_constant":
                            return [{"time_s": i / 80, "value": 7}
                                    for i in range(401)]
                        if key == "analysis_noise":
                            rng = random.Random(42)
                            return [{"time_s": i / 80, "value": rng.gauss(0, 1)}
                                    for i in range(401)]
                        if key == "analysis_irregular":
                            times = [i / 100 for i in range(101)] + [4, 4.3, 4.6, 5]
                            return [{"time_s": t, "value": 1 + 2 * t} for t in times]
                        if key == "analysis_invalid":
                            return ([{"time_s": 0.0, "value": None}]
                                    + [{"time_s": i / 80, "value": 1 + 2 * i / 80}
                                       for i in range(401)])
                        if key == "analysis_all_invalid":
                            return [{"time_s": 5.0, "value": None}]
                        if key == "analysis_single":
                            return [{"time_s": 5.0, "value": 3.0}]
                        if key == "analysis_stopped":
                            return []
                        if key == "analysis_stopped_recent":
                            return [{"time_s": i / 80, "value": i / 80}
                                    for i in range(401)]
                        if key == "analysis_reset":
                            return ([{"time_s": i / 80, "value": 100}
                                     for i in range(401)]
                                    + [{"time_s": i / 80, "value": 2}
                                       for i in range(81)])
                        return [{"time_s": 0.0, "value": 0.0},
                                {"time_s": 0.5, "value": 1.25},
                                {"time_s": 1.0, "value": 0.5}]
                    analyzed_series = any(key.startswith("analysis_")
                                          for key in message["params"]["signals"])
                    value = {"series": {key: history_for(key)
                                        for key in message["params"]["signals"]},
                             "missing": [], "window_end_s": 5.0 if analyzed_series else 1.0,
                             "window_s":
                             message["params"].get("window_s", 1.0),
                             "signal_status": {key: {"state": "stopped_reporting",
                                                     "fresh": False, "age_s": 3.0}
                                               for key in message["params"]["signals"]
                                               if key in ("analysis_stopped",
                                                          "analysis_stopped_recent")}}
                elif method == "device.status":
                    value = {"connected": self.server.connected, "device_port": str(bridge),
                             "transport": self.server.transport, "suspended": False,
                             "responding": self.server.connected}
                elif method == "device.retention":
                    value = {"numeric_budget_bytes": 1000000,
                             "retained_numeric_samples": 6,
                             "estimated_numeric_bytes": 48,
                             "archive_generation": 0, "session_epoch": 1}
                elif method == "device.session_history_page":
                    params = message["params"]
                    offset = params.get("offset", 0)
                    limit = params.get("limit", 200)
                    if params["signal"] == "long_signal":
                        samples = [{"time_s": i * 0.005, "value": i * 0.125}
                                   for i in range(2505)]
                    else:
                        samples = [{"time_s": t, "value": v}
                                   for t, v in ((0.0, 0.0), (0.5, 1.25), (1.0, 0.5))]
                    if params.get("tail"):
                        offset = max(0, len(samples) - limit)
                    page = samples[offset:offset + limit]
                    value = {"signal": params["signal"], "samples": page,
                             "offset": offset, "total": len(samples),
                             "next_offset": offset + len(page)
                                            if offset + len(page) < len(samples) else None,
                             "archive_generation": 0, "session_epoch": 1,
                             "status": {"state": "live", "fresh": True}}
                elif method in ("device.history", "device.string_history"):
                    value = {"signal": message["params"]["signal"],
                             "samples": [{"time_s": 0.1,
                                          "value": "idle" if method == "device.string_history" else 1.25}]}
                elif method == "device.command":
                    self.server.commands.append(message["params"]["command"])
                    self.server.command_sources.append(message["params"].get("source"))
                    value = {"sent": True, "command": self.server.commands[-1],
                             "console_since": 4}
                elif method == "device.console":
                    lines = [{"seq": 5, "text": "[MCP] sent"}]
                    if self.server.commands and self.server.commands[-1] == "help":
                        lines += [
                            {"seq": 6, "text": "[SHELL] === Command Reference "
                                               + ("(3 commands)" if self.server.incomplete_help
                                                  else "(2 commands)") + " ==="},
                            {"seq": 7, "text": "[SHELL] help                        - List commands"},
                            {"seq": 8, "text": "[SHELL] freq     <hz>            - Set frequency"},
                            {"seq": 9, "text": "[SHELL]         hz:0.0-100.0 Hz"},
                            {"seq": 10, "text": "[SHELL] ========================="},
                        ]
                    elif self.server.commands and self.server.commands[-1] == "spikes":
                        lines.append({"seq": 6, "text":
                                      ("[SHELL] spikes: capture #1 (* = trigger), 64 samples @ 2500 Hz clock_hz=550000000 format=2"
                                       if getattr(self.server, "spike_v2", False) else
                                       "[SHELL] spikes: capture #1 (* = trigger), 64 samples @ 5 kHz")})
                        for index in range(64):
                            marker = "*" if index == 47 else " "
                            lines.append({"seq": index + 7, "text":
                                f"[SHELL] spk{marker}{index:02d} t=100 iu={index / 10:.1f} "
                                f"iv={index / 20:.1f} ang={index:.1f} dang=+1.00 "
                                "du=10.0 dv=20.0 dw=30.0 sin=123 cos=456" +
                                (f" tc={(0xfff00000 + index * 220000) & 0xffffffff}"
                                 if getattr(self.server, "spike_v2", False) else "")})
                    elif self.server.commands and self.server.commands[-1] != "silent":
                        lines.append({"seq": 6, "text": "OK: " + self.server.commands[-1]})
                    value = {"lines": lines if self.server.commands else [],
                             "latest_seq": lines[-1]["seq"]}
                elif method == "automation.activity":
                    self.server.activities.append(message["params"])
                    value = {"recorded": True}
                else:
                    value = {"connected": True, "device_port": "mock"}
                self.wfile.write((json.dumps({"ok": True, "result": value}) + "\n").encode())

        session_server = socketserver.ThreadingTCPServer(("127.0.0.1", 0), SessionHandler)
        session_server.daemon_threads = True
        session_server.commands = []
        session_server.command_sources = []
        session_server.activities = []
        session_server.good_frames = 100
        session_server.freeze_frames = False
        session_server.connected = True
        session_server.transport = "serial"
        session_server.incomplete_help = False
        session_worker = threading.Thread(target=session_server.serve_forever, daemon=True)
        session_worker.start()
        descriptor = root / "session.json"
        descriptor.write_text(json.dumps({"version": 1, "app": "RTE Studio",
                         "host": "127.0.0.1", "port": session_server.server_address[1],
                         "token": "test-token", "pid": 1}))
        server = subprocess.Popen([str(executable), "mcp", "--workspace", str(workspace),
                                   "--session", str(descriptor)],
                                  stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                  stderr=subprocess.PIPE, text=True, env=env)
        try:
            info = request(server, 1, "initialize", {"protocolVersion": "2025-03-26",
                     "capabilities": {}, "clientInfo": {"name": "test", "version": "1"}})
            assert "tools" in info["capabilities"], info
            names = {tool["name"] for tool in request(server, 2, "tools/list")["tools"]}
            definitions = {tool["name"]: tool for tool in request(server, 17, "tools/list")["tools"]}
            assert "not correctly implemented" in definitions["rte_sim"]["description"]
            assert "main RTE graph motor control" in definitions["rte_device_commands"]["description"]
            assert "internal test native diagnostic" in definitions["rte_device_commands"]["description"]
            for tool in definitions.values():
                assert isinstance(tool["inputSchema"]["properties"], dict), tool["name"]
            for name in ("rte_flash", "rte_device_telemetry", "rte_device_signal",
                         "rte_device_history", "rte_device_string_history",
                         "rte_device_command_response", "rte_device_mode",
                         "rte_build_info", "rte_signal_info", "rte_control_status",
                         "rte_device_histories", "rte_device_trends",
                         "rte_device_session_history", "rte_device_retention",
                         "rte_device_snapshot", "rte_device_history_export",
                         "rte_spike_capture",
                         "rte_device_commands"):
                assert name in names, name
            assert definitions["rte_device_history"]["inputSchema"]["properties"]["limit"]["maximum"] == 400
            assert definitions["rte_device_console"]["inputSchema"]["properties"]["lines"]["maximum"] == 100
            assert "filter" in definitions["rte_device_telemetry"]["inputSchema"]["properties"]
            resources = request(server, 11, "resources/list")["resources"]
            assert any(item["uri"] == "rte://workspace/Assets/Examples/foc_demo.json"
                       for item in resources), resources
            graph = request(server, 12, "resources/read",
                            {"uri": "rte://workspace/Assets/Examples/foc_demo.json"})
            assert graph["response_withheld"], graph
            assert graph["contents"][0]["mimeType"] == "text/plain", graph
            assert graph["estimated_tokens"] > 8000, graph
            graph_query = request(server, 35, "tools/call", {"name": "rte_graph_read",
                                  "arguments": {"graph": "Assets/Examples/foc_demo.json"}})
            assert not graph_query.get("isError"), graph_query
            assert graph_query["structuredContent"]["section"] == "summary", graph_query
            assert "counts" in graph_query["structuredContent"], graph_query
            assert "inlineCode" not in json.dumps(graph_query), graph_query
            assert len(json.dumps(graph_query)) < 32768, graph_query
            invalid = request(server, 13, "tools/call", {"name": "rte_flash",
                              "arguments": {"firmware": str(firmware), "target": "invalid"}})
            assert invalid["isError"], invalid
            assert [entry["action"] for entry in session_server.activities] == [
                "resources/read", "rte_graph_read", "rte_graph_read"]
            ports = request(server, 3, "tools/call", {"name": "rte_bridge_ports",
                            "arguments": {}})
            assert str(bridge) in ports["content"][0]["text"], ports
            result = request(server, 4, "tools/call", {"name": "rte_flash",
                             "arguments": {"firmware": str(firmware),
                                           "serial": str(bridge),
                                           "programmer": str(programmer)}})
            assert not result.get("isError"), result
            assert result["structuredContent"]["success"], result
            assert result["structuredContent"]["target"] == "main", result
            assert result["content"][0]["text"] == "Firmware flash succeeded.", result
            assert len(json.dumps(result)) < 512, result
            assert received == ["BOOTLOADER", "APP"], received
            main_args = json.loads(log.read_text().splitlines()[0])
            assert "port=" + str(bridge) in main_args, main_args
            assert "br=460800" in main_args and "P=EVEN" in main_args, main_args
            coproc = request(server, 5, "tools/call", {"name": "rte_flash",
                              "arguments": {"firmware": str(firmware), "target": "coproc",
                                            "programmer": str(programmer)}})
            assert not coproc.get("isError"), coproc
            assert coproc["structuredContent"]["target"] == "coproc", coproc
            assert coproc["content"][0]["text"] == "Firmware flash succeeded.", coproc
            assert len(json.dumps(coproc)) < 512, coproc
            calls = [json.loads(line) for line in log.read_text().splitlines()]
            assert ["-c", "port=usb1", "-g", "0x08001235"] == calls[-1], calls
            assert "0x08000000" in calls[-2], calls
            c2000 = request(server, 20, "tools/call", {"name": "rte_flash",
                              "arguments": {"firmware": str(c2000_firmware),
                                            "target": "c2000",
                                            "programmer": str(programmer),
                                            "connection": str(c2000_connection)}})
            assert not c2000.get("isError"), c2000
            assert c2000["structuredContent"]["target"] == "c2000", c2000
            c2000_args = json.loads(log.read_text().splitlines()[-1])
            assert c2000_args == ["-c", str(c2000_connection), "-e", "-f", "-v",
                                  "-r", "0", str(c2000_firmware)], c2000_args
            failed = request(server, 14, "tools/call", {"name": "rte_flash",
                             "arguments": {"firmware": str(failing_firmware),
                                           "serial": str(bridge),
                                           "programmer": str(programmer), "attempts": 2}})
            assert failed.get("isError"), failed
            assert not failed["structuredContent"]["success"], failed
            assert "simulated programmer failure" in failed["structuredContent"]["error"], failed
            assert "cleanup complete" not in failed["structuredContent"]["error"], failed
            assert "A5A5A5" not in json.dumps(failed), failed
            assert len(json.dumps(failed)) < 4096, failed
            assert received[-3:] == ["BOOTLOADER", "BOOTLOADER", "APP"], received
            telemetry = request(server, 6, "tools/call", {"name": "rte_device_telemetry",
                                "arguments": {}})
            assert '"phase_current_a": 1.25' in telemetry["content"][0]["text"], telemetry
            assert telemetry["structuredContent"]["signals"]["stopped_current_a"] is None
            assert telemetry["structuredContent"]["last_known_values"]["stopped_current_a"] == 4.5
            assert telemetry["structuredContent"]["returned"] == 50, telemetry
            assert telemetry["structuredContent"]["matching"] == 124, telemetry
            assert telemetry["structuredContent"]["has_more"], telemetry
            assert telemetry["structuredContent"]["next_offset"] == 50, telemetry
            assert "groups" not in telemetry["structuredContent"], telemetry
            assert len(json.dumps(telemetry)) < 32768, telemetry
            selected_telemetry = request(server, 36, "tools/call", {
                "name": "rte_device_telemetry",
                "arguments": {"signals": ["phase_current_a", "state"],
                              "include_status": False, "include_groups": True}})
            selected = selected_telemetry["structuredContent"]
            assert selected["returned"] == 2 and selected["returned_values"] == 2, selected
            assert "signal_status" not in selected, selected
            assert selected["groups"]["current_sensor"]["phase_current_a"] == 1.25, selected
            signal = request(server, 7, "tools/call", {"name": "rte_device_signal",
                             "arguments": {"signal": "state"}})
            assert '"idle"' in signal["content"][0]["text"], signal
            stopped_signal = request(server, 32, "tools/call", {
                "name": "rte_device_signal", "arguments": {"signal": "stopped_current_a"}})
            assert stopped_signal["structuredContent"]["value"] is None
            assert stopped_signal["structuredContent"]["last_value"] == 4.5
            assert stopped_signal["structuredContent"]["state"] == "stopped_reporting"
            stopped_cli = subprocess.run(
                [str(executable), "--format", "json", "device", "signal",
                 "--session", str(descriptor), "--signal", "stopped_current_a"],
                capture_output=True, text=True, env=env, check=True, timeout=5)
            stopped_cli_value = json.loads(stopped_cli.stdout)["events"][0]["result"]
            assert stopped_cli_value["value"] is None, stopped_cli_value
            assert stopped_cli_value["status"]["state"] == "stopped_reporting"
            missing_signal = request(server, 28, "tools/call", {"name": "rte_device_signal",
                                     "arguments": {"signal": "missing_signal"}})
            assert missing_signal["isError"], missing_signal
            assert missing_signal["structuredContent"]["code"] == "not_in_build"
            history = request(server, 8, "tools/call", {"name": "rte_device_history",
                              "arguments": {"signal": "phase_current_a", "limit": 10}})
            assert '"time_s": 0.1' in history["content"][0]["text"], history
            session_history = request(server, 48, "tools/call", {
                "name": "rte_device_session_history",
                "arguments": {"signal": "phase_current_a", "offset": 1, "limit": 1}})
            assert session_history["structuredContent"]["samples"][0]["value"] == 1.25
            assert session_history["structuredContent"]["next_offset"] == 2
            retention = request(server, 49, "tools/call", {
                "name": "rte_device_retention", "arguments": {}})
            assert retention["structuredContent"]["numeric_budget_bytes"] == 1000000
            strings = request(server, 10, "tools/call", {"name": "rte_device_string_history",
                              "arguments": {"signal": "state", "limit": 10}})
            assert '"idle"' in strings["content"][0]["text"], strings
            build_info = request(server, 20, "tools/call", {"name": "rte_build_info",
                                 "arguments": {}})
            assert build_info["structuredContent"]["identity"]["graph"] == "foc_demo", build_info
            assert build_info["structuredContent"]["manifest_counts"]["nodes"] == 1, build_info
            catalog = request(server, 21, "tools/call", {"name": "rte_signal_info",
                              "arguments": {"signal": "phase_current_a"}})
            assert catalog["structuredContent"]["signals"][0]["unit"] == "A", catalog
            catalog_page = request(server, 37, "tools/call", {"name": "rte_signal_info",
                                   "arguments": {}})
            assert catalog_page["structuredContent"]["returned"] == 50, catalog_page
            assert catalog_page["structuredContent"]["has_more"], catalog_page
            control_status = request(server, 22, "tools/call", {"name": "rte_control_status",
                                     "arguments": {}})
            assert control_status["structuredContent"]["gate_ready"] == 1, control_status
            snapshot = request(server, 26, "tools/call", {"name": "rte_device_snapshot",
                               "arguments": {"signals": ["phase_current_a"]}})
            assert snapshot["structuredContent"]["values"]["phase_current_a"]["fresh"]
            histories = request(server, 23, "tools/call", {"name": "rte_device_histories",
                                "arguments": {"signals": ["phase_current_a"],
                                              "window_s": 1.0}})
            assert len(histories["structuredContent"]["series"]["phase_current_a"]) == 3
            excessive_histories = request(server, 38, "tools/call", {
                "name": "rte_device_histories",
                "arguments": {"signals": ["a", "b", "c"], "limit": 200}})
            assert excessive_histories["isError"], excessive_histories
            assert "400-sample" in excessive_histories["content"][0]["text"], excessive_histories
            export_path = workspace / "build" / "mcp-test-history.csv"
            exported = request(server, 39, "tools/call", {
                "name": "rte_device_history_export",
                "arguments": {"signals": ["phase_current_a", "dc_bus_v"],
                              "output": "build/mcp-test-history.csv", "limit": 100}})
            assert exported["structuredContent"]["success"], exported
            assert exported["structuredContent"]["total_samples"] == 6, exported
            assert "samples" not in exported["structuredContent"], exported
            assert export_path.read_text().splitlines()[0] == "signal,time_s,value"
            assert len(json.dumps(exported)) < 4096, exported
            paged_export = request(server, 50, "tools/call", {
                "name": "rte_device_history_export",
                "arguments": {"signals": ["long_signal"],
                              "output": "build/mcp-test-long-history.csv"}})
            assert paged_export["structuredContent"]["total_samples"] == 2505
            long_lines = (workspace / "build" / "mcp-test-long-history.csv").read_text().splitlines()
            assert len(long_lines) == 2506, len(long_lines)
            assert long_lines[-1].endswith(",313"), long_lines[-1]
            trends = request(server, 24, "tools/call", {"name": "rte_device_trends",
                             "arguments": {"signals": ["phase_current_a"],
                                           "window_s": 1.0}})
            assert trends["structuredContent"]["metrics"]["phase_current_a"]["rms"] > 0
            assert "phase_current_a" in trends["content"][0]["text"], trends
            analyzed = request(server, 29, "tools/call", {"name": "rte_device_trends",
                               "arguments": {"signals": ["analysis_ramp",
                                                         "analysis_ramp_copy",
                                                         "analysis_osc", "analysis_spike"],
                                             "window_s": 5.0}})
            metrics = analyzed["structuredContent"]["metrics"]
            assert metrics["analysis_ramp"]["pattern"] == "rising", metrics
            assert abs(metrics["analysis_ramp"]["slope_per_s"] - 2.0) < 0.01, metrics
            assert metrics["analysis_osc"]["pattern"] == "oscillating", metrics
            assert 1.5 < metrics["analysis_osc"]["oscillation_hz"] < 2.5, metrics
            assert metrics["analysis_spike"]["isolated_spikes"] == 1, metrics
            ramp_correlation = next(item for item in analyzed["structuredContent"]["correlations"]
                                    if {item["left"], item["right"]} ==
                                    {"analysis_ramp", "analysis_ramp_copy"})
            assert ramp_correlation["coefficient"] > 0.999, ramp_correlation
            assert "early→late mean" in analyzed["content"][0]["text"], analyzed
            edge_cases = request(server, 30, "tools/call", {"name": "rte_device_trends",
                                 "arguments": {"signals": ["analysis_constant", "analysis_step",
                                                           "analysis_noise", "analysis_irregular"],
                                               "window_s": 5.0}})
            edge = edge_cases["structuredContent"]["metrics"]
            assert abs(metrics["analysis_ramp"]["mean"] - 6.0) < 1e-9, metrics
            expected_rms = math.sqrt(sum((1 + 2 * i / 80) ** 2 for i in range(401)) / 401)
            assert abs(metrics["analysis_ramp"]["rms"] - expected_rms) < 1e-9, metrics
            assert metrics["analysis_ramp"]["trend_r2"] > 0.999999, metrics
            assert edge["analysis_constant"]["stddev"] == 0, edge
            assert edge["analysis_constant"]["oscillation_hz"] is None, edge
            assert edge["analysis_step"]["isolated_spikes"] == 0, edge
            assert edge["analysis_step"]["oscillation_hz"] is None, edge
            assert edge["analysis_step"]["pattern"] == "step_up", edge
            assert 2.45 < edge["analysis_step"]["step_time_s"] < 2.55, edge
            assert edge["analysis_noise"]["oscillation_hz"] is None, edge
            assert edge["analysis_irregular"]["late_samples"] == 4, edge
            assert edge["analysis_irregular"]["quality"] == "limited", edge
            assert edge["analysis_irregular"]["max_sample_gap_s"] > 2.0, edge
            invalid = request(server, 31, "tools/call", {"name": "rte_device_trends",
                              "arguments": {"signals": ["analysis_invalid",
                                                        "analysis_all_invalid",
                                                        "analysis_single",
                                                        "analysis_reset"],
                                            "window_s": 5.0}})
            invalid_metrics = invalid["structuredContent"]["metrics"]
            assert invalid_metrics["analysis_invalid"]["samples"] == 401, invalid_metrics
            assert invalid_metrics["analysis_invalid"]["invalid_samples"] == 1
            assert invalid_metrics["analysis_invalid"]["quality"] == "limited"
            assert invalid_metrics["analysis_all_invalid"]["pattern"] == "no_finite_samples"
            assert invalid_metrics["analysis_single"]["pattern"] == "insufficient_samples"
            assert invalid_metrics["analysis_single"]["slope_per_s"] == 0
            assert invalid_metrics["analysis_single"]["rms"] == 3
            assert invalid_metrics["analysis_reset"]["samples"] == 81
            assert invalid_metrics["analysis_reset"]["timestamp_resets"] == 1
            assert invalid_metrics["analysis_reset"]["mean"] == 2
            stopped_trend = request(server, 33, "tools/call", {
                "name": "rte_device_trends", "arguments": {"signals": ["analysis_stopped"],
                                                         "window_s": 5.0}})
            stopped_metric = stopped_trend["structuredContent"]["metrics"]["analysis_stopped"]
            assert stopped_metric["pattern"] == "stopped_reporting", stopped_metric
            assert stopped_metric["samples"] == 0, stopped_metric
            stopped_recent = request(server, 34, "tools/call", {
                "name": "rte_device_trends",
                "arguments": {"signals": ["analysis_stopped_recent"], "window_s": 5.0}})
            recent_metric = stopped_recent["structuredContent"]["metrics"]["analysis_stopped_recent"]
            assert recent_metric["pattern"] == "stopped_reporting", recent_metric
            assert recent_metric["current_value"] is None, recent_metric
            assert recent_metric["last_measured"] == 5.0, recent_metric
            bad_trends = request(server, 25, "tools/call", {"name": "rte_device_trends",
                                 "arguments": {"signals": [17]}})
            assert bad_trends["isError"], bad_trends
            reply = request(server, 9, "tools/call", {"name": "rte_device_command_response",
                            "arguments": {"command": "get currents", "timeout_ms": 100}})
            assert "OK: get currents" in reply["content"][0]["text"], reply
            assert reply["structuredContent"]["response_observed"], reply
            assert session_server.commands == ["get currents"], session_server.commands
            assert session_server.command_sources == ["mcp"], session_server.command_sources
            assert any(entry["action"] == "rte_flash" and entry["state"] == "started"
                       and str(firmware) in entry["detail"] for entry in session_server.activities)
            assert any(entry["action"] == "rte_flash" and entry["state"] == "failed"
                       for entry in session_server.activities)
            assert any(entry["action"] == "rte_device_command_response"
                       and entry["state"] == "completed" for entry in session_server.activities)
            assert all("get currents" not in entry["detail"]
                       for entry in session_server.activities)
            silent = request(server, 19, "tools/call", {"name": "rte_device_command_response",
                             "arguments": {"command": "silent", "timeout_ms": 0}})
            assert not silent["structuredContent"]["response_observed"], silent
            assert session_server.command_sources == ["mcp", "mcp"]
            cli_command = subprocess.run(
                [str(executable), "--format", "json", "device", "command",
                 "--session", str(descriptor), "--command", "get status"],
                capture_output=True, text=True, env=env, check=True, timeout=5)
            assert '"sent": true' in cli_command.stdout, cli_command.stdout
            assert session_server.command_sources == ["mcp", "mcp", "cli"]
            for args, expected in (
                (["build-info"], "foc_demo"),
                (["signals", "--filter", "phase"], "current_sensor"),
                (["control-status"], "gate_ready"),
                (["snapshot", "--signal", "phase_current_a"], "phase_current_a"),
                (["signal", "--signal", "phase_current_a"], "1.25"),
                (["histories", "--signal", "phase_current_a", "--window-s", "1"],
                 "window_end_s"),
            ):
                cli_read = subprocess.run(
                    [str(executable), "--format", "json", "device", *args,
                     "--session", str(descriptor)],
                    capture_output=True, text=True, env=env, check=True, timeout=5)
                assert expected in cli_read.stdout, cli_read.stdout
            manual_tool = subprocess.run(
                [str(executable), "--format", "json", "tool", "rte_device_trends",
                 "--arguments", '{"signals":["phase_current_a"],"window_s":1}',
                 "--session", str(descriptor)],
                capture_output=True, text=True, env=env, check=True, timeout=5)
            assert "phase_current_a" in manual_tool.stdout, manual_tool.stdout
            manual_export = subprocess.run(
                [str(executable), "--format", "json", "tool",
                 "rte_device_history_export", "--arguments",
                 '{"signals":["phase_current_a"],'
                 '"output":"build/manual-history.csv","limit":100}',
                 "--workspace", str(workspace), "--session", str(descriptor)],
                capture_output=True, text=True, env=env, check=True, timeout=5)
            assert '"success": true' in manual_export.stdout, manual_export.stdout
            assert (workspace / "build" / "manual-history.csv").is_file()
            mode = request(server, 15, "tools/call", {"name": "rte_device_mode",
                           "arguments": {}})["structuredContent"]
            assert mode["state"] == "app_responding", mode
            assert "UART_BAUD=921600" in mode["control_status"], mode
            session_server.freeze_frames = True
            mode = request(server, 150, "tools/call", {"name": "rte_device_mode",
                           "arguments": {}})["structuredContent"]
            assert mode["state"] == "app_responding", mode
            assert mode["app_frames_observed"] == 0, mode
            session_server.freeze_frames = False
            session_server.connected = False
            mode = request(server, 151, "tools/call", {"name": "rte_device_mode",
                           "arguments": {}})["structuredContent"]
            assert mode["observation_source"] == "passive UART frame sample", mode
            assert mode["state"] == "app_unresponsive_or_silent", mode
            session_server.connected = True
            bridge_mode[0] = "BOOT_8E1"
            mode = request(server, 16, "tools/call", {"name": "rte_device_mode",
                           "arguments": {}})["structuredContent"]
            assert mode["state"] == "bootloader_selected", mode
            assert "UART_BAUD=460800" in mode["control_status"], mode
            session_server.transport = "tcp"
            mode = request(server, 18, "tools/call", {"name": "rte_device_mode",
                           "arguments": {"serial": str(bridge), "control_port": str(control),
                                         "probe_bootloader": True,
                                         "programmer": str(programmer)}})["structuredContent"]
            assert mode["state"] == "bootloader_responding", mode
            assert json.loads(log.read_text().splitlines()[-1]) == [
                "-c", "port=" + str(bridge), "br=460800", "P=EVEN", "db=8", "sb=1"]
            bridge_mode[0] = "APP_8N1"

            def cobs_encode(data):
                out = bytearray([0])
                code_index = 0
                code = 1
                for byte in data:
                    if byte == 0:
                        out[code_index] = code
                        code_index = len(out)
                        out.append(0)
                        code = 1
                    else:
                        out.append(byte)
                        code += 1
                out[code_index] = code
                return bytes(out) + b"\x00"

            def app_writer():
                sequence = 1
                while not stop.is_set():
                    header = struct.pack("<IBBHII", 0x544C4D31, 1, 1, 0, sequence, 0)
                    packet = header + struct.pack("<H", binascii.crc_hqx(header, 0xFFFF))
                    try:
                        os.write(bridge_master, cobs_encode(packet))
                    except OSError:
                        return
                    sequence += 1
                    time.sleep(0.02)

            app_worker = threading.Thread(target=app_writer, daemon=True)
            app_worker.start()
            cli = subprocess.run([str(executable), "--format", "json", "device", "mode",
                                  "--serial", str(bridge), "--control-port", str(control),
                                  "--session", str(descriptor)], capture_output=True,
                                 text=True, env=env, check=True, timeout=5)
            report = json.loads(cli.stdout)["events"][0]
            assert report["operation"] == "mode", cli.stdout
            assert report["result"]["state"] == "app_responding", cli.stdout
            assert report["result"]["observation_source"] == "passive UART frame sample"
            spike = request(server, 27, "tools/call", {"name": "rte_spike_capture",
                            "arguments": {"timeout_ms": 1000}})
            assert spike["structuredContent"]["complete"], spike
            assert spike["structuredContent"]["sample_count"] == 64, spike
            assert "samples" not in spike["structuredContent"], spike
            assert "iu_a" in spike["content"][0]["text"], spike
            spike_samples = request(server, 40, "tools/call", {"name": "rte_spike_capture",
                                    "arguments": {"timeout_ms": 1000,
                                                  "include_samples": True}})
            assert len(spike_samples["structuredContent"]["samples"]) == 64, spike_samples
            assert spike_samples["structuredContent"]["samples"][47]["trigger"], spike_samples
            assert spike_samples["structuredContent"]["sample_rate_hz"] == 5000
            session_server.spike_v2 = True
            spike_v2 = request(server, 140, "tools/call", {"name": "rte_spike_capture",
                               "arguments": {"timeout_ms": 1000, "include_samples": True}})
            assert spike_v2["structuredContent"]["sample_rate_hz"] == 2500, spike_v2
            assert abs(spike_v2["structuredContent"]["samples"][-1]["time_s"] - 63/2500) < 1e-9, spike_v2
            session_server.spike_v2 = False
            commands = request(server, 29, "tools/call", {"name": "rte_device_commands",
                               "arguments": {"timeout_ms": 1000}})
            catalog = commands["structuredContent"]
            assert catalog["complete"] and catalog["count"] == 2, catalog
            assert catalog["count_verified"] and catalog["argument_ranges_complete"], catalog
            assert catalog["motor_control_command"] == "control start", catalog
            assert catalog["motor_control_role"] == "main RTE graph motor control", catalog
            assert catalog["internal_test_command"] == "foc start <iq_a> [id_a]", catalog
            assert "internal testing only" in catalog["internal_test_role"], catalog
            assert "MAIN RTE graph motor control" in commands["content"][0]["text"], commands
            assert "Internal testing only" in commands["content"][0]["text"], commands
            assert catalog["commands"][1]["arguments"][0] == {
                "name": "hz", "required": True, "range": "0.0-100.0 Hz", "type": "float"}, catalog
            assert session_server.commands[-1] == "help"
            filtered_commands = request(server, 41, "tools/call", {
                "name": "rte_device_commands",
                "arguments": {"timeout_ms": 1000, "filter": "freq", "limit": 1}})
            filtered_catalog = filtered_commands["structuredContent"]
            assert filtered_catalog["count"] == 2, filtered_catalog
            assert filtered_catalog["matching"] == 1, filtered_catalog
            assert filtered_catalog["returned"] == 1, filtered_catalog
            assert filtered_catalog["commands"][0]["name"] == "freq", filtered_catalog
            session_server.incomplete_help = True
            incomplete = request(server, 30, "tools/call", {"name": "rte_device_commands",
                                 "arguments": {"timeout_ms": 1000}})
            assert incomplete["isError"] and not incomplete["structuredContent"]["complete"]
            assert incomplete["structuredContent"]["expected_count"] == 3
        finally:
            server.stdin.close()
            server.wait(timeout=5)
            stop.set()
            os.close(bridge_master)
            os.close(bridge_slave)
            os.close(control_master)
            os.close(control_slave)
            session_server.shutdown()
            session_server.server_close()
            assert server.returncode == 0, server.stderr.read()


if __name__ == "__main__":
    main()
