#!/usr/bin/env python3
"""Generate user message wrappers for all four encodings under schemas/.

Inputs (built-in PointCloud files are skipped):
    schemas/protobuf/**/*.proto
    schemas/flatbuffer/**/*.fbs
    schemas/ros1/**/*.msg
    schemas/ros2/**/*.msg

Outputs under generated/user/<encoding>/:
    protobuf: cpp/, include/user_messages/protobuf/, src/
    flatbuffer: include/user_messages/flatbuffer/, src/
    ros1: include/user_messages/ros1/, src/
    ros2: include/user_messages/ros2/, src/

The generated .cpp files are appended by the core CMake to the four encoding
libraries (foxglove_messages_protobuf/flatbuffer/ros1/ros2). This script is the
only place that runs protoc/flatc; core CMake/Conan do not.

ROS1/ROS2 code generation intentionally supports a basic field subset:
primitive scalars, string, and vectors/fixed arrays of those. Nested/custom
message types, Header, time, and duration are rejected with a clear error.
"""

from __future__ import annotations

import argparse
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path
from typing import Dict, List, Optional, Sequence, Tuple

ROOT = Path(__file__).resolve().parent.parent
SCHEMAS = ROOT / "schemas"
GENERATED = ROOT / "generated" / "user"
CONAN_CACHE = ("p/**/bin/protoc.exe", "p/**/bin/protoc", "p/**/bin/flatc.exe", "p/**/bin/flatc")

BUILTIN = {
    "protobuf": "point_cloud.proto",
    "flatbuffer": "point_cloud.fbs",
    "ros1": "point_cloud.msg",
    "ros2": "point_cloud.msg",
}


def fail(message: str) -> None:
    print(f"error: {message}", file=sys.stderr)
    raise SystemExit(1)


def run(command: Sequence[object], *, cwd: Optional[Path] = None) -> None:
    printable = " ".join(str(part) for part in command)
    print(f"+ {printable}", flush=True)
    result = subprocess.run([str(part) for part in command], cwd=str(cwd) if cwd else None)
    if result.returncode != 0:
        raise SystemExit(result.returncode)


def write_text(path: Path, content: str) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open("w", encoding="utf-8", newline="\n") as handle:
        handle.write(content)


def fresh_dir(path: Path) -> None:
    if path.exists():
        shutil.rmtree(path)
    path.mkdir(parents=True, exist_ok=True)


def format_bytes(data: bytes, indent: str = "  ") -> str:
    lines = []
    for index in range(0, len(data), 12):
        chunk = data[index : index + 12]
        lines.append(indent + ", ".join(f"0x{byte:02x}" for byte in chunk) + ",")
    return "\n".join(lines)


def find_tool(name: str, explicit: Optional[Path]) -> Optional[Path]:
    if explicit is not None:
        candidate = explicit.expanduser()
        if not candidate.is_file():
            fail(f"--{name} is not a file: {candidate}")
        return candidate

    env_value = os.environ.get(name.upper())
    if env_value:
        candidate = Path(env_value).expanduser()
        if candidate.is_file():
            return candidate

    which_value = shutil.which(name)
    if which_value:
        return Path(which_value)

    conan_home = Path(os.environ.get("CONAN_HOME", Path.home() / ".conan2"))
    candidates: List[Path] = []
    for pattern in CONAN_CACHE:
        if pattern.endswith(f"{name}.exe") or pattern.endswith(f"/{name}"):
            candidates.extend(conan_home.glob(pattern))
    files = [candidate for candidate in candidates if candidate.is_file()]
    if not files:
        return None
    files.sort(key=lambda candidate: candidate.stat().st_mtime, reverse=True)
    return files[0]


def user_files(encoding: str, suffix: str) -> List[Path]:
    directory = SCHEMAS / encoding
    if not directory.is_dir():
        return []
    return [
        path for path in sorted(directory.rglob(f"*{suffix}"))
        if path.is_file() and path.name != BUILTIN[encoding]
    ]


# ---------------------------------------------------------------------------
# Protobuf
# ---------------------------------------------------------------------------

