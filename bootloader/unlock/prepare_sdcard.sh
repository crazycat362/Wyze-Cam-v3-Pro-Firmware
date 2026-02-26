#!/bin/bash
# ============================================================================
# prepare_sdcard.sh — Prepare an SD card for T31 bootloader unlock
# ============================================================================
# This script creates a bootable SD card that the Ingenic T31 SoC will use
# as a fallback when SPI flash is unavailable. The T31 boot ROM looks for
# U-Boot at a specific offset on the SD card (byte 512 / sector 1).
#
# Usage: ./prepare_sdcard.sh <device> [variant]
#   device  — SD card block device (e.g., /dev/sdb, /dev/mmcblk0)
#   variant — T31 variant: t31n, t31l, t31x, t31zx (default: t31x)
#
# WARNING: This WILL erase all data on the SD card!
# ============================================================================

set -euo pipefail

# ── Configuration ──────────────────────────────────────────────────────────
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_ROOT="$(cd "${SCRIPT_DIR}/../.." && pwd)"
UBOOT_DIR="${PROJECT_ROOT}/bootloader/u-boot"
INSTALLER_DIR="${PROJECT_ROOT}/installer"

# Colors for output
RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
BLUE='\033[0;34m'
CYAN='\033[0;36m'
NC='\033[0m' # No Color

# ── Functions ──────────────────────────────────────────────────────────────

print_banner() {
    echo -e "${CYAN}"
    echo "╔═══════════════════════════════════════════════════════════╗"
    echo "║         Ingenic T31 SD Card Boot Preparation             ║"
    echo "║                Bootloader Unlock Tool                    ║"
    echo "╚═══════════════════════════════════════════════════════════╝"
    echo -e "${NC}"
}

log_info()  { echo -e "${GREEN}[INFO]${NC}  $*"; }
log_warn()  { echo -e "${YELLOW}[WARN]${NC}  $*"; }
log_error() { echo -e "${RED}[ERROR]${NC} $*"; }
log_step()  { echo -e "${BLUE}[STEP]${NC}  $*"; }

check_root() {
    if [[ $EUID -ne 0 ]]; then
        log_error "This script must be run as root (sudo)"
        exit 1
    fi
}

