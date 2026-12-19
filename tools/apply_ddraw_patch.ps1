param(
    [Parameter(Mandatory = $true)]
    [string]$GameDir,
    [int]$TargetRenderFPS = 120,
    [switch]$Revert
)

$ErrorActionPreference = 'Stop'
$RepoRoot = Split-Path -Parent $PSScriptRoot
$ddPath = Join-Path $GameDir 'ddraw.ini'
$bakPath = Join-Path $GameDir 'ddraw.ini.mosmooth.bak'

if (-not (Test-Path -LiteralPath $GameDir)) {
    throw "Game directory not found: $GameDir"
}

if ($Revert) {
    if (Test-Path -LiteralPath $bakPath) {
        Copy-Item -LiteralPath $bakPath -Destination $ddPath -Force
        Remove-Item -LiteralPath $bakPath -Force
        Write-Host "Restored ddraw.ini from $bakPath"
    }
    foreach ($f in @('MOSmoothLoop.dll', 'MOSmoothLoop.dll.inj', 'MOSmoothLoop.ini')) {
        $p = Join-Path $GameDir $f
        if (Test-Path -LiteralPath $p) {
            Remove-Item -LiteralPath $p -Force
            Write-Host "Removed $p"
        }
    }
    Write-Host "Revert complete."
    exit 0
}

if (-not (Test-Path -LiteralPath $ddPath)) {
    throw "ddraw.ini not found in $GameDir"
}

# Backup once
if (-not (Test-Path -LiteralPath $bakPath)) {
    Copy-Item -LiteralPath $ddPath -Destination $bakPath -Force
    Write-Host "Backed up ddraw.ini -> $bakPath"
}

# Patch [gamemd] section safely
$txt = [System.IO.File]::ReadAllText($ddPath, [System.Text.Encoding]::UTF8)
$m = [regex]::Match($txt, '(?ms)^\[gamemd\]\r?\n(.*?)(?=^\[|\Z)')
if (-not $m.Success) {
    throw "[gamemd] section not found in $ddPath"
}
$newSection = "[gamemd]`r`nnoactivateapp=true`r`ntshack=true`r`nmaxfps=-1`r`nminfps=0`r`nmaintas=false`r`nboxing=false`r`nsinglecpu=false`r`nrenderer=direct3d9`r`n`r`n"
$newTxt = $txt.Substring(0, $m.Index) + $newSection + $txt.Substring($m.Index + $m.Length)
[System.IO.File]::WriteAllText($ddPath, $newTxt, (New-Object System.Text.UTF8Encoding($false)))

# Copy MOSmoothLoop release files
foreach ($f in @('MOSmoothLoop.dll', 'MOSmoothLoop.dll.inj', 'MOSmoothLoop.ini')) {
    Copy-Item -LiteralPath (Join-Path $RepoRoot "release\$f") -Destination (Join-Path $GameDir $f) -Force
}

# Apply requested TargetRenderFPS
$iniPath = Join-Path $GameDir 'MOSmoothLoop.ini'
$iniTxt = [System.IO.File]::ReadAllText($iniPath, [System.Text.Encoding]::UTF8)
$iniTxt = [regex]::Replace($iniTxt, '(?m)^TargetRenderFPS=.*$', "TargetRenderFPS=$TargetRenderFPS")
[System.IO.File]::WriteAllText($iniPath, $iniTxt, (New-Object System.Text.UTF8Encoding($false)))

Write-Host "Applied MOSmoothLoop + ddraw.ini [gamemd] optimizations to $GameDir (TargetRenderFPS=$TargetRenderFPS)."
