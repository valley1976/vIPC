#!/usr/bin/env python3
"""Generate C++ wrappers and MCAP schemas for the official ROS 1/2 messages.

The official Foxglove ROS messages depend on standard ROS packages
(geometry_msgs, builtin_interfaces) and on other foxglove_msgs messages. This
tool builds a small dependency graph, generates C++ structs/writers, and emits
the MCAP ros1msg / ros2msg schema text with dependencies.

This is an offline developer tool; CMake/Conan never run it.

Usage:
    python scripts/generate_official_ros_messages.py \
        --official schemas/official/sdk-v0.31.0
"""

from __future__ import annotations

import argparse
import re
import shutil
import sys
from dataclasses import dataclass, field
from pathlib import Path
from typing import Dict, List, Optional, Sequence, Set, Tuple

ROOT = Path(__file__).resolve().parent.parent
DEFAULT_OFFICIAL = ROOT / "schemas" / "official" / "sdk-v0.31.0"
DEFAULT_OUTPUT = ROOT / "generated" / "official"

PRIMITIVES = {
    "bool": ("bool", "bool", 1, 1),
    "byte": ("std::int8_t", "i8", 1, 1),
    "char": ("std::uint8_t", "u8", 1, 1),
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
}


def fail(message: str) -> None:
    print(f"error: {message}", file=sys.stderr)
    raise SystemExit(1)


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


@dataclass
class RosField:
    type_name: str
    name: str
    kind: str  # scalar/string/time/message
    array: str  # "", dynamic, fixed
    length: int
    cpp_type: str
    include: str
    align: int
    elem_align: int
    writer: str = ""


@dataclass
class RosMessage:
    encoding: str
    package: str
    name: str
    namespace: str
    header: str
    source: str
    fields: List[RosField]
    constants: List[Tuple[str, str, str]]
    text: str
    custom: bool
    dependencies: Set[str] = field(default_factory=set)
    alignment: int = 1

    @property
    def key(self) -> str:
        return f"{self.package}/{self.name}"

    @property
    def schema_name(self) -> str:
        if self.encoding == "ros2":
            return f"{self.package}/msg/{self.name}"
        return f"{self.package}/{self.name}"


def parse_constants(text: str) -> List[Tuple[str, str, str]]:
    constants: List[Tuple[str, str, str]] = []
    for raw in text.splitlines():
        line = raw.split("#", 1)[0].strip()
        if not line or "=" not in line:
            continue
        match = re.match(r"([A-Za-z_]\w*)\s+([A-Za-z_]\w*)\s*=\s*(.+)$", line)
        if match:
            constants.append((match.group(1), match.group(2), match.group(3).strip()))
    return constants


def parse_fields(
    encoding: str,
    messages: Dict[str, "RosMessage"],
    standard_keys: Set[str],
    text: str,
    path: Path,
) -> List[RosField]:
    fields: List[RosField] = []
    for raw in text.splitlines():
        line = raw.split("#", 1)[0].strip()
        if not line or "=" in line:
            continue
        match = re.match(
            r"([A-Za-z_][\w/]*)(\[([0-9]*)\])?\s+([A-Za-z_]\w*)\s*$",
            line,
        )
        if not match:
            fail(f"{path}: unsupported field line: {raw!r}")
        type_name = match.group(1)
        array = "dynamic" if match.group(2) == "[]" else ("fixed" if match.group(2) else "")
        length = int(match.group(3)) if match.group(3) else 0
        field_name = match.group(4)

        writer = ""
        if type_name in PRIMITIVES:
            cpp_type, writer, size, align = PRIMITIVES[type_name]
            kind = "scalar"
            include = ""
            elem_align = align
        elif type_name == "string":
            cpp_type, writer, size, align = "std::string", "string", 4, 4
            kind = "string"
            include = ""
            elem_align = 4
        elif type_name in ("time", "duration"):
            if encoding != "ros1":
                fail(f"{path}: {type_name} is only valid in ROS1")
            cpp_type = "Time" if type_name == "time" else "Duration"
            kind = "message"
            include = f"<foxglove/schemas/ros1/{cpp_type}.hpp>"
            size, align, elem_align = 0, 4, 4
        elif "/" in type_name:
            package, type_part = type_name.split("/", 1)
            key = f"{package}/{type_part}"
            if key not in messages and key not in standard_keys:
                fail(f"{path}: unknown ROS type {type_name}")
            cpp_type = type_part if package == "foxglove_msgs" else f"{package}::{type_part}"
            kind = "message"
            if package == "foxglove_msgs":
                include = f"<foxglove/schemas/{encoding}/{type_part}.hpp>"
            else:
                include = f"<foxglove/schemas/{encoding}/{package}/{type_part}.hpp>"
            size, align = 0, 4
            elem_align = 4
        else:
            fail(f"{path}: unsupported ROS type {type_name}")

        if array == "dynamic":
            cpp_type = f"std::vector<{cpp_type}>"
            align = 4
        elif array == "fixed":
            cpp_type = f"std::array<{cpp_type}, {length}>"
            align = elem_align

        fields.append(RosField(
            type_name=type_name,
            name=field_name,
            kind=kind,
            array=array,
            length=length,
            cpp_type=cpp_type,
            include=include,
            align=align,
            elem_align=elem_align,
            writer=writer,
        ))
    return fields


