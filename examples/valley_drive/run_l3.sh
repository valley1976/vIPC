#!/usr/bin/env bash
# Copyright (c) 2026 shangu.
# L3 performance-profile wrapper; Linux only.
set -euo pipefail

script_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
export VALLEY_DRIVE_MODE=l3
exec "$script_dir/run_demo.sh" "$@"
