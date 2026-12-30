#!/bin/bash
# Symbols of a firmware for layout.cpp: address, size, name (hex, sorted). Usage: syms.sh <elf>
riscv-none-elf-nm -n -S --defined-only "$1" | awk 'NF==4 && $3 ~ /[tTwW]/ {print $1,$2,$4}'
