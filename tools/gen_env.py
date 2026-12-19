#!/usr/bin/env python3
"""
Cryptographically secure 128-bit (32 hex chars) key generator for `.env`.

Usage:
  python tools/gen_env.py           # Create `.env` from `.env.example` with fresh keys (if missing)
  python tools/gen_env.py --print   # Print 3 fresh random keys without modifying `.env`
  python tools/gen_env.py --rotate  # Regenerate keys in `.env` while keeping existing MAC_* values
  python tools/gen_env.py --per-node # Also generate distinct LMKs per node when initializing/rotating
"""

import argparse
import os
import secrets
import sys

PROJECT_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EXAMPLE_PATH = os.path.join(PROJECT_DIR, ".env.example")
ENV_PATH = os.path.join(PROJECT_DIR, ".env")

KEY_NAMES = ("ESPNOW_PMK", "ESPNOW_LMK", "ESPNOW_HMAC_KEY")
PER_NODE_LMK_NAMES = (
    "ESPNOW_LMK_CAN_READER",
    "ESPNOW_LMK_CAN_SIM",
    "ESPNOW_LMK_OLED",
    "ESPNOW_LMK_S3",
)


def gen_hex_16() -> str:
    return secrets.token_hex(16).upper()


def print_keys(include_per_node: bool) -> None:
    print("# Freshly generated 128-bit (32 hex chars) ESP-NOW keys:")
    for name in KEY_NAMES:
        print(f"{name}={gen_hex_16()}")
    if include_per_node:
        for name in PER_NODE_LMK_NAMES:
            print(f"{name}={gen_hex_16()}")


def update_env_lines(lines: list, include_per_node: bool) -> list:
    target_keys = set(KEY_NAMES)
    if include_per_node:
        target_keys.update(PER_NODE_LMK_NAMES)

    updated = []
    seen = set()
    for raw_line in lines:
        stripped = raw_line.strip()
        if stripped and not stripped.startswith("#") and "=" in stripped:
            k, _ = stripped.split("=", 1)
            k = k.strip()
            if k in target_keys:
                updated.append(f"{k}={gen_hex_16()}\n")
                seen.add(k)
                continue
        updated.append(raw_line)

    for k in KEY_NAMES:
        if k not in seen:
            updated.append(f"{k}={gen_hex_16()}\n")
    if include_per_node:
        for k in PER_NODE_LMK_NAMES:
            if k not in seen:
                updated.append(f"{k}={gen_hex_16()}\n")
    return updated


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Generate cryptographically secure 16-byte ESP-NOW keys for .env"
    )
    parser.add_argument(
        "--print",
        action="store_true",
        help="Only print random keys to stdout without touching .env",
    )
    parser.add_argument(
        "--rotate",
        action="store_true",
        help="Overwrite keys inside existing .env while preserving MAC_* entries",
    )
    parser.add_argument(
        "--per-node",
        action="store_true",
        help="Also generate separate ESPNOW_LMK_* keys per node",
    )
    args = parser.parse_args()

    if args.print:
        print_keys(args.per_node)
        return 0

    if os.path.isfile(ENV_PATH) and not args.rotate:
        print(f"[INFO] `{ENV_PATH}` already exists.")
        print("       Use `--print` to preview new keys or `--rotate` to replace keys while keeping MACs.")
        return 0

    source_path = ENV_PATH if (args.rotate and os.path.isfile(ENV_PATH)) else EXAMPLE_PATH
    if not os.path.isfile(source_path):
        sys.stderr.write(f"[ERROR] Missing template file: {source_path}\n")
        return 1

    with open(source_path, "r", encoding="utf-8") as f:
        lines = f.readlines()

    new_lines = update_env_lines(lines, args.per_node)
    with open(ENV_PATH, "w", encoding="utf-8") as f:
        f.writelines(new_lines)

    action = "Rotated keys in" if (source_path == ENV_PATH) else "Created"
    print(f"[OK] {action} `{ENV_PATH}` with fresh 128-bit CSPRNG keys.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
