#!/bin/bash
# Helper script to write the rtsp-server.mk file with proper Make syntax
# Run this inside WSL: bash /mnt/d/.../fix_mk.sh

MKFILE="$HOME/wyzebuild/buildroot-2024.02.10/package/rtsp-server/rtsp-server.mk"

cat > "$MKFILE" << 'MKEOF'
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
MKEOF

echo "Written rtsp-server.mk:"
cat "$MKFILE"
