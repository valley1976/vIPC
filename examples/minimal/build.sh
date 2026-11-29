#!/usr/bin/env bash
# Copyright (c) 2026 shangu.
# Developed with DSH (DeepSeek Harness).

set -euo pipefail

script_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
root="$(cd "$script_dir/../.." && pwd)"
host_arch="$(uname -m)"

is_valley_sdk() {
    [[ -n "${1:-}" && -f "$1/lib/cmake/ipc/ipcConfig.cmake" ]]
}

sdk="${VALLEY_SDK:-}"
if ! is_valley_sdk "$sdk"; then
    for candidate in "$root/sdk" "$root"; do
        if is_valley_sdk "$candidate"; then
            sdk="$candidate"
            break
        fi
    done
fi

# 仓库里的 dist/ 存放各平台 SDK，例如：
#   dist/valley-1.0.0-linux-x86_64
#   dist/valley-1.0.0-windows-x86_64
if ! is_valley_sdk "$sdk" && [[ -d "$root/dist" ]]; then
    for candidate in "$root"/dist/valley-*-linux-"$host_arch"; do
        if is_valley_sdk "$candidate"; then
            sdk="$candidate"
        fi
    done
fi

if ! is_valley_sdk "$sdk" && [[ -d "$root/out" ]]; then
    for candidate in "$root"/out/Linux_"$host_arch"_Release "$root"/out/*_Release; do
        if is_valley_sdk "$candidate"; then
            sdk="$candidate"
            break
        fi
    done
fi

if ! is_valley_sdk "$sdk"; then
    echo "build.sh: cannot find Valley SDK; set VALLEY_SDK or extract a package under dist/" >&2
    exit 1
fi
sdk="$(cd "$sdk" && pwd)"

build_dir="${VALLEY_BUILD_DIR:-$script_dir/build-${host_arch}}"
build_type="${VALLEY_RUNTIME_BUILD_TYPE:-Release}"

case "$(uname -s)" in
    Linux*) runtime_os=Linux ;;
    Darwin*) runtime_os=Darwin ;;
    MINGW*|MSYS*|CYGWIN*) runtime_os=Windows ;;
    *) runtime_os="$(uname -s)" ;;
esac
case "$host_arch" in
    x86_64|amd64) runtime_arch=x86_64 ;;
    aarch64|arm64) runtime_arch=aarch64 ;;
    *) runtime_arch="$host_arch" ;;
esac

cmake -S "$script_dir" -B "$build_dir" \
    -DCMAKE_BUILD_TYPE="$build_type" \
    -DCMAKE_PREFIX_PATH="$sdk"
cmake --build "$build_dir" --parallel --config "$build_type"

exe_dir="$build_dir"
if [[ -d "$build_dir/$build_type" ]]; then
    exe_dir="$build_dir/$build_type"
fi

runtime_dir="$root/_runtime/${runtime_os}_${runtime_arch}_${build_type}/minimal"
mkdir -p "$runtime_dir"
for name in minimal_channel minimal_event minimal_synchronized minimal_serve; do
    if [[ -x "$exe_dir/$name" ]]; then
        cp "$exe_dir/$name" "$runtime_dir/$name"
    fi
done
echo "runtime: $runtime_dir"

export LD_LIBRARY_PATH="$sdk/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
"$runtime_dir/minimal_channel"
"$runtime_dir/minimal_event"
"$runtime_dir/minimal_synchronized"
if [[ -x "$runtime_dir/minimal_serve" ]]; then
    "$runtime_dir/minimal_serve"
else
    echo "skip minimal_serve (serve package not found)"
fi
