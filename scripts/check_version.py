#!/usr/bin/env python3
"""Verify that every place recording the library version agrees.

The single source of truth is include/novadev/core.h; meson.build and the
latest CHANGELOG.md release heading must match it.
"""
import pathlib
import re
import sys

root = pathlib.Path(__file__).resolve().parent.parent
core = (root / "include/novadev/core.h").read_text(encoding="utf-8")
parts = []
for name in ("MAJOR", "MINOR", "PATCH"):
    m = re.search(r"^#define NOVA_VERSION_%s (\d+)$" % name, core, re.M)
    if not m:
        sys.exit("core.h: NOVA_VERSION_%s not found" % name)
    parts.append(m.group(1))
version = ".".join(parts)

errors = []
meson = (root / "meson.build").read_text(encoding="utf-8")
m = re.search(r"^\s*version:\s*'([^']+)'", meson, re.M)
if not m or m.group(1) != version:
    errors.append("meson.build version %r != core.h %r" % (m.group(1) if m else None, version))

changelog = (root / "CHANGELOG.md").read_text(encoding="utf-8")
m = re.search(r"^## \[(\d+\.\d+\.\d+)\]", changelog, re.M)
if not m or m.group(1) != version:
    errors.append("latest CHANGELOG.md release %r != core.h %r" % (m.group(1) if m else None, version))

if errors:
    sys.exit("\n".join(errors))
print("version %s is consistent" % version)