def read_varint(data: bytes, position: int) -> Tuple[int, int]:
    result = 0
    shift = 0
    while True:
        if position >= len(data):
            raise ValueError("truncated varint")
        byte = data[position]
        position += 1
        result |= (byte & 0x7F) << shift
        if not (byte & 0x80):
            return result, position
        shift += 7
        if shift > 63:
            raise ValueError("varint too long")


def iter_fields(data: bytes):
    position = 0
    while position < len(data):
        key, position = read_varint(data, position)
        field = key >> 3
        wire = key & 0x07
        if wire == 0:
            value, position = read_varint(data, position)
        elif wire == 1:
            value = data[position : position + 8]
            position += 8
        elif wire == 2:
            length, position = read_varint(data, position)
            value = data[position : position + length]
            position += length
        elif wire == 5:
            value = data[position : position + 4]
            position += 4
        else:
            raise ValueError(f"unsupported descriptor wire type {wire}")
        yield field, wire, value


def parse_message_descriptor(data: bytes) -> Tuple[str, bool]:
    name = ""
    has_nested = False
    for field, wire, value in iter_fields(data):
        if field == 1 and wire == 2:
            name = value.decode("utf-8")
        elif field == 3 and wire == 2:
            has_nested = True
    if not name:
        raise ValueError("message descriptor without a name")
    return name, has_nested


def parse_file_descriptor(data: bytes) -> Tuple[str, str, List[str], List[str]]:
    name = ""
    package = ""
    messages: List[str] = []
    dependencies: List[str] = []
    for field, wire, value in iter_fields(data):
        if field == 1 and wire == 2:
            name = value.decode("utf-8")
        elif field == 2 and wire == 2:
            package = value.decode("utf-8")
        elif field == 3 and wire == 2:
            dependencies.append(value.decode("utf-8").replace("\\", "/"))
        elif field == 4 and wire == 2:
            message_name, has_nested = parse_message_descriptor(value)
            if has_nested:
                raise ValueError(
                    f"{name or '<unknown file>'}: nested messages are not supported "
                    f"(found {message_name})"
                )
            messages.append(message_name)
    return name.replace("\\", "/"), package, messages, dependencies


def parse_descriptor_set(path: Path) -> List[Tuple[str, str, List[str], List[str]]]:
    data = path.read_bytes()
    files: List[Tuple[str, str, List[str], List[str]]] = []
    for field, wire, value in iter_fields(data):
        if field == 1 and wire == 2:
            files.append(parse_file_descriptor(value))
    return files


def generate_protobuf(files: List[Path], protoc: Optional[Path]) -> int:
    out = GENERATED / "protobuf"
    if not files:
        if out.exists():
            shutil.rmtree(out)
        return 0
    if protoc is None:
        fail("protoc not found; pass --protoc or install protobuf via Conan")
    fresh_dir(out)
    cpp_dir = out / "cpp"
    include_dir = out / "include"
    source_dir = out / "src"
    for path in (cpp_dir, include_dir, source_dir):
        path.mkdir(parents=True, exist_ok=True)

    root = SCHEMAS / "protobuf"
    relative_inputs = [path.relative_to(root).as_posix() for path in files]
    descriptor_path = out / "messages.desc"
    command: List[object] = [
        protoc, "-I", str(root),
        f"--cpp_out={cpp_dir}",
        f"--descriptor_set_out={descriptor_path}",
        "--include_imports",
        *relative_inputs,
    ]
    run(command, cwd=root)

    headers = list(cpp_dir.rglob("*.pb.h"))
    if not headers:
        fail("protoc did not produce .pb.h files for user protobuf schemas")
    for header in headers:
        destination = include_dir / "user_messages" / "protobuf" / "proto" / header.relative_to(cpp_dir)
        destination.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(header, destination)

    descriptor_files = parse_descriptor_set(descriptor_path)
    input_set = set(relative_inputs)
    selected = [
        (name, package, messages, dependencies)
        for name, package, messages, dependencies in descriptor_files
        if name in input_set
    ]
    if not selected:
        fail("descriptor set did not contain the user protobuf inputs")
    for name, _package, _messages, dependencies in selected:
        for dependency in dependencies:
            if dependency not in input_set:
                fail(
                    f"{name} imports {dependency}, which is not another user .proto under "
                    "schemas/protobuf; built-in/external imports are not generated"
                )

    schema_bytes = descriptor_path.read_bytes()
    headers_out: List[str] = []
    count = 0
    for file_name, package, messages, _dependencies in selected:
        proto_header = Path(
            "user_messages", "protobuf", "proto", Path(file_name).with_suffix(".pb.h")
        ).as_posix()
        for message in messages:
            parts = package.split(".") if package else []
            header = Path("user_messages", "protobuf", *parts, f"{message}.hpp").as_posix()
            source = Path("user_messages", "protobuf", *parts, f"{message}.cpp").as_posix()
            schema_name = ".".join([part for part in [package, message] if part])
            write_text(include_dir / header, render_protobuf_header(message, parts, proto_header))
            write_text(source_dir / source, render_protobuf_source(
                message, parts, header, schema_name, schema_bytes
            ))
            headers_out.append(header)
            count += 1
    write_all_header(include_dir / "user_messages" / "protobuf", headers_out)
    return count


