param(
    [string]$Uv4Path = "C:\Keil_v5\UV4\UV4.exe",
    [string]$ProjectPath = "F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\MDK-ARM\MY_LTTIT.uvprojx",
    [string]$TargetName = "MY_LTTIT",
    [string]$OutputDir = "F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\MDK-ARM\MY_LTTIT",
    [string]$JLinkPath = "C:\Keil_v5\ARM\Segger\JLink.exe",
    [string]$CommandFile = "F:\CODE_STUDY\MCU\my_lttit\tools\flash_stm32h750.jlink"
)

$ErrorActionPreference = "Stop"
$scriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path

& (Join-Path $scriptDir "build.ps1") `
    -Uv4Path $Uv4Path `
    -ProjectPath $ProjectPath `
    -TargetName $TargetName `
    -OutputDir $OutputDir

& (Join-Path $scriptDir "flash.ps1") `
    -JLinkPath $JLinkPath `
    -CommandFile $CommandFile

Write-Host "[build_and_flash] done"
