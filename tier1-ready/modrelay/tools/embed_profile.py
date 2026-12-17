"""Generate the guest profile block."""
import argparse
import json
import struct
from pathlib import Path


def read_profile(path):
    profile = json.loads(path.read_text(encoding="utf-8-sig"))
    if profile.get("schema") != 1 or not isinstance(profile.get("id"), str) or not profile["id"]:
        raise ValueError(f"Invalid ModRelay profile: {path}")
    return profile


def profile_blob(path):
    profile = read_profile(path)
    payload = json.dumps(profile, ensure_ascii=False, separators=(",", ":")).encode() + b"\0"
    if len(payload) > 64 * 1024:
        raise ValueError(f"ModRelay profile exceeds 64 KiB: {path}")
    mod_id = 2166136261
    for byte in profile["id"].encode():
        mod_id = ((mod_id ^ byte) * 16777619) & 0xffffffff
    return struct.pack("<5I", 0x4c52444d, 0x464f5250, 1, mod_id, len(payload)) + payload


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("mode", choices=("blob",))
    parser.add_argument("output", type=Path)
    parser.add_argument("profile", type=Path)
    args = parser.parse_args()
    args.output.write_bytes(profile_blob(args.profile))


if __name__ == "__main__":
    main()
