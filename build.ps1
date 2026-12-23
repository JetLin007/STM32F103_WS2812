# ==========================================================================
# build.ps1 - command line build for the STM32F103C8T6 WS2812 project
# Toolchain: arm-none-eabi-gcc (auto-detected from PATH or E:\tools)
# Output:    build\ws2812_controller.elf / .hex / .bin
# Usage:     powershell -NoProfile -ExecutionPolicy Bypass -File .\build.ps1
# ==========================================================================
$ErrorActionPreference = 'Stop'
$Root = Split-Path -Parent $MyInvocation.MyCommand.Path
Set-Location $Root

function Find-Gcc {
    if ($env:ARM_NONE_EABI_GCC -and (Test-Path $env:ARM_NONE_EABI_GCC)) {
        return $env:ARM_NONE_EABI_GCC
    }
    $cmd = Get-Command arm-none-eabi-gcc.exe -ErrorAction SilentlyContinue
    if ($cmd) { return $cmd.Source }

    $found = @()
    $found += Get-ChildItem 'E:\tools\arm-gnu-toolchain-*\bin\arm-none-eabi-gcc.exe' -ErrorAction SilentlyContinue
    $found += Get-ChildItem 'C:\Program Files\Arm GNU Toolchain*\bin\arm-none-eabi-gcc.exe' -ErrorAction SilentlyContinue
    $found += Get-ChildItem 'C:\Program Files (x86)\Arm GNU Toolchain*\bin\arm-none-eabi-gcc.exe' -ErrorAction SilentlyContinue
    $found += Get-ChildItem 'C:\Program Files (x86)\GNU Tools Arm Embedded\*\bin\arm-none-eabi-gcc.exe' -ErrorAction SilentlyContinue
    if ($found.Count -gt 0) { return $found[0].FullName }

    throw 'arm-none-eabi-gcc not found. Install Arm GNU Toolchain or add its bin folder to PATH.'
}

$Gcc     = Find-Gcc
$BinDir  = Split-Path -Parent $Gcc
$ObjCopy = Join-Path $BinDir 'arm-none-eabi-objcopy.exe'
$Size    = Join-Path $BinDir 'arm-none-eabi-size.exe'
Write-Host "Using compiler: $Gcc"

$Build  = Join-Path $Root 'build'
$ObjDir = Join-Path $Build 'obj'
New-Item -ItemType Directory -Force -Path $ObjDir | Out-Null

$Defs = @('-DSTM32F103xB', '-DUSE_HAL_DRIVER')
$Includes = @(
    '-ICore/Inc',
    '-IDrivers/CMSIS/Include',
    '-IDrivers/CMSIS/Device/ST/STM32F1xx/Include',
    '-IDrivers/STM32F1xx_HAL_Driver/Inc',
    '-IMiddlewares/ST/STM32_USB_Device_Library/Core/Inc',
    '-IMiddlewares/ST/STM32_USB_Device_Library/Class/CDC/Inc'
)
$CFlags = @(
    '-mcpu=cortex-m3', '-mthumb', '-std=gnu11', '-Os', '-g3',
    '-ffunction-sections', '-fdata-sections',
    '-Wall', '-Wextra', '-Wno-unused-parameter', '-Wno-unused-variable',
    '-MMD', '-MP'
) + $Defs + $Includes

$AsFlags = @('-mcpu=cortex-m3', '-mthumb', '-x', 'assembler-with-cpp')

$LdScript = Join-Path $Root 'STM32F103C8Tx_FLASH.ld'
$MapFile  = Join-Path $Build 'ws2812_controller.map'
$LdFlags = @(
    '-mcpu=cortex-m3', '-mthumb',
    "-T$LdScript",
    '-Wl,--gc-sections',
    "-Wl,-Map=$MapFile,--cref",
    '-specs=nano.specs',
    '-specs=nosys.specs'
)

$Objects = @()

function Add-CompiledObject {
    param([string]$Source, [switch]$Asm)
    $name = [System.IO.Path]::GetFileNameWithoutExtension($Source)
    $obj  = Join-Path $ObjDir ($name + '.o')
    Write-Host "  CC $name"
    if ($Asm) {
        & $Gcc @AsFlags -c $Source -o $obj
    } else {
        & $Gcc @CFlags -c $Source -o $obj
    }
    if ($LASTEXITCODE -ne 0) { throw "Compile failed: $Source" }
    $script:Objects += $obj
}

Write-Host 'Compiling application sources...'
Get-ChildItem (Join-Path $Root 'Core\Src') -Filter *.c | Sort-Object Name | ForEach-Object {
    Add-CompiledObject -Source $_.FullName
}

Write-Host 'Compiling HAL driver sources...'
# The *_template.c files (msp/timebase examples) must not be built: they
# define HAL_MspInit/HAL_InitTick and clash with our own implementations.
Get-ChildItem (Join-Path $Root 'Drivers\STM32F1xx_HAL_Driver\Src') -Filter *.c |
    Where-Object { $_.Name -notlike '*_template.c' } |
    Sort-Object Name | ForEach-Object {
    Add-CompiledObject -Source $_.FullName
}

Write-Host 'Compiling USB Device middleware sources (CDC)...'
$UsbLib = Join-Path $Root 'Middlewares\ST\STM32_USB_Device_Library'
@(
    (Join-Path $UsbLib 'Core\Src\usbd_core.c'),
    (Join-Path $UsbLib 'Core\Src\usbd_ctlreq.c'),
    (Join-Path $UsbLib 'Core\Src\usbd_ioreq.c'),
    (Join-Path $UsbLib 'Class\CDC\Src\usbd_cdc.c')
) | ForEach-Object {
    Add-CompiledObject -Source $_
}

Write-Host 'Compiling CMSIS system source and startup...'
$SystemC = Join-Path $Root 'Drivers\CMSIS\Device\ST\STM32F1xx\Source\Templates\system_stm32f1xx.c'
Add-CompiledObject -Source $SystemC

$Startup = Join-Path $Root 'Drivers\CMSIS\Device\ST\STM32F1xx\Source\Templates\gcc\startup_stm32f103xb.s'
Add-CompiledObject -Source $Startup -Asm

$Elf = Join-Path $Build 'ws2812_controller.elf'
Write-Host 'Linking...'
& $Gcc @Objects @LdFlags -o $Elf -lm
if ($LASTEXITCODE -ne 0) { throw 'Link failed.' }

$Hex = Join-Path $Build 'ws2812_controller.hex'
$Bin = Join-Path $Build 'ws2812_controller.bin'
& $ObjCopy -O ihex   $Elf $Hex
& $ObjCopy -O binary $Elf $Bin
if ($LASTEXITCODE -ne 0) { throw 'objcopy failed.' }

Write-Host ''
& $Size $Elf
Write-Host ''
Write-Host 'BUILD OK:'
Write-Host "  $Hex"
Write-Host "  $Bin"
