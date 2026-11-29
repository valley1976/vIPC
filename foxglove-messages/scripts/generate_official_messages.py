#!/usr/bin/env python3
"""Generate C++ wrappers and schema artifacts for the pinned official schemas.

This is an offline developer tool. The generated files under
generated/official/ are committed; CMake/Conan never run protoc or flatc.

Scope: Protobuf and FlatBuffers only. ROS 1/2 are handled by the M2 pipeline.

Usage:
    python scripts/generate_official_messages.py \
        --official schemas/official/sdk-v0.31.0 \
        --protoc /path/to/protoc --flatc /path/to/flatc
"""

from __future__ import annotations

import argparse
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path
from typing import List, Optional, Tuple

ROOT = Path(__file__).resolve().parent.parent
DEFAULT_OFFICIAL = ROOT / "schemas" / "official" / "sdk-v0.31.0"
DEFAULT_OUTPUT = ROOT / "generated" / "official"
CONAN_TOOL_PATTERNS = (
    "p/**/bin/protoc.exe", "p/**/bin/protoc",
    "p/**/bin/flatc.exe", "p/**/bin/flatc",
)


def fail(message: str) -> None:
    print(f"error: {message}", file=sys.stderr)
    raise SystemExit(1)


def run(command: List[object], cwd: Optional[Path] = None) -> None:
    printable = " ".join(str(part) for part in command)
    print(f"+ {printable}", flush=True)
    result = subprocess.run([str(part) for part in command], cwd=str(cwd) if cwd else None)
    if result.returncode != 0:
        raise SystemExit(result.returncode)


def write_text(path: Path, content: str) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open("w", encoding="utf-8", newline="\n") as handle:
        handle.write(content)


def format_bytes(data: bytes) -> str:
    lines = []
    for index in range(0, len(data), 12):
        chunk = data[index : index + 12]
        lines.append("  " + ", ".join(f"0x{byte:02x}" for byte in chunk) + ",")
    return "\n".join(lines)


def find_tool(name: str, explicit: Optional[Path]) -> Path:
    if explicit is not None:
        candidate = explicit.expanduser()
        if candidate.is_file():
            return candidate
        fail(f"--{name} is not a file: {candidate}")
    env_value = os.environ.get(name.upper())
    if env_value:
        candidate = Path(env_value).expanduser()
        if candidate.is_file():
            return candidate
    which_value = shutil.which(name)
    if which_value:
        return Path(which_value)
    conan_home = Path(os.environ.get("CONAN_HOME", Path.home() / ".conan2"))
    candidates = []
    for pattern in CONAN_TOOL_PATTERNS:
        if pattern.endswith(f"{name}.exe") or pattern.endswith(f"/{name}"):
            candidates.extend(path for path in conan_home.glob(pattern) if path.is_file())
    if not candidates:
        fail(f"{name} not found; pass --{name} PATH")
    candidates.sort(key=lambda path: path.stat().st_mtime, reverse=True)
    return candidates[0]


def protoc_include(protoc: Path) -> Optional[Path]:
    # Conan installs protoc at <pkg>/bin/protoc and the well-known types at
    # <pkg>/include/google/protobuf/timestamp.proto.
    for candidate in (protoc.parent.parent / "include", protoc.parent / "include"):
        if (candidate / "google" / "protobuf" / "timestamp.proto").is_file():
            return candidate
    for candidate in (Path("/usr/include"), Path("/usr/local/include")):
        if (candidate / "google" / "protobuf" / "timestamp.proto").is_file():
            return candidate
    return None


def parse_proto_identity(path: Path) -> Tuple[str, str, List[str]]:
    text = path.read_text(encoding="utf-8")
    package_match = re.search(r"(?m)^\s*package\s+([\w.]+)\s*;", text)
    package = package_match.group(1) if package_match else ""
    messages = re.findall(r"(?m)^\s*message\s+([A-Za-z_]\w*)\s*\{", text)
    if not messages:
        fail(f"{path}: no top-level message found")
    return package, path.stem, messages


