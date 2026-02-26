# Installation Guide — T31 Custom Firmware (Wyze Cam v3 Pro)

## Method 1: SD Card Payload Overlay (Recommended)

This is a non-destructive installation. It uses the "payload injection" method, meaning we bypass the Wyze Secure Boot lock by relying on the stock U-Boot's recovery process. **Nothing is permanently flashed to your camera.**

### What You Need
- MicroSD card (≥ 256MB)
- The Wyze camera
- A computer to run the installer script

### Step 1: Prepare the SD Card

**Windows:**
1. Open PowerShell
2. Run the interactive installer:
```powershell
.\installer\create_installer.ps1
```
*(The script will guide you through selecting your SD card, formatting it, and copying the payload).*

**Linux/macOS:**
```bash
sudo ./installer/create_installer.sh /dev/sdX
```
*This will format the SD card and pack the custom Linux kernel and rootfs into `demo_wcv3.bin`.*

**Manual preparation:**
1. Format SD card as FAT32
2. Copy the generated `demo_wcv3.bin` payload to the root of the SD card.
3. Create a `/config` folder and place your empty `rtsp.conf` inside it.

### Step 2: Configure WiFi

Open `config/rtsp.conf` on the SD card and add your network details:
```ini
[network]
wifi_ssid=YourNetworkName
wifi_password=YourPassword
```

### Step 3: Boot the Custom Firmware

1. **Power OFF** the camera completely.
2. **Insert** the prepared SD card into the camera.
3. **Hold down the SETUP button** on the bottom of the camera.
4. **Plug in power** while keeping the SETUP button held.
5. **Release** the button after about 5-8 seconds (when the LED status changes).
6. The stock bootloader will see `demo_wcv3.bin` on the SD card, load the custom Linux kernel into RAM, and bypass the stock Wyze app completely.

*(Note: Because this is an overlay, removing the SD card and rebooting will return the camera to the stock Wyze software.)*

### Step 4: Connect

Find the camera's IP address:
```bash
# Option 1: Check your router's DHCP lease table
# Option 2: Network scan
nmap -sn 192.168.1.0/24
```

Access the camera:
```bash
# SSH
ssh root@<camera_ip>
# Password: t31cam

# RTSP Stream (open in VLC)
vlc rtsp://<camera_ip>:554/stream0    # Main 1080p stream
vlc rtsp://<camera_ip>:554/stream1    # Sub 360p stream
```

---

## Restoring Stock Firmware

Because **Method 1** does not overwrite the internal flash memory, restoring stock firmware is incredibly easy:
1. Unplug the camera.
2. Remove the SD card.
3. Plug the camera back in. 
It will immediately boot the unmodified Wyze software from its internal flash chip.

### What You Need

- USB-to-UART adapter (**3.3V TTL — NOT 5V!**)
- 3 jumper wires
- Phillips screwdriver or pry tool
- Computer with serial terminal software

### Step 1: Open the Camera

1. Remove the mounting plate (twist counterclockwise)
2. Pry open the front cover (clips around the edge)
3. Carefully disconnect the IR ribbon cable if needed
4. Locate the UART test points on the PCB

### Step 2: Connect UART

```
Camera PCB          USB-UART Adapter
──────────          ────────────────
   TX  ────────────→  RX
   RX  ←────────────  TX
   GND ────────────→  GND

⚠️ Do NOT connect VCC/5V!
```

### Step 3: Open Serial Console

```bash
picocom -b 115200 /dev/ttyUSB0
```

### Step 4: Interrupt Autoboot

1. Power on the camera
2. Quickly press **any key** when you see "Hit any key to stop autoboot"
3. You should see the `=> ` U-Boot prompt

### Step 5: Unlock Bootloader

Run the unlock script:
```bash
./bootloader/unlock/unlock.sh uart /dev/ttyUSB0
```

Or manually in U-Boot:
```
=> setenv bootdelay 3
=> saveenv
```

---

## Restoring Stock Firmware

If you need to go back to stock firmware:

### Method A: SD Card Restore

1. The installer automatically backed up your stock firmware to `backup/` on the SD card
2. Create a file called `.restore` in the `backup/` folder
3. Insert SD card into camera and power on
4. Wait for the restore to complete
5. Remove SD card and reboot

### Method B: Manual Restore via UART

1. Connect UART adapter
2. Interrupt U-Boot autoboot
3. In U-Boot console:
```
=> mmc rescan
=> fatload mmc 0 0x80000000 backup/bootloader.bin
=> sf probe 0
=> sf erase 0x0 0x40000
=> sf write 0x80000000 0x0 ${filesize}
=> fatload mmc 0 0x80600000 backup/kernel.bin
=> sf erase 0x40000 0x200000
=> sf write 0x80600000 0x40000 ${filesize}
=> fatload mmc 0 0x80600000 backup/rootfs.bin
=> sf erase 0x240000 0x380000
=> sf write 0x80600000 0x240000 ${filesize}
=> reset
```

---

## Post-Installation Configuration

### Change SSH Password

```bash
ssh root@<camera_ip>
passwd
```

### Adjust Stream Settings

```bash
ssh root@<camera_ip>
vi /etc/rtsp.conf
# Edit settings, then restart:
/etc/init.d/S80rtsp restart
```

### View Logs

```bash
ssh root@<camera_ip>
cat /var/log/rtsp_server.log
```
