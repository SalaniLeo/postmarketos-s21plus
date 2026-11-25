#!/usr/bin/env python3
"""Restore Linux build files omitted by the pinned Android-oriented fork."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil


parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--donor", required=True, type=Path)
parser.add_argument("--source", required=True, type=Path)
args = parser.parse_args()
manifest = json.loads(Path(__file__).with_name("source.json").read_text())
pending = []
for entry in manifest["restored_files"]:
    relative = Path(entry["file"])
    if relative.is_absolute() or ".." in relative.parts:
        raise RuntimeError("invalid relative source path")
    donor, target = args.donor / relative, args.source / relative
    if not donor.is_file() or hashlib.sha256(donor.read_bytes()).hexdigest() != entry["sha256"]:
        raise RuntimeError("donor checksum mismatch: " + str(relative))
    if target.exists():
        if not target.is_file() or hashlib.sha256(target.read_bytes()).hexdigest() != entry["sha256"]:
            raise RuntimeError("refusing to overwrite changed file: " + str(relative))
    else:
        pending.append((donor, target))
for donor, target in pending:
    target.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(donor, target)
print(json.dumps({"restored": len(pending), "verified": len(manifest["restored_files"])}))
