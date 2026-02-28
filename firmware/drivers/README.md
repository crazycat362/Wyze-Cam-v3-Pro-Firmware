# Proprietary Kernel Modules & Drivers

The Ingenic T31 SoC requires several **proprietary kernel modules** to operate the camera hardware. These cannot be distributed with this open-source project due to licensing restrictions.

## Required Modules

| Module | Purpose | Source |
|--------|---------|--------|
| `tx-isp-t31.ko` | Image Signal Processor driver | Ingenic SDK or stock firmware |
| `sensor_gc2053_t31.ko` | GC2053 image sensor driver | Ingenic SDK or stock firmware |
| `sensor_sc2336_t31.ko` | SC2336 sensor driver (alt) | Ingenic SDK or stock firmware |
| `audio.ko` | Audio codec driver | Ingenic SDK or stock firmware |
| `8189fs.ko` | RTL8189FTV WiFi driver | Realtek/stock firmware |
| `atbm603x_wifi_sdio.ko` | ATBM6031 WiFi driver | ATBM/stock firmware |

## How to Obtain

### Option 1: Extract from Stock Firmware (Recommended)
```bash
# 1. SSH into a camera running stock Wyze firmware (or mount a firmware dump)
# 2. Copy the kernel modules:
scp root@<camera_ip>:/lib/modules/*.ko ./

# Or from a firmware dump:
unsquashfs stock_rootfs.squashfs
cp squashfs-root/lib/modules/*.ko firmware/drivers/
```

### Option 2: Extract from Thingino
Thingino bundles compatible modules. You can extract them from a Thingino firmware image:
```bash
# Download a Thingino release for Wyze Cam v3
wget https://github.com/themactep/thingino-firmware/releases/latest/download/thingino-wyze_cam3_t31x_gc2053_atbm6031.bin
# Extract the SquashFS rootfs partition and copy modules
```

### Option 3: Ingenic SDK
If you have access to the Ingenic T31 SDK, the modules are pre-built in the SDK's `lib/modules/` directory.

## Installation

Place the `.ko` files in `firmware/drivers/modules/`. The build system will copy them into the rootfs at `/lib/modules/`. The `load_drivers.sh` script (installed by the post-build step) handles loading them at boot time.

```
firmware/drivers/modules/
├── tx-isp-t31.ko
├── sensor_gc2053_t31.ko
├── audio.ko
└── 8189fs.ko (or atbm603x_wifi_sdio.ko)
```

## IMP Runtime Libraries

The RTSP server also requires the Ingenic IMP (Ingenic Media Platform) shared libraries at runtime:

| Library | Purpose |
|---------|---------|
| `libimp.so` | Main ISP/encoder API |
| `libalog.so` | Logging framework |
| `libsysutils.so` | System utilities |

These are loaded via `dlopen()`, so the RTSP server compiles without them but will fail to start streaming if they are missing on the target device.

Place them in `firmware/drivers/lib/` and they will be installed to `/usr/lib/` on the target.
