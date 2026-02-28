#!/bin/bash
set -e

BR_DIR=$HOME/wyzebuild/buildroot-2023.02.9
CONFIG_IN=$BR_DIR/package/Config.in

echo "Cleaning up Config.in..."
sed -i '/source "package\/rtsp-server\/Config.in"/d' "$CONFIG_IN"

echo "Inserting RTSP server Config.in under Target packages..."
# Add it right after 'menu "Target packages"' (which is line 1 or 2)
sed -i '/^menu "Target packages"/a \	source "package/rtsp-server/Config.in"' "$CONFIG_IN"

echo "Applying defconfig..."
cd $BR_DIR
make t31x_wyze_defconfig
