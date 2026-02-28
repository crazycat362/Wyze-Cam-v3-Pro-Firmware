################################################################################
#
# rtsp-server — Custom RTSP Streaming Server for T31
#
################################################################################

RTSP_SERVER_VERSION = 1.0
RTSP_SERVER_SITE = $(TOPDIR)/../rtsp
RTSP_SERVER_SITE_METHOD = local

RTSP_SERVER_LICENSE = MIT

# Dependencies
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
