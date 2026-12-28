#!/bin/bash

export GCC="i686-elf-gcc"
export GAS="i686-elf-as"
export LD="i686-elf-ld"
export OBJCOPY="i686-elf-objcopy"
export CFLAGS="-ffreestanding -O2 -Wall -Wextra -fno-exceptions -fno-common -mgeneral-regs-only -nostdlib -fno-pic -fno-PIC -fno-strict-aliasing"
export CPPFLAGS="-ffreestanding -O2 -Wall -Wextra -fno-exceptions -fno-rtti -fno-common -mgeneral-regs-only -nostdlib -g -fno-pic -fno-PIC -fno-strict-aliasing"

c_files="font gui terminal interrupts events tasks ata memory fat bmp elf paging windowmgr window draw lib/string api windowobj window_term window_settings window_popup cboot fs time futex shared pci msg ksync kobj dma timer fpu vmem bcache debug"
o_files="o/start_32.o o/main.o o/cmain.o o/gui.o o/terminal.o o/irq.o o/interrupts.o o/events.o o/tasks.o o/ata.o o/memory.o o/fat.o o/bmp.o o/elf.o o/paging.o o/windowmgr.o o/window.o o/font.o o/draw.o o/lib/string.o o/api.o o/windowobj.o o/window_term.o o/window_settings.o o/window_popup.o o/fs.o o/time.o o/futex.o o/shared.o o/pci.o o/msg.o o/ksync.o o/kobj.o o/dma.o o/timer.o o/fpu.o o/vmem.o o/bcache.o o/debug.o"
boot_o_files="o/boot1.o o/memory.o o/ata.o o/cboot.o o/font.o o/draw.o o/terminal.o o/lib/string.o"

rm -rf o/*

mkdir -p o
mkdir -p o/lib
mkdir -p o/device
mkdir -p fs_root
mkdir -p fs_root/sys
mkdir -p fs_root/sys/device
mkdir -p fs_root/font
mkdir -p fs_root/home
mkdir -p fs_root/home/desktop

nasm boot/boot.asm -f bin -o o/boot.bin
nasm boot/boot1.asm -f elf32 -o o/boot1.o
nasm boot/main.asm -f elf32 -o o/main.o
nasm boot/start_32.asm -f elf32 -o o/start_32.o

nasm irq.asm -f elf32 -o o/irq.o

for file in $c_files; do
   $GCC -c $file.c -o o/$file.o $CFLAGS
done

$GCC -c cmain.cpp -o o/cmain.o $CPPFLAGS
$LD -o o/kernel.elf -T linker_kernel.ld $o_files -no-pie
$LD -o o/boot1.bin -T linker_boot.ld $boot_o_files -no-pie

$OBJCOPY -O binary o/kernel.elf o/kernel.bin

# call script to build userland programs and copy these into fs_root/sys
bash usr/make.sh

# fonts
nasm font.asm -f bin -o o/font11.bin
nasm font7.asm -f bin -o o/font7.bin
nasm font8.asm -f bin -o o/font8.bin
cp o/font11.bin fs_root/font/11.fon
cp o/font7.bin fs_root/font/7.fon
cp o/font8.bin fs_root/font/8.fon

if [ -n "$1" ]; then
   bash make_hd.sh # if any arguments are provided, skip the QEMU/run step
else
bash make_hd.sh && bash make_run.sh
fi

# gdb:
# set disassembly-flavor intel
#target remote localhost:1234 
#continue
#stepi
#b
#s
