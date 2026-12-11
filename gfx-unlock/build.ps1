$ErrorActionPreference = 'Stop'

$bash = $env:MSYS_BASH
if (-not $bash) {
    $candidates = @(
        'C:\msys64\usr\bin\bash.exe'
        (Join-Path $PSScriptRoot '..\..\ps5-veyra-study\tools\msys64\usr\bin\bash.exe')
    )
    $bash = $candidates | Where-Object { Test-Path -LiteralPath $_ -PathType Leaf } | Select-Object -First 1
}
if (-not $bash -or -not (Test-Path -LiteralPath $bash -PathType Leaf)) {
    throw 'MSYS2 bash is required. Set MSYS_BASH to its full path.'
}
$originalSdk = $env:PS5_PAYLOAD_SDK
if (-not $originalSdk) {
    $siblingSdk = Join-Path $PSScriptRoot '..\..\ps5-veyra-study\ps5-mvfg\toolchain\ps5-payload-sdk'
    if (Test-Path -LiteralPath (Join-Path $siblingSdk 'bin\prospero-clang')) {
        $env:PS5_PAYLOAD_SDK = (Resolve-Path -LiteralPath $siblingSdk).Path
    }
}

try {
    & $bash -lc 'exec bash "$(cygpath -u "$1")/build.sh"' 'gfx-unlock' $PSScriptRoot
    if ($LASTEXITCODE -ne 0) { throw "build.sh failed with exit code $LASTEXITCODE" }
} finally {
    $env:PS5_PAYLOAD_SDK = $originalSdk
}
