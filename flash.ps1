# ==========================================================================
# flash.ps1 - program the board with OpenOCD + ST-Link (or DAPLink)
# Usage:
#   .\flash.ps1                 # ST-Link/V2 or ST-Link on-board
#   .\flash.ps1 -Interface cmsis-dap.cfg   # DAPLink/CMSIS-DAP
# Prerequisite: build.ps1 completed and openocd.exe in PATH or E:\tools
# ==========================================================================
param(
    [string]$Interface = 'interface/stlink.cfg',
    [string]$Target    = 'target/stm32f1x.cfg'
)
$ErrorActionPreference = 'Stop'
$Root = Split-Path -Parent $MyInvocation.MyCommand.Path
$Elf  = Join-Path $Root 'build\ws2812_controller.elf'
if (-not (Test-Path $Elf)) { throw 'Firmware not found. Run build.ps1 first.' }

function Find-OpenOcd {
    $cmd = Get-Command openocd.exe -ErrorAction SilentlyContinue
    if ($cmd) { return $cmd.Source }
    $found = Get-ChildItem 'E:\tools\OpenOCD-*\bin\openocd.exe' -ErrorAction SilentlyContinue
    if ($found.Count -gt 0) { return $found[0].FullName }
    throw 'openocd.exe not found in PATH or E:\tools.'
}

$OpenOcd = Find-OpenOcd

# OpenOCD on Windows can mangle non-ASCII (Chinese) paths in -c strings,
# so copy the ELF to an ASCII-only temp path first.
$FlashElf = Join-Path $env:TEMP 'ws2812_controller_flash.elf'
Copy-Item -Force $Elf $FlashElf
$ElfArg = ($FlashElf -replace '\\', '/')

& $OpenOcd -f $Interface -f $Target -c "program $ElfArg verify reset exit"
if ($LASTEXITCODE -ne 0) { throw 'OpenOCD flash failed.' }
Write-Host 'FLASH OK.'
