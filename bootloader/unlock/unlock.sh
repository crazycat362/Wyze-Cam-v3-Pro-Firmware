#!/bin/bash
# ============================================================================
# unlock.sh — Main bootloader unlock orchestrator for Ingenic T31
# ============================================================================
# Unlocks the bootloader on T31-based cameras by replacing the stock U-Boot
# with a custom version that allows full control (serial console, SD card boot,
# TFTP, custom boot commands).
#
# Supports two unlock methods:
#   1. SD Card Boot (no UART required) — Force SD card boot by shorting
#      SPI flash CLK pin, then flash custom U-Boot from SD card
#   2. UART Method — Connect via serial, interrupt autoboot, flash from
#      U-Boot console using sf/mw commands
#
# Usage: ./unlock.sh <method> [options]
#   method: sdcard | uart
# ============================================================================

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_ROOT="$(cd "${SCRIPT_DIR}/../.." && pwd)"

# Colors
RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
BLUE='\033[0;34m'
CYAN='\033[0;36m'
BOLD='\033[1m'
NC='\033[0m'

# ── Output Helpers ─────────────────────────────────────────────────────────

print_banner() {
    echo -e "${CYAN}"
    echo "╔═══════════════════════════════════════════════════════════════╗"
    echo "║            Ingenic T31 Bootloader Unlock Tool                ║"
    echo "║                                                              ║"
    echo "║   ⚡ Unlock your camera. Own your hardware. ⚡               ║"
    echo "╚═══════════════════════════════════════════════════════════════╝"
    echo -e "${NC}"
}

log_info()  { echo -e "${GREEN}[INFO]${NC}  $*"; }
log_warn()  { echo -e "${YELLOW}[WARN]${NC}  $*"; }
log_error() { echo -e "${RED}[ERROR]${NC} $*"; }
log_step()  { echo -e "${BLUE}[STEP]${NC}  $*"; }

# ── SD Card Unlock Method ─────────────────────────────────────────────────

print_sdcard_instructions() {
    echo -e "${BOLD}${CYAN}"
    echo "═══════════════════════════════════════════════════════════════"
    echo "  SD CARD UNLOCK METHOD"
    echo "═══════════════════════════════════════════════════════════════"
    echo -e "${NC}"
    echo ""
    echo "This method exploits the T31's boot fallback mechanism."
    echo "When SPI flash is unavailable, the SoC boots from the SD card."
    echo ""
    echo -e "${BOLD}How it works:${NC}"
    echo ""
    echo "  1. We prepare an SD card with a custom U-Boot"
    echo "  2. You short the SPI flash CLK pin (or cover pin 5 of the"
    echo "     flash chip with tape) to prevent flash read"
    echo "  3. The T31 fails to read SPI flash and falls back to SD card"
    echo "  4. Custom U-Boot boots from SD card"
    echo "  5. From U-Boot, we flash the new bootloader to SPI flash"
    echo ""
    echo -e "${YELLOW}Required hardware:${NC}"
    echo "  • MicroSD card (≥ 256MB)"
    echo "  • Tweezers or fine wire (for shorting SPI flash CLK)"
    echo "  • Steady hands!"
    echo ""
    echo -e "${YELLOW}Optional but recommended:${NC}"
    echo "  • USB-to-UART adapter (to see boot output)"
    echo "  • Magnifying glass (SPI flash pins are tiny)"
    echo ""
}

