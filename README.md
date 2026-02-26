# 🔓 Ingenic T31 Bootloader Unlock & Custom RTSP Firmware

Custom firmware project for Ingenic T31-based IP cameras (Wyze Cam v3/v3 Pro and compatible devices) featuring native RTSP streaming, SSH access, and full device control — no cloud required.

## ⚡ Features

- **Bootloader Unlock** — SD card-based U-Boot unlock, no soldering required
- **Native RTSP Streaming** — Direct H.264/H.265 streams via `rtsp://<ip>/stream0`
- **Dual Stream** — High-res main stream (1080p/2K) + low-res sub stream (360p)
- **SSH Access** — Full shell access via Dropbear SSH
- **WiFi Support** — WPA2 via wpa_supplicant
- **IR Cut Control** — Automatic day/night switching
- **Safety First** — Full flash backup before any modifications, one-click restore

## 🎯 Supported Hardware

| Camera | SoC | Sensor | Flash | Status |
|--------|-----|--------|-------|--------|
| Wyze Cam v3 Pro | T31X | GC2053 | SPI NOR 16MB | ✅ Primary |
| Wyze Cam v3 | T31X | GC2053 | SPI NOR 16MB | ✅ Supported |
| Generic T31N | T31N | Various | SPI NOR 8MB | 🔧 Compatible |
| Generic T31L | T31L | Various | SPI NOR 8MB | 🔧 Compatible |
| Generic T31ZX | T31ZX | Various | SPI NOR/NAND | 🔧 Compatible |

## 🚀 Quick Start

### Prerequisites

- MicroSD card (≥ 256MB, FAT32 formatted)
- Your camera (obviously)
- A computer with a terminal/shell
- (Optional) USB-to-UART adapter (3.3V TTL) for serial console

### 1. Prepare the SD Card

```bash
# Linux/macOS
./installer/create_installer.sh /dev/sdX

# Or manually:
# 1. Format SD card as FAT32
# 2. Copy contents of installer/sdcard/ to the root of the SD card
```

### 2. Install Custom Firmware

1. **Power off** the camera
2. **Insert** the prepared SD card
3. **Power on** the camera
4. Wait for the **blue LED to flash 3 times** (installation complete, ~2 minutes)
5. **Remove** the SD card
6. **Reboot** the camera

### 3. Connect to the Camera

```bash
# Find camera IP (check your router's DHCP leases, or use nmap)
nmap -sn 192.168.1.0/24

# SSH into the camera
ssh root@<camera_ip>
# Default password: t31cam

# Open RTSP stream in VLC
vlc rtsp://<camera_ip>/stream0    # Main stream (1080p)
vlc rtsp://<camera_ip>/stream1    # Sub stream (360p)
```

## 📁 Project Structure

```
├── bootloader/          # Bootloader bypass & payload tools
│   ├── unlock/          # UART-level SPI flash unlock (Advanced)
│   └── payload/         # Payload packager (demo_wcv3.bin mkimage)
├── firmware/            # Custom firmware Linux environment
│   ├── buildroot/       # Buildroot-based build system
│   ├── drivers/         # Kernel modules (ISP, sensor, audio)
│   └── rtsp/            # RTSP streaming server (C source)
├── installer/           # SD card deployment tools
│   ├── create_installer.sh    # Linux/macOS deployment
│   ├── create_installer.ps1   # Windows PowerShell deployment
│   └── sdcard/                # Generated payload output directory
└── docs/                # Documentation
```

## ⚠️ Warnings

> **⚠️ BRICKING RISK**: Improper firmware flashing can brick your device. Always use the backup tools before making any modifications. A stock firmware backup is automatically created during installation.

> **⚠️ WARRANTY VOID**: Modifying firmware will void your manufacturer warranty.

> **⚠️ LEGAL**: This project is for educational and personal use only on devices you own.

## 🔧 Building from Source

See [docs/build_guide.md](docs/build_guide.md) for complete build instructions.

```bash
# Quick build (requires Linux with MIPS cross-compiler)
cd firmware/buildroot
make toolchain
make firmware
make sdcard
```

## 🏗️ Architecture

```
┌─────────────────────────────────┐
│         RTSP Clients            │
│    (VLC, ONVIF, NVR, etc.)      │
└──────────┬──────────────────────┘
           │ RTSP/RTP (TCP/UDP)
┌──────────▼──────────────────────┐
│       RTSP Server (:554)        │
│  ┌─────────────────────────┐    │
│  │   RTP Packetizer        │    │
│  │   (H.264 NAL → RTP)    │    │
│  └─────────┬───────────────┘    │
│  ┌─────────▼───────────────┐    │
│  │   Hardware Encoder      │    │
│  │   (T31 VPU - H.264)    │    │
│  └─────────┬───────────────┘    │
│  ┌─────────▼───────────────┐    │
│  │   Frame Source          │    │
│  │   (IMP FrameSource)    │    │
│  └─────────┬───────────────┘    │
│  ┌─────────▼───────────────┐    │
│  │   ISP Pipeline          │    │
│  │   (tx-isp-t31)         │    │
│  └─────────┬───────────────┘    │
│  ┌─────────▼───────────────┐    │
│  │   Sensor Driver         │    │
│  │   (GC2053 / SC2336)    │    │
│  └─────────────────────────┘    │
└─────────────────────────────────┘
```

## 📝 License

This project is released under the MIT License. See [LICENSE](LICENSE) for details.

## 🙏 Acknowledgments

- [OpenIPC](https://openipc.org/) — Universal IP camera firmware project
- [Thingino](https://thingino.com/) — Open-source firmware for Ingenic cameras
- [Ingenic](https://www.ingenic.com.cn/) — T31 SoC documentation and SDK