def standard_message(
    encoding: str,
    package: str,
    name: str,
    text: str,
    fields: List[RosField],
) -> RosMessage:
    namespace = f"foxglove::schemas::{encoding}"
    if package != "foxglove_msgs":
        namespace += f"::{package}"
    header = (
        f"foxglove/schemas/{encoding}/{package}/{name}.hpp"
        if package != "foxglove_msgs"
        else f"foxglove/schemas/{encoding}/{name}.hpp"
    )
    source = header[:-4] + ".cpp"
    return RosMessage(
        encoding=encoding,
        package=package,
        name=name,
        namespace=namespace,
        header=header,
        source=source,
        fields=fields,
        constants=[],
        text=text,
        custom=False,
    )


def standard_messages(encoding: str) -> List[RosMessage]:
    messages: List[RosMessage] = []
    if encoding == "ros1":
        messages.append(standard_message(
            encoding, "foxglove_msgs", "Time",
            "uint32 sec\nuint32 nsec\n",
            [
                RosField("uint32", "sec", "scalar", "", 0, "std::uint32_t", "", 4, 4, "u32"),
                RosField("uint32", "nsec", "scalar", "", 0, "std::uint32_t", "", 4, 4, "u32"),
            ],
        ))
        messages.append(standard_message(
            encoding, "foxglove_msgs", "Duration",
            "int32 sec\nint32 nsec\n",
            [
                RosField("int32", "sec", "scalar", "", 0, "std::int32_t", "", 4, 4, "i32"),
                RosField("int32", "nsec", "scalar", "", 0, "std::int32_t", "", 4, 4, "i32"),
            ],
        ))
    else:
        messages.append(standard_message(
            encoding, "builtin_interfaces", "Time",
            "int32 sec\nuint32 nanosec\n",
            [
                RosField("int32", "sec", "scalar", "", 0, "std::int32_t", "", 4, 4, "i32"),
                RosField("uint32", "nanosec", "scalar", "", 0, "std::uint32_t", "", 4, 4, "u32"),
            ],
        ))
        messages.append(standard_message(
            encoding, "builtin_interfaces", "Duration",
            "int32 sec\nint32 nanosec\n",
            [
                RosField("int32", "sec", "scalar", "", 0, "std::int32_t", "", 4, 4, "i32"),
                RosField("int32", "nanosec", "scalar", "", 0, "std::int32_t", "", 4, 4, "i32"),
            ],
        ))

    messages.append(standard_message(
        encoding, "geometry_msgs", "Point",
        "float64 x\nfloat64 y\nfloat64 z\n",
        [
            RosField("float64", "x", "scalar", "", 0, "double", "", 8, 8, "f64"),
            RosField("float64", "y", "scalar", "", 0, "double", "", 8, 8, "f64"),
            RosField("float64", "z", "scalar", "", 0, "double", "", 8, 8, "f64"),
        ],
    ))
    messages.append(standard_message(
        encoding, "geometry_msgs", "Vector3",
        "float64 x\nfloat64 y\nfloat64 z\n",
        [
            RosField("float64", "x", "scalar", "", 0, "double", "", 8, 8, "f64"),
            RosField("float64", "y", "scalar", "", 0, "double", "", 8, 8, "f64"),
            RosField("float64", "z", "scalar", "", 0, "double", "", 8, 8, "f64"),
        ],
    ))
    messages.append(standard_message(
        encoding, "geometry_msgs", "Quaternion",
        "float64 x\nfloat64 y\nfloat64 z\nfloat64 w\n",
        [
            RosField("float64", "x", "scalar", "", 0, "double", "", 8, 8, "f64"),
            RosField("float64", "y", "scalar", "", 0, "double", "", 8, 8, "f64"),
            RosField("float64", "z", "scalar", "", 0, "double", "", 8, 8, "f64"),
            RosField("float64", "w", "scalar", "", 0, "double", "", 8, 8, "f64"),
        ],
    ))
    messages.append(standard_message(
        encoding, "geometry_msgs", "Pose",
        "geometry_msgs/Point position\ngeometry_msgs/Quaternion orientation\n",
        [
            RosField("geometry_msgs/Point", "position", "message", "", 0,
                     "geometry_msgs::Point", f"<foxglove/schemas/{encoding}/geometry_msgs/Point.hpp>",
                     8, 8),
            RosField("geometry_msgs/Quaternion", "orientation", "message", "", 0,
                     "geometry_msgs::Quaternion", f"<foxglove/schemas/{encoding}/geometry_msgs/Quaternion.hpp>",
                     8, 8),
        ],
    ))
    return messages