def render_protobuf_header(message: str, parts: List[str], proto_header: str) -> str:
    namespace = "::".join(["user_messages", "protobuf", *parts])
    pb_type = "::" + "::".join([*parts, message])
    return f"""#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

#include <foxglove/schemas/schema.hpp>
#include <{proto_header}>

namespace {namespace} {{

class {message} {{
public:
  {pb_type}& message() noexcept {{ return message_; }}
  const {pb_type}& message() const noexcept {{ return message_; }}

  static foxglove::Schema schema() noexcept;
  static std::string_view message_encoding() noexcept;
  bool encode(std::uint8_t* ptr, std::size_t len, std::size_t* encoded_len) const;

private:
  {pb_type} message_;
}};

}}  // namespace {namespace}
"""


def render_protobuf_source(message: str, parts: List[str], header: str,
                           schema_name: str, schema_bytes: bytes) -> str:
    namespace = "::".join(["user_messages", "protobuf", *parts])
    return f"""#include <{header}>

#include <limits>

namespace {namespace} {{
namespace {{

constexpr std::uint8_t kSchema[] = {{
{format_bytes(schema_bytes)}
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


# ---------------------------------------------------------------------------
# FlatBuffers
# ---------------------------------------------------------------------------

def parse_fbs(path: Path) -> Tuple[str, str]:
    text = path.read_text(encoding="utf-8")
    namespace_match = re.search(r"(?m)^\s*namespace\s+([A-Za-z_][\w.]*)\s*;", text)
    root_match = re.search(r"(?m)^\s*root_type\s+([A-Za-z_]\w*)\s*;", text)
    if root_match is None:
        fail(f"{path}: no root_type declaration")
    namespace = namespace_match.group(1) if namespace_match else ""
    return namespace, root_match.group(1)


def generate_flatbuffer(files: List[Path], flatc: Optional[Path]) -> int:
    out = GENERATED / "flatbuffer"
    if not files:
        if out.exists():
            shutil.rmtree(out)
        return 0
    if flatc is None:
        fail("flatc not found; pass --flatc or build with with_flatbuffers=True")
    fresh_dir(out)
    proto_dir = out / "include" / "user_messages" / "flatbuffer" / "proto"
    source_dir = out / "src"
    bfbs_dir = out / "bfbs"
    for path in (proto_dir, source_dir, bfbs_dir):
        path.mkdir(parents=True, exist_ok=True)

    root = SCHEMAS / "flatbuffer"
    headers_out: List[str] = []
    count = 0
    used_roots: Dict[str, str] = {}

    for fbs in files:
        relative = fbs.relative_to(root)
        stem = fbs.stem
        namespace, root_type = parse_fbs(fbs)
        if root_type in used_roots:
            fail(f"{fbs}: root type {root_type} already used by {used_roots[root_type]}")
        used_roots[root_type] = str(fbs)

        run(
            [flatc, "-b", "--schema", "-o", str(bfbs_dir), str(relative)],
            cwd=root,
        )
        run(
            [flatc, "--cpp", "--gen-object-api", "-o", str(proto_dir), str(relative)],
            cwd=root,
        )

        bfbs_candidates = list(bfbs_dir.rglob(f"{stem}.bfbs"))
        header_candidates = list(proto_dir.rglob(f"{stem}_generated.h"))
        if not bfbs_candidates:
            fail(f"flatc did not produce {stem}.bfbs")
        if not header_candidates:
            fail(f"flatc did not produce {stem}_generated.h")
        bfbs_path = bfbs_candidates[0]
        generated_header = header_candidates[0]
        # Normalize to a flat include path used by the wrapper.
        normalized_header = proto_dir / f"{stem}_generated.h"
        if generated_header != normalized_header:
            shutil.copy2(generated_header, normalized_header)

        header = Path("user_messages", "flatbuffer", f"{root_type}.hpp").as_posix()
        source = Path("user_messages", "flatbuffer", f"{root_type}.cpp").as_posix()
        write_text(
            out / "include" / header,
            render_flatbuffer_header(root_type, namespace, stem),
        )
        write_text(
            source_dir / source,
            render_flatbuffer_source(root_type, namespace, header, bfbs_path.read_bytes()),
        )
        headers_out.append(header)
        count += 1

    write_all_header(out / "include" / "user_messages" / "flatbuffer", headers_out)
    return count


def render_flatbuffer_header(root_type: str, namespace: str, stem: str) -> str:
    cpp_namespace = "::".join(["user_messages", "flatbuffer"])
    native = "::" + "::".join([part for part in namespace.split(".") if part] + [f"{root_type}T"])
    return f"""#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

