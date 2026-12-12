"""PlatformIO pre-build script: gzip web/index.html into a C header.

Generates ``include/generated/web_index_html_gz.h``, which defines
``kWebIndexHtmlGz`` and ``kWebIndexHtmlGzLength``. The header is rewritten
only when its content changes, so incremental builds stay fast.
"""

import gzip
from pathlib import Path

Import("env")  # noqa: F821  (provided by PlatformIO/SCons)

PROJECT_DIR = Path(env.subst("$PROJECT_DIR"))  # noqa: F821
SOURCE = PROJECT_DIR / "web" / "index.html"
TARGET = PROJECT_DIR / "include" / "generated" / "web_index_html_gz.h"


def render_header(payload: bytes) -> str:
    lines = []
    for i in range(0, len(payload), 16):
        chunk = payload[i : i + 16]
        lines.append("    " + ", ".join(f"0x{b:02x}" for b in chunk) + ",")
    body = "\n".join(lines)
    return f"""/**
 * @file web_index_html_gz.h
 * @brief AUTO-GENERATED from web/index.html by scripts/embed_web.py. Do not edit.
 */
#pragma once

#include <cstddef>
#include <cstdint>

/** Gzip-compressed web UI. */
static const uint8_t kWebIndexHtmlGz[] = {{
{body}
}};

/** Size of #kWebIndexHtmlGz in bytes. */
static const size_t kWebIndexHtmlGzLength = sizeof(kWebIndexHtmlGz);
"""


def embed() -> None:
    raw = SOURCE.read_bytes()
    # mtime=0 makes the output reproducible across builds.
    compressed = gzip.compress(raw, compresslevel=9, mtime=0)
    header = render_header(compressed)
    TARGET.parent.mkdir(parents=True, exist_ok=True)
    if TARGET.exists() and TARGET.read_text(encoding="utf-8") == header:
        return
    TARGET.write_text(header, encoding="utf-8")
    print(f"[embed_web] {SOURCE.name}: {len(raw)} B -> {len(compressed)} B gzip")


embed()