def load_messages(official: Path, encoding: str) -> Tuple[List[RosMessage], Dict[str, RosMessage]]:
    directory = official / encoding
    files = sorted(directory.glob("*.msg"))
    if not files:
        fail(f"no official .msg files under {directory}")
    messages: List[RosMessage] = []
    by_key: Dict[str, RosMessage] = {}
    for path in files:
        text = path.read_text(encoding="utf-8")
        first = next((line.strip() for line in text.splitlines() if line.strip()), "")
        package = "foxglove_msgs"
        name = path.stem
        if first.startswith("#") and "foxglove_msgs" in first:
            name = first.split("/")[-1].strip()
        namespace = f"foxglove::schemas::{encoding}"
        header = f"foxglove/schemas/{encoding}/{name}.hpp"
        message = RosMessage(
            encoding=encoding,
            package=package,
            name=name,
            namespace=namespace,
            header=header,
            source=f"foxglove/schemas/{encoding}/{name}.cpp",
            fields=[],
            constants=parse_constants(text),
            text=text,
            custom=True,
        )
        by_key[message.key] = message
        messages.append(message)
    standard = standard_messages(encoding)
    standard_by_key = {message.key: message for message in standard}
    all_messages = standard + messages
    all_by_key = {**standard_by_key, **by_key}
    for message in all_messages:
        message.fields = parse_fields(
            encoding, all_by_key, set(standard_by_key), message.text, directory / f"{message.name}.msg"
        )
        for field in message.fields:
            if field.kind == "message" and "/" in field.type_name:
                message.dependencies.add(field.type_name)
        message.alignment = compute_alignment(message, all_by_key)
    return all_messages, all_by_key


def field_alignment(field: RosField, messages: Dict[str, RosMessage]) -> int:
    if field.array == "fixed":
        return field.elem_align
    if field.array == "dynamic":
        return 4
    if field.kind == "scalar":
        return field.align
    if field.kind == "string":
        return 4
    if field.kind == "message" and "/" in field.type_name:
        return messages[field.type_name].alignment
    if field.kind == "message":
        return 4
    return 4


def compute_alignment(message: RosMessage, messages: Dict[str, RosMessage]) -> int:
    alignment = 1
    for field in message.fields:
        alignment = max(alignment, field_alignment(field, messages))
    return alignment


def dependency_key(field: RosField) -> Optional[str]:
    if field.kind == "message" and "/" in field.type_name:
        return field.type_name
    return None


