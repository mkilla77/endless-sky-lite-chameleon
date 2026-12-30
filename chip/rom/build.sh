#!/bin/bash
# Boot ROM: boot.S and card.c -> rom.hex (runs in the work container). Loads from low addresses go to the SDRAM, so the ROM may hold nothing but code.
set -e; cd "$(dirname "$0")"; P=${P:-riscv-none-elf-}; F="-march=rv32imc_zicsr_zifencei -mabi=ilp32 -Os -ffreestanding -nostdlib -fno-tree-loop-distribute-patterns -fno-jump-tables -fno-tree-switch-conversion -Wl,--no-relax-gp -Wall -Wextra -Wno-misleading-indentation"
${P}gcc $F -Wl,-Ttext=0 -Wl,--build-id=none -o /tmp/boot.elf boot.S card.c -lgcc
if ${P}objdump -h /tmp/boot.elf | grep -E "\.(s?rodata|s?data|s?bss)"; then echo "the boot program has data"; exit 1; fi
${P}objcopy -O binary /tmp/boot.elf /tmp/boot.bin; python3 mkrom.py /tmp/boot.bin rom.hex
