"""Check the MVP diagram's pin assignments and conductive nets without a simulator."""

import argparse
import json
import re
import sys
import tomllib
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
PARTS = {
    "esp": "wokwi-esp32-devkit-v1",
    "bb": "wokwi-breadboard-half",
    "rail_b": "wokwi-vcc",
    "star": "wokwi-gnd",
    "tcs": "chip-tcs34725",
    "hc": "wokwi-hc-sr04",
    "s1": "wokwi-servo",
    "s2": "wokwi-servo",
    "r1": "wokwi-resistor",
    "r2": "wokwi-resistor",
    "spare_1k2": "wokwi-resistor",
    "spare_2k": "wokwi-resistor",
}
VISUAL_LABELS = {
    "usb_data": ("USB laptop", "USB data", "VIN kosong"),
    "usb_c": ("Infinix 45 W", "5 V / 3 A", "USB-C female screw terminal", "AWG 18–20"),
    "posblock": ("8 titik", "P2 S1", "P3 S2", "P5 C1", "P6 C2"),
    "gndblock": ("8 titik", "G5 ESP32", "G6 C1", "G7 C2", "G8 BB"),
    "caps": ("1000 µF / 16 V", "+ P5, strip − G6", "P6 ↔ G7", "21f (+5 V) ↔ 23f (GND)"),
    "breadboard": ("4b–10b", "10d–16d"),
    "wire_legend": ("MM/MF/FF", "AWG 18–20"),
    "sg90_label": ("SG90", "konektor 3 pin", "G2", "P2"),
    "mg_label": ("MG996R", "konektor 3 pin", "G3", "P3", "horn aluminium 25T"),
}


def require(condition, message):
    if not condition:
        raise ValueError(message)


def gpio(name):
    source = (ROOT / "include/config/Pins.hpp").read_text(encoding="utf-8")
    match = re.search(rf"\b{name}\s*=\s*(\d+)\s*;", source)
    require(match is not None, f"Pin configuration missing {name}")
    return f"esp:D{match[1]}"


def strip(pin):
    """Return the implicit conductor shared by holes on the virtual breadboard."""
    row = re.fullmatch(r"bb:(\d+)([tb])\.[a-j]", pin)
    rail = re.fullmatch(r"bb:(tp|tn|bp|bn)\.\d+", pin)
    if row:
        return f"bb:{row[1]}{row[2]}"
    if rail:
        return f"bb:{rail[1]}"
    return pin


