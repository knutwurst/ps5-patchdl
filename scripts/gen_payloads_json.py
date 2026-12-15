#!/usr/bin/env python3
"""Writes payloads.json for the PS5 Payload Manager's custom sources.

The release job attaches it next to patchdl_<version>.elf, so
https://github.com/<repo>/releases/latest/download/payloads.json always
describes the newest release.
"""
import argparse
import datetime
import hashlib
import json
from pathlib import Path


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--version", required=True, help="like 0.3.17, no leading v")
    parser.add_argument("--tag", required=True, help="the release tag, like v0.3.17")
    parser.add_argument("--repo", required=True, help="owner/name")
    parser.add_argument("--elf", required=True, help="the patchdl_<version>.elf to describe")
    parser.add_argument("--out", required=True)
    args = parser.parse_args()

    elf = Path(args.elf)
    digest = hashlib.sha256(elf.read_bytes()).hexdigest()
    repo_url = f"https://github.com/{args.repo}"
    data = {
        "name": "PatchDL",
        "payloads": [{
            "id": "patchdl",
            "name": "PatchDL",
            "filename": elf.name,
            "url": f"{repo_url}/releases/download/{args.tag}/{elf.name}",
            "version": f"v{args.version}",
            "last_update": datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%d"),
            "description": "Downloads the official updates for the games on your console from "
                           "Sony's servers and installs them. The web UI opens on port 12880.",
            "category": "Utilities & Tools",
            "checksum": digest,
            "author": "Knutwurst",
            "source": repo_url,
            "details_url": f"{repo_url}#readme",
        }],
    }
    Path(args.out).write_text(json.dumps(data, indent=2) + "\n")


if __name__ == "__main__":
    main()