def write_field_code(field: RosField, encoding: str) -> List[str]:
    lines: List[str] = []
    value = f"value.{field.name}"
    align = field.elem_align
    if field.array == "dynamic":
        if encoding == "ros2":
            lines.append("  writer.align(4);")
        lines.append("  writer.write_u32(static_cast<std::uint32_t>(%s.size()));" % value)
        lines.append(f"  for (const auto& item : {value}) {{")
        if field.kind == "scalar":
            if encoding == "ros2":
                lines.append(f"    writer.align({align});")
            lines.append(f"    writer.write_{field.writer}(item);")
        elif field.kind == "string":
            lines.append("    writer.write_string(item);")
        else:
            lines.append("    write(writer, item);")
        lines.append("  }")
    elif field.array == "fixed":
        lines.append(f"  for (const auto& item : {value}) {{")
        if field.kind == "scalar":
            if encoding == "ros2":
                lines.append(f"    writer.align({align});")
            lines.append(f"    writer.write_{field.writer}(item);")
        elif field.kind == "string":
            lines.append("    writer.write_string(item);")
        else:
            lines.append("    write(writer, item);")
        lines.append("  }")
    else:
        if field.kind == "scalar":
            if encoding == "ros2":
                lines.append(f"  writer.align({field.align});")
            lines.append(f"  writer.write_{field.writer}({value});")
        elif field.kind == "string":
            lines.append(f"  writer.write_string({value});")
        else:
            lines.append(f"  write(writer, {value});")
    return lines


def render_header(message: RosMessage, encoding: str) -> str:
    includes = [
        "#include <cstddef>",
        "#include <cstdint>",
        "#include <string>",
    ]
    if any(field.array == "dynamic" for field in message.fields):
        includes.append("#include <vector>")
    if any(field.array == "fixed" for field in message.fields):
        includes.append("#include <array>")
    if message.custom:
        includes.append("#include <string_view>")
        includes.append("#include <foxglove/schemas/schema.hpp>")
    for field in message.fields:
        if field.include and field.include not in includes:
            includes.append(f"#include {field.include}")
    includes.append(f"#include <foxglove/schemas/{encoding}/detail/writer.hpp>")

    members: List[str] = []
    for field in message.fields:
        members.append(f"  {field.cpp_type} {field.name}{{}};")
    for const_type, const_name, const_value in message.constants:
        cpp_type = PRIMITIVES.get(const_type, ("std::string", "", 0, 0))[0]
        if const_type == "string":
            escaped = const_value.strip().strip('"').replace("\\", "\\\\").replace('"', '\\"')
            members.append(f'  static constexpr const char* {const_name} = "{escaped}";')
        else:
            members.append(f"  static constexpr {cpp_type} {const_name} = {const_value};")

    methods: List[str] = []
    if message.custom:
        methods = [
            "  static foxglove::Schema schema() noexcept;",
            "  static std::string_view message_encoding() noexcept;",
            "  bool encode(std::uint8_t* ptr, std::size_t len, std::size_t* encoded_len) const;",
        ]
    alignment = ""
    if encoding == "ros2":
        alignment = f"  static constexpr std::size_t kAlignment = {message.alignment};\n"
    writer_type = "Ros2Writer" if encoding == "ros2" else "Ros1Writer"
    body = "\n".join(members)
    method_text = "\n".join(methods)
    return f"""#pragma once

{chr(10).join(includes)}

namespace {message.namespace} {{

class {message.name} {{
public:
{body}
{alignment}
{method_text}
}};

void write(detail::{writer_type}& writer, const {message.name}& value);

}}  // namespace {message.namespace}
"""


