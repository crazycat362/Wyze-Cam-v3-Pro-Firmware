#!/bin/bash
# ============================================================================
# create_installer.sh — Create Bootable SD Card Payload Installer
# ============================================================================
# Formats the SD card and sets up the Wyze Secure Boot bypass payload.
# Instead of overwriting the bootloader, we place a custom payload
# (demo_wcv3.bin) that the stock firmware executes on boot.
#
# Usage: ./create_installer.sh <sd_device>
#   sd_device — SD card block device (e.g., /dev/sdb)
# ============================================================================

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"

RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
CYAN='\033[0;36m'
NC='\033[0m'

log_info()  { echo -e "${GREEN}[INFO]${NC}  $*"; }
log_warn()  { echo -e "${YELLOW}[WARN]${NC}  $*"; }
log_error() { echo -e "${RED}[ERROR]${NC} $*"; }

echo -e "${CYAN}"
echo "╔═══════════════════════════════════════════════════════════╗"
echo "║        T31 SD Card Payload Installer Builder             ║"
echo "╚═══════════════════════════════════════════════════════════╝"
echo -e "${NC}"

if [[ $# -lt 1 ]]; then
    echo "Usage: $0 <sd_device>"
    echo ""
    echo "  sd_device — SD card block device (e.g., /dev/sdb)"
    exit 1
fi

DEVICE="$1"

# Step 1: Format the SD card completely
log_info "Step 1: Formatting SD card (${DEVICE})..."
echo -e "${YELLOW}WARNING: ALL DATA ON ${DEVICE} WILL BE DESTROYED!${NC}"
read -p "Are you sure? (y/N) " -n 1 -r
echo ""
if [[ ! $REPLY =~ ^[Yy]$ ]]; then
    exit 1
fi

# Wipe partition table and create single FAT32 partition
parted -s "$DEVICE" mklabel msdos
parted -s "$DEVICE" mkpart primary fat32 1MiB 100%

PARTITION=""
if [[ "$DEVICE" == *mmcblk* ]]; then
    PARTITION="${DEVICE}p1"
else
    PARTITION="${DEVICE}1"
fi

# Give system time to recognize new partition
sleep 2

mkfs.vfat -F 32 -n "WYZE_RTSP" "$PARTITION"

# Step 2: Pack Payload
log_info "Step 2: Packing firmware payload..."
bash "${PROJECT_ROOT}/bootloader/payload/pack_payload.sh"

# Step 3: Mount and copy files
log_info "Step 3: Copying payload and configuration..."
MOUNT_POINT="/tmp/t31_installer_$$"
mkdir -p "$MOUNT_POINT"
mount "$PARTITION" "$MOUNT_POINT"

# Copy the payload
if [[ -f "${PROJECT_ROOT}/installer/sdcard/demo_wcv3.bin" ]]; then
    cp "${PROJECT_ROOT}/installer/sdcard/demo_wcv3.bin" "${MOUNT_POINT}/"
else
    log_error "Payload file not found!"
    umount "$MOUNT_POINT"
    rmdir "$MOUNT_POINT"
    exit 1
fi

# Copy configuration template
mkdir -p "${MOUNT_POINT}/config"
if [[ -f "${PROJECT_ROOT}/firmware/buildroot/overlay/etc/rtsp.conf" ]]; then
    cp "${PROJECT_ROOT}/firmware/buildroot/overlay/etc/rtsp.conf" "${MOUNT_POINT}/config/"
else
    # Create empty template if overlay doesn't exist
    cat > "${MOUNT_POINT}/config/rtsp.conf" << 'CONF_EOF'
[network]
wifi_ssid=YOUR_SSID_HERE
wifi_password=YOUR_PASSWORD_HERE

[stream0]
width=1920
height=1080
fps=25
CONF_EOF
fi

sync
umount "$MOUNT_POINT"
rmdir "$MOUNT_POINT"

echo ""
echo -e "${GREEN}╔═══════════════════════════════════════════════════════════╗${NC}"
echo -e "${GREEN}║           SD Card Setup Complete!                        ║${NC}"
echo -e "${GREEN}╠═══════════════════════════════════════════════════════════╣${NC}"
echo -e "${GREEN}║                                                           ║${NC}"
echo -e "${GREEN}║  1. Re-insert the SD card into your computer              ║${NC}"
echo -e "${GREEN}║  2. Open the 'config/rtsp.conf' file                      ║${NC}"
echo -e "${GREEN}║  3. Set your WiFi SSID and Password                       ║${NC}"
echo -e "${GREEN}║  4. Insert SD card into the Wyze camera                   ║${NC}"
echo -e "${GREEN}║  5. Power it on while holding the SETUP button            ║${NC}"
echo -e "${GREEN}║                                                           ║${NC}"
echo -e "${GREEN}╚═══════════════════════════════════════════════════════════╝${NC}"
