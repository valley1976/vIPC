# Copyright (c) 2026 shangu.
# Developed with DSH (DeepSeek Harness).

$ErrorActionPreference = 'Stop'
$scriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$root = Split-Path -Parent (Split-Path -Parent $scriptDir)
$sdk = $env:VALLEY_SDK

function Test-ValleySdk([string]$Path) {
    if (-not $Path) {
        return $false
    }
    return Test-Path (Join-Path $Path 'lib/cmake/ipc/ipcConfig.cmake')
}

if (-not (Test-ValleySdk $sdk)) {
    foreach ($candidate in @((Join-Path $root 'sdk'), $root)) {
        if (Test-ValleySdk $candidate) {
            $sdk = $candidate
            break
        }
    }
}

if (-not (Test-ValleySdk $sdk)) {
    $distRoot = Join-Path $root 'dist'
    if (Test-Path $distRoot) {
        $arch = if ($env:PROCESSOR_ARCHITECTURE -match 'ARM64') {
            'aarch64'
        } else {
            'x86_64'
        }
        $candidates = Get-ChildItem -Path $distRoot -Directory `
                -Filter 'valley-*-windows-*' |
            Where-Object { Test-ValleySdk $_.FullName } |
            Sort-Object Name -Descending
        $preferred = $candidates |
            Where-Object { $_.Name -match "-$arch$" } |
            Select-Object -First 1
        if (-not $preferred) {
            $preferred = $candidates | Select-Object -First 1
        }
        if ($preferred) {
            $sdk = $preferred.FullName
        }
    }
}

if (-not (Test-ValleySdk $sdk)) {
    $fallback = Join-Path $root 'out\Windows_x86_64_Release'
    if (Test-ValleySdk $fallback) {
        $sdk = $fallback
    }
}

if (-not (Test-ValleySdk $sdk)) {
    throw 'build.ps1: cannot find Valley SDK; set VALLEY_SDK or extract a package under dist/'
}
$sdk = (Resolve-Path $sdk).Path

$buildDir = if ($env:VALLEY_BUILD_DIR) {
    $env:VALLEY_BUILD_DIR
} else {
    Join-Path $root 'build\valley_drive_win'
}
$buildType = if ($env:VALLEY_RUNTIME_BUILD_TYPE) {
    $env:VALLEY_RUNTIME_BUILD_TYPE
} else {
    'Release'
}

$prefixPath = $sdk
if ($env:VALLEY_CMAKE_PREFIX_PATH) {
    $prefixPath = $prefixPath + ';' + $env:VALLEY_CMAKE_PREFIX_PATH
}

$cmakeArgs = @(
    '-S', $scriptDir,
    '-B', $buildDir,
    "-DCMAKE_BUILD_TYPE=$buildType",
    "-DCMAKE_PREFIX_PATH=$prefixPath"
)
if ($env:VALLEY_CONAN_TOOLCHAIN) {
    $cmakeArgs += "-DCMAKE_TOOLCHAIN_FILE=$env:VALLEY_CONAN_TOOLCHAIN"
}
if ($env:VALLEY_ASIO_INCLUDE) {
    $cmakeArgs += "-DVALLEY_ASIO_INCLUDE=$env:VALLEY_ASIO_INCLUDE"
}
if ($env:FOXGLOVE_MESSAGES_DIR) {
    $cmakeArgs += "-DFOXGLOVE_MESSAGES_DIR=$env:FOXGLOVE_MESSAGES_DIR"
}
if ($env:VALLEY_DRIVE_USE_FOXGLOVE_MESSAGES) {
    $cmakeArgs +=
        "-DVALLEY_DRIVE_USE_FOXGLOVE_MESSAGES=$env:VALLEY_DRIVE_USE_FOXGLOVE_MESSAGES"
}

& cmake @cmakeArgs
if ($LASTEXITCODE -ne 0) {
    throw 'build.ps1: cmake configure failed; set VALLEY_CMAKE_PREFIX_PATH to dependency configs or VALLEY_CONAN_TOOLCHAIN'
}
& cmake --build $buildDir --config $buildType
if ($LASTEXITCODE -ne 0) {
    throw 'build.ps1: cmake build failed'
}

$exeDir = if (Test-Path (Join-Path $buildDir $buildType)) {
    Join-Path $buildDir $buildType
} else {
    $buildDir
}
$exe = Join-Path $exeDir 'valley_drive.exe'
if (Test-Path $exe) {
    $archRaw = if ($env:PROCESSOR_ARCHITEW6432) {
        $env:PROCESSOR_ARCHITEW6432
    } else {
        $env:PROCESSOR_ARCHITECTURE
    }
    if (-not $archRaw) {
        $archRaw = 'x86_64'
    }
    $runtimeArch = switch -Regex ($archRaw) {
        '^(AMD64|x86_64)$' { 'x86_64' }
        '^(ARM64|aarch64)$' { 'aarch64' }
        default { $archRaw.ToLower() }
    }
    $runtimeOs = if ($env:OS -eq 'Windows_NT') { 'Windows' } else { 'Linux' }
    $runtimeDir = Join-Path $root `
        "_runtime\${runtimeOs}_${runtimeArch}_${buildType}\valley_drive"
    New-Item -ItemType Directory -Force -Path $runtimeDir | Out-Null
    $runtimeExe = Join-Path $runtimeDir 'valley_drive.exe'
    Copy-Item -LiteralPath $exe -Destination $runtimeExe -Force
    foreach ($name in @('run_demo.ps1', 'run_demo.sh', 'topology.json',
                        'topology_l3.json', 'scenario.json',
                        'scenario_l3.json', 'verify_mcap.py')) {
        $source = Join-Path $scriptDir $name
        if (Test-Path $source) {
            Copy-Item -LiteralPath $source `
                -Destination (Join-Path $runtimeDir $name) -Force
        }
    }
    Write-Host "built: $exe"
    Write-Host "runtime: $runtimeDir"
} else {
    Write-Host "built in: $exeDir"
}
