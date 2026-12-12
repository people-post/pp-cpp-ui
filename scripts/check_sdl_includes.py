#!/usr/bin/env python3
"""SDL is included only by the platform backend.

pp-cpp-ui's engine is SDL-free; only its platform backend (include/ui/platform/, src/platform/) and the tests'
reference backend (tests/support/reference_backends/) include SDL or SDL_image (pp-specs cpp-source-layout CS022).
Any other first-party file that includes <SDL…> fails, so the engine stays usable over another platform layer.

Usage: scripts/check_sdl_includes.py
"""

from __future__ import annotations

import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SOURCE = (".h", ".hpp", ".inl", ".cpp", ".cc", ".c", ".mm", ".m")
SDL = re.compile(r'^\s*#\s*(?:include|import)\s+[<"](SDL[^>"]*)[>"]', re.M)
ALLOWED = ("include/ui/platform/", "src/platform/", "tests/support/reference_backends/")
SKIP = ("third_party/",)


def main() -> int:
    files = subprocess.run(["git", "ls-files"], cwd=ROOT, check=True, capture_output=True, text=True).stdout.split()
    bad = []
    for path in files:
        if not path.endswith(SOURCE) or path.startswith(SKIP) or path.startswith(ALLOWED):
            continue
        text = (ROOT / path).read_text(encoding="utf-8", errors="replace")
        for match in SDL.finditer(text):
            line = text.count("\n", 0, match.start()) + 1
            bad.append(f"{path}:{line}: includes {match.group(1)} (SDL belongs to the platform backend: {', '.join(ALLOWED)})")
    if bad:
        print("\n".join(bad))
        return 1
    print("SDL includes: only in the platform backend")
    return 0


if __name__ == "__main__":
    sys.exit(main())
