#!/usr/bin/env python3
"""One-off: pull embedded HTML from mux_test_esp8266.ino into index.html."""
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
INO = ROOT / "mux_test_esp8266.ino"
HTML = ROOT / "index.html"


def main() -> int:
    text = INO.read_text(encoding="utf-8")
    m = re.search(
        r'const char INDEX_HTML\[\] PROGMEM = R"rawliteral\(\n(.*)\n\)rawliteral";',
        text,
        re.DOTALL,
    )
    if not m:
        print("INDEX_HTML block not found in .ino", file=sys.stderr)
        return 1
    HTML.write_text(m.group(1) + "\n", encoding="utf-8")
    print(f"wrote {HTML}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
