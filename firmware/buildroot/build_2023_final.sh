#!/bin/bash
set -eo pipefail

BR_DIR=$HOME/wyzebuild/buildroot-2023.02.9
SRC_DIR="/mnt/d/AntiGravity Projects/Wyze Cam v3 Pro Firmware"

echo "Normalizing defconfig and copying..."
# We use a temp file to avoid corrupting the source if something goes wrong
TEMP_DEFCONFIG=$(mktemp)
cat "$SRC_DIR/firmware/buildroot/configs/t31x_wyze_defconfig" | tr -d '\r' > "$TEMP_DEFCONFIG"
cp "$TEMP_DEFCONFIG" "$BR_DIR/configs/t31x_wyze_defconfig"
rm "$TEMP_DEFCONFIG"

echo "Syncing board and overlay files..."
cp -r "$SRC_DIR/firmware/buildroot/board" "$BR_DIR/"
cp -r "$SRC_DIR/firmware/buildroot/overlay" "$BR_DIR/"

# Create native kernel defconfig
mkdir -p "$BR_DIR/arch/mips/configs"
cp "$BR_DIR/board/t31x/linux.config" "$BR_DIR/arch/mips/configs/wyze_defconfig"

cd "$BR_DIR"

echo "Applying base defconfig..."
make t31x_wyze_defconfig

echo "Setting critical paths via utils/config..."
./utils/config --enable BR2_LINUX_KERNEL
./utils/config --set-str BR2_LINUX_KERNEL_CUSTOM_VERSION_VALUE "3.10.14"
./utils/config --enable BR2_LINUX_KERNEL_USE_CUSTOM_CONFIG
./utils/config --set-str BR2_LINUX_KERNEL_CUSTOM_CONFIG_FILE "board/t31x/linux.config"
./utils/config --set-str BR2_ROOTFS_OVERLAY "$BR_DIR/overlay"
./utils/config --set-str BR2_ROOTFS_POST_BUILD_SCRIPT "$BR_DIR/board/t31x/post_build.sh"

echo "Starting isolated build (this will take a while)..."
# We use env -i to strip all Windows-inherited variables that might contain spaces/tabs
# We also explicitly pass tool paths because we bypassed dependencies.sh
env -i \
    HOME="$HOME" \
    USER="$USER" \
    SHELL="/bin/bash" \
    PATH="/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin" \
    TERM="$TERM" \
    LANG="en_US.UTF-8" \
    LC_ALL="en_US.UTF-8" \
    make -j8 \
        TAR=tar \
        GZIP=gzip \
        BZIP2=bzip2 \
        XZ=xz \
        2>&1 | tee build.log
