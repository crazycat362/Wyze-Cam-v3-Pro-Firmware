#!/bin/bash
set -eo pipefail

BR_DIR=$HOME/wyzebuild/buildroot-2023.02.9
SRC_DIR="/mnt/d/AntiGravity Projects/Wyze Cam v3 Pro Firmware"

echo "Copying defconfig..."
cat "$SRC_DIR/firmware/buildroot/configs/t31x_wyze_defconfig" | tr -d '\r' > $BR_DIR/configs/t31x_wyze_defconfig

cd $BR_DIR
echo "Applying base defconfig..."
make t31x_wyze_defconfig

echo "FORCING kernel custom config into .config..."
# Remove any existing kernel config choice
sed -i '/BR2_LINUX_KERNEL_USE_DEFCONFIG/d' .config
sed -i '/BR2_LINUX_KERNEL_USE_CUSTOM_CONFIG/d' .config
sed -i '/BR2_LINUX_KERNEL_CUSTOM_CONFIG_FILE/d' .config

# Append our desired choice
echo 'BR2_LINUX_KERNEL_USE_CUSTOM_CONFIG=y' >> .config
echo 'BR2_LINUX_KERNEL_CUSTOM_CONFIG_FILE="/home/crazycat36/wyzebuild/buildroot-2023.02.9/board/t31x/linux.config"' >> .config

echo "Refreshing configuration..."
make olddefconfig

echo "Verifying .config..."
grep "BR2_LINUX_KERNEL_USE_CUSTOM_CONFIG" .config || echo "FAILED TO SET CUSTOM CONFIG!"
grep "BR2_LINUX_KERNEL_CUSTOM_CONFIG_FILE" .config || echo "FAILED TO SET CONFIG FILE!"

echo "Starting build..."
make -j$(nproc) 2>&1 | tee build.log
