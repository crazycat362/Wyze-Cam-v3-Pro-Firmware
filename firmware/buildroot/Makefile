# ============================================================================
# Makefile — Buildroot Build System for T31X Wyze Cam v3 Pro
# ============================================================================
# Downloads, configures, and builds a complete Linux firmware image using
# Buildroot. Produces uImage (kernel) and rootfs.squashfs suitable for
# wrapping into demo_wcv3.bin via pack_payload.sh.
#
# Usage:
#   make                 # Full build (downloads Buildroot if needed)
#   make menuconfig      # Interactive Buildroot configuration
#   make linux-menuconfig # Interactive kernel configuration
#   make clean           # Clean build artifacts
#   make distclean       # Remove everything including downloaded Buildroot
#
# Requirements: Linux x86_64 host (or WSL2), ~5GB disk, internet connection
# ============================================================================

# ── Configuration ────────────────────────────────────────────────────────
BUILDROOT_VERSION  := 2024.02.10
BUILDROOT_URL      := https://buildroot.org/downloads/buildroot-$(BUILDROOT_VERSION).tar.xz
BUILDROOT_DIR      := $(CURDIR)/buildroot-$(BUILDROOT_VERSION)
BUILDROOT_TARBALL  := $(CURDIR)/dl/buildroot-$(BUILDROOT_VERSION).tar.xz

DEFCONFIG          := t31x_wyze_defconfig
CONFIGS_DIR        := $(CURDIR)/configs
BOARD_DIR          := $(CURDIR)/board/t31x
PACKAGE_DIR        := $(CURDIR)/package
OVERLAY_DIR        := $(CURDIR)/overlay
OUTPUT_DIR         := $(CURDIR)/output

PROJECT_ROOT       := $(realpath $(CURDIR)/../..)
RTSP_SRC_DIR       := $(PROJECT_ROOT)/firmware/rtsp

# Output images
KERNEL_IMAGE       := $(OUTPUT_DIR)/images/uImage
ROOTFS_IMAGE       := $(OUTPUT_DIR)/images/rootfs.squashfs