sdcard_unlock() {
    local device="${1:-}"
    local variant="${2:-t31x}"

    print_sdcard_instructions

    if [[ -z "$device" ]]; then
        echo "Available block devices:"
        lsblk -o NAME,SIZE,TYPE,MOUNTPOINT | grep -E "disk|part"
        echo ""
        read -rp "Enter SD card device (e.g., /dev/sdb): " device
    fi

    # Step 1: Prepare the SD card
    log_step "Step 1: Preparing SD card..."
    bash "${SCRIPT_DIR}/prepare_sdcard.sh" "$device" "$variant"

    # Step 2: Print physical instructions
    echo ""
    echo -e "${BOLD}${CYAN}"
    echo "═══════════════════════════════════════════════════════════════"
    echo "  PHYSICAL STEPS — READ CAREFULLY"
    echo "═══════════════════════════════════════════════════════════════"
    echo -e "${NC}"
    echo ""
    echo -e "${BOLD}Step 2: Identify the SPI flash chip${NC}"
    echo "  • Open the camera case (usually clips, no screws)"
    echo "  • Locate the small 8-pin SPI flash chip (usually Winbond"
    echo "    W25Q128 or GigaDevice GD25Q128)"
    echo "  • It's a small SOIC-8 package, about 5mm × 4mm"
    echo ""
    echo -e "${BOLD}Step 3: Prepare to short the CLK pin${NC}"
    echo ""
    echo "  SPI Flash Pinout (SOIC-8, top view, dot = pin 1):"
    echo ""
    echo "     ┌────────────┐"
    echo "  1 ●│ CS    VCC  │ 8"
    echo "  2  │ DO    HOLD │ 7"
    echo "  3  │ WP    CLK  │ 6  ← SHORT THIS TO GND"
    echo "  4  │ GND   DI   │ 5"
    echo "     └────────────┘"
    echo ""
    echo "  Method A: Short pin 6 (CLK) to pin 4 (GND) with tweezers"
    echo "  Method B: Place a tiny piece of tape over pin 5 (DI) and"
    echo "            pin 6 (CLK) before powering on"
    echo ""
    echo -e "${BOLD}Step 4: Boot from SD card${NC}"
    echo "  1. Insert the prepared SD card"
    echo "  2. While shorting CLK to GND, power on the camera"
    echo "  3. Hold the short for about 1 second after power on"
    echo "  4. Release the short — U-Boot should now boot from SD card"
    echo ""
    echo -e "${BOLD}Step 5: Connect UART (optional but recommended)${NC}"
    echo "  • Connect USB-to-UART adapter at 115200 baud, 3.3V"
    echo "  • You should see U-Boot output on the serial console"
    echo ""

    # Wait for user
    echo -e "${YELLOW}Press ENTER once you have booted from the SD card...${NC}"
    read -r

    # Step 3: Flash U-Boot to SPI
    echo ""
    log_step "Step 6: Flash custom U-Boot to SPI flash"
    echo ""
    echo "Now we'll flash the custom U-Boot to the camera's SPI flash."
    echo "This replaces the stock bootloader."
    echo ""
    echo -e "${RED}⚠️  This is the point of no return!${NC}"
    echo -e "${RED}⚠️  Make sure you have a backup (the SD card installer${NC}"
    echo -e "${RED}⚠️  creates one automatically during installation).${NC}"
    echo ""
    read -rp "Type 'FLASH' to proceed: " confirm
    if [[ "$confirm" != "FLASH" ]]; then
        log_info "Aborted by user"
        exit 0
    fi

    echo ""
    echo "If you have a UART connection, run these commands in U-Boot:"
    echo ""
    echo -e "${CYAN}  # Initialize SPI flash${NC}"
    echo -e "${BOLD}  sf probe 0${NC}"
    echo ""
    echo -e "${CYAN}  # Backup current bootloader to DRAM (just in case)${NC}"
    echo -e "${BOLD}  sf read 0x80000000 0x0 0x40000${NC}"
    echo ""
    echo -e "${CYAN}  # Load new U-Boot from SD card${NC}"
    echo -e "${BOLD}  mmc read 0x80600000 0x2 0x200${NC}"
    echo ""
    echo -e "${CYAN}  # OR load from FAT filesystem on SD card${NC}"
    echo -e "${BOLD}  fatload mmc 0 0x80600000 firmware/u-boot-with-spl.bin${NC}"
    echo ""
    echo -e "${CYAN}  # Erase bootloader area${NC}"
    echo -e "${BOLD}  sf erase 0x0 0x40000${NC}"
    echo ""
    echo -e "${CYAN}  # Write new U-Boot${NC}"
    echo -e "${BOLD}  sf write 0x80600000 0x0 \${filesize}${NC}"
    echo ""
    echo -e "${CYAN}  # Verify${NC}"
    echo -e "${BOLD}  sf read 0x80800000 0x0 0x40000${NC}"
    echo -e "${BOLD}  cmp 0x80600000 0x80800000 0x40000${NC}"
    echo ""
    echo -e "${CYAN}  # Reset to boot with new U-Boot${NC}"
    echo -e "${BOLD}  reset${NC}"
    echo ""

    log_info "After flashing, remove the SD card and power cycle."
    log_info "The camera should now boot with the custom U-Boot."
    log_info "You can access U-Boot console via UART at 115200 baud."
}

# ── UART Unlock Method ────────────────────────────────────────────────────