check_dependencies() {
    local deps=(dd fdisk mkfs.vfat parted lsblk)
    local missing=()

    for dep in "${deps[@]}"; do
        if ! command -v "$dep" &>/dev/null; then
            missing+=("$dep")
        fi
    done

    if [[ ${#missing[@]} -gt 0 ]]; then
        log_error "Missing dependencies: ${missing[*]}"
        log_info "Install them with: sudo apt install dosfstools parted util-linux"
        exit 1
    fi
}

validate_device() {
    local device="$1"

    # Check device exists
    if [[ ! -b "$device" ]]; then
        log_error "Device '$device' does not exist or is not a block device"
        exit 1
    fi

    # Check it's not a system disk
    local root_device
    root_device=$(findmnt -n -o SOURCE / | sed 's/[0-9]*$//' | sed 's/p[0-9]*$//')
    if [[ "$device" == "$root_device" ]]; then
        log_error "Refusing to operate on the system root device!"
        exit 1
    fi

    # Show device info
    log_info "Target device: $device"
    lsblk -o NAME,SIZE,TYPE,MOUNTPOINT "$device" 2>/dev/null || true
    echo ""

    # Confirm with user
    echo -e "${RED}╔═══════════════════════════════════════════════════╗${NC}"
    echo -e "${RED}║  WARNING: ALL DATA ON $device WILL BE ERASED!  ║${NC}"
    echo -e "${RED}╚═══════════════════════════════════════════════════╝${NC}"
    echo ""
    read -rp "Type 'YES' to continue: " confirm
    if [[ "$confirm" != "YES" ]]; then
        log_info "Aborted by user"
        exit 0
    fi
}

get_uboot_binary() {
    local variant="$1"
    local uboot_bin="${UBOOT_DIR}/output/u-boot-${variant}-msc0-lzo-with-spl.bin"

    # Check for pre-built binary
    if [[ -f "$uboot_bin" ]]; then
        echo "$uboot_bin"
        return 0
    fi

    # Check for generic binary
    uboot_bin="${UBOOT_DIR}/output/u-boot-lzo-with-spl.bin"
    if [[ -f "$uboot_bin" ]]; then
        echo "$uboot_bin"
        return 0
    fi

    # Check prebuilt directory
    uboot_bin="${UBOOT_DIR}/prebuilt/${variant}/u-boot-lzo-with-spl.bin"
    if [[ -f "$uboot_bin" ]]; then
        echo "$uboot_bin"
        return 0
    fi

    log_error "U-Boot binary not found for variant '${variant}'"
    log_info "Build it first with: cd ${UBOOT_DIR} && ./build.sh ${variant}"
    log_info "Or place a pre-built binary at: ${uboot_bin}"
    exit 1
}

unmount_device() {
    local device="$1"
    log_step "Unmounting all partitions on $device..."

    # Unmount all partitions
    for partition in "${device}"*; do
        if mountpoint -q "$partition" 2>/dev/null || mount | grep -q "$partition"; then
            umount "$partition" 2>/dev/null || true
            log_info "Unmounted $partition"
        fi
    done
}

partition_sdcard() {
    local device="$1"
    log_step "Partitioning SD card..."

    # Wipe existing partition table
    dd if=/dev/zero of="$device" bs=1M count=1 status=none

    # Create a single FAT32 partition starting at 1MB offset
    # (leaves room for U-Boot SPL at sector 1)
    parted -s "$device" -- \
        mklabel msdos \
        mkpart primary fat32 1MiB 100%

    # Wait for kernel to recognize partitions
    partprobe "$device" 2>/dev/null || true
    sleep 2

    log_info "Partition table created"
}

format_partition() {
    local device="$1"
    local partition

    # Determine partition name (handles both /dev/sdb1 and /dev/mmcblk0p1 styles)
    if [[ "$device" == *mmcblk* ]] || [[ "$device" == *nvme* ]]; then
        partition="${device}p1"
    else
        partition="${device}1"
    fi

    log_step "Formatting ${partition} as FAT32..."
    mkfs.vfat -F 32 -n "T31UNLOCK" "$partition"
    log_info "Formatted as FAT32 with label 'T31UNLOCK'"

    echo "$partition"
}

write_uboot_spl() {
    local device="$1"
    local uboot_bin="$2"

    log_step "Writing U-Boot SPL to SD card..."
    log_info "Source: ${uboot_bin}"
    log_info "Target: ${device} at offset 512 bytes (sector 1)"

    # The T31 boot ROM loads from byte offset 512 (sector 1) of the SD card
    # Write U-Boot with SPL to this offset
    dd if="$uboot_bin" of="$device" bs=512 seek=1 conv=notrunc status=progress

    sync
    log_info "U-Boot SPL written successfully"
}

copy_installer_files() {
    local partition="$1"
    local variant="$2"
    local mount_point="/tmp/t31_sdcard_$$"

    log_step "Copying installer files to SD card..."

    # Mount the FAT32 partition
    mkdir -p "$mount_point"
    mount "$partition" "$mount_point"

    # Create directory structure
    mkdir -p "${mount_point}/autoupdate"
    mkdir -p "${mount_point}/backup"
    mkdir -p "${mount_point}/config"
    mkdir -p "${mount_point}/firmware"

    # Copy autoupdate script (T31 U-Boot looks for this on boot)
    cat > "${mount_point}/autoupdate/autoupdate.sh" << 'AUTOUPDATE_EOF'
#!/bin/sh
# ============================================================================
# T31 Auto-Update Script
# This script runs automatically when the camera boots from this SD card.
# It backs up the stock firmware and installs the custom firmware.
# ============================================================================

SDCARD="/mnt/mmc"
BACKUP_DIR="${SDCARD}/backup"
FIRMWARE_DIR="${SDCARD}/firmware"
LOG_FILE="${SDCARD}/install.log"

# LED control for status indication
led_on()  { echo 1 > /sys/class/gpio/gpio39/value 2>/dev/null; }
led_off() { echo 0 > /sys/class/gpio/gpio39/value 2>/dev/null; }
led_blink() {
    for i in $(seq 1 "$1"); do
        led_on; usleep 200000
        led_off; usleep 200000
    done
}

log() { echo "[$(date '+%Y-%m-%d %H:%M:%S')] $*" | tee -a "$LOG_FILE"; }

# ── Main Installation Flow ──
log "=== T31 Custom Firmware Installer ==="
log "Starting installation..."
led_blink 2

# Step 1: Backup stock firmware
log "Step 1: Backing up stock firmware..."
if [ ! -f "${BACKUP_DIR}/full_flash.bin" ]; then
    # Initialize SPI flash
    insmod /lib/modules/spi-ingenic.ko 2>/dev/null
    insmod /lib/modules/jz-sfc.ko 2>/dev/null

    # Read full flash
    cat /dev/mtdblock0 > "${BACKUP_DIR}/bootloader.bin" 2>/dev/null
    cat /dev/mtdblock1 > "${BACKUP_DIR}/kernel.bin" 2>/dev/null
    cat /dev/mtdblock2 > "${BACKUP_DIR}/rootfs.bin" 2>/dev/null
    cat /dev/mtdblock3 > "${BACKUP_DIR}/config.bin" 2>/dev/null

    # Full flash dump
    dd if=/dev/mtd0 of="${BACKUP_DIR}/full_flash.bin" bs=65536 2>/dev/null

    # Generate checksums
    for f in "${BACKUP_DIR}"/*.bin; do
        md5sum "$f" >> "${BACKUP_DIR}/checksums.md5"
    done

    log "Backup complete!"
else
    log "Backup already exists, skipping..."
fi

# Step 2: Verify firmware files exist
log "Step 2: Verifying firmware files..."
if [ ! -f "${FIRMWARE_DIR}/kernel.bin" ] || [ ! -f "${FIRMWARE_DIR}/rootfs.squashfs" ]; then
    log "ERROR: Firmware files missing! Aborting."
    led_blink 10
    exit 1
fi

# Step 3: Flash custom firmware
log "Step 3: Flashing custom firmware..."

# Flash bootloader (if provided)
if [ -f "${FIRMWARE_DIR}/u-boot-with-spl.bin" ]; then
    log "Flashing custom U-Boot..."
    flash_eraseall /dev/mtd0
    flashcp "${FIRMWARE_DIR}/u-boot-with-spl.bin" /dev/mtd0
    log "U-Boot flashed"
fi

# Flash kernel
log "Flashing kernel..."
flash_eraseall /dev/mtd1
flashcp "${FIRMWARE_DIR}/kernel.bin" /dev/mtd1
log "Kernel flashed"

# Flash rootfs
log "Flashing rootfs..."
flash_eraseall /dev/mtd2
flashcp "${FIRMWARE_DIR}/rootfs.squashfs" /dev/mtd2
log "Rootfs flashed"

# Step 4: Set U-Boot environment
log "Step 4: Configuring U-Boot environment..."
fw_setenv bootargs "console=ttyS1,115200n8 mem=64M@0x0 rmem=64M@0x4000000 root=/dev/mtdblock2 rootfstype=squashfs init=/init mtdparts=jz_sfc:256k(boot),2048k(kernel),3520k(rootfs),-(config)"
fw_setenv bootcmd "sf probe 0; sf read 0x80600000 0x40000 0x200000; bootm 0x80600000"

log "=== Installation Complete ==="
log "The camera will now reboot into custom firmware."
led_blink 3

# Remove autoupdate flag to prevent re-installation
touch "${SDCARD}/.installed"

sync
reboot
AUTOUPDATE_EOF
    chmod +x "${mount_point}/autoupdate/autoupdate.sh"

    # Copy configuration template
    if [[ -f "${PROJECT_ROOT}/firmware/buildroot/overlay/etc/rtsp.conf" ]]; then
        cp "${PROJECT_ROOT}/firmware/buildroot/overlay/etc/rtsp.conf" "${mount_point}/config/"
    else
        # Create default config
        cat > "${mount_point}/config/rtsp.conf" << 'CONFIG_EOF'
[general]
sensor=gc2053
rtsp_port=554
max_clients=4

[stream0]
enabled=true
width=1920
height=1080
fps=25
codec=h264
bitrate=2000
gop=50

[stream1]
enabled=true
width=640
height=360
fps=15
codec=h264
bitrate=512
gop=30

[network]
wifi_ssid=YOUR_SSID_HERE
wifi_password=YOUR_PASSWORD_HERE
hostname=t31cam
dhcp=true

[system]
ir_cut_auto=true
led_enabled=true
ssh_enabled=true
ssh_password=t31cam
CONFIG_EOF
    fi

    # Create README on SD card
    cat > "${mount_point}/README.txt" << 'README_EOF'
T31 Custom Firmware Installer
==============================

This SD card contains everything needed to install custom firmware
on your Ingenic T31-based camera.

BEFORE INSTALLATION:
1. Edit config/rtsp.conf and set your WiFi SSID and password
2. Power off the camera
3. Insert this SD card
4. Power on the camera
5. Wait for the blue LED to flash 3 times (~2 minutes)
6. Remove the SD card
7. Reboot the camera

Your stock firmware backup will be saved to the backup/ folder.

TO RESTORE STOCK FIRMWARE:
1. Rename backup/restore_flag to backup/.restore
2. Insert SD card and power on
3. Wait for LED indication
4. Remove SD card and reboot

For more info, visit the project documentation.
README_EOF

    # Unmount
    sync
    umount "$mount_point"
    rmdir "$mount_point"

    log_info "Installer files copied to SD card"
}

verify_sdcard() {
    local device="$1"
    local uboot_bin="$2"

    log_step "Verifying SD card..."

    # Read back U-Boot header and verify
    local uboot_size
    uboot_size=$(stat -c %s "$uboot_bin")

    local temp_verify="/tmp/uboot_verify_$$"
    dd if="$device" of="$temp_verify" bs=512 skip=1 count=$((uboot_size / 512 + 1)) status=none

    # Compare the written data
    if cmp -s -n "$uboot_size" "$uboot_bin" "$temp_verify"; then
        log_info "✅ U-Boot SPL verification PASSED"
    else
        log_error "❌ U-Boot SPL verification FAILED!"
        log_error "The SD card may be faulty. Try a different card."
        rm -f "$temp_verify"
        exit 1
    fi

    rm -f "$temp_verify"
    log_info "SD card is ready!"
}

print_success() {
    echo ""
    echo -e "${GREEN}╔═══════════════════════════════════════════════════════════╗${NC}"
    echo -e "${GREEN}║              SD Card Preparation Complete!                ║${NC}"
    echo -e "${GREEN}╠═══════════════════════════════════════════════════════════╣${NC}"
    echo -e "${GREEN}║                                                           ║${NC}"
    echo -e "${GREEN}║  Next Steps:                                              ║${NC}"
    echo -e "${GREEN}║  1. Edit config/rtsp.conf on the SD card                  ║${NC}"
    echo -e "${GREEN}║     - Set your WiFi SSID and password                     ║${NC}"
    echo -e "${GREEN}║  2. Power off the camera                                  ║${NC}"
    echo -e "${GREEN}║  3. Insert the SD card into the camera                    ║${NC}"
    echo -e "${GREEN}║  4. Power on the camera                                   ║${NC}"
    echo -e "${GREEN}║  5. Wait for the blue LED to flash 3 times (~2 min)       ║${NC}"
    echo -e "${GREEN}║  6. Remove the SD card and reboot                         ║${NC}"
    echo -e "${GREEN}║                                                           ║${NC}"
    echo -e "${GREEN}║  For serial console access (optional):                    ║${NC}"
    echo -e "${GREEN}║  - Connect UART at 115200 baud (3.3V TTL)                 ║${NC}"
    echo -e "${GREEN}║  - TX/RX/GND test points on the PCB                       ║${NC}"
    echo -e "${GREEN}║                                                           ║${NC}"
    echo -e "${GREEN}╚═══════════════════════════════════════════════════════════╝${NC}"
}

# ── Main ───────────────────────────────────────────────────────────────────

main() {
    print_banner

    # Parse arguments
    if [[ $# -lt 1 ]]; then
        echo "Usage: $0 <device> [variant]"
        echo ""
        echo "  device   — SD card block device (e.g., /dev/sdb)"
        echo "  variant  — T31 variant: t31n, t31l, t31x, t31zx (default: t31x)"
        echo ""
        echo "Examples:"
        echo "  sudo $0 /dev/sdb"
        echo "  sudo $0 /dev/mmcblk0 t31n"
        exit 1
    fi

    local device="$1"
    local variant="${2:-t31x}"

    # Validate variant
    case "$variant" in
        t31n|t31l|t31x|t31zx) ;;
        *)
            log_error "Unknown variant: $variant"
            log_info "Supported variants: t31n, t31l, t31x, t31zx"
            exit 1
            ;;
    esac

    # Pre-flight checks
    check_root
    check_dependencies
    validate_device "$device"

    # Get U-Boot binary
    local uboot_bin
    uboot_bin=$(get_uboot_binary "$variant")
    log_info "Using U-Boot binary: ${uboot_bin}"

    # Prepare the SD card
    unmount_device "$device"
    partition_sdcard "$device"

    local partition
    partition=$(format_partition "$device")

    write_uboot_spl "$device" "$uboot_bin"
    copy_installer_files "$partition" "$variant"
    verify_sdcard "$device" "$uboot_bin"

    print_success
}

main "$@"