#include <foxglove/schemas/schema.hpp>
#include <user_messages/flatbuffer/proto/{stem}_generated.h>

namespace {cpp_namespace} {{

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


def render_flatbuffer_source(root_type: str, namespace: str, header: str,
                             bfbs: bytes) -> str:
    cpp_namespace = "::".join(["user_messages", "flatbuffer"])
    cpp_type = "::" + "::".join([part for part in namespace.split(".") if part])
    create = f"{cpp_type}::Create{root_type}" if cpp_type != "::" else f"::Create{root_type}"
    schema_name = ".".join([part for part in [namespace, root_type] if part])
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


# ---------------------------------------------------------------------------
# ROS 1 / ROS 2
# ---------------------------------------------------------------------------

ROS_TYPES: Dict[str, Tuple[str, str, int, int]] = {
    # msg type: (C++ type, writer suffix, size, cdr alignment)
    "bool": ("bool", "bool", 1, 1),
    "byte": ("std::uint8_t", "u8", 1, 1),
    "char": ("std::int8_t", "i8", 1, 1),
    "int8": ("std::int8_t", "i8", 1, 1),
    "uint8": ("std::uint8_t", "u8", 1, 1),
    "int16": ("std::int16_t", "i16", 2, 2),
    "uint16": ("std::uint16_t", "u16", 2, 2),
    "int32": ("std::int32_t", "i32", 4, 4),
    "uint32": ("std::uint32_t", "u32", 4, 4),
    "int64": ("std::int64_t", "i64", 8, 8),
    "uint64": ("std::uint64_t", "u64", 8, 8),
    "float32": ("float", "f32", 4, 4),
    "float64": ("double", "f64", 8, 8),
    "string": ("std::string", "string", 0, 4),
}

FIELD_RE = re.compile(r"^\s*([A-Za-z_][\w/]*)(?:\[(\d*)\])?\s+([A-Za-z_]\w*)\s*$")


def parse_msg(path: Path) -> Tuple[str, str, List[dict]]:
    # package from schemas/rosN/<package>/<Type>.msg
    for encoding in ("ros1", "ros2"):
        root = SCHEMAS / encoding
        try:
            rel = path.relative_to(root)
        except ValueError:
            continue
        break
    else:
        fail(f"{path}: not under schemas/ros1 or schemas/ros2")
    parts = rel.parts
    if len(parts) != 2:
        fail(f"{path}: expected schemas/{encoding}/<package>/<Type>.msg")
    package = parts[0]
    message = Path(parts[1]).stem

