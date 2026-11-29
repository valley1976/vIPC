#!/usr/bin/env python3
"""Inventory and gap analysis for the official Foxglove schema set.

This is a development-time helper. It reads an extracted copy of
foxglove/foxglove-sdk/schemas and reports the feature distribution that the
four-encoding generator must support. It does not modify generated code.

Usage:
    python scripts/inventory_official_schemas.py \
        --schemas /path/to/foxglove-sdk/schemas \
        --upstream sdk/v0.31.0 \
        --commit fe4b7159c19bfc5b594a38481b517c1140def810 \
        --output docs/official-schema-inventory.md
"""

from __future__ import annotations

import argparse
import re
import sys
from collections import Counter
from datetime import date
from pathlib import Path
from typing import Dict, Iterable, List, Set, Tuple

PROTO_SCALARS = {
    "double", "float", "int32", "int64", "uint32", "uint64", "sint32",
    "sint64", "fixed32", "fixed64", "sfixed32", "sfixed64", "bool", "string",
    "bytes",
}
FBS_SCALARS = {
    "bool", "byte", "ubyte", "short", "ushort", "int", "uint", "long",
    "ulong", "float", "double", "string",
}
ROS_BASIC = {
    "bool", "int8", "uint8", "int16", "uint16", "int32", "uint32",
    "int64", "uint64", "float32", "float64", "string", "time", "duration",
    "byte", "char",
}


def fail(message: str) -> None:
    print(f"error: {message}", file=sys.stderr)
    raise SystemExit(1)


def read(path: Path) -> str:
    return path.read_text(encoding="utf-8", errors="replace")


def clean(line: str) -> str:
    return line.split("//", 1)[0].split("#", 1)[0].strip()


def parse_proto(path: Path) -> dict:
    text = read(path)
    imports = [value for value in re.findall(r'^\s*import\s+"([^"]+)"', text, re.MULTILINE)]
    package_match = re.search(r'^\s*package\s+([\w.]+)\s*;', text, re.MULTILINE)
    package = package_match.group(1) if package_match else ""
    messages: List[str] = []
    enums: List[str] = []
    top_messages = nested_messages = 0
    top_enums = nested_enums = 0
    fields = 0
    repeated = 0
    maps = 0
    oneofs = 0
    custom_types: Set[str] = set()
    depth = 0
    for line in text.splitlines():
        stripped = clean(line)
        if not stripped:
            continue
        message_match = re.match(r"(message)\s+([A-Za-z_]\w*)", stripped)
        enum_match = re.match(r"(enum)\s+([A-Za-z_]\w*)", stripped)
        if message_match:
            messages.append(message_match.group(2))
            if depth == 0:
                top_messages += 1
            else:
                nested_messages += 1
        elif enum_match:
            enums.append(enum_match.group(2))
            if depth == 0:
                top_enums += 1
            else:
                nested_enums += 1
        if "oneof " in stripped:
            oneofs += 1
        if "map<" in stripped:
            maps += 1
        field_match = re.match(
            r"(?:(repeated|optional)\s+)?([A-Za-z_][\w.]*)\s+([A-Za-z_]\w*)\s*=\s*\d+",
            stripped,
        )
        if field_match and depth > 0:
            fields += 1
            if field_match.group(1) == "repeated":
                repeated += 1
            field_type = field_match.group(2)
            if field_type not in PROTO_SCALARS and not field_type.startswith("google.protobuf."):
                custom_types.add(field_type)
        depth += stripped.count("{") - stripped.count("}")
    return {
        "file": path.name,
        "package": package,
        "imports": imports,
        "messages": messages,
        "top_messages": top_messages,
        "nested_messages": nested_messages,
        "enums": enums,
        "top_enums": top_enums,
        "nested_enums": nested_enums,
        "fields": fields,
        "repeated": repeated,
        "maps": maps,
        "oneofs": oneofs,
        "custom_types": sorted(custom_types),
    }


