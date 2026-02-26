#!/bin/bash
# ============================================================================
# backup_flash.sh — Full SPI flash backup utility for Ingenic T31
# ============================================================================
# Backs up the entire SPI flash contents via UART serial connection.
# Communicates with U-Boot running on the camera to read flash memory
# and transfer it to the host computer.
#
# Usage: ./backup_flash.sh <serial_port> [output_dir]
#   serial_port — UART device (e.g., /dev/ttyUSB0, COM3)
#   output_dir  — Directory to save backup files (default: ./backup_YYYYMMDD)
#
# Prerequisites:
#   - Camera must be at U-Boot prompt (interrupt autoboot)
#   - UART connected at 115200 baud, 3.3V TTL
#   - picocom or minicom installed
# ============================================================================

set -euo pipefail

# ── Configuration ──────────────────────────────────────────────────────────

BAUD_RATE=115200
FLASH_SIZE_HEX="0x1000000"  # 16MB default (SPI NOR)
FLASH_SIZE_DEC=16777216

# Standard T31 flash partition layout (16MB SPI NOR)
declare -A PARTITIONS=(
    ["bootloader"]="0x000000:0x040000"     # 256KB  — U-Boot
    ["kernel"]="0x040000:0x200000"          # 1.75MB — Linux kernel
    ["rootfs"]="0x240000:0x380000"          # 3.5MB  — Root filesystem
    ["appfs"]="0x5C0000:0x280000"           # 2.5MB  — Application partition
    ["config"]="0x840000:0x7C0000"          # 7.75MB — Configuration/data
)

# 8MB SPI NOR layout alternative
declare -A PARTITIONS_8M=(
    ["bootloader"]="0x000000:0x040000"     # 256KB
    ["kernel"]="0x040000:0x200000"          # 2MB
    ["rootfs"]="0x240000:0x2F0000"          # 3MB
    ["config"]="0x530000:0x2D0000"          # 2.8MB
)

# Colors
RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
BLUE='\033[0;34m'
CYAN='\033[0;36m'
NC='\033[0m'

# ── Functions ──────────────────────────────────────────────────────────────

print_banner() {
    echo -e "${CYAN}"
    echo "╔═══════════════════════════════════════════════════════════╗"
    echo "║           Ingenic T31 SPI Flash Backup Utility           ║"
    echo "╚═══════════════════════════════════════════════════════════╝"
    echo -e "${NC}"
}

log_info()  { echo -e "${GREEN}[INFO]${NC}  $*"; }
log_warn()  { echo -e "${YELLOW}[WARN]${NC}  $*"; }
log_error() { echo -e "${RED}[ERROR]${NC} $*"; }
log_step()  { echo -e "${BLUE}[STEP]${NC}  $*"; }

