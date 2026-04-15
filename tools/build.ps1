param(
    [string]$Uv4Path = "C:\Keil_v5\UV4\UV4.exe",
    [string]$ProjectPath = "F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\MDK-ARM\MY_LTTIT.uvprojx",
    [string]$TargetName = "MY_LTTIT",
    [string]$OutputDir = "F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\MDK-ARM\MY_LTTIT"
)

$ErrorActionPreference = "Stop"

if (-not (Test-Path -LiteralPath $Uv4Path)) {
    throw "UV4.exe not found: $Uv4Path"
}
if (-not (Test-Path -LiteralPath $ProjectPath)) {
    throw "Project not found: $ProjectPath"
}

Write-Host "[build] project: $ProjectPath"
& $Uv4Path -b $ProjectPath -t $TargetName -j0
if ($LASTEXITCODE -ne 0) {
    throw "MDK build failed with exit code $LASTEXITCODE"
}

$axfPath = Join-Path $OutputDir "$TargetName.axf"
$hexPath = Join-Path $OutputDir "$TargetName.hex"

if (-not (Test-Path -LiteralPath $axfPath)) {
    throw "Missing AXF output: $axfPath"
}
if (-not (Test-Path -LiteralPath $hexPath)) {
    throw "Missing HEX output: $hexPath"
}

Write-Host "[build] ok"
Write-Host "[build] axf: $axfPath"
Write-Host "[build] hex: $hexPath"
