#!/bin/sh
set -eu
cd "$(dirname "$0")"

for tool in nasm i686-elf-gcc i686-elf-ld i686-elf-objcopy python3 mktemp qemu-system-i386; do
    if ! command -v "$tool" >/dev/null 2>&1; then
        printf 'Error: %s is not installed or not in PATH.\n' "$tool" >&2
        exit 1
    fi
done

LUMO_TRUST_QEMU_RTC=${LUMO_TRUST_QEMU_RTC:-1}
case "$LUMO_TRUST_QEMU_RTC" in
    0|1) ;;
    *) printf '%s\n' 'Error: LUMO_TRUST_QEMU_RTC must be 0 or 1.' >&2; exit 1 ;;
esac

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

i686-elf-gcc -std=c11 -m32 -ffreestanding -fno-pie -fno-stack-protector -fno-asynchronous-unwind-tables -fno-builtin -Os -Icodec/shim -c codec/imagecodec.c -o imagecodec.o
i686-elf-ld -m elf_i386 -T codec/module.ld -o imgdec.elf imagecodec.o
i686-elf-objcopy -O binary imgdec.elf imgdec.mod

for app in fileman lext libo minesweeper lumtab tabpoint calc clock netcfg viewer; do
    nasm -f elf32 "apps/$app.asm" -o "${app}_entry.o"
    app_opt=-O2
    if [ "$app" = libo ]; then app_opt=-Os; fi
    i686-elf-gcc -std=c11 -m32 -ffreestanding -fno-pie -fno-stack-protector -fno-asynchronous-unwind-tables -fno-builtin -Wall -Wextra "$app_opt" -c "apps/$app.c" -o "${app}_app.o"
    extra_objects=""
    if [ "$app" = libo ]; then
        i686-elf-gcc -std=c11 -m32 -ffreestanding -fno-pie -fno-stack-protector -fno-asynchronous-unwind-tables -fno-builtin -Wall -Wextra -O2 -c gui/font.c -o libo_font.o
        extra_objects="libo_font.o"
    fi
    i686-elf-ld -m elf_i386 -T apps/app.ld -o "${app}.elf" "${app}_entry.o" "${app}_app.o" $extra_objects
    i686-elf-objcopy -O binary "${app}.elf" "${app}.lxe"
done

i686-elf-gcc -std=c11 -m32 -ffreestanding -fno-pie -fno-stack-protector -fno-asynchronous-unwind-tables -fno-builtin -Wall -Wextra -Os -DLUMO_BUILTIN -Dapp_main=fileman_builtin_main -c apps/fileman.c -o fileman_builtin.o

bear_tmp=$(mktemp -d "${TMPDIR:-/tmp}/lumo-bearssl.XXXXXXXX")
trap 'rm -rf -- "$bear_tmp"' EXIT HUP INT TERM
while IFS= read -r file; do
    object="$(basename "${file%.c}").o"
    i686-elf-gcc -std=c99 -m32 -ffreestanding -fno-pie -fno-stack-protector -fno-asynchronous-unwind-tables -fno-builtin -Os -DBR_USE_UNIX_TIME=0 -DBR_USE_WIN32_TIME=0 -DBR_USE_URANDOM=0 -DBR_USE_GETENTROPY=0 -Ithird_party/bearssl/shim -Ithird_party/bearssl/inc -Ithird_party/bearssl/src -c "third_party/bearssl/$file" -o "$bear_tmp/$object"
done < third_party/bearssl/files.list

i686-elf-gcc -std=c11 -m32 -ffreestanding -fno-pie -fno-stack-protector -fno-asynchronous-unwind-tables -fno-builtin -Wall -Wextra -Os -Ithird_party/bearssl/inc -Ithird_party/bearssl/shim -c net/x509_anchor.c -o x509_anchor.o

i686-elf-gcc -std=c11 -m32 -ffreestanding -fno-pie -fno-stack-protector -fno-asynchronous-unwind-tables -fno-builtin -Wall -Wextra -Os -c net/bear_memory.c -o bear_memory.o

i686-elf-gcc -std=c11 -m32 -ffreestanding -fno-pie -fno-stack-protector -fno-asynchronous-unwind-tables -fno-builtin -Wall -Wextra -Os -Ithird_party/bearssl/inc -Ithird_party/bearssl/shim -c net/x509_verify.c -o x509_verify.o

