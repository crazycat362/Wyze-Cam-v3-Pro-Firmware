# Troubleshooting Guide

## Camera Won't Boot After Flashing

### Symptoms
- No LED activity
- No UART output

### Solutions

1. **Try SD card recovery boot**:
   - Prepare a recovery SD card using `prepare_sdcard.sh`
   - Short the SPI flash CLK pin (pin 6) to GND (pin 4) while powering on
   - This forces the T31 to boot from SD card instead of flash
   - From U-Boot SD card boot, reflash working firmware

2. **Use SPI programmer**:
   - If SD card boot doesn't work, use a CH341A SPI programmer
   - Connect directly to the SPI flash chip
   - Write back the stock firmware backup (`full_flash.bin`)

3. **Check power supply**:
   - Ensure the camera is getting stable 5V power
   - Try a different USB cable/power adapter

---

## RTSP Stream Not Working

### "Connection refused" in VLC

1. Check the camera has an IP address:
   ```bash
   ssh root@<camera_ip>
   ifconfig wlan0
   ```

2. Check RTSP server is running:
   ```bash
   ps | grep rtsp
   cat /var/log/rtsp_server.log
   ```

3. Check port 554 is listening:
   ```bash
   netstat -tlnp | grep 554
   ```

4. Restart the RTSP server:
   ```bash
   /etc/init.d/S80rtsp restart
   ```

### Stream plays but no video

1. Check ISP modules are loaded:
   ```bash
   lsmod | grep isp
   lsmod | grep sensor
   ```

2. Reload modules if needed:
   ```bash
   /etc/init.d/S80rtsp stop
   rmmod sensor_gc2053_t31
   rmmod tx-isp-t31
   insmod /lib/modules/tx-isp-t31.ko sensor_name=gc2053 sensor_i2c_addr=0x37
   insmod /lib/modules/sensor_gc2053_t31.ko
   /etc/init.d/S80rtsp start
   ```

3. Check the sensor is detected:
   ```bash
   cat /proc/jz/isp/isp_info
   ```

### High latency / buffering

1. Use TCP transport in VLC: `rtsp://<ip>/stream0` → Show more options → `:rtsp-tcp`
2. Reduce bitrate in `/etc/rtsp.conf`
3. Use the sub-stream (stream1) for lower latency

---

## WiFi Not Connecting

### Driver not loading

```bash
# Check available WiFi modules
ls /lib/modules/ | grep 8189

# Try loading manually
insmod /lib/modules/8189fs.ko
# or
insmod /lib/modules/8189es.ko

# Check for errors
dmesg | tail -20
```

### Wrong credentials

```bash
# Check wpa_supplicant status
wpa_cli -i wlan0 status

# Update credentials
vi /etc/rtsp.conf
# Edit wifi_ssid and wifi_password
/etc/init.d/S40network restart
```

### No IP address

```bash
# Run DHCP manually
udhcpc -i wlan0 -t 10

# Check for IP
ifconfig wlan0
```

---

## IR Night Vision Not Working

```bash
# Test manually
echo 1 > /sys/class/gpio/gpio49/value   # IR LED on
echo 0 > /sys/class/gpio/gpio25/value   # IR-cut open
echo 1 > /sys/class/gpio/gpio26/value   # IR-cut motor
sleep 1
echo 0 > /sys/class/gpio/gpio26/value   # Stop motor

# Switch back to day mode
echo 0 > /sys/class/gpio/gpio49/value   # IR LED off
echo 1 > /sys/class/gpio/gpio25/value   # IR-cut close
sleep 1
echo 0 > /sys/class/gpio/gpio25/value   # Stop motor
```

---

## Useful Debug Commands

```bash
# System information
cat /proc/cpuinfo
cat /proc/meminfo
free -m
df -h
uptime

# Boot log
dmesg

# Module list
lsmod

# Process list
ps aux

# Flash partitions
cat /proc/mtd

# GPIO status
cat /sys/kernel/debug/gpio

# Network interfaces
ifconfig -a
iwconfig
route -n

# RTSP server log
tail -f /var/log/rtsp_server.log
```

## Getting Help

If you're stuck:
1. Check the serial console output (UART at 115200 baud)
2. Review `/var/log/rtsp_server.log`
3. Run `dmesg` to check kernel messages
4. Verify your hardware matches the [Hardware Guide](hardware_guide.md)
