#!/usr/bin/env python3
"""Generic build driver for foxglove-messages.

Examples:
    python scripts/build.py --all --examples
    python scripts/build.py --with-ros2 --user-dir ../my_messages
    python scripts/build.py --all --refresh-lock --dry-run

The script is a developer convenience; it calls the same Conan/CMake commands
documented in README.md and docs/design.md. It delegates schema C++ generation
to scripts/generate_user_messages.py; CMake/Conan never run those generators.
"""

from __future__ import annotations

import argparse
import json
import shutil
import subprocess
import sys
from pathlib import Path
from typing import Dict, Iterable, List, Optional

ROOT = Path(__file__).resolve().parent.parent
EXE_SUFFIX = ".exe" if sys.platform == "win32" else ""


def fail(message: str) -> None:
    print(f"error: {message}", file=sys.stderr)
    raise SystemExit(1)


def run(command: List[str], *, dry_run: bool) -> None:
    printable = " ".join(str(part) for part in command)
    print(f"+ {printable}", flush=True)
    if dry_run:
        return
    result = subprocess.run([str(part) for part in command], cwd=str(ROOT))
    if result.returncode != 0:
        raise SystemExit(result.returncode)


def require_tool(name: str) -> str:
    path = shutil.which(name)
    if path is None:
        fail(f"'{name}' not found on PATH")
    return path


def collect_preset_files() -> List[dict]:
    user_presets = ROOT / "CMakeUserPresets.json"
    if not user_presets.exists():
        fail(
            "CMakeUserPresets.json not found; run 'conan install' first "
            "(the script normally does this)"
        )
    pending = [user_presets]
    seen = set()
    files: List[dict] = []
    while pending:
        path = pending.pop()
        if path in seen or not path.exists():
            continue
        seen.add(path)
        try:
            data = json.loads(path.read_text(encoding="utf-8"))
        except (OSError, json.JSONDecodeError) as error:
            fail(f"cannot read CMake presets {path}: {error}")
        files.append(data)
        for include in data.get("include", []):
            pending.append((path.parent / include).resolve())
    return files


def preset_map(files: Iterable[dict], kind: str) -> Dict[str, dict]:
    result: Dict[str, dict] = {}
    for data in files:
        for preset in data.get(kind, []):
            name = preset.get("name")
            if name:
                result[name] = preset
    return result


def pick_preset(
    presets: Dict[str, dict], explicit: Optional[str], preferred: str
) -> Optional[str]:
    if explicit:
        if explicit not in presets:
            fail(f"preset '{explicit}' not found; available: {', '.join(sorted(presets))}")
        return explicit
    if preferred in presets:
        return preferred
    if presets:
        return next(iter(presets))
    return None


def binary_dir_of(configure_preset: Optional[dict]) -> Path:
    if configure_preset and configure_preset.get("binaryDir"):
        return Path(configure_preset["binaryDir"])
    return ROOT / "build"