# ── Colors ───────────────────────────────────────────────────────────────
GREEN  := \033[0;32m
YELLOW := \033[1;33m
CYAN   := \033[0;36m
RED    := \033[0;31m
NC     := \033[0m

# ── Primary Targets ──────────────────────────────────────────────────────
.PHONY: all firmware kernel rootfs sdcard toolchain clean distclean \
        menuconfig linux-menuconfig savedefconfig help download configure

all: firmware
	@echo ""
	@echo -e "$(GREEN)╔═══════════════════════════════════════════════════════════╗$(NC)"
	@echo -e "$(GREEN)║              Firmware Build Complete!                    ║$(NC)"
	@echo -e "$(GREEN)╠═══════════════════════════════════════════════════════════╣$(NC)"
	@echo -e "$(GREEN)║  Kernel:  $(KERNEL_IMAGE)$(NC)"
	@echo -e "$(GREEN)║  RootFS:  $(ROOTFS_IMAGE)$(NC)"
	@echo -e "$(GREEN)║                                                         ║$(NC)"
	@echo -e "$(GREEN)║  Next: Run pack_payload.sh to create demo_wcv3.bin      ║$(NC)"
	@echo -e "$(GREEN)╚═══════════════════════════════════════════════════════════╝$(NC)"

# ── Download Buildroot ───────────────────────────────────────────────────
download: $(BUILDROOT_DIR)/.stamp_extracted

$(CURDIR)/dl:
	mkdir -p $@

$(BUILDROOT_TARBALL): | $(CURDIR)/dl
	@echo -e "$(CYAN)[DOWNLOAD]$(NC) Downloading Buildroot $(BUILDROOT_VERSION)..."
	wget -q --show-progress -O $@ $(BUILDROOT_URL)

$(BUILDROOT_DIR)/.stamp_extracted: $(BUILDROOT_TARBALL)
	@echo -e "$(CYAN)[EXTRACT]$(NC) Extracting Buildroot..."
	tar -xf $(BUILDROOT_TARBALL) -C $(CURDIR)
	touch $@

# ── Configure Buildroot ──────────────────────────────────────────────────
configure: $(OUTPUT_DIR)/.stamp_configured

$(OUTPUT_DIR)/.stamp_configured: $(BUILDROOT_DIR)/.stamp_extracted $(CONFIGS_DIR)/$(DEFCONFIG)
	@echo -e "$(CYAN)[CONFIG]$(NC) Applying defconfig: $(DEFCONFIG)"
	mkdir -p $(OUTPUT_DIR)
	# Symlink external packages into Buildroot
	@if [ ! -L "$(BUILDROOT_DIR)/package/rtsp-server" ]; then \
		ln -sf $(PACKAGE_DIR)/rtsp-server $(BUILDROOT_DIR)/package/rtsp-server; \
	fi
	# Add our package to Buildroot's package Config.in if not already present
	@if ! grep -q "rtsp-server" $(BUILDROOT_DIR)/package/Config.in 2>/dev/null; then \
		sed -i '/^endmenu/i source "package/rtsp-server/Config.in"' \
			$(BUILDROOT_DIR)/package/Config.in; \
	fi
	# Apply defconfig
	$(MAKE) -C $(BUILDROOT_DIR) O=$(OUTPUT_DIR) \
		BR2_EXTERNAL_DIRS= \
		BR2_DL_DIR=$(CURDIR)/dl \
		$(DEFCONFIG)
	touch $@

# ── Build Targets ────────────────────────────────────────────────────────
firmware: configure
	@echo -e "$(CYAN)[BUILD]$(NC) Building complete firmware..."
	@echo -e "$(YELLOW)[INFO]$(NC)  This may take 30-60 minutes on the first build."
	$(MAKE) -C $(BUILDROOT_DIR) O=$(OUTPUT_DIR) \
		BR2_DL_DIR=$(CURDIR)/dl \
		RTSP_SERVER_OVERRIDE_SRCDIR=$(RTSP_SRC_DIR)

toolchain: configure
	@echo -e "$(CYAN)[BUILD]$(NC) Building cross-compilation toolchain..."
	$(MAKE) -C $(BUILDROOT_DIR) O=$(OUTPUT_DIR) \
		BR2_DL_DIR=$(CURDIR)/dl \
		toolchain

kernel: configure
	@echo -e "$(CYAN)[BUILD]$(NC) Building Linux kernel..."
	$(MAKE) -C $(BUILDROOT_DIR) O=$(OUTPUT_DIR) \
		BR2_DL_DIR=$(CURDIR)/dl \
		linux-rebuild

rootfs: configure
	@echo -e "$(CYAN)[BUILD]$(NC) Building root filesystem..."
	$(MAKE) -C $(BUILDROOT_DIR) O=$(OUTPUT_DIR) \
		BR2_DL_DIR=$(CURDIR)/dl \
		rtsp-server-rebuild all

sdcard: firmware
	@echo -e "$(CYAN)[PACK]$(NC) Creating SD card payload..."
	cd $(PROJECT_ROOT) && bash bootloader/payload/pack_payload.sh

# ── Interactive Configuration ────────────────────────────────────────────
menuconfig: configure
	$(MAKE) -C $(BUILDROOT_DIR) O=$(OUTPUT_DIR) menuconfig

linux-menuconfig: configure
	$(MAKE) -C $(BUILDROOT_DIR) O=$(OUTPUT_DIR) linux-menuconfig

savedefconfig: configure
	$(MAKE) -C $(BUILDROOT_DIR) O=$(OUTPUT_DIR) savedefconfig \
		BR2_DEFCONFIG=$(CONFIGS_DIR)/$(DEFCONFIG)
	@echo -e "$(GREEN)[SAVED]$(NC) Defconfig saved to $(CONFIGS_DIR)/$(DEFCONFIG)"

# ── Cleanup ──────────────────────────────────────────────────────────────
clean:
	@echo -e "$(YELLOW)[CLEAN]$(NC) Removing build output..."
	rm -rf $(OUTPUT_DIR)

distclean: clean
	@echo -e "$(RED)[DISTCLEAN]$(NC) Removing Buildroot and downloads..."
	rm -rf $(BUILDROOT_DIR)
	rm -rf $(CURDIR)/dl

# ── Help ─────────────────────────────────────────────────────────────────
help:
	@echo "T31X Wyze Cam v3 Pro — Buildroot Firmware Build System"
	@echo ""
	@echo "Build Targets:"
	@echo "  all / firmware  - Build complete firmware (kernel + rootfs)"
	@echo "  toolchain       - Build cross-compilation toolchain only"
	@echo "  kernel          - Rebuild kernel only"
	@echo "  rootfs          - Rebuild rootfs only"
	@echo "  sdcard          - Build firmware and create demo_wcv3.bin"
	@echo ""
	@echo "Configuration:"
	@echo "  menuconfig      - Interactive Buildroot configuration"
	@echo "  linux-menuconfig - Interactive kernel configuration"
	@echo "  savedefconfig   - Save current config to defconfig"
	@echo ""
	@echo "Cleanup:"
	@echo "  clean           - Remove build output"
	@echo "  distclean       - Remove everything (Buildroot, downloads, output)"
	@echo ""
	@echo "Output:"
	@echo "  Kernel:  $(KERNEL_IMAGE)"
	@echo "  RootFS:  $(ROOTFS_IMAGE)"
	@echo "  Payload: $(PROJECT_ROOT)/installer/sdcard/demo_wcv3.bin"