def verify(path):
    diagram = json.loads(path.read_text(encoding="utf-8"))
    parts = {part["id"]: part for part in diagram["parts"]}
    require(len(parts) == len(diagram["parts"]), "Duplicate part ID")
    actual_parts = {pid: p["type"] for pid, p in parts.items() if p["type"] != "wokwi-text"}
    require(actual_parts == PARTS, f"Unexpected MVP parts: {actual_parts}")
    for pid, phrases in VISUAL_LABELS.items():
        part = parts.get(pid, {})
        label = part.get("attrs", {}).get("text", "")
        require(part.get("type") == "wokwi-text" and all(phrase in label for phrase in phrases),
                f"Missing physical representation: {pid}")
    for pid, ohms in {"r1": "1200", "r2": "2000", "spare_1k2": "1200", "spare_2k": "2000"}.items():
        require(parts[pid]["attrs"]["value"] == ohms, f"Wrong resistor value: {pid}")

    sda = gpio("kI2cSda")
    scl = gpio("kI2cScl")
    trigger = gpio("kUltrasonicTrig")
    echo = gpio("kUltrasonicEcho")
    gate = gpio("kServoGateS1Pwm")
    guide = gpio("kServoGuideS2Pwm")
    expected = [
        ("esp:TX0", "$serialMonitor:RX", ""),
        ("esp:RX0", "$serialMonitor:TX", ""),
        ("esp:3V3", "bb:tp.1", "red"),
        ("esp:GND.1", "star:GND", "black"),
        ("star:GND", "bb:tn.2", "black"),
        ("bb:tp.20", "tcs:VCC", "red"),
        ("bb:tn.22", "tcs:GND", "black"),
        (sda, "tcs:SDA", "blue"),
        (scl, "tcs:SCL", "yellow"),
        (trigger, "hc:TRIG", "green"),
        ("hc:ECHO", "bb:4t.a", "purple"),
        ("r1:1", "bb:4t.b", ""),
        ("r1:2", "bb:10t.b", ""),
        ("r2:1", "bb:10t.d", ""),
        ("r2:2", "bb:16t.d", ""),
        ("bb:10t.a", echo, "purple"),
        ("bb:16t.e", "bb:tn.6", "black"),
        ("rail_b:VCC", "bb:21b.j", "red"),
        ("star:GND", "bb:23b.j", "black"),
        ("bb:21b.i", "hc:VCC", "red"),
        ("bb:23b.i", "hc:GND", "black"),
        ("rail_b:VCC", "s1:V+", "red"),
        ("star:GND", "s1:GND", "black"),
        (gate, "s1:PWM", "orange"),
        ("rail_b:VCC", "s2:V+", "red"),
        ("star:GND", "s2:GND", "black"),
        (guide, "s2:PWM", "orange"),
    ]

    def connection_set(wires):
        return {(frozenset((a, b)), color) for a, b, color in wires}

    edges = [(a, b, color) for a, b, color, _ in diagram["connections"]]
    adjacency = {}
    for a, b, _ in edges:
        a, b = strip(a), strip(b)
        adjacency.setdefault(a, set()).add(b)
        adjacency.setdefault(b, set()).add(a)

    def net(pin):
        pending = [strip(pin)]
        seen = set()
        while pending:
            item = pending.pop()
            if item not in seen:
                seen.add(item)
                pending.extend(adjacency.get(item, set()) - seen)
        return seen

    # A resistor is a component, so its two pins are not unioned as a wire.
    require(net("hc:ECHO") == {"hc:ECHO", "bb:4t", "r1:1"}, "Raw ECHO net is incorrect")
    require(net(echo) == {echo, "bb:10t", "r1:2", "r2:1"}, "GPIO18 must only see the divider midpoint")
    require(net("esp:3V3") == {"esp:3V3", "bb:tp", "tcs:VCC"}, "Rail A positive net is incorrect")
    require(net("esp:VIN") == {"esp:VIN"}, "ESP32 VIN must be unconnected")
    require(net("rail_b:VCC") == {"rail_b:VCC", "bb:21b", "hc:VCC", "s1:V+", "s2:V+"},
            "Rail B positive net is incorrect")
    require(net("star:GND") == {
        "star:GND", "esp:GND.1", "bb:tn", "bb:16t", "r2:2", "tcs:GND",
        "bb:23b", "hc:GND", "s1:GND", "s2:GND",
    }, "The common ground net is incorrect")

    actual_edges = connection_set(edges)
    expected_edges = connection_set(expected)
    require(len(edges) == len(actual_edges), "Duplicate wire")
    require(actual_edges == expected_edges,
            f"Unexpected/missing pin or wire color: {actual_edges ^ expected_edges}")
    mounts = [
        route for a, b, _, route in diagram["connections"]
        if any(pin.startswith(("r1:", "r2:")) for pin in (a, b))
    ]
    require(mounts == [["$bb"]] * 4, "Resistor legs must seat in the breadboard")

    config = tomllib.loads((ROOT / "wokwi.toml").read_text(encoding="utf-8"))
    firmware = config["wokwi"]
    base = ".pio/build/esp32doit-devkit-v1/firmware"
    require(firmware["firmware"] == base + ".bin" and firmware["elf"] == base + ".elf",
            "The main Wokwi project must use the production firmware")
    require(config["chip"] == [
        {"name": "tcs34725", "binary": "simulation/wokwi/chips/tcs34725.chip.wasm"},
    ], "The main Wokwi project must use the existing TCS34725 custom chip only")
    print(f"{len(edges)} connections checked against Pins.hpp, including 4 resistor legs and 2 serial links.")
    print("PASS: divider nets, isolated positive rails and VIN, shared ground, direct servo power, MVP parts and labels.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("diagram", nargs="?", type=Path, default=ROOT / "diagram.json")
    try:
        verify(parser.parse_args().diagram)
    except (KeyError, ValueError) as error:
        sys.exit(f"FAIL: {error}")