def render_source(message: RosMessage, encoding: str, schema: Optional[bytes]) -> str:
    writer_type = "Ros2Writer" if encoding == "ros2" else "Ros1Writer"
    message_encoding = "cdr" if encoding == "ros2" else "ros1"
    lines: List[str] = [f"#include <{message.header}>", ""]
    if schema is not None:
        lines += [
            "namespace {",
            "",
            "constexpr std::uint8_t kSchema[] = {",
            format_bytes(schema),
            "};",
            "",
            "}  // namespace",
            "",
        ]
    lines += [
        f"namespace {message.namespace} {{",
        "",
    ]
    if schema is not None:
        lines += [
            f"foxglove::Schema {message.name}::schema() noexcept {{",
            f'  return {{"{message.schema_name}", "{encoding}msg", kSchema, sizeof(kSchema)}};',
            "}",
            "",
            f"std::string_view {message.name}::message_encoding() noexcept {{",
            f'  return "{message_encoding}";',
            "}",
            "",
            f"bool {message.name}::encode(std::uint8_t* ptr, std::size_t len,",
            "                      std::size_t* encoded_len) const {",
            "  if (encoded_len == nullptr) {",
            "    return false;",
            "  }",
            f"  detail::{writer_type} writer;",
            f"  write(writer, *this);",
            "  const auto& payload = writer.data();",
            "  *encoded_len = payload.size();",
            "  if (ptr == nullptr || len < payload.size()) {",
            "    return false;",
            "  }",
            "  std::memcpy(ptr, payload.data(), payload.size());",
            "  return true;",
            "}",
            "",
        ]
    lines += [
        f"void write(detail::{writer_type}& writer, const {message.name}& value) {{",
    ]
    if encoding == "ros2":
        lines.append(f"  writer.align({message.alignment});")
    for field in message.fields:
        lines += write_field_code(field, encoding)
    lines += [
        "}",
        "",
        f"}}  // namespace {message.namespace}",
    ]
    return "\n".join(lines) + "\n"


def schema_for(message: RosMessage, messages: Dict[str, RosMessage]) -> bytes:
    visited: Set[str] = set()
    ordered: List[RosMessage] = []

    def visit(current: RosMessage) -> None:
        if current.key in visited:
            return
        visited.add(current.key)
        for field in current.fields:
            key = dependency_key(field)
            if key is None or key not in messages:
                continue
            visit(messages[key])
        if current.key != message.key:
            ordered.append(current)

    visit(message)
    text = message.text
    separator = "=" * 80
    if message.encoding == "ros1":
        for dependency in ordered:
            text += f"\n{separator}\nMSG: {dependency.key}\n{dependency.text}"
    else:
        for dependency in ordered:
            text += f"\n{separator}\nMSG: {dependency.key}\n{dependency.text}"
    return text.encode("utf-8")


