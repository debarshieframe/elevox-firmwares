#!/usr/bin/env python3
"""
Live mock of the Direct Sense ESP32 v1.7 web UI.

Extracts INDEX_HTML from index_html.h and serves it with fake
/data (and POST handlers) so you can view and exercise the page without flashing.

  python direct_sense_preview.py

Then open http://127.0.0.1:8765
Stop with Ctrl+C. Telemetry loops forever until you quit.
"""
from __future__ import annotations

import json
import math
import random
import re
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import parse_qs, urlparse

HOST = "127.0.0.1"
PORT = 8765
HERE = Path(__file__).resolve().parent
SKETCH = HERE / "index_html.h"
PINS = [32, 33, 25, 26]
CHANNELS = len(PINS)
MHZ = 240
CEIL_DEFAULT = {0: 100, 1: 300, 2: 200, 3: 1}
IDLE_CYCLES = 20000.0  # RISE external free-hook ballpark


def extract_html(path: Path) -> str:
    text = path.read_text(encoding="utf-8", errors="replace")
    m = re.search(r'R"rawliteral\((.*)\)rawliteral"', text, re.DOTALL)
    if not m:
        raise SystemExit(f"INDEX_HTML rawliteral block not found in {path}")
    return m.group(1)


class MockState:
    def __init__(self) -> None:
        self.t0 = time.time()
        self.settings_rev = 1
        self.motion_rev = 1
        self.cfg = {
            "mode": 1,
            "ceil": 300,
            "samples": 16,
            "hz": 400,
            "poll": 200,
            "median": True,
            "ema": False,
            "alpha": 20,
            "band": 3,
            "contact": 10,
            "cpf": 225,
            "fk": 80,
        }
        self.mcfg = {
            "ff": 400,
            "ffms": 300,
            "imp": 30,
            "jerk": 50,
            "rash": 50,
            "rashms": 2000,
            "imuhz": 200,
        }
        self.baseline = [0.0] * CHANNELS
        self.base_at = 0
        self.fall_latched = False
        self.fall_at = 0.0
        self.fall_ff = 0
        self.fall_peak = 0.0
        self.counts = [0, 0, 0, 0, 0]
        self.events: list[tuple[int, int, str]] = []
        self.event_id = 0
        self.wifi_nets: list[dict] = []
        self.wifi_default = -1
        self.ap_keep = True
        self.sta_ssid = ""
        self.sta_ok = False
        self.log("mock preview boot direct-esp32-v1.7 (no hardware)")

    def up_ms(self) -> int:
        return int((time.time() - self.t0) * 1000)

    def log(self, text: str) -> None:
        self.event_id += 1
        safe = text.replace('"', "'").replace("\n", " ")
        self.events.append((self.event_id, self.up_ms(), safe))
        if len(self.events) > 48:
            self.events = self.events[-48:]

    def raw_for_channel(self, i: int, t: float) -> float:
        """Looping free rise-time with slow drift; CH0 periodically contacts."""
        base = IDLE_CYCLES * (0.98 + 0.015 * i)
        drift = 80.0 * math.sin(t * 0.35 + i * 1.2) + 25.0 * math.sin(t * 1.7 + i)
        noise = random.uniform(-40.0, 40.0)
        # ~12 s period: 3 s contact bump on CH0
        phase = (t % 12.0)
        contact = 0.0
        if i == 0 and 4.0 <= phase < 7.0:
            contact = IDLE_CYCLES * 0.18 * math.sin((phase - 4.0) / 3.0 * math.pi)
        return max(500.0, base + drift + noise + contact)

    def build_data(self, since: int) -> dict:
        t = time.time() - self.t0
        cfg = self.cfg
        mode = cfg["mode"]
        ceil_cyc = cfg["ceil"] * MHZ
        ch = []
        for i in range(CHANNELS):
            if mode == 0:
                # FALL: free = at ceiling; fake one return path on CH1 half the time
                phase = (t + i) % 10.0
                if i == 1 and phase < 5.0:
                    raw = 440.0 + 20.0 * math.sin(t)  # ~10k ID
                else:
                    raw = float(ceil_cyc)
            elif mode == 3:
                # PASSIVE: 0/1 level; CH0 toggles periodically
                raw = 1.0 if (i == 0 and (t % 8.0) < 3.0) else 0.0
            else:
                raw = self.raw_for_channel(i, t)
            value = raw
            spread = (0.0 if mode == 3 else 30.0 + 10.0 * abs(math.sin(t + i)))
            mn = value - spread
            mx = value + spread
            samples = cfg["samples"]
            af = max(1, int(cfg["hz"] * (cfg["poll"] / 1000.0)))
            asamp = af * samples
            at = 0 if mode == 3 else (1 if raw >= ceil_cyc - 0.5 else 0)
            ch.append(
                {
                    "valid": True,
                    "v": round(value, 3),
                    "f": round(value, 3),
                    "b": round(self.baseline[i], 3),
                    "p2p": int(spread * 2 + 0.5),
                    "af": af,
                    "as": asamp,
                    "at": at * af,
                    "mn": round(mn, 3),
                    "mx": round(mx, 3),
                    "avg": round(value, 3),
                }
            )

        mag = 1.0 + 0.02 * math.sin(t * 0.8)
        rms = 0.04 + 0.02 * abs(math.sin(t * 0.5))
        jk = 2.0 + abs(math.sin(t * 2.0)) * 5.0
        st = 2 if rms >= 0.10 else 1  # ACTIVE / STILL
        if self.fall_latched:
            st = 7

        ev = []
        for eid, ems, etxt in self.events:
            if eid > since:
                ev.append([eid, ems, etxt])

        sps = cfg["hz"] * CHANNELS
        return {
            "fw": "direct-esp32-v1.7-mock",
            "up": self.up_ms(),
            "sps": sps,
            "rev": self.settings_rev,
            "mhz": MHZ,
            "pins": list(PINS),
            "cfg": {
                "mode": cfg["mode"],
                "ceil": cfg["ceil"],
                "samples": cfg["samples"],
                "hz": cfg["hz"],
                "poll": cfg["poll"],
                "median": cfg["median"],
                "ema": cfg["ema"],
                "alpha": cfg["alpha"],
                "band": cfg["band"],
                "contact": cfg["contact"],
                "cpf": cfg["cpf"],
                "fk": cfg["fk"],
            },
            "ch": ch,
            "imu": {
                "ok": True,
                "who": 0x68,
                "rate": self.mcfg["imuhz"],
                "ovf": 0,
                "n": max(1, int(self.mcfg["imuhz"] * cfg["poll"] / 1000.0)),
                "mn": round(mag - 0.03, 3),
                "mx": round(mag + 0.05, 3),
                "jk": round(jk, 1),
                "mag": round(mag, 3),
                "rms": round(rms, 3),
                "ax": round(0.02 * math.sin(t), 3),
                "ay": round(0.01 * math.cos(t * 0.7), 3),
                "az": round(mag, 3),
                "st": st,
                "fall": self.fall_latched,
                "fallAgo": int((time.time() - self.fall_at) * 1000) if self.fall_latched else 0,
                "fallFf": self.fall_ff,
                "fallPeak": round(self.fall_peak, 2),
                "cnt": list(self.counts),
                "rev": self.motion_rev,
                "cfg": dict(self.mcfg),
            },
            "sys": {
                "ok": True,
                "c0": 12 + int(5 * abs(math.sin(t * 0.3))),
                "c1": 18 + int(8 * abs(math.cos(t * 0.25))),
                "sn": round(8.0 + 2.0 * abs(math.sin(t)), 1),
                "ht": 327680,
                "hf": 180000,
                "hm": 160000,
                "ds": 0,
            },
            "bat": {"ok": True, "v": round(3.85 + 0.02 * math.sin(t * 0.1), 3), "lo": 3.50, "cr": 3.30, "pin": 34},
            "wifi": {
                "ap": True,
                "apKeep": self.ap_keep,
                "apSsid": "SBox-Direct-preview",
                "apIp": "192.168.4.1",
                "sta": self.sta_ok,
                "staSsid": self.sta_ssid if self.sta_ok else "",
                "staIp": "192.168.1.50" if self.sta_ok else "",
                "trying": False,
                "trySsid": "",
                "host": "sbox-direct-preview",
                "def": self.wifi_default,
                "nets": [
                    {"ssid": n["ssid"], "def": i == self.wifi_default}
                    for i, n in enumerate(self.wifi_nets)
                ],
            },
            "baseAt": self.base_at,
            "rst": "power-on",
            "ev": ev,
        }

    def capture_baseline(self) -> None:
        t = time.time() - self.t0
        ceil_cyc = self.cfg["ceil"] * MHZ
        mode = self.cfg["mode"]
        for i in range(CHANNELS):
            if mode == 0:
                raw = float(ceil_cyc)
            elif mode == 3:
                raw = 1.0 if i == 0 else 0.0
            else:
                raw = self.raw_for_channel(i, t)
            usable = mode == 3 or (0 < raw < ceil_cyc - 0.5)
            self.baseline[i] = raw if usable else 0.0
        self.base_at = max(1, self.up_ms())
        self.settings_rev += 1
        self.log("baseline captured (mock)")

    def clear_baseline(self) -> None:
        self.baseline = [0.0] * CHANNELS
        self.base_at = 0
        self.settings_rev += 1
        self.log("baseline cleared")

    def wifi_find(self, ssid: str) -> int:
        for i, n in enumerate(self.wifi_nets):
            if n["ssid"] == ssid:
                return i
        return -1

    def wifi_save(self, ssid: str, password: str) -> bool:
        if not ssid or len(ssid) > 32:
            return False
        if password and (len(password) < 8 or len(password) > 64):
            return False
        i = self.wifi_find(ssid)
        if i < 0:
            if len(self.wifi_nets) >= 5:
                return False
            self.wifi_nets.append({"ssid": ssid, "pass": password or ""})
        else:
            if password:
                self.wifi_nets[i]["pass"] = password
        return True


