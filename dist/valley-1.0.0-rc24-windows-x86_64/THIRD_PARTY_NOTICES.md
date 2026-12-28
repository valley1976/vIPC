# Third-Party Notices

Valley binary packages may include or link against the following components.
The components remain under their respective licenses. The full license texts
are in `third_party/licenses/` and are copied into release packages.

| Component | Version | License | License text |
|---|---|---|---|
| Asio | 1.36.0 | Boost Software License 1.0 | `third_party/licenses/asio-LICENSE_1_0.txt` |
| fmt | 12.1.0 | MIT | `third_party/licenses/fmt-LICENSE` |
| FTXUI | 6.1.9 | MIT | `third_party/licenses/ftxui-LICENSE` |
| LZ4 | 1.9.4 | BSD 2-Clause | `third_party/licenses/lz4-LICENSE` |
| MCAP | 2.1.1 | MIT | `third_party/licenses/mcap-LICENSE` |
| nlohmann/json | 3.12.0 | MIT | `third_party/licenses/nlohmann_json-LICENSE.MIT` |
| Protocol Buffers | 3.21.12 | BSD 3-Clause | `third_party/licenses/protobuf-LICENSE` |
| zlib | 1.3.1 | zlib License | `third_party/licenses/zlib-LICENSE` |
| Zstandard | 1.5.5 | BSD 3-Clause | `third_party/licenses/zstd-LICENSE` |

## Notes

- Asio is used header-only by `serve`.
- fmt is vendored header-only under `valley/base/include/base/log/fmt` for `base/log/log_fmt.h`.
- MCAP, LZ4, Zstandard, zlib, and protobuf are linked into the storage and
  data libraries where applicable.
- FTXUI is linked into the workbench UI.
- nlohmann/json is used by configuration and Trigger serialization.
- The exact dependency set of a package is the set of libraries present in
  that package and its runtime dependencies.
