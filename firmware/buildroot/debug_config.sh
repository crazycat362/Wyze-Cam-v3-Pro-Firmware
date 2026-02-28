#!/bin/bash
BR_DIR=$HOME/wyzebuild/buildroot-2023.02.9
cd $BR_DIR
make test_defconfig

{
echo "--- BEFORE ---"
grep -E "BR2_LINUX_KERNEL_USE_|BR2_LINUX_KERNEL_CUSTOM_CONFIG_FILE" .config || true

echo "Applying manual overrides..."
sed -i 's/BR2_LINUX_KERNEL_USE_DEFCONFIG=y/# BR2_LINUX_KERNEL_USE_DEFCONFIG is not set/' .config
echo 'BR2_LINUX_KERNEL_USE_CUSTOM_CONFIG=y' >> .config
echo 'BR2_LINUX_KERNEL_CUSTOM_CONFIG_FILE="board/t31x/linux.config"' >> .config

echo "--- MODIFIED ---"
grep -E "BR2_LINUX_KERNEL_USE_|BR2_LINUX_KERNEL_CUSTOM_CONFIG_FILE" .config

echo "Running oldconfig..."
make olddefconfig

echo "--- AFTER ---"
grep -E "BR2_LINUX_KERNEL_USE_|BR2_LINUX_KERNEL_CUSTOM_CONFIG_FILE" .config
} > /tmp/config_debug.log 2>&1

