#!/bin/bash
# ============================================================================
# build_wsl.sh — Build firmware inside WSL
# ============================================================================
# Copies the project to a native Linux path (to avoid spaces/NTFS issues)
# and runs the Buildroot build.
#
# Usage (from PowerShell): wsl -d kali-linux -- bash ./firmware/buildroot/build_wsl.sh
# ============================================================================

set -euo pipefail

GREEN='\033[0;32m'
CYAN='\033[0;36m'
YELLOW='\033[1;33m'
RED='\033[0;31m'
NC='\033[0m'

BUILD_DIR="$HOME/wyzebuild"
BR_VERSION="2024.02.10"
BR_DIR="${BUILD_DIR}/buildroot-${BR_VERSION}"

echo -e "${CYAN}╔═══════════════════════════════════════════════════════════╗${NC}"
echo -e "${CYAN}║       T31X Firmware Build System (WSL)                   ║${NC}"
echo -e "${CYAN}╚═══════════════════════════════════════════════════════════╝${NC}"
echo ""

# ── Step 1: Ensure Buildroot is downloaded ───────────────────────────────
if [ ! -d "${BR_DIR}" ]; then
    echo -e "${YELLOW}[DOWNLOAD]${NC} Fetching Buildroot ${BR_VERSION}..."
    mkdir -p "${BUILD_DIR}/dl"
    wget -q --show-progress -O "${BUILD_DIR}/dl/buildroot-${BR_VERSION}.tar.xz" \
        "https://buildroot.org/downloads/buildroot-${BR_VERSION}.tar.xz"
    echo -e "${YELLOW}[EXTRACT]${NC} Extracting..."
    tar -xf "${BUILD_DIR}/dl/buildroot-${BR_VERSION}.tar.xz" -C "${BUILD_DIR}"
fi

# ── Step 2: Write clean Config.in (avoid CRLF issues) ───────────────────
echo -e "${CYAN}[SETUP]${NC} Creating RTSP server package..."
mkdir -p "${BR_DIR}/package/rtsp-server"

# Write Config.in with proper Unix line endings and tab indentation
printf 'config BR2_PACKAGE_RTSP_SERVER\n' > "${BR_DIR}/package/rtsp-server/Config.in"
printf '\tbool "rtsp-server"\n' >> "${BR_DIR}/package/rtsp-server/Config.in"
printf '\tselect BR2_PACKAGE_BUSYBOX\n' >> "${BR_DIR}/package/rtsp-server/Config.in"
printf '\thelp\n' >> "${BR_DIR}/package/rtsp-server/Config.in"
printf '\t  Custom RTSP streaming server for Ingenic T31 IP cameras.\n' >> "${BR_DIR}/package/rtsp-server/Config.in"

# Copy the .mk file (convert CRLF to LF)
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
if [ -f "${SCRIPT_DIR}/package/rtsp-server/rtsp-server.mk" ]; then
    sed 's/\r$//' "${SCRIPT_DIR}/package/rtsp-server/rtsp-server.mk" \
        > "${BR_DIR}/package/rtsp-server/rtsp-server.mk"
fi

# Add our package to Buildroot's Config.in
if ! grep -q "rtsp-server" "${BR_DIR}/package/Config.in" 2>/dev/null; then
    sed -i '/^endmenu$/i source "package/rtsp-server/Config.in"' \
        "${BR_DIR}/package/Config.in"
    echo -e "${CYAN}[SETUP]${NC} RTSP server package registered in Buildroot"
fi

# ── Step 3: Copy defconfig (convert CRLF to LF) ─────────────────────────
echo -e "${CYAN}[CONFIG]${NC} Applying T31X defconfig..."
sed 's/\r$//' "${SCRIPT_DIR}/configs/t31x_wyze_defconfig" \
    > "${BR_DIR}/configs/t31x_wyze_defconfig"

cd "${BR_DIR}"
make t31x_wyze_defconfig

echo ""
echo -e "${GREEN}[OK]${NC} Configuration complete!"
echo ""
echo -e "${YELLOW}To start the full build, run:${NC}"
echo "  cd ${BR_DIR} && make -j\$(nproc)"
echo ""
echo -e "${YELLOW}Or to build with output monitoring:${NC}"
echo "  cd ${BR_DIR} && make 2>&1 | tee build.log"
