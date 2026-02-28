#!/bin/bash
set -eo pipefail

BR_DIR=$HOME/wyzebuild/buildroot-2023.02.9
SRC_DIR="/mnt/d/AntiGravity Projects/Wyze Cam v3 Pro Firmware"

echo "Copying defconfig..."
sed 's/\r$//' "$SRC_DIR/firmware/buildroot/configs/t31x_wyze_defconfig" > $BR_DIR/configs/t31x_wyze_defconfig

echo "Setting up package..."
mkdir -p $BR_DIR/package/rtsp-server

cat > $BR_DIR/package/rtsp-server/Config.in << 'EOF'
config BR2_PACKAGE_RTSP_SERVER
	bool "rtsp-server"
	select BR2_PACKAGE_BUSYBOX
	help
	  Custom RTSP streaming server for Ingenic T31 IP cameras.
EOF

cat > $BR_DIR/package/rtsp-server/rtsp-server.mk << 'EOF'
################################################################################
#
# rtsp-server
#
################################################################################

RTSP_SERVER_VERSION = 1.0
RTSP_SERVER_SITE = $(TOPDIR)/../rtsp
RTSP_SERVER_SITE_METHOD = local
RTSP_SERVER_LICENSE = MIT
RTSP_SERVER_DEPENDENCIES = busybox

define RTSP_SERVER_BUILD_CMDS
	$(MAKE) -C $(@D) \
		CC="$(TARGET_CC)" \
		CROSS_COMPILE="$(TARGET_CROSS)" \
		CFLAGS="$(TARGET_CFLAGS)" \
		LDFLAGS="$(TARGET_LDFLAGS) -lpthread -ldl -lrt -lm" \
		clean all
endef

define RTSP_SERVER_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(@D)/rtsp_server $(TARGET_DIR)/usr/bin/rtsp_server
endef

$(eval $(generic-package))
EOF

if ! grep -q "rtsp-server" $BR_DIR/package/Config.in; then
    sed -i '/^endmenu/i source "package/rtsp-server/Config.in"' $BR_DIR/package/Config.in
fi

echo "Applying defconfig..."
cd $BR_DIR
make t31x_wyze_defconfig

echo "Done configuration setup."