    fields: List[dict] = []
    for line_number, raw in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
        line = raw.split("#", 1)[0].strip()
        if not line or "=" in line:
            continue
        match = FIELD_RE.match(line)
        if match is None:
            fail(f"{path}:{line_number}: unsupported .msg line: {raw!r}")
        msg_type, array_length, name = match.group(1), match.group(2), match.group(3)
        if msg_type not in ROS_TYPES:
            fail(
                f"{path}:{line_number}: unsupported type {msg_type!r}; "
                "basic scalars/string and their arrays are supported"
            )
        cpp_type, writer, size, alignment = ROS_TYPES[msg_type]
        if array_length is None:
            kind = "scalar"
        elif array_length == "":
            kind = "dynamic"
        else:
            kind = "fixed"
            if int(array_length) <= 0:
                fail(f"{path}:{line_number}: invalid array length {array_length}")
        fields.append({
            "type": msg_type,
            "name": name,
            "kind": kind,
            "length": int(array_length) if kind == "fixed" else 0,
            "cpp_type": cpp_type,
            "writer": writer,
            "size": size,
            "alignment": alignment,
        })
    return package, message, fields


def generate_ros1(files: List[Path]) -> int:
    out = GENERATED / "ros1"
    if not files:
        if out.exists():
            shutil.rmtree(out)
        return 0
    fresh_dir(out)
    include_dir = out / "include"
    source_dir = out / "src"
    write_text(include_dir / "user_messages" / "ros1" / "serialization.hpp", ROS1_HELPER)
    headers_out: List[str] = []
    count = 0
    for path in files:
        package, message, fields = parse_msg(path)
        header = Path("user_messages", "ros1", package, f"{message}.hpp").as_posix()
        source = Path("user_messages", "ros1", package, f"{message}.cpp").as_posix()
        schema_text = path.read_bytes()
        write_text(include_dir / header, render_ros_header("ros1", package, message, fields))
        write_text(source_dir / source, render_ros1_source(
            package, message, header, schema_text, fields
        ))
        headers_out.append(header)
        count += 1
    write_all_header(include_dir / "user_messages" / "ros1", headers_out)
    return count


def generate_ros2(files: List[Path]) -> int:
    out = GENERATED / "ros2"
    if not files:
        if out.exists():
            shutil.rmtree(out)
        return 0
    fresh_dir(out)
    include_dir = out / "include"
    source_dir = out / "src"
    write_text(include_dir / "user_messages" / "ros2" / "cdr_writer.hpp", ROS2_HELPER)
    headers_out: List[str] = []
    count = 0
    for path in files:
        package, message, fields = parse_msg(path)
        header = Path("user_messages", "ros2", package, f"{message}.hpp").as_posix()
        source = Path("user_messages", "ros2", package, f"{message}.cpp").as_posix()
        schema_text = path.read_bytes()
        write_text(include_dir / header, render_ros_header("ros2", package, message, fields))
        write_text(source_dir / source, render_ros2_source(
            package, message, header, schema_text, fields
        ))
        headers_out.append(header)
        count += 1
    write_all_header(include_dir / "user_messages" / "ros2", headers_out)
    return count


def render_ros_header(encoding: str, package: str, message: str, fields: List[dict]) -> str:
    namespace = "::".join(["user_messages", encoding, package])
    includes = [
        "#include <cstddef>",
        "#include <cstdint>",
        "#include <string>",
        "#include <string_view>",
    ]
    if any(field["kind"] == "dynamic" for field in fields):
        includes.append("#include <vector>")
    if any(field["kind"] == "fixed" for field in fields):
        includes.append("#include <array>")
    includes.append("#include <foxglove/schemas/schema.hpp>")

