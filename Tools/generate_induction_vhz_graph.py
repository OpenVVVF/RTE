#!/usr/bin/env python3
"""Generate Assets/Examples/induction_vhz.json from node templates + custom nodes."""

import json
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
TEMPLATES = ROOT / "Assets" / "NodeTemplates"
OUT = ROOT / "Assets" / "Examples" / "induction_vhz.json"

def load_template(category_name: str) -> dict:
    d = TEMPLATES / category_name
    meta = json.loads((d / "node.json").read_text())
    inline_file = d / "inline.cpp"
    if inline_file.exists():
        meta["inlineCode"] = inline_file.read_text()
    # Ensure the GUI-emitted keys exist.
    meta.setdefault("classDefinition", "")
    meta.setdefault("classHeader", "")
    meta.setdefault("constructorCode", "")
    meta.setdefault("displayName", meta.get("id", "").split(".")[-1])
    meta.setdefault("domain", "")
    meta.setdefault("defaultName", meta.get("displayName", ""))
    meta.setdefault("description", "")
    return meta


def make_custom_types() -> list[dict]:
    return [
        {
            "id": "induction.AngleIntegrator",
            "displayName": "Angle Integrator",
            "defaultName": "AngleIntegrator",
            "description": "Integrates electrical frequency in Hz to a wrapped angle in radians.",
            "domain": "",
            "isEntryPoint": False,
            "maxInstances": 0,
            "classDefinition": "",
            "classHeader": "",
            "constructorCode": "",
            "inputPorts": [
                {
                    "name": "Hz",
                    "description": "Electrical frequency in Hz.",
                    "direction": "input",
                    "type": {"quantity": "dimensionless", "frame": "scalar", "dtype": "f32"},
                }
            ],
            "outputPorts": [
                {
                    "name": "Theta",
                    "description": "Wrapped electrical angle in radians.",
                    "direction": "output",
                    "type": {"quantity": "dimensionless", "frame": "scalar", "dtype": "f32"},
                }
            ],
            "parameterTypes": {
                "Angle": {
                    "description": "Persistent integrated angle state in radians.",
                    "quantity": "dimensionless",
                    "frame": "scalar",
                    "dtype": "f32",
                },
            },
            "inlineCode": (
                "Angle += Hz * 6.28318530718f * platform_get_current_domain_dt();\n"
                "while (Angle >= 6.28318530718f) Angle -= 6.28318530718f;\n"
                "while (Angle < 0.0f) Angle += 6.28318530718f;\n"
                "Theta = Angle;\n"
            ),
        },
        {
            "id": "induction.DualRateSlew",
            "displayName": "Dual-Rate Frequency Ramp",
            "defaultName": "DualRateSlew",
            "description": "Rate-limits a reference with independent increasing and decreasing rates.",
            "domain": "",
            "isEntryPoint": False,
            "maxInstances": 0,
            "classDefinition": "",
            "classHeader": "",
            "constructorCode": "",
            "inputPorts": [
                {
                    "name": "In",
                    "description": "Target value for the limiter to follow.",
                    "direction": "input",
                    "type": {"quantity": "dimensionless", "frame": "scalar", "dtype": "f32"},
                }
            ],
            "outputPorts": [
                {
                    "name": "Out",
                    "description": "Rate-limited output value.",
                    "direction": "output",
                    "type": {"quantity": "dimensionless", "frame": "scalar", "dtype": "f32"},
                }
            ],
            "parameterTypes": {
                "RateUp": {
                    "description": "Increasing rate in units per second; zero or negative applies immediately.",
                    "quantity": "dimensionless", "frame": "scalar", "dtype": "f32",
                },
                "RateDown": {
                    "description": "Decreasing rate in units per second; zero or negative applies immediately.",
                    "quantity": "dimensionless", "frame": "scalar", "dtype": "f32",
                },
                "Value": {
                    "description": "Persistent current output state.",
                    "quantity": "dimensionless", "frame": "scalar", "dtype": "f32",
                },
            },
            "inlineCode": (
                "float v = Value;\n"
                "const float rate = In > v ? RateUp : RateDown;\n"
                "if (!(rate > 0.0f)) {\n"
                "    v = In;\n"
                "} else {\n"
                "    const float step = rate * platform_get_current_domain_dt();\n"
                "    if (In > v + step) v += step;\n"
                "    else if (In < v - step) v -= step;\n"
                "    else v = In;\n"
                "}\n"
                "Value = v;\n"
                "Out = v;\n"
            ),
        },
        {
            "id": "induction.PwmFrequency",
            "displayName": "PWM Switching Frequency",
            "defaultName": "PwmFrequency",
            "description": "Sets TIM1 switching frequency at runtime and reports the applied frequencies.",
            "domain": "",
            "isEntryPoint": False,
            "maxInstances": 0,
            "classDefinition": "",
            "classHeader": "",
            "constructorCode": "",
            "inputPorts": [
                {
                    "name": "RequestedHz",
                    "description": "Requested switching frequency; the platform clamps it to 300..16000 Hz.",
                    "direction": "input",
                    "type": {"quantity": "dimensionless", "frame": "scalar", "dtype": "f32"},
                }
            ],
            "outputPorts": [
                {
                    "name": "AppliedHz",
                    "description": "Actual switching frequency after clamping and timer quantization.",
                    "direction": "output",
                    "type": {"quantity": "dimensionless", "frame": "scalar", "dtype": "f32"},
                },
                {
                    "name": "UpdateHz",
                    "description": "Actual TIM1 update ISR frequency.",
                    "direction": "output",
                    "type": {"quantity": "dimensionless", "frame": "scalar", "dtype": "f32"},
                },
            ],
            "parameterTypes": {},
            "inlineCode": (
                "AppliedHz = platform_pwm_set_frequency(RequestedHz);\n"
                "UpdateHz = platform_pwm_get_update_frequency();\n"
            ),
        },
        {
            "id": "induction.VHzToAlphaBeta",
            "displayName": "V/Hz to Alpha/Beta",
            "defaultName": "VHzToAlphaBeta",
            "description": "Scalar V/Hz law: converts frequency and angle to alpha-beta voltage vector.",
            "domain": "",
            "isEntryPoint": False,
            "maxInstances": 0,
            "classDefinition": "",
            "classHeader": "",
            "constructorCode": "",
            "inputPorts": [
                {
                    "name": "Hz",
                    "description": "Electrical frequency in Hz.",
                    "direction": "input",
                    "type": {"quantity": "dimensionless", "frame": "scalar", "dtype": "f32"},
                },
                {
                    "name": "Theta",
                    "description": "Electrical angle in radians.",
                    "direction": "input",
                    "type": {"quantity": "dimensionless", "frame": "scalar", "dtype": "f32"},
                },
            ],
            "outputPorts": [
                {
                    "name": "V_Alpha",
                    "description": "Stationary-frame alpha-axis voltage.",
                    "direction": "output",
                    "type": {"quantity": "voltage", "frame": "scalar", "dtype": "f32"},
                },
                {
                    "name": "V_Beta",
                    "description": "Stationary-frame beta-axis voltage.",
                    "direction": "output",
                    "type": {"quantity": "voltage", "frame": "scalar", "dtype": "f32"},
                },
                {
                    "name": "V_Mag",
                    "description": "Requested alpha-beta voltage vector magnitude in peak line-neutral volts.",
                    "direction": "output",
                    "type": {"quantity": "voltage", "frame": "scalar", "dtype": "f32"},
                },
            ],
            "parameterTypes": {
                "VoltsPerHz": {
                    "description": "V/Hz ratio in peak line-neutral volts per hertz.",
                    "quantity": "dimensionless",
                    "frame": "scalar",
                    "dtype": "f32",
                },
                "BoostVolts": {
                    "description": "Voltage boost added at all frequencies for low-speed torque.",
                    "quantity": "dimensionless",
                    "frame": "scalar",
                    "dtype": "f32",
                },
            },
            "inlineCode": (
                "float vmag = fabsf(Hz) * VoltsPerHz + BoostVolts;\n"
                "if (vmag < 0.0f) vmag = 0.0f;\n"
                "V_Alpha = rte::Volts(vmag * cosf(Theta));\n"
                "V_Beta  = rte::Volts(vmag * sinf(Theta));\n"
                "V_Mag   = rte::Volts(vmag);\n"
            ),
        },
    ]


