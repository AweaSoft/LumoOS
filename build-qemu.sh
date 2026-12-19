#!/bin/sh
# Compile everything in an isolated temporary copy and create a NEW experimental QEMU-only USB image.
set -eu
run_tests=0
if [ "${1:-}" = "--test" ]; then run_tests=1; shift; fi
if [ "$#" -ne 0 ]; then echo 'Usage: ./build-qemu.sh [--test]' >&2; exit 2; fi
cd "$(dirname "$0")"
for t in nasm python3 mktemp cp dd wc ln; do
    command -v "$t" >/dev/null 2>&1 || { echo "Missing: $t. Ubuntu: sudo apt install nasm python3 gcc binutils" >&2; exit 1; }
done
if [ -e LumoOS-xHCI-SuperT-QEMU-only.img ] || [ -L LumoOS-xHCI-SuperT-QEMU-only.img ]; then
    echo 'LumoOS-xHCI-SuperT-QEMU-only.img already exists; move or rename it before building.' >&2; exit 1
fi
tmp=$(mktemp -d "./.lumo-usb-build.XXXXXXXX")
trap 'rm -rf -- "$tmp"' EXIT HUP INT TERM
mkdir -p "$tmp/work" "$tmp/bin" "$tmp/tree/boot"
# Do not use or overwrite generated images or outputs in the user's source tree.
for d in apps boot codec drivers gui kernel net netrtl third_party tools xhci_lab; do cp -R "$d" "$tmp/work/"; done
# Prefer a complete cross toolchain; a native x86 GCC/binutils with -m32 also works.
if command -v i686-elf-gcc >/dev/null 2>&1 && command -v i686-elf-ld >/dev/null 2>&1 && command -v i686-elf-objcopy >/dev/null 2>&1; then
    echo 'Using i686-elf cross toolchain.'
else
    for t in gcc ld objcopy; do command -v "$t" >/dev/null 2>&1 || { echo "Missing $t (install gcc and binutils)." >&2; exit 1; }; done
    for t in gcc ld objcopy; do
        printf '#!/bin/sh\nexec %s "$@"\n' "$(command -v "$t")" > "$tmp/bin/i686-elf-$t"
        chmod +x "$tmp/bin/i686-elf-$t"
    done
    PATH="$(cd "$tmp/bin" && pwd):$PATH"; export PATH
    echo 'Using native gcc/binutils with -m32.'
fi
printf 'Compiling kernel, applications and network modules...\n'
(cd "$tmp/work" && sh tools/compile-iso-components.sh)
python3 "$tmp/work/apps/mkfloppy.py" \
 "$tmp/work/hello.lxe" "$tmp/work/window.lxe" "$tmp/work/fileman.lxe" "$tmp/work/lext.lxe" \
 "$tmp/work/libo.lxe" "$tmp/work/minesweeper.lxe" "$tmp/work/lumtab.lxe" "$tmp/work/tabpoint.lxe" \
 "$tmp/work/calc.lxe" "$tmp/work/clock.lxe" "$tmp/work/netcfg.lxe" "$tmp/work/viewer.lxe" \
 "$tmp/work/imgdec.mod" "$tmp/work/netrtl.mod" "$tmp/work/xhcilab.mod" "$tmp/floppy.img"
python3 "$tmp/work/tools/make_usb_boot.py" --floppy "$tmp/floppy.img" "$tmp/new.img"
if [ "$run_tests" = 1 ]; then
    command -v qemu-system-i386 >/dev/null 2>&1 || { echo 'Missing qemu-system-i386 for tests' >&2; exit 1; }
    python3 "$tmp/work/tools/check_xhci_qemu_lab.py" "$tmp/new.img"
    python3 "$tmp/work/tools/check_xhci_usb_keyboard_qemu.py" "$tmp/new.img" --mouse-first
    python3 "$tmp/work/tools/check_supert_usb_hid_qemu.py" "$tmp/new.img"
fi
ln "$tmp/new.img" LumoOS-xHCI-SuperT-QEMU-only.img
printf '\nCreated LumoOS-xHCI-SuperT-QEMU-only.img (QEMU ONLY: do not use on physical hardware).\n'
