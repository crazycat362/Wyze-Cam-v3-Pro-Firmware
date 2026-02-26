#!/bin/bash
# ============================================================================
# pack_payload.sh — Wyze Cam v3 Pro SD Card Payload Packer
# ============================================================================
# Wraps the custom Linux kernel and rootfs into a Wyze recovery package
# (`demo_wcv3.bin`). The stock, Secure Boot-locked U-Boot will load this
# file from the SD card, bypassing hardware restrictions.
# ============================================================================

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_ROOT="$(cd "${SCRIPT_DIR}/../.." && pwd)"

# Input files (from Buildroot output)
KERNEL_IN="${PROJECT_ROOT}/firmware/buildroot/output/images/uImage"
ROOTFS_IN="${PROJECT_ROOT}/firmware/buildroot/output/images/rootfs.squashfs"

# Output Payload
PAYLOAD_DIR="${PROJECT_ROOT}/installer/sdcard"
OUT_FILE="${PAYLOAD_DIR}/demo_wcv3.bin"

RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
NC='\033[0m'

echo -e "${GREEN}Creating Wyze format SD payload...${NC}"

# 1. Check dependencies
if ! command -v mkimage &> /dev/null; then
    echo -e "${RED}[ERROR] mkimage (u-boot-tools) is required but not installed.${NC}"
    echo "Run: sudo apt install u-boot-tools"
    exit 1
fi

if [[ ! -f "$KERNEL_IN" ]]; then
    echo -e "${RED}[ERROR] Kernel not found: ${KERNEL_IN}${NC}"
    echo "Please build the firmware first."
    exit 1
fi

if [[ ! -f "$ROOTFS_IN" ]]; then
    echo -e "${RED}[ERROR] RootFS not found: ${ROOTFS_IN}${NC}"
    exit 1
fi

mkdir -p "$PAYLOAD_DIR"

# 2. Extract raw zImage from uImage (Wyze bootloader expects raw zImage often, or specific multi-image formats)
# For this script, we create a multi-file U-Boot image containing both Kernel and RootFs
# which the Wyze U-Boot bootm/bootcmd can extract and run.

echo -e "${YELLOW}Packing kernel and rootfs into multi-image payload...${NC}"

# Wyze bootloader commonly expects a specific magic offset or a standard legacy multi-image.
# We generate a standard U-Boot multi-file image:
mkimage -A mips -O linux -T multi -C lzma -a 0x80000000 -e 0x80000000 \
    -n "T31 Custom RTSP Payload" \
    -d "${KERNEL_IN}:${ROOTFS_IN}" \
    "${OUT_FILE}"

echo -e "${GREEN}Payload created successfully: ${OUT_FILE}${NC}"
echo ""
echo "SD Card Structure needed:"
echo " SD_ROOT/"
echo " ├── demo_wcv3.bin    <-- The payload"
echo " └── config/"
echo "     └── rtsp.conf    <-- Configuration file"
echo ""
echo "To boot: Insert SD card into Wyze Cam, hold Setup button, and power on."
