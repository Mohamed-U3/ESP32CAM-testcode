"""PlatformIO pre-build script: gzip the web pages in web/ into C headers.

For every entry in ASSETS a header ``include/generated/<header>`` is generated
that defines ``<symbol>`` (the gzip bytes) and ``<symbol>Length``. A header is
rewritten only when its content changes, so incremental builds stay fast.
"""

import gzip
from pathlib import Path

Import("env")  # noqa: F821  (provided by PlatformIO/SCons)

PROJECT_DIR = Path(env.subst("$PROJECT_DIR"))  # noqa: F821
WEB_DIR = PROJECT_DIR / "web"
OUT_DIR = PROJECT_DIR / "include" / "generated"

# (source file in web/, C symbol, generated header)
ASSETS = [
    ("index.html", "kWebIndexHtmlGz", "web_index_html_gz.h"),
    ("wifi.html", "kWebWifiHtmlGz", "web_wifi_html_gz.h"),
]


def render_header(source: str, symbol: str, header: str, payload: bytes) -> str:
    lines = []
    for i in range(0, len(payload), 16):
        chunk = payload[i : i + 16]
        lines.append("    " + ", ".join(f"0x{b:02x}" for b in chunk) + ",")
    body = "\n".join(lines)
    return f"""/**
 * @file {header}
 * @brief AUTO-GENERATED from web/{source} by scripts/embed_web.py. Do not edit.
 */
#pragma once

#include <cstddef>
#include <cstdint>

/** Gzip-compressed web/{source}. */
static const uint8_t {symbol}[] = {{
{body}
}};

/** Size of #{symbol} in bytes. */
static const size_t {symbol}Length = sizeof({symbol});
"""


def embed(source: str, symbol: str, header: str) -> None:
    raw = (WEB_DIR / source).read_bytes()
    # mtime=0 makes the output reproducible across builds.
    compressed = gzip.compress(raw, compresslevel=9, mtime=0)
    text = render_header(source, symbol, header, compressed)
    target = OUT_DIR / header
    if target.exists() and target.read_text(encoding="utf-8") == text:
        return
    target.write_text(text, encoding="utf-8")
    print(f"[embed_web] {source}: {len(raw)} B -> {len(compressed)} B gzip")


OUT_DIR.mkdir(parents=True, exist_ok=True)
for asset in ASSETS:
    embed(*asset)
