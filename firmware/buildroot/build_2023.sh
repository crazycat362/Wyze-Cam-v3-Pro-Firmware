#!/bin/bash
set -eo pipefail

BR_DIR=$HOME/wyzebuild/buildroot-2023.02.9
SRC_DIR="/mnt/d/AntiGravity Projects/Wyze Cam v3 Pro Firmware"

echo "Copying full defconfig from Windows..."
# Use tr to remove any potential DOS line endings
cat "$SRC_DIR/firmware/buildroot/configs/t31x_wyze_defconfig" | tr -d '\r' > $BR_DIR/configs/t31x_wyze_defconfig

cd $BR_DIR
echo "Applying base defconfig..."
make t31x_wyze_defconfig

echo "Setting configuration via utils/config..."
./utils/config --set-str BR2_LINUX_KERNEL_CUSTOM_VERSION_VALUE "3.10.14"
./utils/config --enable BR2_LINUX_KERNEL_USE_DEFCONFIG
./utils/config --set-str BR2_LINUX_KERNEL_DEFCONFIG "wyze"
./utils/config --set-str BR2_ROOTFS_OVERLAY "/home/crazycat36/wyzebuild/buildroot-2023.02.9/overlay"
./utils/config --set-str BR2_ROOTFS_POST_BUILD_SCRIPT "/home/crazycat36/wyzebuild/buildroot-2023.02.9/board/t31x/post_build.sh"

echo "Refreshing configuration..."
make olddefconfig

echo "Verifying .config..."
grep "BR2_LINUX_KERNEL_CUSTOM_VERSION_VALUE" .config
grep "BR2_LINUX_KERNEL_DEFCONFIG" .config

echo "Starting build (this will take a while)..."
make -j$(nproc) 2>&1 | tee build.log
