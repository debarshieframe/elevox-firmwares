#!/usr/bin/env python3
"""Read index.html and write index_html.h + index_html.cpp (PROGMEM)."""
import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
HTML = ROOT / "index.html"
HDR = ROOT / "index_html.h"
CPP = ROOT / "index_html.cpp"


def main() -> int:
    if not HTML.is_file():
        print(f"missing {HTML}", file=sys.stderr)
        return 1
    body = HTML.read_text(encoding="utf-8").rstrip("\n")
    if ")rawliteral" in body:
        print("index.html must not contain )rawliteral", file=sys.stderr)
        return 1

    HDR.write_text(
        "// Auto-generated — run: python tools/embed_html.py\n"
        "#pragma once\n"
        "#include <Arduino.h>\n"
        "extern const char INDEX_HTML[] PROGMEM;\n",
        encoding="utf-8",
    )
    CPP.write_text(
        "// Auto-generated from index.html — run: python tools/embed_html.py\n"
        '#include "index_html.h"\n'
        "\n"
        'const char INDEX_HTML[] PROGMEM = R"rawliteral(\n'
        + body
        + '\n)rawliteral";\n',
        encoding="utf-8",
    )
    print(f"wrote {HDR.name} and {CPP.name} ({len(body)} chars)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
