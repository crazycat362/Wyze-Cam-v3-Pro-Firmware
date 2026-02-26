# ============================================================================
# Makefile — RTSP Server for Ingenic T31
# ============================================================================
# Cross-compilation Makefile for the T31 RTSP streaming server.
#
# Usage:
#   make                              # Build with default cross-compiler
#   make CROSS_COMPILE=mipsel-linux-  # Specify cross-compiler prefix
#   make clean                        # Clean build artifacts
#   make install DESTDIR=/path        # Install to target rootfs
# ============================================================================

# Cross-compiler prefix (override on command line or env)
CROSS_COMPILE ?= mipsel-linux-gnu-

CC      = $(CROSS_COMPILE)gcc
STRIP   = $(CROSS_COMPILE)strip
AR      = $(CROSS_COMPILE)ar

# Target binary
TARGET  = rtsp_server
SRCDIR  = src
OBJDIR  = obj

# Source files
SRCS    = $(SRCDIR)/main.c \
          $(SRCDIR)/rtsp_server.c \
          $(SRCDIR)/video_pipeline.c \
          $(SRCDIR)/encoder.c \
          $(SRCDIR)/config.c

OBJS    = $(patsubst $(SRCDIR)/%.c,$(OBJDIR)/%.o,$(SRCS))

# Compiler flags
CFLAGS  = -Wall -Wextra -Werror -O2 -g
CFLAGS += -march=mips32r2
CFLAGS += -I$(SRCDIR)
CFLAGS += -D_GNU_SOURCE
CFLAGS += -DPLATFORM_T31

# Linker flags
LDFLAGS = -lpthread -ldl -lrt -lm

# IMP SDK paths (for on-device compilation or if SDK is available)
IMP_SDK ?=
ifneq ($(IMP_SDK),)
    CFLAGS  += -I$(IMP_SDK)/include
    LDFLAGS += -L$(IMP_SDK)/lib -limp -lalog -lsysutils
endif

# Install paths
PREFIX    ?= /usr
DESTDIR   ?=
BINDIR    = $(DESTDIR)$(PREFIX)/bin
CONFDIR   = $(DESTDIR)/etc

# ── Build Rules ──────────────────────────────────────────────────────────

.PHONY: all clean install strip help

all: $(TARGET)
	@echo ""
	@echo "Build complete: $(TARGET)"
	@echo "  Cross compiler: $(CC)"
	@file $(TARGET) 2>/dev/null || true

$(TARGET): $(OBJS)
	$(CC) -o $@ $^ $(LDFLAGS)

$(OBJDIR)/%.o: $(SRCDIR)/%.c | $(OBJDIR)
	$(CC) $(CFLAGS) -c -o $@ $<

$(OBJDIR):
	mkdir -p $(OBJDIR)

clean:
	rm -rf $(OBJDIR) $(TARGET)

strip: $(TARGET)
	$(STRIP) $(TARGET)

# ── Installation ─────────────────────────────────────────────────────────

install: $(TARGET) strip
	install -d $(BINDIR)
	install -d $(CONFDIR)
	install -m 755 $(TARGET) $(BINDIR)/$(TARGET)
	@if [ ! -f $(CONFDIR)/rtsp.conf ]; then \
		install -m 644 rtsp.conf.example $(CONFDIR)/rtsp.conf; \
	fi
	@echo "Installed $(TARGET) to $(BINDIR)"

# ── Development Helpers ──────────────────────────────────────────────────

# Build for host (x86) — for testing config parser, etc.
host:
	gcc -Wall -Wextra -O2 -g \
		-DPLATFORM_HOST \
		-o $(TARGET)_host \
		$(SRCS) \
		-lpthread -ldl -lrt -lm
	@echo "Built host binary: $(TARGET)_host"

# Static analysis
check:
	cppcheck --enable=all --suppress=missingInclude $(SRCDIR)/

help:
	@echo "T31 RTSP Server Build System"
	@echo ""
	@echo "Targets:"
	@echo "  all      - Build RTSP server (default)"
	@echo "  clean    - Remove build artifacts"
	@echo "  strip    - Strip debug symbols"
	@echo "  install  - Install to DESTDIR"
	@echo "  host     - Build for host system (testing)"
	@echo "  check    - Run static analysis"
	@echo ""
	@echo "Variables:"
	@echo "  CROSS_COMPILE  - Cross-compiler prefix (default: mipsel-linux-gnu-)"
	@echo "  IMP_SDK        - Path to Ingenic IMP SDK"
	@echo "  DESTDIR        - Installation root directory"
