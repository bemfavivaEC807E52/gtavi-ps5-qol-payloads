[CmdletBinding()]
param([switch]$Test)

$ErrorActionPreference = "Stop"
$Here = $PSScriptRoot
$Bash = $env:MSYS_BASH
if (-not $Bash) {
    $Bash = @(
        'C:\msys64\usr\bin\bash.exe'
        (Join-Path $Here '..\..\ps5-veyra-study\tools\msys64\usr\bin\bash.exe')
    ) | Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1
}
if (-not $Bash -or -not (Test-Path -LiteralPath $Bash)) {
    throw 'Set MSYS_BASH to MSYS2 usr\bin\bash.exe.'
}

$mode = if ($Test) { '--test' } else { '--build' }
& $Bash -lc 'cd "$(cygpath -u "$1")" && bash ./build.sh "$2"' mandy-build $Here $mode
if ($LASTEXITCODE -ne 0) {
    throw "build.sh failed with exit code $LASTEXITCODE"
}
