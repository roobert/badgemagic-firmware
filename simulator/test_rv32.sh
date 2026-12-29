#!/bin/sh
# From the firmware root, after make b1144c.
set -eu
dir=build/b1144c
cat > "$dir/test.ld" <<'LDSCRIPT'
ENTRY(_start)
SECTIONS {
 . = 0x80000000;
 .text : { *(.start) *(.text*) *(.rodata*) *(.srodata*) }
 .data : { *(.data*) *(.sdata*) }
 .bss : { *(.bss*) *(.sbss*) *(COMMON) }
}
LDSCRIPT
"${PREFIX:-riscv-none-embed-}gcc" -march=rv32imac -mabi=ilp32 -Os -nostartfiles -msmall-data-limit=0 \
    -Wl,--no-relax -T "$dir/test.ld" simulator/sc_rv32.c "$dir/src/ble/sc.o" -lc -lgcc -lnosys -o "$dir/sc-test.elf"
echo 'RV32 provider stack watermark in bytes'
python3 - "$dir/sc-test.elf" <<'PY'
import subprocess, sys
subprocess.run(["qemu-system-riscv32", "-machine", "virt", "-bios", "none", "-nographic",
                "-monitor", "none", "-kernel", sys.argv[1]], timeout=15, check=True)
PY
