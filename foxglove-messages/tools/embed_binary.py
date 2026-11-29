#!/usr/bin/env python3
"""Embed a binary schema artifact as a C++ byte array.

This is a development-time helper only; CMake and Conan never invoke it.
Usage:
    python tools/embed_binary.py schemas/protobuf/point_cloud.desc \
        --name kPointCloudFileDescriptorSet --per-line 12
"""

from __future__ import annotations

import argparse
import pathlib


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("input", type=pathlib.Path)
    parser.add_argument("--name", required=True, help="C++ array identifier")
    parser.add_argument("--per-line", type=int, default=12)
    args = parser.parse_args()

    data = args.input.read_bytes()
    lines = []
    for index in range(0, len(data), args.per_line):
        chunk = data[index : index + args.per_line]
        lines.append("    " + ", ".join(f"0x{byte:02x}" for byte in chunk) + ",")

    print(f"// {len(data)} bytes from {args.input.as_posix()}")
    print(f"static constexpr std::uint8_t {args.name}[] = {{")
    print("\n".join(lines))
    print("};")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
