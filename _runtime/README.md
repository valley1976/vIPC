# _runtime

构建 examples 后，构建脚本会把可执行文件复制到平台子目录：

```text
_runtime/
  Windows_x86_64_Release/
    minimal/
      minimal_channel.exe
      minimal_event.exe
      minimal_synchronized.exe
      minimal_serve.exe
    valley_drive/
      valley_drive.exe
      run_demo.ps1
      run_demo.sh
      topology.json
      scenario.json
      verify_mcap.py
  Linux_x86_64_Release/
    minimal/
    valley_drive/
```

目录名为 `<OS>_<ARCH>_<BuildType>`，例如 `Windows_x86_64_Release`、
`Linux_aarch64_Release`。BuildType 默认 `Release`，可用
`VALLEY_RUNTIME_BUILD_TYPE` 覆盖。

这里是构建产物目录，不提交可执行文件；平台子目录由仓库的 svn:ignore 忽略。