def parse_fbs(path: Path) -> dict:
    text = read(path)
    includes = re.findall(r'^\s*include\s+"([^"]+)"', text, re.MULTILINE)
    namespace_match = re.search(r"(?m)^\s*namespace\s+([\w.]+)\s*;", text)
    namespace = namespace_match.group(1) if namespace_match else ""
    root_types = re.findall(r"(?m)^\s*root_type\s+([A-Za-z_]\w*)\s*;", text)
    declarations = Counter()
    fields = 0
    vectors = 0
    custom_types: Set[str] = set()
    current_table = False
    for line in text.splitlines():
        stripped = line.strip()
        if stripped.startswith("//") or stripped.startswith("///"):
            continue
        declaration = re.match(r"(table|struct|enum|union)\s+([A-Za-z_]\w*)", stripped)
        if declaration:
            declarations[declaration.group(1)] += 1
            current_table = declaration.group(1) in ("table", "struct")
        if current_table:
            field_match = re.match(r"([A-Za-z_]\w*)\s*:\s*([^;]+)", stripped)
            if field_match and not stripped.startswith("//"):
                fields += 1
                field_type = field_match.group(2).split("(", 1)[0].strip()
                if field_type.startswith("["):
                    vectors += 1
                    field_type = field_type.strip("[]")
                base_type = field_type.split(".")[-1]
                if base_type not in FBS_SCALARS:
                    custom_types.add(field_type)
        if stripped.endswith("}"):
            current_table = False
    return {
        "file": path.name,
        "namespace": namespace,
        "includes": includes,
        "root_types": root_types,
        "declarations": declarations,
        "fields": fields,
        "vectors": vectors,
        "custom_types": sorted(custom_types),
    }


def parse_ros(path: Path, encoding: str) -> dict:
    text = read(path)
    package = ""
    message = path.stem
    for line in text.splitlines():
        stripped = line.strip()
        if stripped.startswith("#") and "foxglove_msgs" in stripped:
            comment = stripped[1:].strip()
            package = "foxglove_msgs"
            message = comment.split("/")[-1].strip()
            break
    fields = 0
    constants = 0
    arrays = 0
    types: Counter = Counter()
    for raw in text.splitlines():
        line = raw.split("#", 1)[0].strip()
        if not line:
            continue
        if "=" in line:
            constants += 1
            continue
        match = re.match(
            r"([A-Za-z_][\w/]*)(\[[0-9]*\])?\s+([A-Za-z_]\w*)\s*$",
            line,
        )
        if not match:
            continue
        field_type = match.group(1)
        fields += 1
        if match.group(2):
            arrays += 1
        types[field_type] += 1
    custom = {
        field_type: count for field_type, count in types.items()
        if field_type not in ROS_BASIC
    }
    return {
        "file": path.name,
        "encoding": encoding,
        "package": package,
        "message": message,
        "fields": fields,
        "constants": constants,
        "arrays": arrays,
        "types": types,
        "custom_types": custom,
    }


def collect(root: Path, pattern: str) -> List[Path]:
    return sorted(path for path in root.glob(pattern) if path.is_file())


def table_rows(rows: Iterable[Tuple[str, str, str]]) -> List[str]:
    result = ["| 项目 | 数量 | 说明 |", "|---|---:|---|"]
    for name, count, note in rows:
        result.append(f"| {name} | {count} | {note} |")
    return result


