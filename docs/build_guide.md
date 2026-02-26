# Build Guide — T31 Custom RTSP Firmware

## Prerequisites

### Host System

- **Linux** (Ubuntu 20.04+ recommended, also works in WSL2)
- **Disk Space**: ~5GB for toolchain + build artifacts
- **RAM**: 2GB minimum

### Required Packages

```bash
# Ubuntu/Debian
sudo apt update
sudo apt install -y \
    build-essential gcc make git wget curl \
    binutils patch gzip bzip2 perl tar cpio unzip \
    rsync bc python3 file \
    libncurses5-dev libssl-dev \
    dosfstools parted u-boot-tools \
    picocom expect xxd

# For cross-compilation (alternative to downloaded toolchain)
sudo apt install -y gcc-mipsel-linux-gnu
```

## Quick Build

```bash
# Clone the repository
git clone <repo_url>
cd "Wyze Cam v3 Pro Firmware"

# Build RTSP server
cd firmware/rtsp
make CROSS_COMPILE=mipsel-linux-gnu-
cd ../..

# Complete the Buildroot Firmware
# (Assuming Buildroot output /uImage and /rootfs.squashfs are generated)

# Pack the Payload and format SD card
sudo ./installer/create_installer.sh /dev/sdX
```

## Step-by-Step Build

### 1. Build RTSP Server

```bash
cd firmware/rtsp

# Cross-compile for T31 (MIPS)
make CROSS_COMPILE=mipsel-linux-gnu-

# With IMP SDK (if a local copy is available)
make CROSS_COMPILE=mipsel-linux-gnu- IMP_SDK=/path/to/imp_sdk

# Strip debug symbols (smaller binary)
make strip
```

### 2. Pack the Payload (demo_wcv3.bin)

Because the Wyze Cam v3 Pro uses Secure Boot, we do not compile a custom U-Boot. Instead, we use `mkimage` to wrap our kernel and rootfs so the stock bootloader accepts it.

```bash
cd bootloader/payload
./pack_payload.sh
```
*Outputs: `installer/sdcard/demo_wcv3.bin`*

### 3. Build Complete Firmware (Buildroot)

For a full firmware image (Linux kernel + rootfs):

```bash
cd firmware/buildroot

# Download and extract Buildroot
make toolchain

# Build everything
make firmware

# Build individual components
make kernel     # Linux kernel only
make rootfs     # Root filesystem only
make sdcard     # SD card image
```

## Configuration

### RTSP Server Config

Edit `firmware/buildroot/overlay/etc/rtsp.conf` before building:

```ini
[network]
wifi_ssid=MyNetwork
wifi_password=MyPassword

[stream0]
width=1920
height=1080
fps=25
bitrate=2000
```

### U-Boot Environment

Edit `bootloader/u-boot/env/default_env_t31x.txt` to customize boot parameters.

## Troubleshooting Build Issues

### "mipsel-linux-gnu-gcc: not found"

```bash
# Install system cross-compiler
sudo apt install gcc-mipsel-linux-gnu

# Or let the build script download one
cd bootloader/u-boot && ./build.sh t31x
# The script auto-downloads the Thingino toolchain
```

### "libimp.so: No such file"

The IMP library is only available on the actual T31 device. The RTSP server
uses dynamic loading (`dlopen`), so it compiles fine without it but requires
the library at runtime on the camera.

### Kernel Build Failures

The T31 uses Linux 3.10.14 with Ingenic BSP patches. Make sure you're using
the correct kernel source with T31 patches applied.
