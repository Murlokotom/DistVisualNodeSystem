#!/usr/bin/env python3
"""Runs the plugin test executables in each enabled mode and compares their PARITY_SIGNATURE output."""

import argparse
import re
import subprocess
import sys

HASH_RE = re.compile(r"PARITY_SIGNATURE\s+(.+)")


def run(mode: str, exe: str, args: list[str]) -> str:
    result = subprocess.run([exe] + args, capture_output=True, text=True)
    if result.returncode != 0:
        sys.stderr.write(result.stdout)
        sys.stderr.write(result.stderr)
        raise SystemExit(f"{mode}: test executable failed with exit code {result.returncode}")
    match = HASH_RE.search(result.stdout)
    if not match:
        sys.stderr.write(result.stdout)
        raise SystemExit(f"{mode}: no PARITY_SIGNATURE line in output")
    return match.group(1).strip()


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--static-exe")
    parser.add_argument("--shared-exe")
    parser.add_argument("--iplugin-exe")
    parser.add_argument("--iplugin-plugin")
    args = parser.parse_args()

    hashes: dict[str, str] = {}
    if args.static_exe:
        hashes["static"] = run("static", args.static_exe, [])
    if args.shared_exe:
        hashes["shared"] = run("shared", args.shared_exe, [])
    if args.iplugin_exe:
        plugin_args = [args.iplugin_plugin] if args.iplugin_plugin else []
        hashes["iplugin"] = run("iplugin", args.iplugin_exe, plugin_args)

    if len(hashes) < 2:
        print("mode parity: fewer than two modes built, nothing to compare")
        return 0
    values = set(hashes.values())
    for mode, value in hashes.items():
        print(f"{mode}: {value}")
    if len(values) != 1:
        sys.stderr.write("mode parity: mismatch between plugin modes\n")
        return 1
    print("mode parity: ok")
    return 0


if __name__ == "__main__":
    sys.exit(main())