uart_unlock() {
    local port="${1:-}"
    local variant="${2:-t31x}"
    local uboot_bin

    echo -e "${BOLD}${CYAN}"
    echo "═══════════════════════════════════════════════════════════════"
    echo "  UART UNLOCK METHOD"
    echo "═══════════════════════════════════════════════════════════════"
    echo -e "${NC}"
    echo ""
    echo "This method uses the serial UART connection to interact with"
    echo "U-Boot directly. You need to interrupt the autoboot sequence"
    echo "by pressing a key during startup."
    echo ""

    if [[ -z "$port" ]]; then
        echo "Available serial ports:"
        ls -la /dev/ttyUSB* /dev/ttyACM* 2>/dev/null || echo "  No USB serial ports found"
        echo ""
        read -rp "Enter serial port (e.g., /dev/ttyUSB0): " port
    fi

    # Validate port
    if [[ ! -c "$port" ]]; then
        log_error "Serial port '$port' not found"
        exit 1
    fi

    # Step 1: Backup first
    log_step "Step 1: Backing up stock firmware..."
    echo ""
    read -rp "Backup stock firmware first? (recommended) [Y/n]: " do_backup
    if [[ "${do_backup,,}" != "n" ]]; then
        bash "${SCRIPT_DIR}/backup_flash.sh" "$port"
    fi

    # Step 2: Provide interactive instructions
    echo ""
    log_step "Step 2: Unlock via U-Boot console"
    echo ""
    echo "Connect to the serial console with:"
    echo ""
    echo -e "${BOLD}  picocom -b 115200 $port${NC}"
    echo ""
    echo "Then:"
    echo "  1. Power on the camera"
    echo "  2. Quickly press any key to interrupt autoboot"
    echo "  3. You should see the U-Boot '=> ' prompt"
    echo ""
    echo "Useful U-Boot commands:"
    echo ""
    echo -e "  ${CYAN}printenv${NC}         — Show all environment variables"
    echo -e "  ${CYAN}setenv bootdelay 5${NC} — Set boot delay to 5 seconds"
    echo -e "  ${CYAN}saveenv${NC}          — Save environment to flash"
    echo -e "  ${CYAN}sf probe 0${NC}       — Initialize SPI flash"
    echo -e "  ${CYAN}help${NC}             — Show available commands"
    echo ""

    # Step 3: Offer automated flash via expect
    echo ""
    read -rp "Attempt automated U-Boot unlock via serial? [y/N]: " auto_unlock
    if [[ "${auto_unlock,,}" == "y" ]]; then
        automated_uart_unlock "$port" "$variant"
    fi
}

automated_uart_unlock() {
    local port="$1"
    local variant="$2"

    log_step "Starting automated UART unlock..."
    log_warn "Power cycle the camera NOW and wait..."

    expect << EXPECT_EOF
        set timeout 30

        system "stty -F $port 115200 cs8 -parenb -cstopb raw"
        spawn -open [open $port r+]

        # Wait for U-Boot and interrupt autoboot
        expect {
            -re "Hit any key to stop autoboot" {
                send "\r"
                puts "Autoboot interrupted!"
            }
            -re "autoboot" {
                send "\r"
            }
            timeout {
                puts "Timeout waiting for U-Boot. Make sure UART is connected and camera is powering on."
                exit 1
            }
        }

        # Wait for U-Boot prompt
        expect {
            "=> " { }
            "U-Boot> " { }
            timeout {
                puts "Did not get U-Boot prompt"
                exit 1
            }
        }

        puts "\n=== U-Boot console access achieved! ==="

        # Enable boot delay for future access
        send "setenv bootdelay 3\r"
        expect "=> "

        # Remove any boot restrictions
        send "setenv bootcmd 'sf probe 0; sf read 0x80600000 0x40000 0x200000; bootm 0x80600000'\r"
        expect "=> "

        # Enable serial console in Linux
        send "setenv bootargs 'console=ttyS1,115200n8 mem=64M@0x0 rmem=64M@0x4000000 root=/dev/mtdblock2 rootfstype=squashfs init=/init'\r"
        expect "=> "

        # Save environment
        send "saveenv\r"
        expect {
            "done" { puts "Environment saved!" }
            "=> " { }
            timeout { puts "Save timeout" }
        }

        puts "\n=== Bootloader unlocked! ==="
        puts "You now have persistent U-Boot console access."
        puts "Boot delay set to 3 seconds for future interrupts."

        # Return to interactive mode
        interact
EXPECT_EOF
}

# ── Main ───────────────────────────────────────────────────────────────────

print_usage() {
    echo "Usage: $0 <method> [options]"
    echo ""
    echo "Methods:"
    echo "  sdcard <device> [variant]  — SD card boot unlock"
    echo "  uart <port> [variant]      — UART serial unlock"
    echo "  help                       — Show this help"
    echo ""
    echo "Variants:"
    echo "  t31n   — Ingenic T31N"
    echo "  t31l   — Ingenic T31L"
    echo "  t31x   — Ingenic T31X (default, Wyze Cam v3/v3 Pro)"
    echo "  t31zx  — Ingenic T31ZX"
    echo ""
    echo "Examples:"
    echo "  sudo $0 sdcard /dev/sdb"
    echo "  sudo $0 sdcard /dev/sdb t31n"
    echo "  $0 uart /dev/ttyUSB0"
    echo "  $0 uart /dev/ttyUSB0 t31zx"
}

main() {
    print_banner

    if [[ $# -lt 1 ]]; then
        print_usage
        exit 1
    fi

    local method="$1"
    shift

    case "$method" in
        sdcard)
            sdcard_unlock "$@"
            ;;
        uart)
            uart_unlock "$@"
            ;;
        help|--help|-h)
            print_usage
            ;;
        *)
            log_error "Unknown method: $method"
            print_usage
            exit 1
            ;;
    esac
}

main "$@"
