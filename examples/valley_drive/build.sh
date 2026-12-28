#!/usr/bin/env bash
# Copyright (c) 2026 shangu.
# Developed with DSH (DeepSeek Harness).

set -euo pipefail

script_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
root="$(cd "$script_dir/../.." && pwd)"
arch_name="$(uname -m)"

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

if ! is_valley_sdk "$sdk" && [[ -d "$root/dist" ]]; then
    for candidate in "$root"/dist/valley-*-linux-"$arch_name"; do
        if is_valley_sdk "$candidate"; then
            sdk="$candidate"
        fi
    done
fi

if ! is_valley_sdk "$sdk"; then
    candidate="$root/out/Linux_${arch_name}_Release"
    if is_valley_sdk "$candidate"; then
        sdk="$candidate"
    fi
fi

if ! is_valley_sdk "$sdk"; then
    echo "build.sh: cannot find Valley SDK; set VALLEY_SDK or extract a package under dist/" >&2
    exit 1
fi
sdk="$(cd "$sdk" && pwd)"

build_dir="${VALLEY_BUILD_DIR:-$root/build/valley_drive_linux}"
build_type="${VALLEY_RUNTIME_BUILD_TYPE:-Release}"

case "$(uname -s)" in
    Linux*) runtime_os=Linux ;;
    Darwin*) runtime_os=Darwin ;;
    MINGW*|MSYS*|CYGWIN*) runtime_os=Windows ;;
    *) runtime_os="$(uname -s)" ;;
esac
case "$arch_name" in
    x86_64|amd64) runtime_arch=x86_64 ;;
    aarch64|arm64) runtime_arch=aarch64 ;;
    *) runtime_arch="$arch_name" ;;
esac

prefix_path="$sdk"
if [[ -n "${VALLEY_CMAKE_PREFIX_PATH:-}" ]]; then
    prefix_path="$prefix_path;$VALLEY_CMAKE_PREFIX_PATH"
fi

cmake_args=(
    -S "$script_dir"
    -B "$build_dir"
    -DCMAKE_BUILD_TYPE="$build_type"
    "-DCMAKE_PREFIX_PATH=$prefix_path"
)
if [[ -n "${VALLEY_CONAN_TOOLCHAIN:-}" ]]; then
    cmake_args+=("-DCMAKE_TOOLCHAIN_FILE=$VALLEY_CONAN_TOOLCHAIN")
fi
if [[ -n "${VALLEY_ASIO_INCLUDE:-}" ]]; then
    cmake_args+=("-DVALLEY_ASIO_INCLUDE=$VALLEY_ASIO_INCLUDE")
fi
if [[ -n "${FOXGLOVE_MESSAGES_DIR:-}" ]]; then
    cmake_args+=("-DFOXGLOVE_MESSAGES_DIR=$FOXGLOVE_MESSAGES_DIR")
fi
if [[ -n "${VALLEY_DRIVE_USE_FOXGLOVE_MESSAGES:-}" ]]; then
    cmake_args+=("-DVALLEY_DRIVE_USE_FOXGLOVE_MESSAGES=$VALLEY_DRIVE_USE_FOXGLOVE_MESSAGES")
fi
if [[ -n "${VALLEY_DRIVE_USE_FASTCDR:-}" ]]; then
    cmake_args+=("-DVALLEY_DRIVE_USE_FASTCDR=$VALLEY_DRIVE_USE_FASTCDR")
fi

if ! cmake "${cmake_args[@]}"; then
    echo "build.sh: cmake configure failed; set VALLEY_CMAKE_PREFIX_PATH to dependency configs or VALLEY_CONAN_TOOLCHAIN" >&2
    exit 1
fi
cmake --build "$build_dir" --parallel --config "$build_type"

exe="$build_dir/valley_drive"
if [[ ! -x "$exe" && -x "$build_dir/$build_type/valley_drive" ]]; then
    exe="$build_dir/$build_type/valley_drive"
fi
if [[ -x "$exe" ]]; then
    runtime_dir="$root/_runtime/${runtime_os}_${runtime_arch}_${build_type}/valley_drive"
    mkdir -p "$runtime_dir"
    cp "$exe" "$runtime_dir/valley_drive"
    for name in run_demo.ps1 run_demo.sh run_l3.sh topology.json topology_l3.json scenario.json scenario_l3.json verify_mcap.py; do
        if [[ -f "$script_dir/$name" ]]; then
            cp "$script_dir/$name" "$runtime_dir/$name"
        fi
    done
    chmod +x "$runtime_dir/run_demo.sh" "$runtime_dir/run_l3.sh" 2>/dev/null || true
    echo "built: $exe"
    echo "runtime: $runtime_dir"
else
    echo "built in: $build_dir"
fi
