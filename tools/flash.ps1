# usage: tools\flash.ps1 tx|rx
# Puts the board into its UF2 bootloader without buttons (1200 baud touch on
# our CDC ACM port), then copies build\<app>\zephyr\zephyr.uf2 to the drive.
param([Parameter(Mandatory)][ValidateSet('tx', 'rx')][string]$App)
$ErrorActionPreference = 'Stop'

$root = Split-Path $PSScriptRoot -Parent
$uf2 = Join-Path $root "build\$App\zephyr\zephyr.uf2"
if (-not (Test-Path $uf2)) { throw "not built: $uf2" }

$pid_ = @{ tx = 'A0A1'; rx = 'A0A2' }[$App]
# XIAO bootloader ships S140 7.3.0 (app at 0x27000); nice!nano ships 6.1.1 (0x26000)
$sd = @{ tx = '7.3.0'; rx = '6.1.1' }[$App]

function Get-Uf2Drive {
    foreach ($d in Get-CimInstance Win32_LogicalDisk -Filter 'DriveType=2') {
        try {
            $info = $d.DeviceID + '\INFO_UF2.TXT'
            if (Test-Path $info) {
                $t = Get-Content $info -Raw -ErrorAction Stop
                $isXiao = $t -match 'XIAO'
                if (($App -eq 'tx') -eq $isXiao) { return @{ Root = $d.DeviceID + '\'; Info = $t } }
            }
        } catch { } # drive can vanish while we look at it
    }
    return $null
}

function Wait-Uf2Drive([int]$sec) {
    $end = (Get-Date).AddSeconds($sec)
    while ((Get-Date) -lt $end) {
        $d = Get-Uf2Drive
        if ($d) { return $d }
        Start-Sleep -Milliseconds 300
    }
    return $null
}

$drive = Get-Uf2Drive
if (-not $drive) {
    $port = Get-CimInstance Win32_PnPEntity |
        Where-Object { $_.PNPDeviceID -match "VID_2FE3&PID_$pid_" -and $_.Name -match '\((COM\d+)\)' } |
        ForEach-Object { $Matches[1] } | Select-Object -First 1
    if ($port) {
        Write-Host "touch 1200 baud on $port"
        $sp = New-Object System.IO.Ports.SerialPort $port, 1200
        try { $sp.Open(); Start-Sleep -Milliseconds 100; $sp.Close() } catch { }
        $drive = Wait-Uf2Drive 15
    }
}
if (-not $drive) {
    Write-Host "no app port and no bootloader drive: double-tap reset on the $App board (waiting 15 min)"
    $drive = Wait-Uf2Drive 900
}
if (-not $drive) { throw 'bootloader drive not found' }

if ($drive.Info -notmatch "SoftDevice: S140 (version )?$([regex]::Escape($sd))") {
    Write-Host $drive.Info
    throw "unexpected SoftDevice for $App (expected S140 $sd): app offset would be wrong"
}

Write-Host "copy $uf2 -> $($drive.Root)"
try { Copy-Item $uf2 $drive.Root -Force } catch { } # drive vanishes when the bootloader reboots
Start-Sleep -Seconds 2
Write-Host 'done'