def main() -> int:
    parser = argparse.ArgumentParser(description="Inventory official Foxglove schemas.")
    parser.add_argument("--schemas", type=Path, required=True, help="extracted foxglove-sdk/schemas")
    parser.add_argument("--upstream", default="sdk/v0.31.0", help="upstream tag")
    parser.add_argument("--commit", default="", help="upstream commit")
    parser.add_argument("--output", type=Path, default=Path("docs/official-schema-inventory.md"))
    args = parser.parse_args()

    root = args.schemas.expanduser().resolve()
    for relative in ("proto/foxglove", "flatbuffer", "ros1", "ros2"):
        if not (root / relative).is_dir():
            fail(f"missing {relative} under {root}")

    proto_files = collect(root / "proto" / "foxglove", "*.proto")
    fbs_files = collect(root / "flatbuffer", "*.fbs")
    ros1_files = collect(root / "ros1", "*.msg")
    ros2_files = collect(root / "ros2", "*.msg")
    if not proto_files or not fbs_files or not ros1_files or not ros2_files:
        fail("one or more encoding directories are empty")

    protos = [parse_proto(path) for path in proto_files]
    fbs = [parse_fbs(path) for path in fbs_files]
    ros1 = [parse_ros(path, "ros1") for path in ros1_files]
    ros2 = [parse_ros(path, "ros2") for path in ros2_files]

    proto_imports = sorted({item for entry in protos for item in entry["imports"]})
    proto_external = [item for item in proto_imports if item.startswith("google/")]
    proto_custom = sorted({item for entry in protos for item in entry["custom_types"]})
    proto_messages = sum(entry["top_messages"] for entry in protos)
    proto_nested = sum(entry["nested_messages"] for entry in protos)
    proto_enums = sum(entry["top_enums"] for entry in protos)
    proto_nested_enums = sum(entry["nested_enums"] for entry in protos)
    proto_enums_total = proto_enums + proto_nested_enums
    proto_fields = sum(entry["fields"] for entry in protos)
    proto_repeated = sum(entry["repeated"] for entry in protos)
    proto_maps = sum(entry["maps"] for entry in protos)
    proto_oneofs = sum(entry["oneofs"] for entry in protos)

    fbs_includes = sorted({item for entry in fbs for item in entry["includes"]})
    fbs_custom = sorted({item for entry in fbs for item in entry["custom_types"]})
    fbs_tables = sum(entry["declarations"]["table"] for entry in fbs)
    fbs_structs = sum(entry["declarations"]["struct"] for entry in fbs)
    fbs_enums = sum(entry["declarations"]["enum"] for entry in fbs)
    fbs_unions = sum(entry["declarations"]["union"] for entry in fbs)
    fbs_roots = sum(len(entry["root_types"]) for entry in fbs)
    fbs_fields = sum(entry["fields"] for entry in fbs)
    fbs_vectors = sum(entry["vectors"] for entry in fbs)

    ros_types: Counter = Counter()
    ros_constants = 0
    ros_arrays = 0
    ros_fields = 0
    ros1_fields = sum(entry["fields"] for entry in ros1)
    ros2_fields = sum(entry["fields"] for entry in ros2)
    ros1_arrays = sum(entry["arrays"] for entry in ros1)
    ros2_arrays = sum(entry["arrays"] for entry in ros2)
    for entry in ros1 + ros2:
        ros_types.update(entry["types"])
        ros_constants += entry["constants"]
        ros_arrays += entry["arrays"]
        ros_fields += entry["fields"]
    ros_custom = {name: count for name, count in ros_types.items() if name not in ROS_BASIC}
    ros_standard = {
        name: count for name, count in ros_custom.items()
        if name.startswith(("builtin_interfaces/", "geometry_msgs/", "std_msgs/"))
    }
    ros_foxglove = {
        name: count for name, count in ros_custom.items()
        if name.startswith("foxglove_msgs/")
    }
    ros_time_types = {
        name: count for name, count in ros_types.items()
        if name in ("time", "duration")
        or name in ("builtin_interfaces/Time", "builtin_interfaces/Duration")
    }
    ros_time = sum(ros_time_types.values())
    ros_basic_scalar = sum(
        count for name, count in ros_types.items()
        if name in ROS_BASIC and name not in ("time", "duration")
    )

    lines: List[str] = []
    lines.append("# 官方 Foxglove Schema 清点与生成器差距")
    lines.append("")
    lines.append(f"- 上游：`foxglove/foxglove-sdk` `{args.upstream}`")
    if args.commit:
        lines.append(f"- Commit：`{args.commit}`")
    lines.append("- 来源：https://github.com/foxglove/foxglove-sdk/tree/sdk/v0.31.0/schemas")
    lines.append("- 说明：源文件固定在 `schemas/official/sdk-v0.31.0`；Protobuf/FlatBuffers/ROS 1/2 wrapper 已生成并接入，待字节级兼容性验证")
    lines.append(f"- 清点日期：{date.today().isoformat()}")
    lines.append("- 范围：`schemas/proto/foxglove`、`schemas/flatbuffer`、`schemas/ros1`、`schemas/ros2`")
    lines.append("- 不包含：JSON Schema、OMG IDL、TypeScript 生成物")
    lines.append("")

    lines.append("## 1. 汇总")
    lines.append("")
    lines.append("| Encoding | 文件数 | 主要声明 | 当前自动生成器状态 |")
    lines.append("|---|---:|---|---|")
    lines.append(
        f"| Protobuf | {len(protos)} | {proto_messages} message, {proto_enums_total} enum（{proto_nested_enums} nested） | 顶层 message 基础支持；缺 import/enum/完整字段 |"
    )
    lines.append(
        f"| FlatBuffers | {len(fbs)} | {fbs_tables} table, {fbs_structs} struct, {fbs_enums} enum, {fbs_roots} root_type | flatc 可生成；wrapper/include 策略需补齐 |"
    )
    lines.append(
        f"| ROS 1 | {len(ros1)} | {ros1_fields} fields（含 {ros1_arrays} arrays） | 仅基础标量/字符串/数组；缺标准/custom/time |"
    )
    lines.append(
        f"| ROS 2 | {len(ros2)} | {ros2_fields} fields（含 {ros2_arrays} arrays） | 仅基础标量/字符串/数组；缺标准/custom/time |"
    )
    lines.append("")

    lines.append("## 2. Protobuf")
    lines.append("")
    lines.extend(table_rows([
        ("文件", len(protos), "每个文件一个 package/message 入口"),
        ("顶层 message", proto_messages, "官方消息基本是扁平结构"),
        ("嵌套 message", proto_nested, "当前生成器不支持嵌套"),
        ("顶层 enum", proto_enums, "官方 enum 均为 message 内嵌套"),
        ("嵌套 enum", proto_nested_enums, "当前 wrapper 未导出 nested enum"),
        ("字段总数", proto_fields, "含 repeated/custom 类型"),
        ("repeated 字段", proto_repeated, "生成器需支持 repeated/bytes"),
        ("map 字段", proto_maps, "官方集合中未发现"),
        ("oneof", proto_oneofs, "官方集合中未发现"),
        ("import 文件数", len(proto_imports), "含 foxglove 内部和 google/protobuf"),
        ("google.protobuf import", len(proto_external), "Timestamp/Duration 需要特殊映射"),
        ("自定义字段类型", len(proto_custom), "cross-file message 依赖"),
    ]))
    lines.append("")
    lines.append("import 依赖：")
    lines.append("")
    lines.extend(f"- `{item}`" for item in proto_imports)
    lines.append("")

    lines.append("## 3. FlatBuffers")
    lines.append("")
    lines.extend(table_rows([
        ("文件", len(fbs), ""),
        ("table", fbs_tables, "多数文件一个 root table"),
        ("struct", fbs_structs, "Time/Duration"),
        ("enum", fbs_enums, "flatc 生成 C++ enum"),
        ("union", fbs_unions, "官方集合中未发现"),
        ("root_type", fbs_roots, "wrapper 按 root_type 生成"),
        ("字段总数", fbs_fields, ""),
        ("vector 字段", fbs_vectors, "生成器需保留 [T] 语义"),
        ("include 文件数", len(fbs_includes), "生成头文件布局/依赖顺序"),
        ("自定义类型", len(fbs_custom), "cross-file table/struct"),
    ]))
    lines.append("")
    lines.append("include 依赖：")
    lines.append("")
    lines.extend(f"- `{item}`" for item in fbs_includes)
    lines.append("")

    lines.append("## 4. ROS 1 / ROS 2")
    lines.append("")
    lines.extend(table_rows([
        ("Field 总数（ROS1）", ros1_fields, ""),
        ("Field 总数（ROS2）", ros2_fields, ""),
        ("数组字段（ROS1）", ros1_arrays, "含固定/变长数组"),
        ("数组字段（ROS2）", ros2_arrays, "含固定/变长数组"),
        ("常量（ROS1+ROS2）", ros_constants, "当前生成器跳过"),
        ("基础标量/字符串", ros_basic_scalar, "不含 time/duration"),
        ("time/duration 相关", ros_time, "time/duration + builtin_interfaces"),
        ("标准类型", sum(ros_standard.values()), "builtin_interfaces/geometry_msgs/std_msgs；与 time 统计有重叠"),
        ("Foxglove 自定义类型", sum(ros_foxglove.values()), "需要递归生成/依赖图"),
    ]))
    lines.append("")
    lines.append("出现频率最高的类型（ROS1+ROS2 合计）：")
    lines.append("")
    lines.append("| 类型 | 次数 | 分类 |")
    lines.append("|---|---:|---|")
    for name, count in ros_types.most_common():
        if name in ("time", "duration") or name.startswith("builtin_interfaces/"):
            category = "时间类型（需映射）"
        elif name in ROS_BASIC:
            category = "基础"
        elif name.startswith(("geometry_msgs/", "std_msgs/")):
            category = "标准"
        elif name.startswith("foxglove_msgs/"):
            category = "Foxglove 自定义"
        else:
            category = "未知/custom"
        lines.append(f"| `{name}` | {count} | {category} |")
    lines.append("")

    lines.append("## 5. 当前生成器差距")
    lines.append("")
    lines.append("| 差距 | 官方数据 | 当前实现 | 影响 |")
    lines.append("|---|---|---|---|")
    lines.append(
        f"| Protobuf enum | {proto_enums_total} 个（{proto_nested_enums} nested） | 未导出 enum | 无法表达 NumericType/Level/Type 等字段 |"
    )
    lines.append(
        f"| Protobuf import | {len(proto_imports)} 个（含 {len(proto_external)} 个 google） | 只接受 input 内的 .proto，拒绝外部 import | 官方 PointCloud/Scene 等无法生成 |"
    )
    lines.append(
        f"| Protobuf repeated/bytes | {proto_repeated} 个 repeated 字段 | wrapper 生成器未覆盖 repeated/bytes | 数据字段不完整 |"
    )
    lines.append(
        f"| FlatBuffers include | {len(fbs_includes)} 个 | flatc 可处理，但头文件复制/依赖顺序未系统化 | 生成头可能找不到依赖 |"
    )
    lines.append(
        f"| FlatBuffers enum/struct | {fbs_enums} enum + {fbs_structs} struct | flatc 生成，但 wrapper 只处理 root table | 字段类型/默认值不完整 |"
    )
    lines.append(
        f"| ROS 标准类型 | {sum(ros_standard.values())} 个字段 | 一律拒绝 | 几乎所有官方消息不可生成 |"
    )
    lines.append(
        f"| ROS time/duration | {ros_time} 个字段 | 一律拒绝 | PointCloud/Image 等核心消息不可生成 |"
    )
    lines.append(
        f"| ROS Foxglove 自定义类型 | {sum(ros_foxglove.values())} 个字段 | 一律拒绝 | 需要递归依赖图和序列化 |"
    )
    lines.append(
        f"| ROS 常量 | {ros_constants} 行 | 跳过 | 生成类缺少常量 |"
    )
    lines.append("")

    lines.append("## 6. 结论")
    lines.append("")
    lines.append("- Protobuf 的官方结构比预期扁平：无嵌套 message、无 map/oneof；主要工作是 6 个 nested enum、import、repeated/bytes 和 Timestamp/Duration。")
    lines.append("- FlatBuffers 有 6 个 enum、2 个 struct、27 个 include；flatc 本身能处理，工程侧主要是头文件布局、依赖顺序和 wrapper 生成。")
    lines.append("- ROS 1/2 是最大工作量：官方消息大量依赖 time/duration、geometry_msgs、builtin_interfaces 和 Foxglove 自定义消息，当前基础 .msg 解析器无法覆盖。")
    lines.append("- M1/M2 的 Protobuf/FlatBuffers/ROS wrapper 已生成接入；下一步是 ROS 字节级/Studio 兼容性验证和 legacy 清理。")
    lines.append("")

    output = args.output
    output.parent.mkdir(parents=True, exist_ok=True)
    with output.open("w", encoding="utf-8", newline="\n") as handle:
        handle.write("\n".join(lines) + "\n")
    print(f"wrote {output}")
    print(f"protobuf={len(protos)} flatbuffer={len(fbs)} ros1={len(ros1)} ros2={len(ros2)}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