def example_path(binary_dir: Path, name: str, configuration: str) -> Optional[Path]:
    candidates = [
        binary_dir / f"{name}{EXE_SUFFIX}",
        binary_dir / configuration / f"{name}{EXE_SUFFIX}",
    ]
    for candidate in candidates:
        if candidate.exists():
            return candidate
    # Examples can live in a subdirectory (for example
    # build/examples/custom_message/Release/write_custom_message.exe).
    for candidate in sorted(binary_dir.rglob(f"{name}{EXE_SUFFIX}")):
        if candidate.is_file():
            return candidate
    return None


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Configure, build, and test foxglove-messages with Conan 2 + CMake presets."
    )
    parser.add_argument("--all", action="store_true", help="enable FlatBuffers, ROS 1, and ROS 2")
    parser.add_argument("--with-flatbuffers", action="store_true", help="enable the FlatBuffers path")
    parser.add_argument("--with-ros1", action="store_true", help="enable the ROS 1 path")
    parser.add_argument("--with-ros2", action="store_true", help="enable the ROS 2 path")
    parser.add_argument("--user-dir", type=Path, help="FOXGLOVE_MESSAGES_USER_DIR for in-tree messages")
    parser.add_argument("--no-examples", dest="examples", action="store_false", help="do not build examples")
    parser.add_argument("--no-tests", dest="tests", action="store_false", help="do not build/run tests")
    parser.add_argument("--refresh-lock", action="store_true",
                        help="recreate conan.lock with all optional encodings enabled")
    parser.add_argument("--jobs", type=int, default=None, help="parallel build jobs")
    parser.add_argument("--pic", action="store_true",
                        help="build static libraries as position-independent code")
    parser.add_argument("--conan-setting", action="append", default=[], metavar="KEY=VALUE",
                        help="extra Conan -s setting (repeatable), e.g. compiler.version=192")
    parser.add_argument("--configure-preset", help="override the CMake configure preset")
    parser.add_argument("--build-preset", help="override the CMake build preset")
    parser.add_argument("--test-preset", help="override the CTest test preset")
    parser.add_argument("--run-examples", action="store_true", help="run built examples after tests")
    parser.add_argument("--protoc", type=Path, help="protoc for schemas/ user message generation")
    parser.add_argument("--flatc", type=Path, help="flatc for schemas/ flatbuffer generation")
    parser.add_argument("--skip-user-messages", action="store_true",
                        help="do not regenerate generated/user from schemas/")
    parser.add_argument("--dry-run", action="store_true", help="print commands without executing them")
    args = parser.parse_args()
    parser.set_defaults(examples=True, tests=True)

    conan = require_tool("conan")
    cmake = require_tool("cmake")
    ctest = require_tool("ctest")

    options = {
        "with_flatbuffers": args.all or args.with_flatbuffers,
        "with_ros1": args.all or args.with_ros1,
        "with_ros2": args.all or args.with_ros2,
    }

    def has_user_schema(encoding: str, suffix: str, builtin_name: str) -> bool:
        directory = ROOT / "schemas" / encoding
        if not directory.is_dir():
            return False
        return any(
            path.is_file() and path.name != builtin_name
            for path in directory.rglob(f"*{suffix}")
        )

    # User messages for an encoding require that encoding library to exist.
    if not args.skip_user_messages:
        if has_user_schema("flatbuffer", ".fbs", "point_cloud.fbs"):
            options["with_flatbuffers"] = True
        if has_user_schema("ros1", ".msg", "point_cloud.msg"):
            options["with_ros1"] = True
        if has_user_schema("ros2", ".msg", "point_cloud.msg"):
            options["with_ros2"] = True

    conan_settings = list(args.conan_setting)
    if not any(setting.startswith("compiler.cppstd=") for setting in conan_settings):
        conan_settings.append("compiler.cppstd=17")
    setting_args: List[str] = []
    for setting in conan_settings:
        setting_args += ["-s", setting]

    user_dir = None
    if args.user_dir:
        user_dir = args.user_dir.expanduser()
        if not user_dir.is_absolute():
            user_dir = (Path.cwd() / user_dir).resolve()
        if not (user_dir / "CMakeLists.txt").is_file():
            fail(f"--user-dir must contain CMakeLists.txt: {user_dir}")

    # The committed lockfile covers every optional encoding. If it is missing or
    # being refreshed, generate it with all options enabled so later toggles do
    # not invalidate the lock.
    lockfile = ROOT / "conan.lock"
    if args.refresh_lock or not lockfile.exists():
        run(
            [
                conan, "lock", "create", "conanfile.py",
                "--lockfile=conan.lock",
                "-o", "&:with_flatbuffers=True",
                "-o", "&:with_ros1=True",
                "-o", "&:with_ros2=True",
                *setting_args,
            ],
            dry_run=args.dry_run,
        )

    conan_install = [
        conan, "install", "conanfile.py",
        "--lockfile=conan.lock",
        "--build=missing",
        *setting_args,
    ]
    for name, enabled in options.items():
        conan_install += ["-o", f"&:{name}={'True' if enabled else 'False'}"]
    run(conan_install, dry_run=args.dry_run)

    # User message definitions under schemas/ are generated before CMake
    # configures. The core CMake/Conan build itself never runs protoc.
    if not args.skip_user_messages:
        generator = ROOT / "scripts" / "generate_user_messages.py"
        if generator.is_file():
            generator_command: List[object] = [sys.executable, str(generator)]
            if args.protoc:
                generator_command += ["--protoc", str(args.protoc)]
            if args.flatc:
                generator_command += ["--flatc", str(args.flatc)]
            run(generator_command, dry_run=args.dry_run)
        else:
            print(f"warning: user message generator not found: {generator}", file=sys.stderr)

    if args.dry_run:
        print("+ cmake --preset <conan-release|conan-default> "
              f"-DFOXGLOVE_MESSAGES_BUILD_EXAMPLES={'ON' if args.examples else 'OFF'} "
              f"-DFOXGLOVE_MESSAGES_BUILD_TESTS={'ON' if args.tests else 'OFF'}"
              + (" -DFOXGLOVE_MESSAGES_PIC=ON" if args.pic else "")
              + (f" -DFOXGLOVE_MESSAGES_USER_DIR={user_dir}" if user_dir else ""))
        print("+ cmake --build --preset <conan-release>")
        if args.tests:
            print("+ ctest --preset <conan-release> --output-on-failure")
        return 0

    files = collect_preset_files()
    configure_presets = preset_map(files, "configurePresets")
    build_presets = preset_map(files, "buildPresets")
    test_presets = preset_map(files, "testPresets")

    configure_name = pick_preset(configure_presets, args.configure_preset, "conan-release")
    if configure_name is None:
        fail("no CMake configure preset found")
    configure_preset = configure_presets[configure_name]

    build_name = pick_preset(build_presets, args.build_preset, "conan-release")
    test_name = pick_preset(test_presets, args.test_preset, "conan-release")

    cache_args = [
        f"-DFOXGLOVE_MESSAGES_BUILD_EXAMPLES={'ON' if args.examples else 'OFF'}",
        f"-DFOXGLOVE_MESSAGES_BUILD_TESTS={'ON' if args.tests else 'OFF'}",
    ]
    if args.pic:
        cache_args.append("-DFOXGLOVE_MESSAGES_PIC=ON")
    if user_dir is not None:
        cache_args.append(f"-DFOXGLOVE_MESSAGES_USER_DIR={user_dir}")

    run([cmake, "--preset", configure_name, *cache_args], dry_run=False)

    binary_dir = binary_dir_of(configure_preset)
    build_configuration = "Release"
    if build_name:
        build_configuration = build_presets[build_name].get("configuration", "Release")
        build_command = [cmake, "--build", "--preset", build_name]
        if args.jobs:
            build_command += ["--parallel", str(args.jobs)]
    else:
        build_command = [cmake, "--build", str(binary_dir), "--config", build_configuration]
        if args.jobs:
            build_command += ["--parallel", str(args.jobs)]
    run(build_command, dry_run=False)

    if args.tests:
        if test_name:
            run([ctest, "--preset", test_name, "--output-on-failure"], dry_run=False)
        else:
            run(
                [ctest, "--test-dir", str(binary_dir), "-C", build_configuration,
                 "--output-on-failure"],
                dry_run=False,
            )

    if args.run_examples:
        for name in ("write_all_encodings", "write_custom_message"):
            path = example_path(binary_dir, name, build_configuration)
            if path is None:
                print(f"skip: {name} not found under {binary_dir}")
                continue
            print(f"+ {path}", flush=True)
            result = subprocess.run([str(path)], cwd=str(binary_dir))
            if result.returncode != 0:
                return result.returncode

    print()
    print(f"build directory: {binary_dir}")
    if args.examples:
        print("examples: search under the build directory for write_all_encodings "
              "and write_custom_message")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
