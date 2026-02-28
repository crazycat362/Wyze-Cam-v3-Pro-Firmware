#!/bin/bash
# ============================================================================
# post_build.sh — Buildroot post-build script for T31X
# ============================================================================
# Runs after Buildroot finishes assembling the root filesystem but before
# the final image is created. Used to apply last-minute fixups.
# ============================================================================

set -euo pipefail

TARGET_DIR="$1"  # Buildroot passes the target rootfs directory as $1

echo "[POST_BUILD] Applying T31X customizations to rootfs..."

# ── 1. Ensure init scripts are executable ────────────────────────────────
if [ -d "${TARGET_DIR}/etc/init.d" ]; then
    chmod +x "${TARGET_DIR}/etc/init.d/"S* 2>/dev/null || true
    echo "[POST_BUILD] Init scripts marked executable"
fi

# ── 2. Create required directories ──────────────────────────────────────
mkdir -p "${TARGET_DIR}/lib/modules"
mkdir -p "${TARGET_DIR}/var/log"
mkdir -p "${TARGET_DIR}/mnt/mmc"
mkdir -p "${TARGET_DIR}/config"

# ── 3. Create module loading helper ─────────────────────────────────────
# The proprietary kernel modules (.ko files) must be placed in
# /lib/modules/ either from the stock firmware dump or the Ingenic SDK.
cat > "${TARGET_DIR}/usr/bin/load_drivers.sh" << 'DRIVER_EOF'
#!/bin/sh
# Load Ingenic T31 ISP and sensor kernel modules
# These .ko files must be present in /lib/modules/

MODULES_DIR="/lib/modules"

load_module() {
    local module="$1"
    shift
    if [ -f "${MODULES_DIR}/${module}" ]; then
        insmod "${MODULES_DIR}/${module}" "$@" 2>/dev/null && \
            echo "[OK] Loaded ${module}" || \
            echo "[FAIL] Failed to load ${module}"
    else
        echo "[SKIP] ${module} not found"
    fi
}

echo "=== Loading T31 Hardware Drivers ==="

# ISP (Image Signal Processor)
load_module "tx-isp-t31.ko" sensor_name=gc2053 sensor_i2c_addr=0x37

# Sensor
load_module "sensor_gc2053_t31.ko"

# Audio (optional)
load_module "audio.ko" spk_gpio=-1 sign_mode=0

# WiFi — try both common chipsets
if [ -f "${MODULES_DIR}/atbm603x_wifi_sdio.ko" ]; then
    load_module "atbm603x_wifi_sdio.ko"
elif [ -f "${MODULES_DIR}/8189fs.ko" ]; then
    load_module "8189fs.ko"
elif [ -f "${MODULES_DIR}/8189es.ko" ]; then
    load_module "8189es.ko"
else
    echo "[WARN] No WiFi driver found!"
fi

echo "=== Driver loading complete ==="
DRIVER_EOF
chmod +x "${TARGET_DIR}/usr/bin/load_drivers.sh"

# ── 4. Create firmware version file ─────────────────────────────────────
cat > "${TARGET_DIR}/etc/firmware_version" << VERSION_EOF
T31 Custom RTSP Firmware
Built: $(date '+%Y-%m-%d %H:%M:%S')
Target: Wyze Cam v3 Pro (T31X + GC2053)
VERSION_EOF

# ── 5. Symlink SD card mount point ──────────────────────────────────────
# The init scripts expect the SD card at /mnt/mmc
if [ ! -e "${TARGET_DIR}/sdcard" ]; then
    ln -sf /mnt/mmc "${TARGET_DIR}/sdcard"
fi

echo "[POST_BUILD] T31X customizations applied successfully"