def make_graph() -> dict:
    standard = [
        "Values.Var",
        "Values.Config",
        "Control.Slew",
        "Sensors.DcLinkVoltage",
        "Transforms.Svpwm",
        "Actuators.PwmOut",
        "Debug.TelemetryLog",
        "induction.NPulseScheduler",
        "induction.HybridModulator",
        "induction.SyncScheduler",
        "induction.JubileeScheduler",
        "induction.JubileeModulator",
    ]
    node_types = make_custom_types()
    for t in standard:
        node_types.append(load_template(t))

    nodes = [
        # Frequency command + ramp
        {
            "id": "TargetHz",
            "type": "Values.Var",
            "domain": "tim_isr",
            "position": {"x": 0, "y": 0},
            "parameters": {"Stored": "0.0", "Set": "0.0", "In": "0.0"},
        },
        {
            "id": "CfgSlewRate",
            "type": "Values.Config",
            "domain": "tim_isr",
            "position": {"x": 0, "y": 0},
            "parameters": {
                "Cached": "0.0",
                "DefaultValue": "20.0",
                "Key": "Induction.SlewRateHzPs",
            },
        },
        {
            "id": "CfgSlewDownRate",
            "type": "Values.Config",
            "domain": "tim_isr",
            "position": {"x": 0, "y": 0},
            "parameters": {
                "Cached": "0.0",
                "DefaultValue": "20.0",
                "Key": "Induction.SlewDownRateHzPs",
            },
        },
        {
            "id": "FreqSlew",
            "type": "induction.DualRateSlew",
            "domain": "tim_isr",
            "position": {"x": 0, "y": 0},
            "parameterInputs": ["RateUp", "RateDown"],
            "parameters": {"RateUp": "20.0", "RateDown": "20.0", "Value": "0.0"},
        },
        {
            "id": "CfgFswHz",
            "type": "Values.Config",
            "domain": "tim_isr",
            "position": {"x": 0, "y": 0},
            "parameters": {
                "Cached": "0.0",
                "DefaultValue": "300.0",
                "Key": "Induction.FswHz",
            },
        },
        {
            "id": "CfgTransitionHysteresisHz",
            "type": "Values.Config",
            "domain": "tim_isr",
            "position": {"x": 0, "y": 0},
            "parameters": {
                "Cached": "0.0",
                "DefaultValue": "0.5",
                "Key": "Induction.TransitionHysteresisHz",
            },
        },
        {
            "id": "ModulationScheduler",
            "type": "induction.JubileeScheduler",
            "domain": "tim_isr",
            "position": {"x": 0, "y": 0},
            "parameterInputs": ["FloorHz", "HysteresisHz"],
            "parameters": {
                "FloorHz": "300.0",
                "HysteresisHz": "0.5",
                "AsyncTo21Hz": "14.285714",
                "Sync21To15Hz": "20.0",
                "Sync15To9Hz": "33.333333",
                "She9To7Hz": "42.857143",
                "She7To5Hz": "60.0",
                "She5ToWide3Hz": "100.0",
                "Wide3To1Hz": "300.0",
                "ModeState": "0.0",
                "PreviousTheta": "0.0",
            },
        },
        {
            "id": "PwmFrequency",
            "type": "induction.PwmFrequency",
            "domain": "tim_isr",
            "position": {"x": 0, "y": 0},
            "parameters": {},
        },
        # V/Hz tuning constants
        {
            "id": "CfgVoltsPerHz",
            "type": "Values.Config",
            "domain": "tim_isr",
            "position": {"x": 0, "y": 0},
            "parameters": {
                "Cached": "0.0",
                "DefaultValue": "1.6",
                "Key": "Induction.VoltsPerHz",
            },
        },
        {
            "id": "CfgBoostVolts",
            "type": "Values.Config",
            "domain": "tim_isr",
            "position": {"x": 0, "y": 0},
            "parameters": {
                "Cached": "0.0",
                "DefaultValue": "0.0",
                "Key": "Induction.BoostVolts",
            },
        },
        # Angle + V/Hz vector generation
        {
            "id": "AngleGen",
            "type": "induction.AngleIntegrator",
            "domain": "tim_isr",
            "position": {"x": 0, "y": 0},
            "parameters": {"Angle": "0.0"},
        },
        {
            "id": "VHzGen",
            "type": "induction.VHzToAlphaBeta",
            "domain": "tim_isr",
            "position": {"x": 0, "y": 0},
            "parameterInputs": ["VoltsPerHz", "BoostVolts"],
            "parameters": {"VoltsPerHz": "1.6", "BoostVolts": "0.0"},
        },
        # DC link + modulation
        {
            "id": "VdcSense",
            "type": "Sensors.DcLinkVoltage",
            "domain": "tim_isr",
            "position": {"x": 0, "y": 0},
            "parameters": {},
        },
        {
            "id": "Svpwm",
            "type": "Transforms.Svpwm",
            "domain": "tim_isr",
            "position": {"x": 0, "y": 0},
            "parameters": {},
        },
        {
            "id": "JubileeModulator",
            "type": "induction.JubileeModulator",
            "domain": "tim_isr",
            "position": {"x": 0, "y": 0},
            "parameters": {},
        },
        {
            "id": "PwmOut",
            "type": "Actuators.PwmOut",
            "domain": "tim_isr",
            "position": {"x": 0, "y": 0},
            "parameters": {},
        },
        # Telemetry
        {
            "id": "LogFreq",
            "type": "Debug.TelemetryLog",
            "domain": "tim_isr",
            "position": {"x": 0, "y": 0},
            "parameters": {"Key": "ind_hz"},
        },
        {
            "id": "LogFsw",
            "type": "Debug.TelemetryLog",
            "domain": "tim_isr",
            "position": {"x": 0, "y": 0},
            "parameters": {"Key": "ind_fsw_hz"},
        },
        {
            "id": "LogPwmUpdate",
            "type": "Debug.TelemetryLog",
            "domain": "tim_isr",
            "position": {"x": 0, "y": 0},
            "parameters": {"Key": "ind_pwm_update_hz"},
        },
        {
            "id": "LogJubileeMode",
            "type": "Debug.TelemetryLog",
            "domain": "tim_isr",
            "position": {"x": 0, "y": 0},
            "parameters": {"Key": "ind_jubilee_mode"},
        },
        {
            "id": "LogEffectivePulseHz",
            "type": "Debug.TelemetryLog",
            "domain": "tim_isr",
            "position": {"x": 0, "y": 0},
            "parameters": {"Key": "ind_effective_pulse_hz"},
        },
        {
            "id": "LogModulation",
            "type": "Debug.TelemetryLog",
            "domain": "tim_isr",
            "position": {"x": 0, "y": 0},
            "parameters": {"Key": "ind_modulation"},
        },
        {
            "id": "LogPulseCount",
            "type": "Debug.TelemetryLog",
            "domain": "tim_isr",
            "position": {"x": 0, "y": 0},
            "parameters": {"Key": "ind_pulse_count"},
        },
        {
            "id": "LogVmag",
            "type": "Debug.TelemetryLog",
            "domain": "tim_isr",
            "position": {"x": 0, "y": 0},
            "parameters": {"Key": "ind_vmag"},
        },
        {
            "id": "LogAngle",
            "type": "Debug.TelemetryLog",
            "domain": "tim_isr",
            "position": {"x": 0, "y": 0},
            "parameters": {"Key": "ind_theta"},
        },
        {
            "id": "LogVdc",
            "type": "Debug.TelemetryLog",
            "domain": "tim_isr",
            "position": {"x": 0, "y": 0},
            "parameters": {"Key": "ind_vdc"},
        },
    ]

    connections = [
        # TargetHz -> Slew
        {
            "id": "c_target_to_slew",
            "from": {"nodeId": "TargetHz", "portName": "Value"},
            "to": {"nodeId": "FreqSlew", "portName": "In"},
        },
        # Config -> Slew Rate param
        {
            "id": "c_cfg_slew",
            "from": {"nodeId": "CfgSlewRate", "portName": "Value"},
            "to": {"nodeId": "FreqSlew", "portName": "RateUp"},
        },
        {
            "id": "c_cfg_slew_down",
            "from": {"nodeId": "CfgSlewDownRate", "portName": "Value"},
            "to": {"nodeId": "FreqSlew", "portName": "RateDown"},
        },
        {
            "id": "c_cfg_fsw",
            "from": {"nodeId": "CfgFswHz", "portName": "Value"},
            "to": {"nodeId": "ModulationScheduler", "portName": "FloorHz"},
        },
        {
            "id": "c_cfg_transition_hysteresis",
            "from": {"nodeId": "CfgTransitionHysteresisHz", "portName": "Value"},
            "to": {"nodeId": "ModulationScheduler", "portName": "HysteresisHz"},
        },
        {
            "id": "c_scheduler_fsw",
            "from": {"nodeId": "ModulationScheduler", "portName": "TimerHz"},
            "to": {"nodeId": "PwmFrequency", "portName": "RequestedHz"},
        },
        # Slew -> Angle + VHz
        {
            "id": "c_slew_to_angle",
            "from": {"nodeId": "FreqSlew", "portName": "Out"},
            "to": {"nodeId": "AngleGen", "portName": "Hz"},
        },
        {
            "id": "c_slew_to_scheduler",
            "from": {"nodeId": "FreqSlew", "portName": "Out"},
            "to": {"nodeId": "ModulationScheduler", "portName": "Hz"},
        },
        {
            "id": "c_slew_to_vhz",
            "from": {"nodeId": "FreqSlew", "portName": "Out"},
            "to": {"nodeId": "VHzGen", "portName": "Hz"},
        },
        # Angle -> VHz
        {
            "id": "c_angle_to_vhz",
            "from": {"nodeId": "AngleGen", "portName": "Theta"},
            "to": {"nodeId": "VHzGen", "portName": "Theta"},
        },
        {
            "id": "c_angle_to_scheduler",
            "from": {"nodeId": "AngleGen", "portName": "Theta"},
            "to": {"nodeId": "ModulationScheduler", "portName": "Theta"},
        },
        {
            "id": "c_angle_to_jubilee",
            "from": {"nodeId": "AngleGen", "portName": "Theta"},
            "to": {"nodeId": "JubileeModulator", "portName": "Theta"},
        },
        {
            "id": "c_pulse_count_to_jubilee",
            "from": {"nodeId": "ModulationScheduler", "portName": "PulseCount"},
            "to": {"nodeId": "JubileeModulator", "portName": "PulseCount"},
        },
        {
            "id": "c_use_pattern_to_jubilee",
            "from": {"nodeId": "ModulationScheduler", "portName": "UsePattern"},
            "to": {"nodeId": "JubileeModulator", "portName": "UsePattern"},
        },
        # VHz -> SVPWM
        {
            "id": "c_valpha",
            "from": {"nodeId": "VHzGen", "portName": "V_Alpha"},
            "to": {"nodeId": "Svpwm", "portName": "V_Alpha"},
        },
        {
            "id": "c_vbeta",
            "from": {"nodeId": "VHzGen", "portName": "V_Beta"},
            "to": {"nodeId": "Svpwm", "portName": "V_Beta"},
        },
        {
            "id": "c_valpha_to_jubilee",
            "from": {"nodeId": "VHzGen", "portName": "V_Alpha"},
            "to": {"nodeId": "JubileeModulator", "portName": "V_Alpha"},
        },
        {
            "id": "c_vbeta_to_jubilee",
            "from": {"nodeId": "VHzGen", "portName": "V_Beta"},
            "to": {"nodeId": "JubileeModulator", "portName": "V_Beta"},
        },
        # Vdc -> SVPWM
        {
            "id": "c_vdc",
            "from": {"nodeId": "VdcSense", "portName": "V_Dc"},
            "to": {"nodeId": "Svpwm", "portName": "V_Dc"},
        },
        {
            "id": "c_vdc_to_jubilee",
            "from": {"nodeId": "VdcSense", "portName": "V_Dc"},
            "to": {"nodeId": "JubileeModulator", "portName": "V_Dc"},
        },
        # SVPWM -> PWM out
        {
            "id": "c_duty_a",
            "from": {"nodeId": "Svpwm", "portName": "Duty_A"},
            "to": {"nodeId": "JubileeModulator", "portName": "SvpwmA"},
        },
        {
            "id": "c_duty_b",
            "from": {"nodeId": "Svpwm", "portName": "Duty_B"},
            "to": {"nodeId": "JubileeModulator", "portName": "SvpwmB"},
        },
        {
            "id": "c_duty_c",
            "from": {"nodeId": "Svpwm", "portName": "Duty_C"},
            "to": {"nodeId": "JubileeModulator", "portName": "SvpwmC"},
        },
        {
            "id": "c_jubilee_duty_a",
            "from": {"nodeId": "JubileeModulator", "portName": "Duty_A"},
            "to": {"nodeId": "PwmOut", "portName": "Duty_A"},
        },
        {
            "id": "c_jubilee_duty_b",
            "from": {"nodeId": "JubileeModulator", "portName": "Duty_B"},
            "to": {"nodeId": "PwmOut", "portName": "Duty_B"},
        },
        {
            "id": "c_jubilee_duty_c",
            "from": {"nodeId": "JubileeModulator", "portName": "Duty_C"},
            "to": {"nodeId": "PwmOut", "portName": "Duty_C"},
        },
        # Config -> V/Hz params
        {
            "id": "c_cfg_vhz_ratio",
            "from": {"nodeId": "CfgVoltsPerHz", "portName": "Value"},
            "to": {"nodeId": "VHzGen", "portName": "VoltsPerHz"},
        },
        {
            "id": "c_cfg_vhz_boost",
            "from": {"nodeId": "CfgBoostVolts", "portName": "Value"},
            "to": {"nodeId": "VHzGen", "portName": "BoostVolts"},
        },
        # Telemetry taps
        {
            "id": "c_log_freq",
            "from": {"nodeId": "FreqSlew", "portName": "Out"},
            "to": {"nodeId": "LogFreq", "portName": "Value"},
        },
        {
            "id": "c_log_fsw",
            "from": {"nodeId": "PwmFrequency", "portName": "AppliedHz"},
            "to": {"nodeId": "LogFsw", "portName": "Value"},
        },
        {
            "id": "c_log_pwm_update",
            "from": {"nodeId": "PwmFrequency", "portName": "UpdateHz"},
            "to": {"nodeId": "LogPwmUpdate", "portName": "Value"},
        },
        {
            "id": "c_log_jubilee_mode",
            "from": {"nodeId": "ModulationScheduler", "portName": "Mode"},
            "to": {"nodeId": "LogJubileeMode", "portName": "Value"},
        },
        {
            "id": "c_log_effective_pulse_hz",
            "from": {"nodeId": "ModulationScheduler", "portName": "EffectiveHz"},
            "to": {"nodeId": "LogEffectivePulseHz", "portName": "Value"},
        },
        {
            "id": "c_log_modulation",
            "from": {"nodeId": "JubileeModulator", "portName": "Modulation"},
            "to": {"nodeId": "LogModulation", "portName": "Value"},
        },
        {
            "id": "c_log_pulse_count",
            "from": {"nodeId": "ModulationScheduler", "portName": "PulseCount"},
            "to": {"nodeId": "LogPulseCount", "portName": "Value"},
        },
        {
            "id": "c_log_vmag",
            "from": {"nodeId": "VHzGen", "portName": "V_Mag"},
            "to": {"nodeId": "LogVmag", "portName": "Value"},
        },
        {
            "id": "c_log_angle",
            "from": {"nodeId": "AngleGen", "portName": "Theta"},
            "to": {"nodeId": "LogAngle", "portName": "Value"},
        },
        {
            "id": "c_log_vdc",
            "from": {"nodeId": "VdcSense", "portName": "V_Dc"},
            "to": {"nodeId": "LogVdc", "portName": "Value"},
        },
    ]

    return {
        "name": "induction_vhz",
        "nodeTypes": node_types,
        "nodes": nodes,
        "connections": connections,
        "bridges": [],
    }


if __name__ == "__main__":
    graph = make_graph()
    OUT.parent.mkdir(parents=True, exist_ok=True)
    OUT.write_text(json.dumps(graph, indent=2) + "\n")
    print(f"Wrote {OUT}")