STATE = MockState()
HTML = ""


def _int_arg(qs: dict, name: str) -> int | None:
    if name not in qs or not qs[name]:
        return None
    try:
        return int(qs[name][0])
    except ValueError:
        return None


class Handler(BaseHTTPRequestHandler):
    def log_message(self, fmt: str, *args) -> None:
        # quieter than default; still show path briefly
        print(f"{self.command} {self.path.split('?', 1)[0]}")

    def _cors(self) -> None:
        self.send_header("Access-Control-Allow-Origin", "*")
        self.send_header("Cache-Control", "no-store")

    def _send(self, code: int, ctype: str, body: bytes) -> None:
        self.send_response(code)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(body)))
        self._cors()
        self.end_headers()
        self.wfile.write(body)

    def _send_json(self, obj, code: int = 200) -> None:
        body = json.dumps(obj, separators=(",", ":")).encode("utf-8")
        self._send(code, "application/json", body)

    def _send_text(self, text: str, code: int = 400) -> None:
        self._send(code, "text/plain; charset=utf-8", text.encode("utf-8"))

    def do_OPTIONS(self) -> None:
        self.send_response(204)
        self._cors()
        self.send_header("Access-Control-Allow-Methods", "GET, POST, OPTIONS")
        self.send_header("Access-Control-Allow-Headers", "*")
        self.end_headers()

    def do_GET(self) -> None:
        u = urlparse(self.path)
        if u.path in ("/", "/index.html"):
            body = HTML.encode("utf-8")
            self._send(200, "text/html; charset=utf-8", body)
            return
        if u.path == "/data":
            qs = parse_qs(u.query)
            since = _int_arg(qs, "ev") or 0
            self._send_json(STATE.build_data(since))
            return
        self._send_text("not found", 404)

    def do_POST(self) -> None:
        u = urlparse(self.path)
        qs = parse_qs(u.query)
        if u.path == "/settings":
            self._settings(qs)
            return
        if u.path == "/baseline":
            action = (qs.get("action") or [""])[0]
            if action == "capture":
                STATE.capture_baseline()
            elif action == "clear":
                STATE.clear_baseline()
            else:
                self._send_text("action must be capture or clear", 400)
                return
            self._send_json({"ok": True})
            return
        if u.path == "/motion":
            self._motion(qs)
            return
        if u.path == "/check":
            STATE.log("wiring check (mock): all pins OK")
            self._send_json({"ok": True})
            return
        if u.path == "/wifi":
            self._wifi(qs)
            return
        self._send_text("not found", 404)

    def _settings(self, qs: dict) -> None:
        c = STATE.cfg
        bad = None

        def take(name: str, lo: int, hi: int, err: str):
            nonlocal bad
            v = _int_arg(qs, name)
            if v is None:
                return None
            if v < lo or v > hi:
                bad = err
                return None
            return v

        if "mode" in qs:
            v = take(
                "mode",
                0,
                3,
                "mode must be 0 (fall), 1 (rise external), 2 (rise internal) or 3 (passive)",
            )
            if v is not None and v != c["mode"]:
                c["mode"] = v
                c["ceil"] = CEIL_DEFAULT[v]
        if "ceil" in qs:
            v = take("ceil", 20, 2000, "timeout must be 20-2000 us")
            if v is not None:
                c["ceil"] = v
        if "n" in qs:
            v = take("n", 1, 64, "n must be 1-64")
            if v is not None:
                c["samples"] = v
        if "hz" in qs:
            v = take(
                "hz",
                25,
                1600,
                "hz must be 25-1600 per input, at most 6400 for all inputs together, and give at least 4 points per 20 ms mains cycle (200, 400, 800, 1600 are fine; 25, 50, 100 are not)",
            )
            if v is not None:
                if v * CHANNELS > 6400 or v in (25, 50, 100):
                    bad = "hz must be 25-1600 per input, at most 6400 for all inputs together, and give at least 4 points per 20 ms mains cycle (200, 400, 800, 1600 are fine; 25, 50, 100 are not)"
                else:
                    c["hz"] = v
        if "poll" in qs:
            v = take("poll", 50, 5000, "poll must be 50-5000 ms")
            if v is not None:
                c["poll"] = v
        if "median" in qs:
            v = take("median", 0, 1, "median must be 0 or 1")
            if v is not None:
                c["median"] = bool(v)
        if "ema" in qs:
            v = take("ema", 0, 1, "ema must be 0 or 1")
            if v is not None:
                c["ema"] = bool(v)
        if "alpha" in qs:
            v = take("alpha", 1, 100, "alpha must be 1-100")
            if v is not None:
                c["alpha"] = v
        if "band" in qs:
            v = take("band", 1, 100, "band must be 1-100")
            if v is not None:
                c["band"] = v
        if "contact" in qs:
            v = take("contact", 1, 1000, "contact must be 1-1000")
            if v is not None:
                c["contact"] = v

        if bad:
            self._send_text(bad, 400)
            return

        STATE.settings_rev += 1
        STATE.log(
            f"rev {STATE.settings_rev}: mode={c['mode']} t/o={c['ceil']}us n={c['samples']} {c['hz']}/s"
        )
        self._send_json({"rev": STATE.settings_rev})

    def _motion(self, qs: dict) -> None:
        if "clear" in qs:
            was = STATE.fall_latched
            STATE.fall_latched = False
            STATE.fall_peak = 0.0
            STATE.fall_ff = 0
            STATE.log(
                "fall alert cleared from the page"
                if was
                else "clear fall alert pressed (no alert was active)"
            )
            self._send_json({"ok": True})
            return

        m = STATE.mcfg
        bad = None

        def take(name: str, lo: int, hi: int, err: str, allowed=None):
            nonlocal bad
            v = _int_arg(qs, name)
            if v is None:
                return None
            if allowed is not None and v not in allowed:
                bad = err
                return None
            if v < lo or v > hi:
                bad = err
                return None
            return v

        mapping = [
            ("ff", 100, 900, "ff must be 100-900 milli-g", None),
            ("ffms", 50, 2000, "ffms must be 50-2000 ms", None),
            ("imp", 15, 160, "imp must be 15-160 (tenths of g)", None),
            ("jerk", 5, 2000, "jerk must be 5-2000 g/s", None),
            ("rash", 5, 400, "rash must be 5-400 (hundredths of g)", None),
            ("rashms", 200, 10000, "rashms must be 200-10000 ms", None),
            ("imuhz", 50, 200, "imuhz must be 50, 100 or 200", (50, 100, 200)),
        ]
        for name, lo, hi, err, allowed in mapping:
            if name in qs:
                v = take(name, lo, hi, err, allowed)
                if v is not None:
                    m[name] = v

        if bad:
            self._send_text(bad, 400)
            return

        STATE.motion_rev += 1
        STATE.log(f"motion rev {STATE.motion_rev}: {m['imuhz']}/s (mock)")
        self._send_json({"rev": STATE.motion_rev})

    def _wifi(self, qs: dict) -> None:
        act = (qs.get("action") or [""])[0]
        ssid = (qs.get("ssid") or [""])[0].strip()
        password = (qs.get("pass") or [""])[0]
        if act == "apkeep":
            keep = _int_arg(qs, "keep")
            if keep is None or keep not in (0, 1):
                self._send_text("keep must be 0 or 1", 400)
                return
            STATE.ap_keep = bool(keep)
            STATE.log(
                "hotspot setting: keep on always"
                if STATE.ap_keep
                else "hotspot setting: turn off when connected to Wi-Fi"
            )
            self._send_json({"ok": True})
            return
        if act == "save":
            if not STATE.wifi_save(ssid, password):
                self._send_text("could not save network", 400)
                return
            STATE.log(f"Wi-Fi network saved: {ssid}")
            self._send_json({"ok": True})
            return
        if act == "delete":
            i = STATE.wifi_find(ssid)
            if i < 0:
                self._send_text("network not found", 400)
                return
            STATE.wifi_nets.pop(i)
            if STATE.wifi_default == i:
                STATE.wifi_default = -1
            elif STATE.wifi_default > i:
                STATE.wifi_default -= 1
            if STATE.sta_ssid == ssid:
                STATE.sta_ok = False
                STATE.sta_ssid = ""
            STATE.log(f"Wi-Fi network deleted: {ssid}")
            self._send_json({"ok": True})
            return
        if act in ("default", "connect"):
            if not ssid:
                self._send_text("ssid required", 400)
                return
            if not STATE.wifi_save(ssid, password) and STATE.wifi_find(ssid) < 0:
                self._send_text("could not save network", 400)
                return
            i = STATE.wifi_find(ssid)
            if act == "default":
                STATE.wifi_default = i
                STATE.log(f"default Wi-Fi: {ssid}")
            STATE.sta_ok = True
            STATE.sta_ssid = ssid
            STATE.log(f"Wi-Fi connected (mock): {ssid}")
            self._send_json({"ok": True})
            return
        self._send_text("action must be save, delete, default, connect or apkeep", 400)


def main() -> None:
    global HTML
    if not SKETCH.is_file():
        raise SystemExit(f"Sketch not found: {SKETCH}")
    HTML = extract_html(SKETCH)
    httpd = ThreadingHTTPServer((HOST, PORT), Handler)
    print(f"Direct Sense mock preview", flush=True)
    print(f"  sketch: {SKETCH.name}", flush=True)
    print(f"  open:   http://{HOST}:{PORT}/", flush=True)
    print(f"  stop:   Ctrl+C  (telemetry loops until then)", flush=True)
    try:
        httpd.serve_forever()
    except KeyboardInterrupt:
        print("\nstopped", flush=True)
    finally:
        httpd.server_close()


if __name__ == "__main__":
    main()
