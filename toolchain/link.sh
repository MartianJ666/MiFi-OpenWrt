#!/bin/bash
# Shell function for explicit uClibc static linking, without the host glibc startup.
linkapp() {
    local name=$1 stack=$2
    shift 2
    $cc $flags -nostdlib -static -no-pie -Wl,--gc-sections,--build-id=none,--emit-relocs,-T,"$L/flat.ld" \
       "$R/lib/crt1.o" "$R/lib/crti.o" -Wl,--start-group "$@" "$R/lib/libc.a" "$R/lib/libm.a" -lgcc \
       -Wl,--end-group "$R/lib/crtn.o" -o "$A/$name.elf"
    python3 "$L/flat.py" "$A/$name.elf" "$T/$name" "$stack"
}