def rewrite_namespace(path: Path, old: str, new: str) -> None:
    """Remap generated C++ namespaces to keep encodings linkable together.

    The official .proto/.fbs files all use ``foxglove`` as the language
    namespace. Including protoc and flatc generated headers in one translation
    unit would define conflicting ``foxglove::PointCloud`` types. The schema
    names stay ``foxglove.*``; only the C++ namespace is made encoding-specific.
    """
    text = path.read_text(encoding="utf-8")
    text = text.replace(f"namespace {old} {{", f"namespace {new} {{")
    text = text.replace(f"}}  // namespace {old}", f"}}  // namespace {new}")
    text = text.replace(f"::{old}::", f"::{new}::")
    text = text.replace(f"{old}::", f"{new}::")
    with path.open("w", encoding="utf-8", newline="\n") as handle:
        handle.write(text)


def generate_protobuf(official: Path, output: Path, protoc: Path) -> int:
    root = output / "protobuf"
    if root.exists():
        shutil.rmtree(root)
    cpp_dir = root / "cpp"
    include_dir = root / "include"
    source_dir = root / "src"
    desc_dir = root / "desc"
    for path in (cpp_dir, include_dir, source_dir, desc_dir):
        path.mkdir(parents=True, exist_ok=True)

    proto_root = official / "proto"
    proto_files = sorted((proto_root / "foxglove").glob("*.proto"))
    if not proto_files:
        fail(f"no official .proto files under {proto_root / 'foxglove'}")
    inputs = [path.relative_to(proto_root).as_posix() for path in proto_files]
    includes = ["-I", str(proto_root)]
    well_known = protoc_include(protoc)
    if well_known is not None:
        includes += ["-I", str(well_known)]

    run([
        protoc, *includes,
        f"--cpp_out={cpp_dir}",
        *inputs,
    ], cwd=proto_root)

    for generated in list(cpp_dir.rglob("*.pb.h")) + list(cpp_dir.rglob("*.pb.cc")):
        rewrite_namespace(generated, "foxglove", "foxglove_pb")
    headers = list(cpp_dir.rglob("*.pb.h"))
    if not headers:
        fail("protoc produced no .pb.h files")
    for header in headers:
        destination = include_dir / header.relative_to(cpp_dir)
        destination.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(header, destination)

    count = 0
    all_headers: List[str] = []
    for path, relative in zip(proto_files, inputs):
        descriptor = desc_dir / f"{path.stem}.desc"
        run([
            protoc, *includes,
            f"--descriptor_set_out={descriptor}",
            "--include_imports",
            relative,
        ], cwd=proto_root)
        package, stem, messages = parse_proto_identity(path)
        proto_header = Path(relative).with_suffix(".pb.h").as_posix()
        schema_bytes = descriptor.read_bytes()
        for message in messages:
            header = Path(
                "foxglove", "schemas", "protobuf", f"{message}.hpp"
            ).as_posix()
            source = Path(
                "foxglove", "schemas", "protobuf", f"{message}.cpp"
            ).as_posix()
            schema_name = ".".join(part for part in (package, message) if part)
            write_text(
                include_dir / header,
                render_protobuf_header(message, package, proto_header, schema_name),
            )
            write_text(
                source_dir / source,
                render_protobuf_source(
                    message, package, header, schema_name, schema_bytes
                ),
            )
            all_headers.append(header)
            count += 1
    write_all_header(include_dir / "foxglove" / "schemas" / "protobuf", all_headers)
    write_manifest(include_dir / "foxglove" / "schemas" / "protobuf", "protobuf",
                   all_headers)
    return count


def render_protobuf_header(
    message: str, package: str, proto_header: str, schema_name: str
) -> str:
    namespace = "foxglove::schemas::protobuf"
    parts = package.split(".") if package else []
    if parts and parts[0] == "foxglove":
        parts[0] = "foxglove_pb"
    qualified = "::".join(parts + [message])
    return f"""#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

#include <foxglove/schemas/schema.hpp>
#include <{proto_header}>

namespace {namespace} {{

// Thin wrapper around the protoc-generated message. Fields and nested enums are
// reached through message(); schema bytes are the pinned official descriptor.
class {message} {{
public:
  ::{qualified}& message() noexcept {{ return message_; }}
  const ::{qualified}& message() const noexcept {{ return message_; }}

  static foxglove::Schema schema() noexcept;
  static std::string_view message_encoding() noexcept;
  bool encode(std::uint8_t* ptr, std::size_t len, std::size_t* encoded_len) const;

private:
  ::{qualified} message_;
}};

}}  // namespace {namespace}
"""


