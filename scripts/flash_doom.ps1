# Doom's firmware onto a unit, beside the pager (ADR-004):
#     .\scripts\flash_doom.ps1 -Port COM14 [-Wad doom\wad\doom1.wad] [-NoBuild]
# Builds doom/ and writes its app into the second app slot (ota_1); with -Wad, also the game's data into `wad`. It
# writes by partition name, read from the unit's own partition table, so it never touches the pager's slot, its
# settings, messages or Doom's saved games, and a unit whose pager predates ADR-004's table is refused before anything
# is written. The unit restarts into the pager; its menu or its console's `doom` starts Doom.
# -Port is the ESP32-S3's own USB port (Espressif 303A:1001), the one `idf.py flash` uses.
param(
    [Parameter(Mandatory = $true)][string]$Port,
    [string]$Wad,
    [switch]$NoBuild
)
$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
. (Join-Path $PSScriptRoot 'idf_env.ps1')

# The WAD first, so a wrong file stops everything before the unit is touched: an IWAD whose directory has E1M1
if ($Wad) {
    $Wad = (Resolve-Path $Wad).Path
    $bytes = [System.IO.File]::ReadAllBytes($Wad)
    $id = [System.Text.Encoding]::ASCII.GetString($bytes, 0, 4)
    $lumps = [BitConverter]::ToInt32($bytes, 4)
    $directory = [BitConverter]::ToInt32($bytes, 8)
    if ($id -ne 'IWAD' -or $lumps -le 0 -or $directory + 16 * $lumps -gt $bytes.Length) {
        throw "$Wad is not an IWAD"
    }
    $maps = 0
    for ($i = 0; $i -lt $lumps; $i++) {
        $name = [System.Text.Encoding]::ASCII.GetString($bytes, $directory + 16 * $i + 8, 8).TrimEnd([char]0)
        if ($name -eq 'E1M1') { $maps++ }
    }
    if ($maps -eq 0) { throw "$Wad has no E1M1: Doom's firmware plays Doom 1's episodes" }
    Write-Host "WAD: $Wad, $($bytes.Length) bytes, $lumps lumps"
}

$doom = Join-Path $repo 'doom'
if (-not $NoBuild) {
    idf.py -C $doom build
    if ($LASTEXITCODE -ne 0) { throw 'the build of doom/ failed' }
}
$app = Join-Path $doom 'build\OpenMessengerDoom.bin'
if (-not (Test-Path $app)) { throw "no ${app}: build doom/ first" }

$parttool = Join-Path $env:IDF_PATH 'components\partition_table\parttool.py'
python $parttool --port $Port --baud 921600 write_partition --partition-name ota_1 --input $app
if ($LASTEXITCODE -ne 0) {
    throw 'Doom into ota_1 failed (parttool above): the port busy (it comes back a moment after a reset), or a pager flashed before ADR-004''s partition table (no ota_1 or wad)'
}
if ($Wad) {
    python $parttool --port $Port --baud 921600 write_partition --partition-name wad --input $Wad
    if ($LASTEXITCODE -ne 0) { throw 'the WAD into `wad` failed' }
}
Write-Host 'Doom is beside the pager: the console''s `doom`, or the menu, starts it'
