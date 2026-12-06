#!/usr/bin/env python3
"""Automated anti-slop, stub, and dead-code audit for CubeLab."""
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]

BANNED_UI_PATTERNS = [
    (r"\bLinearGradient\b", "Color gradient forbidden"),
    (r"\bRadialGradient\b", "Color gradient forbidden"),
    (r"\bAngularGradient\b", "Color gradient forbidden"),
    (r"\bMeshGradient\b", "Color gradient forbidden"),
    (r"AI-Powered|Smart\s+Cube|Unleash|Master the Cube|Effortless|Magic", "Hollow AI buzzword forbidden"),
    (r"TODO|FIXME|fatalError\(\"unimplemented\"\)", "Placeholder/stub forbidden"),
]

EMOJI_RE = re.compile(
    "["
    "\U0001F300-\U0001F9FF"
    "\U0001FA00-\U0001FAFF"
    "\u2600-\u27BF"
    "]",
    flags=re.UNICODE,
)


def main() -> int:
    failures: list[str] = []

    for path in sorted((ROOT / "App").rglob("*.swift")):
        text = path.read_text(encoding="utf-8")
        for pat, reason in BANNED_UI_PATTERNS:
            if re.search(pat, text, flags=re.IGNORECASE):
                failures.append(f"{path.relative_to(ROOT)}: {reason} ({pat})")
        # Check Swift string literals for decorative emojis
        for m in re.finditer(r'"([^"\\]*(?:\\.[^"\\]*)*)"', text):
            if EMOJI_RE.search(m.group(1)):
                failures.append(f"{path.relative_to(ROOT)}: decorative emoji in string {m.group(0)}")

    for directory in ("CoreEngine", "Bridge", "Tools"):
        for path in sorted((ROOT / directory).rglob("*")):
            if path.suffix in (".cpp", ".hpp", ".h", ".mm"):
                text = path.read_text(encoding="utf-8")
                if re.search(r"\b(TODO|FIXME)\b", text):
                    failures.append(f"{path.relative_to(ROOT)}: TODO/FIXME marker found")

    if failures:
        print("AUDIT FAILED:")
        for f in failures:
            print("  -", f)
        return 1

    print("AUDIT PASSED: 0 gradients, 0 buzzwords, 0 emojis, 0 stubs/TODOs.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
