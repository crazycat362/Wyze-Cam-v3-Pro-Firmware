# Build Guide — T31 Custom RTSP Firmware

## Prerequisites

### Host System

- **Linux x86_64** (Ubuntu 20.04+, Debian 11+, or **WSL2** on Windows)
- **Disk Space**: ~5GB for toolchain + build artifacts
- **RAM**: 2GB minimum
- **Internet**: Required for initial Buildroot + toolchain download

### Required Packages

```bash
# Ubuntu/Debian / WSL2
sudo apt update
sudo apt install -y \
    build-essential gcc g++ make git wget curl \
    binutils patch gzip bzip2 perl tar cpio unzip \
    rsync bc python3 file libncurses5-dev libssl-dev \
    dosfstools parted u-boot-tools \
    picocom expect xxd
```

---

## Quick Build

```bash
# Clone the repository (if you haven't already)
git clone <repo_url>
cd "Wyze Cam v3 Pro Firmware"

# Build the complete firmware (downloads Buildroot automatically)
cd firmware/buildroot
make

# Create the SD card payload (demo_wcv3.bin)
make sdcard
```

The first build takes **30-60 minutes** as it downloads and compiles the entire cross-compilation toolchain and Linux kernel. Subsequent builds are much faster.

---

## Step-by-Step Build

### 1. Build the Complete Firmware

```bash
cd firmware/buildroot

# Download Buildroot, configure, and build everything
make firmware

# Or build individual components:
make toolchain    # Cross-compiler only
make kernel       # Linux kernel only
make rootfs       # Root filesystem only
```

**Output files** (in `firmware/buildroot/output/images/`):
| File | Description |
|------|-------------|
| `uImage` | Linux kernel in U-Boot image format |
| `rootfs.squashfs` | Root filesystem (SquashFS + LZO) |

### 2. Install Proprietary Drivers

Before creating the payload, you **must** place the proprietary kernel modules and IMP libraries in the correct directories. See [`firmware/drivers/README.md`](../drivers/README.md) for how to obtain them.

```bash
# Place kernel modules
cp tx-isp-t31.ko sensor_gc2053_t31.ko audio.ko 8189fs.ko \
   firmware/drivers/modules/

# Place IMP runtime libraries
cp libimp.so libalog.so libsysutils.so \
   firmware/drivers/lib/
```

### 3. Pack the Payload (demo_wcv3.bin)

Because the Wyze Cam v3 Pro uses Secure Boot, we do not flash a custom U-Boot. Instead, we use `mkimage` to wrap our kernel and rootfs so the stock bootloader loads it from the SD card.

```bash
cd bootloader/payload
./pack_payload.sh
```
**Output**: `installer/sdcard/demo_wcv3.bin`

### 4. Build the RTSP Server Standalone (Optional)

If you only want to rebuild the RTSP server without redoing the entire firmware:

```bash
cd firmware/rtsp

# Cross-compile for T31 (MIPS)
make CROSS_COMPILE=mipsel-linux-gnu-

# With IMP SDK (if a local copy is available)
make CROSS_COMPILE=mipsel-linux-gnu- IMP_SDK=/path/to/imp_sdk

# Strip debug symbols (smaller binary)
make strip
```

---

## Interactive Configuration

```bash
cd firmware/buildroot

# Configure Buildroot options (packages, features)
make menuconfig

# Configure Linux kernel options
make linux-menuconfig

# Save your changes back to the defconfig
make savedefconfig
```

---

## Building on Windows (via WSL2)

```powershell
# Open WSL terminal
wsl

# Navigate to the project
cd /mnt/d/path/to/Wyze\ Cam\ v3\ Pro\ Firmware/firmware/buildroot

# Build
make
make sdcard

# Return to Windows and run the SD card installer
exit
.\installer\create_installer.ps1
```

---

## Troubleshooting Build Issues

### "mipsel-linux-gnu-gcc: not found"
The Buildroot build system includes its own toolchain. If building the RTSP server standalone, install the system cross-compiler:
```bash
sudo apt install gcc-mipsel-linux-gnu
```

### "libimp.so: No such file"
The IMP library is only available on the actual T31 device. The RTSP server uses dynamic loading (`dlopen`), so it compiles fine without it but requires the library at runtime on the camera. See `firmware/drivers/README.md`.

### Kernel Build Failures
The T31 uses Linux 3.10.14 with Ingenic BSP patches. The vanilla kernel from kernel.org will **not** work. You need the patched kernel source from the Ingenic SDK or Thingino.

### Buildroot Download Failures
If Buildroot fails to download source packages, check your internet connection and try:
```bash
make distclean
make
```