check_dependencies() {
    local missing=()

    # Check for serial communication tool
    if command -v picocom &>/dev/null; then
        SERIAL_TOOL="picocom"
    elif command -v minicom &>/dev/null; then
        SERIAL_TOOL="minicom"
    elif command -v screen &>/dev/null; then
        SERIAL_TOOL="screen"
    else
        missing+=("picocom (or minicom/screen)")
    fi

    # Check for expect (for automated serial commands)
    if ! command -v expect &>/dev/null; then
        missing+=("expect")
    fi

    if ! command -v xxd &>/dev/null; then
        missing+=("xxd")
    fi

    if [[ ${#missing[@]} -gt 0 ]]; then
        log_error "Missing dependencies: ${missing[*]}"
        log_info "Install with: sudo apt install picocom expect xxd"
        exit 1
    fi

    log_info "Using serial tool: $SERIAL_TOOL"
}

validate_serial_port() {
    local port="$1"

    if [[ ! -c "$port" ]]; then
        log_error "Serial port '$port' does not exist or is not a character device"
        log_info "Available serial ports:"
        ls -la /dev/ttyUSB* /dev/ttyACM* /dev/ttyS* 2>/dev/null || echo "  No serial ports found"
        exit 1
    fi

    # Check if port is in use
    if fuser "$port" &>/dev/null; then
        log_warn "Serial port $port appears to be in use by another process"
        read -rp "Continue anyway? (y/n): " confirm
        [[ "$confirm" != "y" ]] && exit 0
    fi
}

detect_flash_size() {
    local port="$1"

    log_step "Detecting flash size..."

    # Send SF probe command to U-Boot and parse output
    local response
    response=$(expect -c "
        set timeout 5
        spawn -open [open $port r+]
        # Configure serial
        system \"stty -F $port $BAUD_RATE cs8 -parenb -cstopb raw\"

        # Send newline to get prompt
        send \"\r\"
        expect {
            \"=>\" { }
            \"U-Boot>\" { }
            timeout { puts \"TIMEOUT\"; exit 1 }
        }

        # Probe SPI flash
        send \"sf probe 0\r\"
        expect {
            -re \"SF: Detected (.+) with\" {
                puts \"FLASH_DETECTED: \$expect_out(1,string)\"
            }
            timeout { puts \"PROBE_TIMEOUT\"; exit 1 }
        }
        expect \"=>\"

        # Get flash ID
        send \"sf read 0x80000000 0x0 0x1\r\"
        expect \"=>\"
    " 2>/dev/null)

    if echo "$response" | grep -q "FLASH_DETECTED"; then
        local flash_name
        flash_name=$(echo "$response" | grep "FLASH_DETECTED" | cut -d: -f2 | tr -d ' ')
        log_info "Detected flash: $flash_name"

        # Determine size based on chip name
        case "$flash_name" in
            *"w25q128"*|*"gd25q128"*|*"mx25l128"*)
                FLASH_SIZE_HEX="0x1000000"
                FLASH_SIZE_DEC=16777216
                log_info "Flash size: 16MB"
                ;;
            *"w25q64"*|*"gd25q64"*|*"mx25l64"*)
                FLASH_SIZE_HEX="0x800000"
                FLASH_SIZE_DEC=8388608
                log_info "Flash size: 8MB"
                ;;
            *"w25q32"*|*"gd25q32"*)
                FLASH_SIZE_HEX="0x400000"
                FLASH_SIZE_DEC=4194304
                log_info "Flash size: 4MB"
                ;;
            *)
                log_warn "Unknown flash chip, assuming 16MB"
                ;;
        esac
    else
        log_warn "Could not auto-detect flash. Assuming 16MB SPI NOR"
    fi
}

backup_full_flash() {
    local port="$1"
    local output_dir="$2"
    local block_size=65536  # 64KB blocks
    local num_blocks=$((FLASH_SIZE_DEC / block_size))
    local output_file="${output_dir}/full_flash.bin"

    log_step "Backing up full flash (${FLASH_SIZE_DEC} bytes in ${num_blocks} blocks)..."
    log_info "Output: ${output_file}"

    # Use expect to send U-Boot commands and capture output
    # Strategy: Read flash to DRAM, then dump DRAM via md command
    expect << EXPECT_EOF > /dev/null 2>&1 &
        set timeout 30
        log_file -noappend "${output_dir}/serial.log"
        spawn -open [open $port r+]
        system "stty -F $port $BAUD_RATE cs8 -parenb -cstopb raw"

        # Initialize SPI flash
        send "\r"
        expect "=>"
        send "sf probe 0\r"
        expect "=>"

        # Read entire flash to DRAM
        send "sf read 0x80000000 0x0 ${FLASH_SIZE_HEX}\r"
        expect {
            "=>" { }
            timeout {
                puts "Flash read timeout"
                exit 1
            }
        }

        # Dump DRAM contents via memory dump
        # We use 'md.b' command to dump bytes
        set offset 0
        set chunk_size 0x1000  ;# 4KB per dump command

        while {\$offset < $FLASH_SIZE_DEC} {
            set hex_offset [format "0x%x" [expr {0x80000000 + \$offset}]]
            send "md.b \$hex_offset \$chunk_size\r"
            expect "=>"
            incr offset [expr {0x1000}]

            # Progress indication
            if {[expr {\$offset % 0x10000}] == 0} {
                set pct [expr {\$offset * 100 / $FLASH_SIZE_DEC}]
                puts "\rProgress: \$pct%"
            }
        }

        puts "\nDump complete"
EXPECT_EOF

    local expect_pid=$!

    # Parse the serial log to extract binary data
    wait $expect_pid 2>/dev/null || true

    if [[ -f "${output_dir}/serial.log" ]]; then
        log_info "Parsing flash dump from serial log..."
        parse_memory_dump "${output_dir}/serial.log" "$output_file"
    fi

    # Verify
    local actual_size
    actual_size=$(stat -c %s "$output_file" 2>/dev/null || echo 0)
    if [[ "$actual_size" -eq "$FLASH_SIZE_DEC" ]]; then
        log_info "✅ Full flash backup complete: ${output_file} (${actual_size} bytes)"
    else
        log_warn "Backup size mismatch: expected ${FLASH_SIZE_DEC}, got ${actual_size}"
        log_warn "Backup may be incomplete. Verify manually."
    fi
}

backup_via_mtd() {
    local port="$1"
    local output_dir="$2"

    log_step "Attempting MTD-based backup (if Linux is running)..."

    # This method works if the camera is already booted into Linux
    # (either stock or custom firmware)
    expect << EXPECT_EOF
        set timeout 10
        spawn -open [open $port r+]
        system "stty -F $port $BAUD_RATE cs8 -parenb -cstopb raw"

        send "\r"
        expect {
            "# " {
                # We're in Linux shell
                send "cat /proc/mtd\r"
                expect "# "

                # Dump each MTD partition
                send "dd if=/dev/mtd0 of=/tmp/bootloader.bin bs=65536\r"
                expect "# "
                send "dd if=/dev/mtd1 of=/tmp/kernel.bin bs=65536\r"
                expect "# "
                send "dd if=/dev/mtd2 of=/tmp/rootfs.bin bs=65536\r"
                expect "# "
                send "dd if=/dev/mtd3 of=/tmp/config.bin bs=65536\r"
                expect "# "

                puts "MTD backup complete on device"
                puts "Transfer files via: scp root@<camera_ip>:/tmp/*.bin ${output_dir}/"
            }
            "=>" {
                puts "Device is at U-Boot prompt, not Linux. Use full flash dump method."
            }
            timeout {
                puts "No response from serial port"
            }
        }
EXPECT_EOF
}

parse_memory_dump() {
    local log_file="$1"
    local output_file="$2"

    # Parse U-Boot 'md.b' output format:
    # 80000000: 4d 53 54 41 52 20 20 20    MSTAR
    python3 - "$log_file" "$output_file" << 'PYTHON_EOF' 2>/dev/null || {
        # Fallback to shell-based parsing
        log_warn "Python3 not available, using shell parser (slower)"
        grep -E '^[0-9a-f]{8}:' "$log_file" | \
            awk '{for(i=2;i<=NF&&i<=17;i++) printf "%s", $i; printf "\n"}' | \
            sed 's/[^0-9a-fA-F]//g' | \
            xxd -r -p > "$output_file"
    }
import sys
import re

log_path = sys.argv[1]
out_path = sys.argv[2]

data = bytearray()
with open(log_path, 'r', errors='ignore') as f:
    for line in f:
        # Match U-Boot md.b output lines
        match = re.match(r'^([0-9a-f]{8}):\s+((?:[0-9a-f]{2}\s+)+)', line.strip(), re.IGNORECASE)
        if match:
            hex_bytes = match.group(2).strip().split()
            for hb in hex_bytes:
                try:
                    data.append(int(hb, 16))
                except ValueError:
                    pass

with open(out_path, 'wb') as f:
    f.write(data)

print(f"Extracted {len(data)} bytes")
PYTHON_EOF
}

generate_checksums() {
    local output_dir="$1"

    log_step "Generating checksums..."

    local checksum_file="${output_dir}/checksums.sha256"
    : > "$checksum_file"

    for bin_file in "${output_dir}"/*.bin; do
        if [[ -f "$bin_file" ]]; then
            sha256sum "$bin_file" >> "$checksum_file"
            log_info "SHA256: $(basename "$bin_file") → $(sha256sum "$bin_file" | awk '{print $1}')"
        fi
    done

    log_info "Checksums saved to: ${checksum_file}"
}

create_restore_archive() {
    local output_dir="$1"

    log_step "Creating restore archive..."

    local archive="${output_dir}/stock_firmware_backup.tar.gz"
    tar -czf "$archive" -C "$output_dir" \
        --exclude="*.tar.gz" \
        --exclude="serial.log" \
        .

    log_info "Restore archive: ${archive}"
    log_info "Archive size: $(du -h "$archive" | awk '{print $1}')"
}

print_success() {
    local output_dir="$1"

    echo ""
    echo -e "${GREEN}╔═══════════════════════════════════════════════════════════╗${NC}"
    echo -e "${GREEN}║               Flash Backup Complete!                      ║${NC}"
    echo -e "${GREEN}╠═══════════════════════════════════════════════════════════╣${NC}"
    echo -e "${GREEN}║                                                           ║${NC}"
    echo -e "${GREEN}║  Backup saved to: ${output_dir}${NC}"
    echo -e "${GREEN}║                                                           ║${NC}"
    echo -e "${GREEN}║  Files:                                                   ║${NC}"
    for f in "${output_dir}"/*.bin; do
        local fname=$(basename "$f")
        local fsize=$(du -h "$f" | awk '{print $1}')
        echo -e "${GREEN}║    ${fname} (${fsize})${NC}"
    done
    echo -e "${GREEN}║                                                           ║${NC}"
    echo -e "${GREEN}║  KEEP THIS BACKUP SAFE! You will need it to              ║${NC}"
    echo -e "${GREEN}║  restore stock firmware if needed.                        ║${NC}"
    echo -e "${GREEN}║                                                           ║${NC}"
    echo -e "${GREEN}╚═══════════════════════════════════════════════════════════╝${NC}"
}

# ── Main ───────────────────────────────────────────────────────────────────

main() {
    print_banner

    if [[ $# -lt 1 ]]; then
        echo "Usage: $0 <serial_port> [output_dir]"
        echo ""
        echo "  serial_port — UART device (e.g., /dev/ttyUSB0)"
        echo "  output_dir  — Backup output directory (default: ./backup_YYYYMMDD)"
        echo ""
        echo "Examples:"
        echo "  $0 /dev/ttyUSB0"
        echo "  $0 /dev/ttyUSB0 ./my_backup"
        echo ""
        echo "The camera must be at U-Boot prompt or Linux shell."
        echo "Connect UART at 115200 baud (3.3V TTL) before running."
        exit 1
    fi

    local port="$1"
    local output_dir="${2:-./backup_$(date +%Y%m%d_%H%M%S)}"

    check_dependencies
    validate_serial_port "$port"

    # Create output directory
    mkdir -p "$output_dir"
    log_info "Backup directory: ${output_dir}"

    # Detect flash
    detect_flash_size "$port"

    # Perform backup
    backup_full_flash "$port" "$output_dir"

    # Generate verification data
    generate_checksums "$output_dir"
    create_restore_archive "$output_dir"

    print_success "$output_dir"
}

main "$@"