    members = []
    for field in fields:
        if field["kind"] == "scalar":
            members.append(f"  {field['cpp_type']} {field['name']}{{}};")
        elif field["kind"] == "dynamic":
            members.append(f"  std::vector<{field['cpp_type']}> {field['name']};")
        else:
            members.append(f"  std::array<{field['cpp_type']}, {field['length']}> {field['name']}{{}};")
    return (
        "#pragma once\n\n"
        + "\n".join(includes)
        + f"\n\nnamespace {namespace} {{\n\nclass {message} {{\npublic:\n"
        + "\n".join(members)
        + "\n\n  static foxglove::Schema schema() noexcept;\n"
        + "  static std::string_view message_encoding() noexcept;\n"
        + "  bool encode(std::uint8_t* ptr, std::size_t len, std::size_t* encoded_len) const;\n"
        + "};\n\n"
        + f"}}  // namespace {namespace}\n"
    )


def render_ros1_source(package: str, message: str, header: str,
                       schema_text: bytes, fields: List[dict]) -> str:
    namespace = "::".join(["user_messages", "ros1", package])
    schema_name = f"{package}/{message}"
    size_lines = []
    write_lines = []
    for field in fields:
        name = field["name"]
        writer = field["writer"]
        size = field["size"]
        if field["kind"] == "scalar":
            if field["type"] == "string":
                size_lines.append(f"  needed += 4 + {name}.size();")
                write_lines.append(f"  detail::write_string(cursor, {name});")
            else:
                size_lines.append(f"  needed += {size};")
                write_lines.append(f"  detail::write_{writer}(cursor, {name});")
        elif field["kind"] == "dynamic":
            if field["type"] == "string":
                size_lines.append(f"  needed += 4;")
                size_lines.append(f"  for (const auto& item : {name}) needed += 4 + item.size();")
                write_lines.append(f"  detail::write_u32(cursor, static_cast<std::uint32_t>({name}.size()));")
                write_lines.append(f"  for (const auto& item : {name}) detail::write_string(cursor, item);")
            else:
                size_lines.append(f"  needed += 4 + {name}.size() * {size};")
                write_lines.append(f"  detail::write_u32(cursor, static_cast<std::uint32_t>({name}.size()));")
                write_lines.append(f"  for (const auto& item : {name}) detail::write_{writer}(cursor, item);")
        else:
            if field["type"] == "string":
                size_lines.append(f"  for (const auto& item : {name}) needed += 4 + item.size();")
                write_lines.append(f"  for (const auto& item : {name}) detail::write_string(cursor, item);")
            else:
                size_lines.append(f"  needed += {field['length']} * {size};")
                write_lines.append(f"  for (const auto& item : {name}) detail::write_{writer}(cursor, item);")
    return f"""#include <{header}>

#include <user_messages/ros1/serialization.hpp>

namespace {namespace} {{
namespace {{

constexpr std::uint8_t kSchema[] = {{
{format_bytes(schema_text)}
}};

}}  // namespace

foxglove::Schema {message}::schema() noexcept {{
  return {{"{schema_name}", "ros1msg", kSchema, sizeof(kSchema)}};
}}

std::string_view {message}::message_encoding() noexcept {{
  return "ros1";
}}

bool {message}::encode(std::uint8_t* ptr, std::size_t len,
                       std::size_t* encoded_len) const {{
  if (encoded_len == nullptr) {{
    return false;
  }}
  std::size_t needed = 0;
{os.linesep.join(size_lines)}
  *encoded_len = needed;
  if (ptr == nullptr || len < needed) {{
    return false;
  }}
  std::uint8_t* cursor = ptr;
{os.linesep.join(write_lines)}
  return true;
}}

}}  // namespace {namespace}
"""


def render_ros2_source(package: str, message: str, header: str,
                       schema_text: bytes, fields: List[dict]) -> str:
    namespace = "::".join(["user_messages", "ros2", package])
    schema_name = f"{package}/msg/{message}"
    write_lines = []
    for field in fields:
        name = field["name"]
        writer = field["writer"]
        alignment = field["alignment"]
        if field["kind"] == "scalar":
            if field["type"] == "string":
                write_lines.append(f"  writer.string({name});")
            else:
                write_lines.append(f"  writer.align({alignment});")
                write_lines.append(f"  writer.write_{writer}({name});")
        elif field["kind"] == "dynamic":
            write_lines.append("  writer.align(4);")
            write_lines.append(f"  writer.write_u32(static_cast<std::uint32_t>({name}.size()));")
            if field["type"] == "string":
                write_lines.append(f"  for (const auto& item : {name}) writer.string(item);")
            else:
                write_lines.append(f"  for (const auto& item : {name}) {{")
                write_lines.append(f"    writer.align({alignment});")
                write_lines.append(f"    writer.write_{writer}(item);")
                write_lines.append("  }")
        else:
            write_lines.append(f"  for (const auto& item : {name}) {{")
            if field["type"] == "string":
                write_lines.append("    writer.string(item);")
            else:
                write_lines.append(f"    writer.align({alignment});")
                write_lines.append(f"    writer.write_{writer}(item);")
            write_lines.append("  }")
    return f"""#include <{header}>

#include <user_messages/ros2/cdr_writer.hpp>

#include <cstring>

namespace {namespace} {{
namespace {{

constexpr std::uint8_t kSchema[] = {{
{format_bytes(schema_text)}
}};

}}  // namespace

foxglove::Schema {message}::schema() noexcept {{
  return {{"{schema_name}", "ros2msg", kSchema, sizeof(kSchema)}};
}}

std::string_view {message}::message_encoding() noexcept {{
  return "cdr";
}}

bool {message}::encode(std::uint8_t* ptr, std::size_t len,
                       std::size_t* encoded_len) const {{
  if (encoded_len == nullptr) {{
    return false;
  }}
  detail::CdrWriter writer;
{os.linesep.join(write_lines)}
  const auto& payload = writer.data();
  *encoded_len = payload.size();
  if (ptr == nullptr || len < payload.size()) {{
    return false;
  }}
  std::memcpy(ptr, payload.data(), payload.size());
  return true;
}}

}}  // namespace {namespace}
"""


def write_all_header(directory: Path, headers: List[str]) -> None:
    includes = "\n".join(f"#include <{header}>" for header in sorted(set(headers)))
    write_text(directory / "all.hpp",
               f"#pragma once\n// Generated by scripts/generate_user_messages.py. Do not edit.\n{includes}\n")


ROS1_HELPER = """#pragma once

#include <cstdint>
#include <cstring>
#include <string>

namespace user_messages::ros1::detail {

inline void write_u8(std::uint8_t*& cursor, std::uint8_t value) { *cursor++ = value; }
inline void write_i8(std::uint8_t*& cursor, std::int8_t value) {
  *cursor++ = static_cast<std::uint8_t>(value);
}
inline void write_bool(std::uint8_t*& cursor, bool value) { *cursor++ = value ? 1 : 0; }
inline void write_u16(std::uint8_t*& cursor, std::uint16_t value) {
  cursor[0] = static_cast<std::uint8_t>(value & 0xffu);
  cursor[1] = static_cast<std::uint8_t>((value >> 8) & 0xffu);
  cursor += 2;
}
inline void write_i16(std::uint8_t*& cursor, std::int16_t value) {
  write_u16(cursor, static_cast<std::uint16_t>(value));
}
inline void write_u32(std::uint8_t*& cursor, std::uint32_t value) {
  cursor[0] = static_cast<std::uint8_t>(value & 0xffu);
  cursor[1] = static_cast<std::uint8_t>((value >> 8) & 0xffu);
  cursor[2] = static_cast<std::uint8_t>((value >> 16) & 0xffu);
  cursor[3] = static_cast<std::uint8_t>((value >> 24) & 0xffu);
  cursor += 4;
}
inline void write_i32(std::uint8_t*& cursor, std::int32_t value) {
  write_u32(cursor, static_cast<std::uint32_t>(value));
}
inline void write_u64(std::uint8_t*& cursor, std::uint64_t value) {
  for (int index = 0; index < 8; ++index) {
    *cursor++ = static_cast<std::uint8_t>((value >> (8 * index)) & 0xffu);
  }
}
inline void write_i64(std::uint8_t*& cursor, std::int64_t value) {
  write_u64(cursor, static_cast<std::uint64_t>(value));
}
inline void write_f32(std::uint8_t*& cursor, float value) {
  std::uint32_t bits = 0;
  std::memcpy(&bits, &value, sizeof(bits));
  write_u32(cursor, bits);
}
inline void write_f64(std::uint8_t*& cursor, double value) {
  std::uint64_t bits = 0;
  std::memcpy(&bits, &value, sizeof(bits));
  write_u64(cursor, bits);
}
inline void write_string(std::uint8_t*& cursor, const std::string& value) {
  write_u32(cursor, static_cast<std::uint32_t>(value.size()));
  if (!value.empty()) {
    std::memcpy(cursor, value.data(), value.size());
    cursor += value.size();
  }
}

}  // namespace user_messages::ros1::detail
"""


ROS2_HELPER = """#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace user_messages::ros2::detail {

// XCDR1 little-endian writer with an RTPS SerializedPayload encapsulation
// header. Alignment is relative to the first byte after the 4-byte header.
class CdrWriter {
public:
  CdrWriter() : data_(4, 0) { data_[1] = 0x01; }

  void align(std::size_t alignment) {
    while ((data_.size() - 4) % alignment != 0) {
      data_.push_back(0);
    }
  }

  void write_u8(std::uint8_t value) { data_.push_back(value); }
  void write_i8(std::int8_t value) { data_.push_back(static_cast<std::uint8_t>(value)); }
  void write_bool(bool value) { data_.push_back(value ? 1 : 0); }
  void write_u16(std::uint16_t value) {
    data_.push_back(static_cast<std::uint8_t>(value & 0xffu));
    data_.push_back(static_cast<std::uint8_t>((value >> 8) & 0xffu));
  }
  void write_i16(std::int16_t value) { write_u16(static_cast<std::uint16_t>(value)); }
  void write_u32(std::uint32_t value) {
    for (int index = 0; index < 4; ++index) {
      data_.push_back(static_cast<std::uint8_t>((value >> (8 * index)) & 0xffu));
    }
  }
  void write_i32(std::int32_t value) { write_u32(static_cast<std::uint32_t>(value)); }
  void write_u64(std::uint64_t value) {
    for (int index = 0; index < 8; ++index) {
      data_.push_back(static_cast<std::uint8_t>((value >> (8 * index)) & 0xffu));
    }
  }
  void write_i64(std::int64_t value) { write_u64(static_cast<std::uint64_t>(value)); }
  void write_f32(float value) {
    std::uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    write_u32(bits);
  }
  void write_f64(double value) {
    std::uint64_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    write_u64(bits);
  }
  void string(const std::string& value) {
    align(4);
    write_u32(static_cast<std::uint32_t>(value.size() + 1));
    if (!value.empty()) {
      data_.insert(data_.end(), value.begin(), value.end());
    }
    data_.push_back(0);
  }

  const std::vector<std::uint8_t>& data() const { return data_; }

private:
  std::vector<std::uint8_t> data_;
};

}  // namespace user_messages::ros2::detail
"""


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Generate C++ wrappers for schemas/{protobuf,flatbuffer,ros1,ros2}."
    )
    parser.add_argument("--protoc", type=Path, help="protoc path (PATH/PROTOC/Conan cache fallback)")
    parser.add_argument("--flatc", type=Path, help="flatc path (PATH/FLATC/Conan cache fallback)")
    args = parser.parse_args()

    protobuf_files = user_files("protobuf", ".proto")
    flatbuffer_files = user_files("flatbuffer", ".fbs")
    ros1_files = user_files("ros1", ".msg")
    ros2_files = user_files("ros2", ".msg")

    if not any((protobuf_files, flatbuffer_files, ros1_files, ros2_files)):
        if GENERATED.exists():
            shutil.rmtree(GENERATED)
        print("no user schema files under schemas/ (nothing to generate)")
        return 0

    GENERATED.mkdir(parents=True, exist_ok=True)
    counts = {
        "protobuf": generate_protobuf(protobuf_files, find_tool("protoc", args.protoc)),
        "flatbuffer": generate_flatbuffer(flatbuffer_files, find_tool("flatc", args.flatc)),
        "ros1": generate_ros1(ros1_files),
        "ros2": generate_ros2(ros2_files),
    }
    print("generated user messages: " + ", ".join(
        f"{encoding}={count}" for encoding, count in counts.items()
    ))
    print(f"output: {GENERATED}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