i686-elf-gcc -std=c11 -m32 -ffreestanding -fno-pie -fno-stack-protector -fno-asynchronous-unwind-tables -fno-builtin -Wall -Wextra -Os "-DLUMO_TRUST_QEMU_RTC=$LUMO_TRUST_QEMU_RTC" -c net/x509_qemu_time.c -o x509_qemu_time.o

i686-elf-gcc -std=c11 -m32 -ffreestanding -fno-pie -fno-stack-protector -fno-asynchronous-unwind-tables -fno-builtin -Wall -Wextra -Os -Ithird_party/bearssl/inc -Ithird_party/bearssl/shim -c net/tls_handshake.c -o tls_handshake.o

for file in kernel/main.c kernel/system_files.c kernel/clipboard.c kernel/interrupts.c kernel/fs.c kernel/snapshot.c kernel/loader.c kernel/fat12.c drivers/screen.c drivers/timer.c drivers/rtc.c drivers/rtc_calendar.c drivers/keyboard.c drivers/mouse.c drivers/floppy.c drivers/storage.c drivers/pci.c drivers/virtio_rng.c drivers/e1000.c net/net.c net/tls.c net/tls_record.c net/tls_frame.c net/tls_probe.c net/x509_policy.c net/isrg_root_x1.c net/prf.c net/x25519.c net/sha256.c net/aes_gcm.c gui/gui.c gui/alarms.c gui/clock_display.c gui/window_manager.c gui/font.c gui/wallpaper.c apps/lunsole.c; do
    object="$(basename "${file%.c}").o"
    i686-elf-gcc -std=c11 -m32 -ffreestanding -fno-pie -fno-stack-protector -fno-asynchronous-unwind-tables -Wall -Wextra -Os -c "$file" -o "$object"
done

i686-elf-ld -m elf_i386 -T kernel/linker.ld -o kernel.elf kernel_entry.o interrupts_asm.o loader_entry.o main.o system_files.o clipboard.o interrupts.o fs.o snapshot.o loader.o fat12.o screen.o timer.o rtc.o rtc_calendar.o keyboard.o mouse.o floppy.o storage.o pci.o virtio_rng.o e1000.o net.o tls.o tls_handshake.o tls_record.o tls_frame.o tls_probe.o x509_policy.o x509_verify.o x509_qemu_time.o x509_anchor.o bear_memory.o isrg_root_x1.o prf.o x25519.o sha256.o aes_gcm.o gui.o alarms.o clock_display.o window_manager.o font.o wallpaper.o lunsole.o fileman_builtin.o "$bear_tmp"/*.o
rm -rf -- "$bear_tmp"
trap - EXIT HUP INT TERM
i686-elf-objcopy -O binary kernel.elf kernel.bin

if [ "$(wc -c < kernel.bin)" -gt 131072 ]; then
    printf '%s\n' 'Error: kernel.bin exceeds 256 sectors.' >&2
    exit 1
fi

if [ ! -e lumo-floppy-rng.img ]; then
    python3 apps/mkfloppy.py hello.lxe window.lxe fileman.lxe lext.lxe libo.lxe minesweeper.lxe lumtab.lxe tabpoint.lxe calc.lxe clock.lxe netcfg.lxe viewer.lxe imgdec.mod lumo-floppy-rng.img
fi

if [ ! -e lumo-data.img ] && [ ! -L lumo-data.img ]; then
    python3 tools/mkdata.py lumo-data.img
fi

dd if=/dev/zero of=lumo.img bs=512 count=257 2>/dev/null
dd if=boot.bin of=lumo.img bs=512 count=1 conv=notrunc 2>/dev/null
dd if=kernel.bin of=lumo.img bs=512 seek=1 conv=notrunc 2>/dev/null
exec qemu-system-i386 -m 64M -vga std -rtc base=utc -boot order=c -drive file=lumo.img,format=raw,if=ide,index=0 -drive file=lumo-data.img,format=raw,if=ide,index=1 -drive file=lumo-floppy-rng.img,format=raw,if=floppy -object rng-random,id=hostrng,filename=/dev/urandom -device virtio-rng-pci,rng=hostrng,disable-modern=on -netdev user,id=net0 -device e1000,netdev=net0,romfile= -object filter-dump,id=f1,netdev=net0,file=dump.pcap
