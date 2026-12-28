#!/usr/bin/env bash
# Copyright (c) 2026 shangu.
# Developed with DSH (DeepSeek Harness).

# 谷道通勤 multi-process demo/performance runner:
# supervisor / broker / sensor / processor / recorder / workbench

set -euo pipefail

script_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
root="$(cd "$script_dir/../.." && pwd)"
if [[ "$(basename "$root")" == "_runtime" ]]; then
    root="$(cd "$root/.." && pwd)"
fi
arch_name="$(uname -m)"

is_valley_sdk() {
    [[ -n "${1:-}" && -f "$1/lib/cmake/ipc/ipcConfig.cmake" ]]
}

release_arg="${1:-}"
duration="${2:-30}"
mode="${VALLEY_DRIVE_MODE:-demo}"
if [[ "$mode" != "demo" && "$mode" != "l3" ]]; then
    echo "unsupported VALLEY_DRIVE_MODE: $mode (expected demo|l3)" >&2
    exit 2
fi
if (( duration < 30 )); then
    echo "duration < 30s; using 30s" >&2
    duration=30
fi

sdk="${VALLEY_SDK:-}"
if ! is_valley_sdk "$sdk" && [[ -d "$root/dist" ]]; then
    for candidate in "$root"/dist/valley-*-linux-"$arch_name"; do
        if is_valley_sdk "$candidate"; then
            sdk="$candidate"
        fi
    done
fi

if [[ -n "$release_arg" ]]; then
    release_dir="$release_arg"
elif is_valley_sdk "$sdk"; then
    release_dir="$sdk"
elif [[ -x "$root/bin/supervisor" ]]; then
    release_dir="$root"
elif [[ -d "$root/out/Linux_${arch_name}_Release" ]]; then
    release_dir="$root/out/Linux_${arch_name}_Release"
else
    echo "cannot find Valley SDK; set VALLEY_SDK or extract a package under dist/" >&2
    exit 1
