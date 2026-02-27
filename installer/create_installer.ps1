<#
.SYNOPSIS
    T31 Custom Firmware SD Card Installer Builder for Windows
.DESCRIPTION
    This script safely identifies removable SD cards, formats them to FAT32,
    and copies the required Wyze payload (demo_wcv3.bin) and configuration
    files needed to boot the custom Linux RTSP environment.
.EXAMPLE
    .\create_installer.ps1
#>

$ErrorActionPreference = "Stop"

# --- 0. Require Administrator Privileges ---
$WindowsPrincipal = New-Object Security.Principal.WindowsPrincipal([Security.Principal.WindowsIdentity]::GetCurrent())
if (-not $WindowsPrincipal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
    Write-Host "[INFO] Administrator privileges are required to format disks. Requesting elevation..." -ForegroundColor Yellow
    Start-Process powershell.exe "-NoProfile -ExecutionPolicy Bypass -File `"$PSCommandPath`"" -Verb RunAs
    Exit
}

$ScriptDir = Split-Path -Parent $MyInvocation.MyCommand.Definition
$ProjectRoot = Split-Path -Parent $ScriptDir
$PayloadFile = Join-Path $ProjectRoot "installer\sdcard\demo_wcv3.bin"
$TemplateConfig = Join-Path $ProjectRoot "firmware\buildroot\overlay\etc\rtsp.conf"

Write-Host ""
Write-Host "╔═══════════════════════════════════════════════════════════╗" -ForegroundColor Cyan
Write-Host "║        T31 SD Card Payload Installer Builder             ║" -ForegroundColor Cyan
Write-Host "╚═══════════════════════════════════════════════════════════╝" -ForegroundColor Cyan
Write-Host ""

# 1. Check if payload exists
if (-not (Test-Path $PayloadFile)) {
    Write-Host "[ERROR] Payload not found at: $PayloadFile" -ForegroundColor Red
    Write-Host "You must compile the firmware payload on a Linux host (or WSL2) first," -ForegroundColor Yellow
    Write-Host "or download a pre-compiled 'demo_wcv3.bin' release." -ForegroundColor Yellow
    Read-Host "Press Enter to exit..."
    Exit
}

# 2. Find removable drives
Write-Host "[INFO] Scanning for removable USB/SD drives..." -ForegroundColor Green
$Drives = Get-Disk | Where-Object { ($_.BusType -eq 'USB' -or $_.BusType -eq 'SD') -and $_.OperationalStatus -eq 'Online' }

if (-not $Drives) {
    Write-Host "[ERROR] No removable SD cards or USB drives found!" -ForegroundColor Red
    Read-Host "Press Enter to exit..."
    Exit
}

Write-Host ""
Write-Host "Available Removable Drives:" -ForegroundColor Yellow
$DriveIndex = 0
$DriveMap = @{}

foreach ($Drive in $Drives) {
    # Check if drive is write-protected
    $ReadOnlyWarning = if ($Drive.IsReadOnly) { " [WRITE PROTECTED]" } else { "" }
    
    $SizeGB = [math]::Round($Drive.Size / 1GB, 2)
    $Partitions = Get-Partition -DiskNumber $Drive.Number | Where-Object { $_.DriveLetter }
    $DriveLetters = ($Partitions.DriveLetter) -join ", "
    
    if (-not $DriveLetters) { $DriveLetters = "(No Drive Letter)" }
    
    Write-Host "  [$DriveIndex] Disk $($Drive.Number) - $($Drive.FriendlyName) - $($SizeGB) GB - Drives: $DriveLetters$ReadOnlyWarning"
    $DriveMap[$DriveIndex] = $Drive
    $DriveIndex++
}

Write-Host ""
$Selection = Read-Host "Select the number of the drive to format (or 'q' to quit)"
if ($Selection -eq 'q') { Exit }

if (-not $DriveMap.ContainsKey([int]$Selection)) {
    Write-Host "[ERROR] Invalid selection." -ForegroundColor Red
    Read-Host "Press Enter to exit..."
    Exit
}

$SelectedDisk = $DriveMap[[int]$Selection]

if ($SelectedDisk.IsReadOnly) {
    Write-Host "[ERROR] The selected disk is write-protected! Please flip the physical lock switch on the SD card." -ForegroundColor Red
    Read-Host "Press Enter to exit..."
    Exit
}

# --- 3. Confirm format (with safety check) ---
$SizeGB = [math]::Round($SelectedDisk.Size / 1GB, 2)
Write-Host ""
Write-Host "!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!" -ForegroundColor Red
Write-Host "WARNING: ALL DATA ON DISK $($SelectedDisk.Number) ($($SelectedDisk.FriendlyName)) WILL BE ERASED!" -ForegroundColor Red
Write-Host "!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!" -ForegroundColor Red
Write-Host ""

if ($SizeGB -gt 64) {
    Write-Host "[DANGER] YOU HAVE SELECTED A DRIVE LARGER THAN 64GB ($SizeGB GB)!" -ForegroundColor Red
    Write-Host "[DANGER] IP Cameras typically use 16GB-64GB micro SD cards." -ForegroundColor Red
    Write-Host "[DANGER] Are you absolutely sure this is not an external backup hard drive?" -ForegroundColor Red
    $Confirm = Read-Host "Type 'WIPE EVERYTHING' to proceed"
    if ($Confirm -cne "WIPE EVERYTHING") {
        Write-Host "Aborted for your safety." -ForegroundColor Yellow
        Read-Host "Press Enter to exit..."
        Exit
    }
} else {
    $Confirm = Read-Host "Type 'YES' to proceed formatting"
    if ($Confirm -cne "YES") {
        Write-Host "Aborted." -ForegroundColor Yellow
        Read-Host "Press Enter to exit..."
        Exit
    }
}

# 4. Format the drive
Write-Host ""
Write-Host "[INFO] Formatting Disk $($SelectedDisk.Number) to FAT32..." -ForegroundColor Green

try {
    # Clear disk
    Clear-Disk -Number $SelectedDisk.Number -RemoveData -RemoveOEM -Confirm:$false
    
    # Initialize disk (MBR)
    Initialize-Disk -Number $SelectedDisk.Number -PartitionStyle MBR
    
    # Create Partition
    $Partition = New-Partition -DiskNumber $SelectedDisk.Number -UseMaximumSize -IsActive -AssignDriveLetter
    $DriveLetter = $Partition.DriveLetter + ":\"
    
    # Format Volume FAT32
    Format-Volume -Partition $Partition -FileSystem FAT32 -NewFileSystemLabel "WYZE_RTSP" -Confirm:$false | Out-Null
    
    Write-Host "[INFO] Formatted successfully as Drive $DriveLetter" -ForegroundColor Green
} catch {
    Write-Host "[ERROR] Failed to format disk: $_" -ForegroundColor Red
    Read-Host "Press Enter to exit..."
    Exit
}

# --- 5. Wait for Drive to Mount ---
Write-Host "[INFO] Waiting for Windows to mount the drive..." -ForegroundColor Green
$RetryCount = 0
while (!(Test-Path $DriveLetter) -and $RetryCount -lt 15) {
    Start-Sleep -Seconds 1
    $RetryCount++
}

if (!(Test-Path $DriveLetter)) {
    Write-Host "[ERROR] Drive $DriveLetter did not mount in time. You may need to copy files manually." -ForegroundColor Red
    Read-Host "Press Enter to exit..."
    Exit
}
Start-Sleep -Seconds 1 # Extra buffer for Antivirus hooks

# 6. Copy Payload
Write-Host "[INFO] Copying payload (demo_wcv3.bin) to SD card..." -ForegroundColor Green
Copy-Item -Path $PayloadFile -Destination $DriveLetter -Force

# 7. Create Configuration Directory
$ConfigDir = Join-Path $DriveLetter "config"
New-Item -ItemType Directory -Force -Path $ConfigDir | Out-Null
$DestConfig = Join-Path $ConfigDir "rtsp.conf"

Write-Host "[INFO] Setting up networking configuration..." -ForegroundColor Green
if (Test-Path $TemplateConfig) {
    Copy-Item -Path $TemplateConfig -Destination $DestConfig -Force
} else {
    $ConfigContent = @"
[network]
wifi_ssid=YOUR_SSID_HERE
wifi_password=YOUR_PASSWORD_HERE

[stream0]
width=1920
height=1080
fps=25
"@
    Set-Content -Path $DestConfig -Value $ConfigContent
}

Write-Host ""
Write-Host "╔═══════════════════════════════════════════════════════════╗" -ForegroundColor Green
Write-Host "║           SD Card Setup Complete!                        ║" -ForegroundColor Green
Write-Host "╠═══════════════════════════════════════════════════════════╣" -ForegroundColor Green
Write-Host "║                                                           ║" -ForegroundColor Green
Write-Host "║  1. Re-insert the SD card into your computer              ║" -ForegroundColor Green
Write-Host "║  2. Open the 'config\rtsp.conf' file on $DriveLetter       " -ForegroundColor Green
Write-Host "║  3. Set your WiFi SSID and Password                       ║" -ForegroundColor Green
Write-Host "║  4. Insert SD card into the Wyze camera                   ║" -ForegroundColor Green
Write-Host "║  5. Power it on while holding the SETUP button            ║" -ForegroundColor Green
Write-Host "║                                                           ║" -ForegroundColor Green
Write-Host "╚═══════════════════════════════════════════════════════════╝" -ForegroundColor Green

Read-Host "Press Enter to exit..."
