# 官方 Foxglove Schema 清点与生成器差距

- 上游：`foxglove/foxglove-sdk` `sdk/v0.31.0`
- Commit：`fe4b7159c19bfc5b594a38481b517c1140def810`
- 来源：https://github.com/foxglove/foxglove-sdk/tree/sdk/v0.31.0/schemas
- 说明：源文件固定在 `schemas/official/sdk-v0.31.0`；Protobuf/FlatBuffers/ROS 1/2 wrapper 已生成并接入，待字节级兼容性验证
- 清点日期：2026-11-28
- 范围：`schemas/proto/foxglove`、`schemas/flatbuffer`、`schemas/ros1`、`schemas/ros2`
- 不包含：JSON Schema、OMG IDL、TypeScript 生成物

## 1. 汇总

| Encoding | 文件数 | 主要声明 | 当前自动生成器状态 |
|---|---:|---|---|
| Protobuf | 48 | 48 message, 6 enum（6 nested） | 顶层 message 基础支持；缺 import/enum/完整字段 |
| FlatBuffers | 51 | 49 table, 2 struct, 6 enum, 49 root_type | flatc 可生成；wrapper/include 策略需补齐 |
| ROS 1 | 43 | 222 fields（含 55 arrays） | 仅基础标量/字符串/数组；缺标准/custom/time |
| ROS 2 | 43 | 222 fields（含 55 arrays） | 仅基础标量/字符串/数组；缺标准/custom/time |

## 2. Protobuf

| 项目 | 数量 | 说明 |
|---|---:|---|
| 文件 | 48 | 每个文件一个 package/message 入口 |
| 顶层 message | 48 | 官方消息基本是扁平结构 |
| 嵌套 message | 0 | 当前生成器不支持嵌套 |
| 顶层 enum | 0 | 官方 enum 均为 message 内嵌套 |
| 嵌套 enum | 6 | 当前 wrapper 未导出 nested enum |
| 字段总数 | 237 | 含 repeated/custom 类型 |
| repeated 字段 | 45 | 生成器需支持 repeated/bytes |
| map 字段 | 0 | 官方集合中未发现 |
| oneof | 0 | 官方集合中未发现 |
| import 文件数 | 27 | 含 foxglove 内部和 google/protobuf |
| google.protobuf import | 2 | Timestamp/Duration 需要特殊映射 |
| 自定义字段类型 | 29 | cross-file message 依赖 |

import 依赖：

- `foxglove/ArrowPrimitive.proto`
- `foxglove/CircleAnnotation.proto`
- `foxglove/Color.proto`
- `foxglove/CubePrimitive.proto`
- `foxglove/CylinderPrimitive.proto`
- `foxglove/FrameTransform.proto`
- `foxglove/JointState.proto`
- `foxglove/KeyValuePair.proto`
- `foxglove/LinePrimitive.proto`
- `foxglove/LocationFix.proto`
- `foxglove/ModelPrimitive.proto`
- `foxglove/PackedElementField.proto`
- `foxglove/Point2.proto`
- `foxglove/Point3.proto`
- `foxglove/PointsAnnotation.proto`
- `foxglove/Pose.proto`
- `foxglove/Quaternion.proto`
- `foxglove/SceneEntity.proto`
- `foxglove/SceneEntityDeletion.proto`
- `foxglove/SpherePrimitive.proto`
- `foxglove/TextAnnotation.proto`
- `foxglove/TextPrimitive.proto`
- `foxglove/TriangleListPrimitive.proto`
- `foxglove/Vector2.proto`
- `foxglove/Vector3.proto`
- `google/protobuf/duration.proto`
- `google/protobuf/timestamp.proto`

## 3. FlatBuffers

| 项目 | 数量 | 说明 |
|---|---:|---|
| 文件 | 51 |  |
| table | 49 | 多数文件一个 root table |
| struct | 2 | Time/Duration |
| enum | 6 | flatc 生成 C++ enum |
| union | 0 | 官方集合中未发现 |
| root_type | 49 | wrapper 按 root_type 生成 |
| 字段总数 | 242 |  |
| vector 字段 | 56 | 生成器需保留 [T] 语义 |
| include 文件数 | 27 | 生成头文件布局/依赖顺序 |
| 自定义类型 | 39 | cross-file table/struct |

include 依赖：

- `ArrowPrimitive.fbs`
- `CircleAnnotation.fbs`
- `Color.fbs`
- `CubePrimitive.fbs`
- `CylinderPrimitive.fbs`
- `Duration.fbs`
- `FrameTransform.fbs`
- `JointState.fbs`
- `KeyValuePair.fbs`
- `LinePrimitive.fbs`
- `LocationFix.fbs`
- `ModelPrimitive.fbs`
- `PackedElementField.fbs`
- `Point2.fbs`
- `Point3.fbs`
- `PointsAnnotation.fbs`
- `Pose.fbs`
- `Quaternion.fbs`
- `SceneEntity.fbs`
- `SceneEntityDeletion.fbs`
- `SpherePrimitive.fbs`
- `TextAnnotation.fbs`
- `TextPrimitive.fbs`
- `Time.fbs`
- `TriangleListPrimitive.fbs`
- `Vector2.fbs`
- `Vector3.fbs`

## 4. ROS 1 / ROS 2

