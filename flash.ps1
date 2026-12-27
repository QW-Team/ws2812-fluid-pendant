param([string]$Port = "")
$ErrorActionPreference = "Stop"
Set-Location $PSScriptRoot
$env:PYTHONUTF8 = "1"

$pio = Get-Command pio -ErrorAction SilentlyContinue
if (-not $pio) {
    Write-Host "[ERROR] pio not found in PATH. Please install PlatformIO Core first."
    exit 1
}

$cmdArgs = @("run", "-e", "esp32-pico", "-t", "upload")
if ($Port) { $cmdArgs += @("--upload-port", $Port) }

Write-Host "Running: pio $($cmdArgs -join ' ')"
if ($Port) {
    Write-Host "Port: $Port"
} else {
    Write-Host "Port: auto detect by PlatformIO"
}
& $pio.Source @cmdArgs
if ($LASTEXITCODE -ne 0) {
    Write-Host ""
    Write-Host "[ERROR] Build/upload failed."
    Write-Host "If port auto-detect failed, run: .\flash.ps1 COMx (replace COMx with your port)."
    exit $LASTEXITCODE
}
Write-Host ""
Write-Host "[OK] Build + upload finished."