#!/bin/sh
set -eu
cd "$(dirname "$0")"

for tool in nasm i686-elf-gcc i686-elf-ld i686-elf-objcopy python3 qemu-system-i386; do
    if ! command -v "$tool" >/dev/null 2>&1; then
        printf 'Error: %s is not installed or not in PATH.\n' "$tool" >&2
        exit 1
    fi
done

if [ -e dump.pcap ] || [ -L dump.pcap ]; then
    printf '%s\n' 'Error: dump.pcap already exists. Move or rename it before starting QEMU.' >&2
    exit 1
fi

nasm -f bin boot/boot.asm -o boot.bin
nasm -f elf32 kernel/kernel_entry.asm -o kernel_entry.o
nasm -f elf32 kernel/interrupts.asm -o interrupts_asm.o
nasm -f elf32 kernel/loader_entry.asm -o loader_entry.o
nasm -f bin apps/hello.asm -o hello.lxe
nasm -f bin apps/window.asm -o window.lxe

for app in fileman lext libo minesweeper lumtab; do
    nasm -f elf32 "apps/$app.asm" -o "${app}_entry.o"
    i686-elf-gcc -std=c11 -m32 -ffreestanding -fno-pie -fno-stack-protector -fno-asynchronous-unwind-tables -fno-builtin -Wall -Wextra -O2 -c "apps/$app.c" -o "${app}_app.o"
    i686-elf-ld -m elf_i386 -T apps/app.ld -o "${app}.elf" "${app}_entry.o" "${app}_app.o"
    i686-elf-objcopy -O binary "${app}.elf" "${app}.lxe"
done

i686-elf-gcc -std=c11 -m32 -ffreestanding -fno-pie -fno-stack-protector -fno-asynchronous-unwind-tables -fno-builtin -Wall -Wextra -Os -DLUMO_BUILTIN -Dapp_main=fileman_builtin_main -c apps/fileman.c -o fileman_builtin.o

for file in kernel/main.c kernel/system_files.c kernel/interrupts.c kernel/fs.c kernel/snapshot.c kernel/loader.c kernel/fat12.c drivers/screen.c drivers/timer.c drivers/keyboard.c drivers/mouse.c drivers/floppy.c drivers/storage.c drivers/pci.c drivers/e1000.c net/net.c gui/gui.c gui/window_manager.c gui/font.c gui/wallpaper.c apps/lunsole.c; do
    object="$(basename "${file%.c}").o"
    i686-elf-gcc -std=c11 -m32 -ffreestanding -fno-pie -fno-stack-protector -fno-asynchronous-unwind-tables -Wall -Wextra -Os -c "$file" -o "$object"
done

i686-elf-ld -m elf_i386 -T kernel/linker.ld -o kernel.elf kernel_entry.o interrupts_asm.o loader_entry.o main.o system_files.o interrupts.o fs.o snapshot.o loader.o fat12.o screen.o timer.o keyboard.o mouse.o floppy.o storage.o pci.o e1000.o net.o gui.o window_manager.o font.o wallpaper.o lunsole.o fileman_builtin.o
i686-elf-objcopy -O binary kernel.elf kernel.bin

if [ "$(wc -c < kernel.bin)" -gt 61440 ]; then
    printf '%s\n' 'Error: kernel.bin exceeds 120 sectors.' >&2
    exit 1
fi

if [ ! -e lumo-floppy-lunsole.img ]; then
    python3 apps/mkfloppy.py hello.lxe window.lxe fileman.lxe lext.lxe libo.lxe minesweeper.lxe lumtab.lxe lumo-floppy-lunsole.img
fi

if [ ! -e lumo-data.img ] && [ ! -L lumo-data.img ]; then
    python3 tools/mkdata.py lumo-data.img
fi

dd if=/dev/zero of=lumo.img bs=512 count=121 2>/dev/null
dd if=boot.bin of=lumo.img bs=512 count=1 conv=notrunc 2>/dev/null
dd if=kernel.bin of=lumo.img bs=512 seek=1 conv=notrunc 2>/dev/null
exec qemu-system-i386 -m 64M -vga std -rtc base=localtime -boot order=c -drive file=lumo.img,format=raw,if=ide,index=0 -drive file=lumo-data.img,format=raw,if=ide,index=1 -drive file=lumo-floppy-lunsole.img,format=raw,if=floppy -netdev user,id=net0 -device e1000,netdev=net0,romfile= -object filter-dump,id=f1,netdev=net0,file=dump.pcap
