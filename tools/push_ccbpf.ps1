param(
    [Parameter(Mandatory = $true)]
    [string]$LocalPath,

    [Parameter(Mandatory = $true)]
    [string]$RemotePath,

    [string]$Port = "COM3",
    [int]$BaudRate = 115200,
    [string]$HookName = "",
    [int]$PreDelayMs = 1200,
    [int]$HookWaitMs = 10000
)

$ErrorActionPreference = "Stop"

if (-not (Test-Path -LiteralPath $LocalPath)) {
    throw "Local file not found: $LocalPath"
}

$bytes = [System.IO.File]::ReadAllBytes((Resolve-Path -LiteralPath $LocalPath))
$sp = [System.IO.Ports.SerialPort]::new($Port, $BaudRate, 'None', 8, 'One')
$sp.DtrEnable = $false
$sp.RtsEnable = $false
$sp.ReadTimeout = 1000
$sp.WriteTimeout = 1000
$sp.NewLine = "`r`n"

function Read-Log {
    param([int]$DelayMs = 200)
    Start-Sleep -Milliseconds $DelayMs
    try {
        return $sp.ReadExisting()
    } catch {
        return ""
    }
}

function Show-BoardLog {
    param([string]$Text)
    if (-not [string]::IsNullOrWhiteSpace($Text)) {
        Write-Host "[board]"
        Write-Host ($Text.TrimEnd())
    }
}

try {
    Write-Host "[1/4] open $Port"
    $sp.Open()
    $combinedLog = Read-Log -DelayMs $PreDelayMs
    Show-BoardLog -Text $combinedLog

    Write-Host "[2/4] send bpf_put $RemotePath ($($bytes.Length) bytes)"
    $sp.Write("bpf_put $RemotePath $($bytes.Length)`r`n")
    $putLog = Read-Log -DelayMs 2500
    $combinedLog += $putLog
    Show-BoardLog -Text $putLog

    Write-Host "[3/4] send raw payload"
    $sp.Write($bytes, 0, $bytes.Length)
    $payloadLog = Read-Log -DelayMs 2500
    $combinedLog += $payloadLog
    Show-BoardLog -Text $payloadLog

    if ($HookName -ne "") {
        Write-Host "[4/4] send bpf_hook $HookName $RemotePath"
        $sp.Write("bpf_hook $HookName $RemotePath`r`n")
        $hookLog = Read-Log -DelayMs $HookWaitMs
        $combinedLog += $hookLog
        Show-BoardLog -Text $hookLog
    }

    Write-Host "`n[done] upload workflow complete"
}
finally {
    if ($sp.IsOpen) {
        $sp.Close()
    }
}
