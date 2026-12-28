#!/usr/bin/env bash

# After a failed HW CI run: attach to the ECU over SWD without resetting it, halt it, and print where it is and why.
# Tells a hung or faulted ECU (one that went silent on USB) apart from a plain test failure, and points at the code.
#
# - halted already: "target halted due to breakpoint" is a fault handler's BKPT, since OpenOCD leaves
#   DHCSR.C_DEBUGEN set after flashing (README.md, gotchas)
# - CFSR/HFSR non-zero: a fault, with MMFAR/BFAR the faulting address where valid
# - ICSR VECTACTIVE: the exception being handled (0 = thread mode)
# - otherwise PC/LR show what it's stuck in, and the words at MSP/PSP hold a stacked exception frame
#   (r0 r1 r2 r3 r12 lr pc xpsr) when it's in an exception
#
# It also saves every RAM region as core_dump/<address>.bin: with the matching ELF that's a core dump, readable in
# gdb through a post-mortem tool such as CrashDebug (every thread's stack, every variable).
#
# Usage, from the firmware directory: dump_core_state.sh <openocd-config> [elf]

OPENOCD_CFG=$1
ELF=${2:-build/fome.elf}

# Never fail the job any further: this only adds information
set -u

# RAM regions, as "address size", and the clocks to turn on first so they read back (after a reset the H7 has
# SRAM1-3 and backup SRAM clocked off, and reads them as zero; the backup SRAM holds the firmware's fault record)
case "$OPENOCD_CFG" in
*atlas*)
	# H7: DTCM, AXI SRAM, SRAM1-3, SRAM4, backup SRAM
	REGIONS="0x20000000 0x20000 0x24000000 0x80000 0x30000000 0x48000 0x38000000 0x10000 0x38800000 0x1000"
	# RCC_AHB2ENR SRAM1-3EN, RCC_AHB4ENR BKPRAMEN
	CLOCKS=(-c "mmw 0x580244DC 0xE0000000 0" -c "mmw 0x580244E0 0x10000000 0")
	BKPSRAM=0x38800000
	# Where it boots from: FLASH_BOOT_CURR's low half is BOOT_ADD0 >> 16 (0x0800 for the bootloader)
	EXTRA=(-c "echo {FLASH_BOOT_CURR:}" -c "mdw 0x52002040")
	;;
*proteus_f7*)
	# F76x: DTCM and SRAM1-2 (contiguous), backup SRAM
	REGIONS="0x20000000 0x80000 0x40024000 0x1000"
	# RCC_AHB1ENR BKPSRAMEN
	CLOCKS=(-c "mmw 0x40023830 0x00040000 0")
	BKPSRAM=0x40024000
	# Where it boots from: FLASH_OPTCR1's low half is BOOT_ADD0 >> 14 (0x2000 for the bootloader)
	EXTRA=(-c "echo {FLASH_OPTCR1:}" -c "mdw 0x40023C18")
	;;
*)
	# F42x: SRAM1-3, CCM, backup SRAM
	REGIONS="0x20000000 0x30000 0x10000000 0x10000 0x40024000 0x1000"
	# RCC_AHB1ENR BKPSRAMEN
	CLOCKS=(-c "mmw 0x40023830 0x00040000 0")
	BKPSRAM=0x40024000
	EXTRA=()
	;;
esac

mkdir -p core_dump
DUMPS=()
set -- $REGIONS
while [ $# -ge 2 ]; do
	# catch: a region that won't read (an unclocked H7 RAM bank) mustn't stop the rest
	DUMPS+=(-c "catch {dump_image core_dump/$1.bin $1 $2}")
	shift 2
done

echo "=== ECU core state after the failure"
# Override the config's reset_config: Proteus F7's connects with reset held, which would lose the state we're after
openocd -f "$OPENOCD_CFG" -c "reset_config none separate connect_deassert_srst" -c "gdb_port disabled" -c "tcl_port disabled" -c "telnet_port disabled" \
	-c init \
	-c "halt 1000" \
	-c "reg pc" -c "reg lr" -c "reg sp" -c "reg msp" -c "reg psp" -c "reg xPSR" \
	-c "echo {CFSR HFSR DFSR MMFAR BFAR:}" -c "mdw 0xE000ED28 5" \
	-c "echo {ICSR (VECTACTIVE is the low 9 bits):}" -c "mdw 0xE000ED04" \
	-c "echo {DHCSR:}" -c "mdw 0xE000EDF0" \
	-c "echo {Stack at MSP:}" -c 'catch {mdw [lindex [reg msp] 2] 16} out; echo $out' \
	-c "echo {Stack at PSP:}" -c 'catch {mdw [lindex [reg psp] 2] 16} out; echo $out' \
	"${CLOCKS[@]}" \
	"${EXTRA[@]}" \
	-c "echo {Backup SRAM, the firmware's fault record:}" -c "catch {mdw $BKPSRAM 64} out; echo \$out" \
	"${DUMPS[@]}" \
	-c "resume" \
	-c "shutdown" 2>&1 | tee core_state.txt
cp core_state.txt core_dump/
[ -f "$ELF" ] && cp "$ELF" core_dump/

if [ ! -f "$ELF" ]; then
	echo "No $ELF to resolve addresses with"
	exit 0
fi

ADDR2LINE="$(make -s print-arm-toolchain 2>/dev/null | tail -1)addr2line"
if [ ! -x "$ADDR2LINE" ]; then
	echo "No addr2line at $ADDR2LINE"
	exit 0
fi

# Every address in flash printed above: registers (0x0801abcd or 0x801abcd) and memory words (0801abcd)
echo "=== Addresses in flash, resolved against $ELF"
grep -oE '\b(0x0?8[0-9a-fA-F]{6}|08[0-9a-fA-F]{6})\b' core_state.txt | sed -E 's/^(0x)?0?/0x0/' | sort -u | while read -r address; do
	echo "$address: $("$ADDR2LINE" -f -C -p -e "$ELF" "$address")"
done
exit 0