def generate(official: Path, output: Path, encoding: str) -> int:
    messages, by_key = load_messages(official, encoding)
    out = output / encoding
    if out.exists():
        shutil.rmtree(out)
    include_dir = out / "include"
    source_dir = out / "src"
    for path in (include_dir, source_dir):
        path.mkdir(parents=True, exist_ok=True)
    write_text(
        include_dir / f"foxglove/schemas/{encoding}/detail/writer.hpp",
        render_writer(encoding),
    )
    for message in messages:
        schema = schema_for(message, by_key) if message.custom else None
        write_text(include_dir / message.header, render_header(message, encoding))
        write_text(source_dir / message.source, render_source(message, encoding, schema))
    # all.hpp only for public foxglove_msgs wrappers.
    custom_headers = sorted(
        message.header for message in messages if message.custom
    )
    write_text(
        include_dir / f"foxglove/schemas/{encoding}/all.hpp",
        "#pragma once\n// Generated from the pinned official ROS schemas. Do not edit.\n"
        + "\n".join(f"#include <{header}>" for header in custom_headers)
        + "\n",
    )
    classes = sorted(Path(header).stem for header in custom_headers)
    entries = "\n".join(f"    {class_name}::schema()," for class_name in classes)
    write_text(
        include_dir / f"foxglove/schemas/{encoding}/manifest.hpp",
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
    return len(messages)


def render_writer(encoding: str) -> str:
    namespace = f"foxglove::schemas::{encoding}::detail"
    if encoding == "ros1":
        return f"""#pragma once

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace {namespace} {{

class Ros1Writer {{
public:
  void write_u8(std::uint8_t value) {{ data_.push_back(value); }}
  void write_i8(std::int8_t value) {{ data_.push_back(static_cast<std::uint8_t>(value)); }}
  void write_bool(bool value) {{ data_.push_back(value ? 1 : 0); }}
  void write_u16(std::uint16_t value) {{ write_u8(value & 0xffu); write_u8((value >> 8) & 0xffu); }}
  void write_i16(std::int16_t value) {{ write_u16(static_cast<std::uint16_t>(value)); }}
  void write_u32(std::uint32_t value) {{
    for (int i = 0; i < 4; ++i) write_u8(static_cast<std::uint8_t>((value >> (8 * i)) & 0xffu));
  }}
  void write_i32(std::int32_t value) {{ write_u32(static_cast<std::uint32_t>(value)); }}
  void write_u64(std::uint64_t value) {{
    for (int i = 0; i < 8; ++i) write_u8(static_cast<std::uint8_t>((value >> (8 * i)) & 0xffu));
  }}
  void write_i64(std::int64_t value) {{ write_u64(static_cast<std::uint64_t>(value)); }}
  void write_f32(float value) {{
    std::uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    write_u32(bits);
  }}
  void write_f64(double value) {{
    std::uint64_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    write_u64(bits);
  }}
  void write_string(const std::string& value) {{
    write_u32(static_cast<std::uint32_t>(value.size()));
    data_.insert(data_.end(), value.begin(), value.end());
  }}
  const std::vector<std::uint8_t>& data() const {{ return data_; }}

private:
  std::vector<std::uint8_t> data_;
}};

}}  // namespace {namespace}
"""
    return f"""#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace {namespace} {{

class Ros2Writer {{
public:
  Ros2Writer() : data_(4, 0) {{ data_[1] = 0x01; }}
  void align(std::size_t alignment) {{
    while ((data_.size() - 4) % alignment != 0) data_.push_back(0);
  }}
  void write_u8(std::uint8_t value) {{ data_.push_back(value); }}
  void write_i8(std::int8_t value) {{ data_.push_back(static_cast<std::uint8_t>(value)); }}
  void write_bool(bool value) {{ data_.push_back(value ? 1 : 0); }}
  void write_u16(std::uint16_t value) {{ write_u8(value & 0xffu); write_u8((value >> 8) & 0xffu); }}
  void write_i16(std::int16_t value) {{ write_u16(static_cast<std::uint16_t>(value)); }}
  void write_u32(std::uint32_t value) {{
    for (int i = 0; i < 4; ++i) write_u8(static_cast<std::uint8_t>((value >> (8 * i)) & 0xffu));
  }}
  void write_i32(std::int32_t value) {{ write_u32(static_cast<std::uint32_t>(value)); }}
  void write_u64(std::uint64_t value) {{
    for (int i = 0; i < 8; ++i) write_u8(static_cast<std::uint8_t>((value >> (8 * i)) & 0xffu));
  }}
  void write_i64(std::int64_t value) {{ write_u64(static_cast<std::uint64_t>(value)); }}
  void write_f32(float value) {{
    std::uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    write_u32(bits);
  }}
  void write_f64(double value) {{
    std::uint64_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    write_u64(bits);
  }}
  void write_string(const std::string& value) {{
    align(4);
    write_u32(static_cast<std::uint32_t>(value.size() + 1));
    data_.insert(data_.end(), value.begin(), value.end());
    data_.push_back(0);
  }}
  const std::vector<std::uint8_t>& data() const {{ return data_; }}

private:
  std::vector<std::uint8_t> data_;
}};

}}  // namespace {namespace}
"""


def main() -> int:
    parser = argparse.ArgumentParser(description="Generate official ROS 1/2 message wrappers.")
    parser.add_argument("--official", type=Path, default=DEFAULT_OFFICIAL)
    parser.add_argument("--output", type=Path, default=DEFAULT_OUTPUT)
    parser.add_argument("--encoding", choices=("ros1", "ros2", "both"), default="both")
    args = parser.parse_args()
    official = args.official.expanduser().resolve()
    output = args.output.expanduser().resolve()
    encodings = ("ros1", "ros2") if args.encoding == "both" else (args.encoding,)
    total = 0
    for encoding in encodings:
        total += generate(official, output, encoding)
    print(f"generated official ROS messages: {total}")
    print(f"output: {output}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