def render_protobuf_source(
    message: str, package: str, header: str, schema_name: str, schema: bytes
) -> str:
    namespace = "foxglove::schemas::protobuf"
    return f"""#include <{header}>

#include <limits>

namespace {namespace} {{
namespace {{

constexpr std::uint8_t kSchema[] = {{
{format_bytes(schema)}
}};

}}  // namespace

foxglove::Schema {message}::schema() noexcept {{
  return {{"{schema_name}", "protobuf", kSchema, sizeof(kSchema)}};
}}

std::string_view {message}::message_encoding() noexcept {{
  return "protobuf";
}}

bool {message}::encode(std::uint8_t* ptr, std::size_t len,
                       std::size_t* encoded_len) const {{
  if (encoded_len == nullptr) {{
    return false;
  }}
  const std::size_t needed = message_.ByteSizeLong();
  *encoded_len = needed;
  if (needed == 0) {{
    return true;
  }}
  if (ptr == nullptr || len < needed) {{
    return false;
  }}
  if (needed > static_cast<std::size_t>(std::numeric_limits<int>::max())) {{
    *encoded_len = 0;
    return false;
  }}
  return message_.SerializeToArray(ptr, static_cast<int>(needed));
}}

}}  // namespace {namespace}
"""


def parse_fbs(path: Path) -> Tuple[str, Optional[str]]:
    text = path.read_text(encoding="utf-8")
    namespace_match = re.search(r"(?m)^\s*namespace\s+([\w.]+)\s*;", text)
    root_match = re.search(r"(?m)^\s*root_type\s+([A-Za-z_]\w*)\s*;", text)
    namespace = namespace_match.group(1) if namespace_match else ""
    return namespace, root_match.group(1) if root_match else None


def generate_flatbuffer(official: Path, output: Path, flatc: Path) -> int:
    root = output / "flatbuffer"
    if root.exists():
        shutil.rmtree(root)
    include_dir = root / "include" / "foxglove"
    source_dir = root / "src" / "foxglove" / "schemas" / "flatbuffer"
    bfbs_dir = root / "bfbs"
    for path in (include_dir, source_dir, bfbs_dir):
        path.mkdir(parents=True, exist_ok=True)

    fbs_dir = official / "flatbuffer"
    files = sorted(fbs_dir.glob("*.fbs"))
    if not files:
        fail(f"no official .fbs files under {fbs_dir}")
    count = 0
    all_headers: List[str] = []
    used_roots = set()
    for path in files:
        # Every .fbs contributes a generated header (Time/Duration are structs
        # without root_type and are pulled in by other schemas).
        run([
            flatc, "--cpp", "--gen-object-api",
            "-o", str(include_dir), path.name,
        ], cwd=fbs_dir)
        generated_header = include_dir / f"{path.stem}_generated.h"
        if generated_header.is_file():
            rewrite_namespace(generated_header, "foxglove", "foxglove_fb")
        namespace, root_type = parse_fbs(path)
        if root_type is None:
            continue
        if root_type in used_roots:
            fail(f"duplicate official root_type: {root_type}")
        used_roots.add(root_type)
        bfbs = bfbs_dir / f"{path.stem}.bfbs"
        run([
            flatc, "-b", "--schema", "-o", str(bfbs_dir), path.name,
        ], cwd=fbs_dir)
        if not bfbs.is_file():
            fail(f"flatc did not produce {bfbs}")
        header = Path(
            "foxglove", "schemas", "flatbuffer", f"{root_type}.hpp"
        ).as_posix()
        source = Path(
            "foxglove", "schemas", "flatbuffer", f"{root_type}.cpp"
        ).as_posix()
        write_text(
            root / "include" / header,
            render_flatbuffer_header(root_type, namespace),
        )
        write_text(
            source_dir / f"{root_type}.cpp",
            render_flatbuffer_source(
                root_type, namespace, header, bfbs.read_bytes()
            ),
        )
        all_headers.append(header)
        count += 1
    write_all_header(root / "include" / "foxglove" / "schemas" / "flatbuffer",
                     all_headers)
    write_manifest(root / "include" / "foxglove" / "schemas" / "flatbuffer",
                   "flatbuffer", all_headers)
    return count


