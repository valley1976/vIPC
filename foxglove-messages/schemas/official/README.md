# Official Foxglove schema snapshot

This directory contains a read-only, pinned copy of the official Foxglove schema
definitions used by the M1/M2 work.

| Field | Value |
|---|---|
| Upstream | `foxglove/foxglove-sdk` |
| Tag | `sdk/v0.31.0` |
| Commit | `fe4b7159c19bfc5b594a38481b517c1140def810` |
| Source | https://github.com/foxglove/foxglove-sdk/tree/sdk/v0.31.0/schemas |
| License | MIT, see [sdk-v0.31.0/LICENSE](sdk-v0.31.0/LICENSE) |

Layout mirrors upstream:

```text
schemas/official/sdk-v0.31.0/
├── proto/foxglove/*.proto   # 48 files
├── flatbuffer/*.fbs         # 51 files
├── ros1/*.msg               # 43 files
├── ros2/*.msg               # 43 files
└── LICENSE
```

These files are **wired into the build**:

- Protobuf/FlatBuffers/ROS 1/2 wrappers are generated into `generated/official/`
  and appended to the four encoding libraries;
- the old minimal PointCloud stand-in has been removed;
- M2 validation (full byte-level ROS/Studio compatibility) is follow-up work.

The generation is reproducible with
[scripts/generate_official_messages.py](../../scripts/generate_official_messages.py)
and
[scripts/generate_official_ros_messages.py](../../scripts/generate_official_ros_messages.py).
They are offline tools; CMake/Conan do not run them.

```bash
python scripts/generate_official_messages.py \
  --official schemas/official/sdk-v0.31.0
python scripts/generate_official_ros_messages.py \
  --official schemas/official/sdk-v0.31.0
```

Inventory and generator-gap analysis:
[docs/official-schema-inventory.md](../../docs/official-schema-inventory.md).

Regenerate the report from this snapshot:

```bash
python scripts/inventory_official_schemas.py \
  --schemas schemas/official/sdk-v0.31.0 \
  --upstream sdk/v0.31.0 \
  --commit fe4b7159c19bfc5b594a38481b517c1140def810 \
  --output docs/official-schema-inventory.md
```
