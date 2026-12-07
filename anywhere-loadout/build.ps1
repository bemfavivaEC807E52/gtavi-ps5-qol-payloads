$ErrorActionPreference = "Stop"

$Here = Split-Path -Parent $MyInvocation.MyCommand.Path
$MsysBash = if ($env:MSYS_BASH) { $env:MSYS_BASH } else { "C:\msys64\usr\bin\bash.exe" }

if (-not (Test-Path $MsysBash)) {
    throw "MSYS2 bash not found at $MsysBash (set `$env:MSYS_BASH and `$env:PS5_PAYLOAD_SDK)"
}

$UnixHere = ($Here -replace '\\', '/') -replace '^([A-Za-z]):', { '/' + $_.Groups[1].Value.ToLower() }
& $MsysBash -lc "cd '$UnixHere' && ./build.sh"
if ($LASTEXITCODE -ne 0) {
    throw "build.sh failed with exit code $LASTEXITCODE"
}
