"""Embed the build version in the firmware."""

import json
import os
from pathlib import Path
import subprocess

Import("env")

version = os.environ.get("FW_VERSION")
if not version:
    try:
        version = subprocess.check_output(
            ["git", "describe", "--tags", "--always", "--dirty"],
            cwd=env.subst("$PROJECT_DIR"),
            stderr=subprocess.DEVNULL,
            text=True,
        ).strip()
    except (OSError, subprocess.CalledProcessError):
        version = "dev"

# Write the C++ literal directly so tag names never pass through shell quoting.
build_dir = Path(env.subst("$BUILD_DIR"))
build_dir.mkdir(parents=True, exist_ok=True)
header = build_dir / "fw_version.h"
content = f'#pragma once\n#define FW_VERSION {json.dumps(version or "dev", ensure_ascii=False)}\n'
if not header.exists() or header.read_text(encoding="utf-8") != content:
    header.write_text(content, encoding="utf-8")
env.Append(CPPPATH=[str(build_dir)])