| 项目 | 数量 | 说明 |
|---|---:|---|
| Field 总数（ROS1） | 222 |  |
| Field 总数（ROS2） | 222 |  |
| 数组字段（ROS1） | 55 | 含固定/变长数组 |
| 数组字段（ROS2） | 55 | 含固定/变长数组 |
| 常量（ROS1+ROS2） | 58 | 当前生成器跳过 |
| 基础标量/字符串 | 236 | 不含 time/duration |
| time/duration 相关 | 54 | time/duration + builtin_interfaces |
| 标准类型 | 83 | builtin_interfaces/geometry_msgs/std_msgs；与 time 统计有重叠 |
| Foxglove 自定义类型 | 98 | 需要递归生成/依赖图 |

出现频率最高的类型（ROS1+ROS2 合计）：

| 类型 | 次数 | 分类 |
|---|---:|---|
| `float64` | 78 | 基础 |
| `string` | 76 | 基础 |
| `uint32` | 40 | 基础 |
| `foxglove_msgs/Color` | 36 | Foxglove 自定义 |
| `geometry_msgs/Pose` | 32 | 标准 |
| `uint8` | 32 | 基础 |
| `time` | 26 | 时间类型（需映射） |
| `builtin_interfaces/Time` | 26 | 时间类型（需映射） |
| `geometry_msgs/Vector3` | 18 | 标准 |
| `foxglove_msgs/KeyValuePair` | 16 | Foxglove 自定义 |
| `bool` | 10 | 基础 |
| `foxglove_msgs/Point2` | 6 | Foxglove 自定义 |
| `foxglove_msgs/PackedElementField` | 6 | Foxglove 自定义 |
| `geometry_msgs/Point` | 4 | 标准 |
| `geometry_msgs/Quaternion` | 2 | 标准 |
| `foxglove_msgs/FrameTransform` | 2 | Foxglove 自定义 |
| `foxglove_msgs/Vector2` | 2 | Foxglove 自定义 |
| `foxglove_msgs/CircleAnnotation` | 2 | Foxglove 自定义 |
| `foxglove_msgs/PointsAnnotation` | 2 | Foxglove 自定义 |
| `foxglove_msgs/TextAnnotation` | 2 | Foxglove 自定义 |
| `foxglove_msgs/JointState` | 2 | Foxglove 自定义 |
| `foxglove_msgs/LocationFix` | 2 | Foxglove 自定义 |
| `foxglove_msgs/ArrowPrimitive` | 2 | Foxglove 自定义 |
| `foxglove_msgs/CubePrimitive` | 2 | Foxglove 自定义 |
| `foxglove_msgs/SpherePrimitive` | 2 | Foxglove 自定义 |
| `foxglove_msgs/CylinderPrimitive` | 2 | Foxglove 自定义 |
| `foxglove_msgs/LinePrimitive` | 2 | Foxglove 自定义 |
| `foxglove_msgs/TriangleListPrimitive` | 2 | Foxglove 自定义 |
| `foxglove_msgs/TextPrimitive` | 2 | Foxglove 自定义 |
| `foxglove_msgs/ModelPrimitive` | 2 | Foxglove 自定义 |
| `foxglove_msgs/SceneEntityDeletion` | 2 | Foxglove 自定义 |
| `foxglove_msgs/SceneEntity` | 2 | Foxglove 自定义 |
| `duration` | 1 | 时间类型（需映射） |
| `builtin_interfaces/Duration` | 1 | 时间类型（需映射） |

## 5. 当前生成器差距

| 差距 | 官方数据 | 当前实现 | 影响 |
|---|---|---|---|
| Protobuf enum | 6 个（6 nested） | 未导出 enum | 无法表达 NumericType/Level/Type 等字段 |
| Protobuf import | 27 个（含 2 个 google） | 只接受 input 内的 .proto，拒绝外部 import | 官方 PointCloud/Scene 等无法生成 |
| Protobuf repeated/bytes | 45 个 repeated 字段 | wrapper 生成器未覆盖 repeated/bytes | 数据字段不完整 |
| FlatBuffers include | 27 个 | flatc 可处理，但头文件复制/依赖顺序未系统化 | 生成头可能找不到依赖 |
| FlatBuffers enum/struct | 6 enum + 2 struct | flatc 生成，但 wrapper 只处理 root table | 字段类型/默认值不完整 |
| ROS 标准类型 | 83 个字段 | 一律拒绝 | 几乎所有官方消息不可生成 |
| ROS time/duration | 54 个字段 | 一律拒绝 | PointCloud/Image 等核心消息不可生成 |
| ROS Foxglove 自定义类型 | 98 个字段 | 一律拒绝 | 需要递归依赖图和序列化 |
| ROS 常量 | 58 行 | 跳过 | 生成类缺少常量 |

## 6. 结论

- Protobuf 的官方结构比预期扁平：无嵌套 message、无 map/oneof；主要工作是 6 个 nested enum、import、repeated/bytes 和 Timestamp/Duration。
- FlatBuffers 有 6 个 enum、2 个 struct、27 个 include；flatc 本身能处理，工程侧主要是头文件布局、依赖顺序和 wrapper 生成。
- ROS 1/2 是最大工作量：官方消息大量依赖 time/duration、geometry_msgs、builtin_interfaces 和 Foxglove 自定义消息，当前基础 .msg 解析器无法覆盖。
- M1/M2 的 Protobuf/FlatBuffers/ROS wrapper 已生成接入；下一步是 ROS 字节级/Studio 兼容性验证和 legacy 清理。

