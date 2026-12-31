#!/bin/bash
if test -e /work/v54/owrt/sdk/complete; then
    R=/work/v54/owrt/sysroot
    cc="arm-linux-gnueabi-gcc --sysroot=$R -isystem $R/include"
fi
