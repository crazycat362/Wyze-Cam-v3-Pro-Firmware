# Hardware Guide — Ingenic T31 (Wyze Cam v3 Pro)

## SoC Specifications

| Spec | Value |
|------|-------|
| **SoC** | Ingenic T31X (T31ZX for newer revisions) |
| **Architecture** | MIPS32 Release 2 (XBurst1) |
| **CPU** | 1.2 GHz single-core |
| **RAM** | 64MB DDR2 (integrated) |
| **ISP** | Ingenic Starlight ISP, supports up to 2592×1944 |
| **Video Encoder** | Hardware H.264/H.265, up to 2592×1944@20fps |
| **Audio** | IVS audio codec, G.711/G.726 |
| **Interfaces** | SPI, I2C, UART, GPIO, USB, SDIO, Ethernet MAC |
| **Flash** | SPI NOR (typically 16MB) or SPI NAND |

## Image Sensor

| Spec | Value |
|------|-------|
| **Model** | Galaxycore GC2053 |
| **Resolution** | 1920×1080 (2MP) |
| **Interface** | MIPI CSI-2 / DVP |
| **I2C Address** | 0x37 |
| **Pixel Size** | 3.0 μm |
| **Format** | RAW Bayer (RGGB) |

## UART Serial Console

Connect a **3.3V TTL** USB-to-UART adapter. **Do NOT use 5V** — it will damage the SoC.

### Pinout (Wyze Cam v3 Pro PCB)

```
    Camera PCB (component side, near antenna connector)

    ┌─────────────────────────────────┐
    │                                 │
    │    ● GND  (Ground)              │
    │    ● TX   (Camera transmit)     │
    │    ● RX   (Camera receive)      │
    │                                 │
    └─────────────────────────────────┘

    Connections:
      Camera TX  →  Adapter RX
      Camera RX  →  Adapter TX
      Camera GND →  Adapter GND
```

### Serial Settings

| Setting | Value |
|---------|-------|
| Baud Rate | 115200 |
| Data Bits | 8 |
| Parity | None |
| Stop Bits | 1 |
| Flow Control | None |

### Connection Tools

```bash
# Linux (picocom)
picocom -b 115200 /dev/ttyUSB0

# Linux (minicom)
minicom -b 115200 -D /dev/ttyUSB0

# Linux (screen)
screen /dev/ttyUSB0 115200

# Windows (PuTTY)
# Open PuTTY → Serial → COM port → 115200 baud
```

## SPI Flash Chip

| Spec | Value |
|------|-------|
| **Typical Chip** | Winbond W25Q128 / GigaDevice GD25Q128 |
| **Size** | 16MB (128 Mbit) |
| **Package** | SOIC-8 |
| **Interface** | SPI (Mode 0/3) |
| **Max Clock** | 104 MHz |

### Flash Pinout (SOIC-8)

```
     ┌────────────┐
  1 ●│ CS    VCC  │ 8     Pin 1 (CS)  — Chip Select
  2  │ DO    HOLD │ 7     Pin 2 (DO)  — Data Out (MISO)
  3  │ WP    CLK  │ 6     Pin 3 (WP)  — Write Protect
  4  │ GND   DI   │ 5     Pin 4 (GND) — Ground
     └────────────┘       Pin 5 (DI)  — Data In (MOSI)
                          Pin 6 (CLK) — Serial Clock
                          Pin 7 (HOLD)— Hold
                          Pin 8 (VCC) — Power (3.3V)
```

### Flash Partition Layout (16MB SPI NOR)

```
Address      Size     Name          Description
────────────────────────────────────────────────
0x000000     256KB    boot          U-Boot bootloader
0x040000     2MB      kernel        Linux kernel (uImage)
0x240000     3.5MB    rootfs        Root filesystem (SquashFS)
0x5C0000     2.5MB    appfs         Application partition
0x840000     7.75MB   config        Configuration data (JFFS2)
────────────────────────────────────────────────
Total: 16MB (0x1000000)
```

## GPIO Pin Assignments (Wyze Cam v3 Pro)

| GPIO | Function | Direction | Notes |
|------|----------|-----------|-------|
| 38 | Red LED | Output | Status LED |
| 39 | Blue LED | Output | Status LED |
| 25 | IR-Cut A | Output | IR-cut filter control |
| 26 | IR-Cut B | Output | IR-cut filter control |
| 46 | Reset Button | Input | Active low, with pull-up |
| 48 | Light Sensor | Input | Ambient light detection |
| 49 | IR LED | Output | IR illuminator enable |
| 63 | Speaker | Output | Speaker enable |

## WiFi Module

| Spec | Value |
|------|-------|
| **Chipset** | Realtek RTL8189FTV |
| **Standard** | 802.11 b/g/n |
| **Band** | 2.4 GHz only |
| **Interface** | SDIO |
| **Driver** | 8189fs.ko / 8189es.ko |

## Opening the Camera

1. **Remove the mounting plate** (twist counterclockwise)
2. **Pry open the front plate** — there are clips around the edge, start from the bottom
3. **Lift the front housing** carefully — the ribbon cable for the IR board is attached
4. **Disconnect the ribbon cable** if needed for full access
5. The main PCB is now accessible with UART pads and SPI flash visible

> ⚠️ **Static discharge warning**: Touch a grounded metal surface before handling the PCB.