fi
if [[ "$release_dir" != /* ]]; then
    release_dir="$root/$release_dir"
fi
if [[ ! -d "$release_dir" ]]; then
    echo "release directory not found: $release_dir" >&2
    exit 1
fi

bin_dir="$release_dir/bin"
supervisor="$bin_dir/supervisor"
workbench="$bin_dir/workbench"
monitor="$bin_dir/monitor"
if [[ ! -x "$supervisor" ]]; then
    echo "missing supervisor: $supervisor" >&2
    exit 1
fi

exe="${3:-${VALLEY_DRIVE_EXE:-}}"
if [[ -z "$exe" ]]; then
    for candidate in \
        "$script_dir/valley_drive" \
        "$root"/_runtime/*/valley_drive/valley_drive \
        "$bin_dir/valley_drive" \
        "$root/build/valley_drive_linux/valley_drive" \
        "$root/build/valley_drive/valley_drive"; do
        if [[ -x "$candidate" ]]; then
            exe="$candidate"
            break
        fi
    done
fi
if [[ -n "$exe" && "$exe" != /* ]]; then
    exe="$root/$exe"
fi
if [[ -z "$exe" || ! -x "$exe" ]]; then
    echo "missing valley_drive; build examples/valley_drive or pass it as arg 3" >&2
    exit 1
fi

echo "example: $exe"
echo "sdk: $release_dir"

export LD_LIBRARY_PATH="$release_dir/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"

if [[ "$mode" == "l3" && -z "${VALLEY_DRIVE_RUN_DIR:-}" ]]; then
    run_base="${HOME}/valley_runs"
else
    run_base="${VALLEY_DRIVE_RUN_DIR:-$PWD}"
fi
mkdir -p "$run_base"
run_dir="$run_base/valley_drive_$(date +%Y%m%d_%H%M%S)_$$"
mkdir -p "$run_dir/conf"
topology="$run_dir/conf/topology.json"
scenario="$run_dir/conf/scenario.json"
if [[ "$mode" == "l3" ]]; then
    install -m 644 "$script_dir/topology_l3.json" "$topology"
    install -m 644 "$script_dir/scenario_l3.json" "$scenario"
else
    install -m 644 "$script_dir/topology.json" "$topology"
    install -m 644 "$script_dir/scenario.json" "$scenario"
fi
application="$(sed -n 's/.*"application"[[:space:]]*:[[:space:]]*"\([^"]*\)".*/\1/p' \
    "$topology" | head -n 1)"
if [[ -z "$application" ]]; then
    echo "topology.json is missing application" >&2
    exit 1
fi
scenario="$(cd "$(dirname "$scenario")" && pwd)/$(basename "$scenario")"
echo "config: $topology"
echo "scenario: $scenario"
echo "mode: $mode"
echo "application: $application"

# A previous abnormal exit can leave active vIPC state; CMake/topology then
# reports Channel layout mismatch or active config hash mismatch.
trigger_address="ipc:///tmp/vIPC-trigger-${application}.sock"
rm -f "/dev/shm/vIPC-chan-${application}" \
      "/dev/shm/sem.vIPC-notify-FAULT" \
      "/dev/shm/valley-metrics-${application}" \
      "/tmp/dsh-channel-1000/${application}/active.json" \
      "/tmp/vIPC-trigger-${application}.sock" \
      "/tmp/vIPC-recorder-control-${application}.sock" 2>/dev/null || true

pids=()
cleanup() {
    for pid in "${pids[@]:-}"; do
        kill "$pid" 2>/dev/null || true
    done
    wait 2>/dev/null || true
}
trap cleanup EXIT INT TERM

"$supervisor" --config "$topology" \
    >"$run_dir/supervisor.out" 2>"$run_dir/supervisor.err" &
pids+=("$!")
for _ in $(seq 1 50); do
    if grep -q "supervisor endpoint:" "$run_dir/supervisor.err" 2>/dev/null; then
        break
    fi
    sleep 0.1
done
if ! grep -q "supervisor endpoint:" "$run_dir/supervisor.err" 2>/dev/null; then
    echo "supervisor did not become ready" >&2
    exit 1
fi

processor_duration=$((duration + 1))
recorder_duration=$((duration + 2))
sensor_duration=$((duration + 1))
broker_duration=$((duration + 4))

# 独立 broker 进程：用于 workbench/monitor 的 Broker 行和周期任务指标。
"$exe" broker --application "$application" --duration "$broker_duration" \
    >"$run_dir/broker.out" 2>"$run_dir/broker.err" &
pids+=("$!")

"$exe" recorder --application "$application" --duration "$recorder_duration" \
    --storage "$run_dir" --trigger-address "$trigger_address" --mode "$mode" \
    >"$run_dir/recorder.out" 2>"$run_dir/recorder.err" &
role_pids=("$!")

"$exe" processor --application "$application" --duration "$processor_duration" \
    --trigger-address "$trigger_address" --mode "$mode" \
    >"$run_dir/processor.out" 2>"$run_dir/processor.err" &
role_pids+=("$!")

"$exe" sensor --application "$application" --duration "$sensor_duration" \
    --scenario "$scenario" --mode "$mode" \
    >"$run_dir/sensor.out" 2>"$run_dir/sensor.err" &
role_pids+=("$!")

monitor_mode="${MONITOR:-auto}"
if [[ "$monitor_mode" == "auto" ]]; then
    if [[ -t 0 && -t 1 ]]; then
        monitor_mode=1
    else
        monitor_mode=0
    fi
fi

ui=""
if [[ -x "$workbench" ]]; then
    ui="$workbench"
elif [[ -x "$monitor" ]]; then
    ui="$monitor"
fi

if [[ "$monitor_mode" == "1" && -n "$ui" ]]; then
    if [[ "$ui" == "$workbench" ]]; then
        echo "workbench: $ui (F1 Monitoring; q/Ctrl+C quit)"
    else
        echo "monitor: $ui (press q to exit)"
    fi
    "$ui" --application "$application" || true
else
    echo "running for $duration seconds; dir=$run_dir"
    wait "${role_pids[@]}" 2>/dev/null || true
    if [[ -n "$ui" ]]; then
        "$ui" --application "$application" --once || true
    fi
fi

echo "run dir: $run_dir"
find "$run_dir" -maxdepth 1 -name '*.mcap' -printf '%f\n' | sort