def render_flatbuffer_header(root_type: str, namespace: str) -> str:
    cpp_namespace = "foxglove::schemas::flatbuffer"
    parts = namespace.split(".") if namespace else []
    if parts and parts[0] == "foxglove":
        parts[0] = "foxglove_fb"
    native = "::" + "::".join([part for part in parts if part] + [f"{root_type}T"])
    return f"""#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

#include <foxglove/schemas/schema.hpp>
#include <foxglove/{root_type}_generated.h>

namespace {cpp_namespace} {{

// Thin wrapper around the flatc object API. Fields and enums are reached
// through message(); schema bytes are the pinned official .bfbs.
class {root_type} {{
public:
  {native}& message() noexcept {{ return message_; }}
  const {native}& message() const noexcept {{ return message_; }}

  static foxglove::Schema schema() noexcept;
  static std::string_view message_encoding() noexcept;
  bool encode(std::uint8_t* ptr, std::size_t len, std::size_t* encoded_len) const;

private:
  {native} message_;
}};

}}  // namespace {cpp_namespace}
"""


def render_flatbuffer_source(
    root_type: str, namespace: str, header: str, bfbs: bytes
) -> str:
    cpp_namespace = "foxglove::schemas::flatbuffer"
    parts = namespace.split(".") if namespace else []
    if parts and parts[0] == "foxglove":
        parts[0] = "foxglove_fb"
    cpp_type = "::" + "::".join(part for part in parts if part)
    create = f"{cpp_type}::Create{root_type}" if cpp_type != "::" else f"::Create{root_type}"
    schema_name = ".".join(part for part in (namespace, root_type) if part)
    return f"""#include <{header}>

#include <flatbuffers/flatbuffers.h>

#include <cstring>

namespace {cpp_namespace} {{
namespace {{

constexpr std::uint8_t kSchema[] = {{
{format_bytes(bfbs)}
}};

}}  // namespace

foxglove::Schema {root_type}::schema() noexcept {{
  return {{"{schema_name}", "flatbuffer", kSchema, sizeof(kSchema)}};
}}

std::string_view {root_type}::message_encoding() noexcept {{
  return "flatbuffer";
}}

bool {root_type}::encode(std::uint8_t* ptr, std::size_t len,
                         std::size_t* encoded_len) const {{
  if (encoded_len == nullptr) {{
    return false;
  }}
  flatbuffers::FlatBufferBuilder builder(1024);
  const auto root = {create}(builder, &message_);
  builder.Finish(root);
  const std::size_t needed = builder.GetSize();
  *encoded_len = needed;
  if (ptr == nullptr || len < needed) {{
    return false;
  }}
  std::memcpy(ptr, builder.GetBufferPointer(), needed);
  return true;
}}

}}  // namespace {cpp_namespace}
"""


def write_all_header(directory: Path, headers: List[str]) -> None:
    includes = "\n".join(f"#include <{header}>" for header in sorted(set(headers)))
    write_text(
        directory / "all.hpp",
        "#pragma once\n// Generated from the pinned official schemas. Do not edit.\n"
        + includes + "\n",
    )


def write_manifest(directory: Path, encoding: str, headers: List[str]) -> None:
    classes = sorted(Path(header).stem for header in headers)
    entries = "\n".join(f"    {class_name}::schema()," for class_name in classes)
    write_text(
        directory / "manifest.hpp",
        f"""#pragma once

#include <vector>

#include <foxglove/schemas/{encoding}/all.hpp>

namespace foxglove::schemas::{encoding}::manifest {{

inline std::vector<foxglove::Schema> all_schemas() {{
  return {{
{entries}
  }};
}}

}}  // namespace foxglove::schemas::{encoding}::manifest
""",
    )


def main() -> int:
    parser = argparse.ArgumentParser(description="Generate official Protobuf/FlatBuffers wrappers.")
    parser.add_argument("--official", type=Path, default=DEFAULT_OFFICIAL)
    parser.add_argument("--output", type=Path, default=DEFAULT_OUTPUT)
    parser.add_argument("--protoc", type=Path)
    parser.add_argument("--flatc", type=Path)
    args = parser.parse_args()

    official = args.official.expanduser().resolve()
    output = args.output.expanduser().resolve()
    for relative in ("proto/foxglove", "flatbuffer"):
        if not (official / relative).is_dir():
            fail(f"missing {relative} under {official}")

    protoc = find_tool("protoc", args.protoc)
    flatc = find_tool("flatc", args.flatc)
    output.mkdir(parents=True, exist_ok=True)
    protobuf_count = generate_protobuf(official, output, protoc)
    flatbuffer_count = generate_flatbuffer(official, output, flatc)
    print(f"generated official wrappers: protobuf={protobuf_count} flatbuffer={flatbuffer_count}")
    print(f"output: {output}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
