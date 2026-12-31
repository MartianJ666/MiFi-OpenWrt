#!/bin/bash
if ! cmp -s "$X/nz-bringup.c" "$P/drivers/misc/nz-bringup.c"; then
    cp "$X/nz-bringup.c" "$P/drivers/misc/nz-bringup.c"
fi
if ! grep -q 'nz-bringup\.o' "$P/drivers/misc/Makefile"; then
    printf '\nobj-$(CONFIG_NZ_R5_LAB) += nz-bringup.o\n' >>"$P/drivers/misc/Makefile"
fi
if ! cmp -s "$X/nz-survey.c" "$P/drivers/misc/nz-survey.c"; then
    cp "$X/nz-survey.c" "$P/drivers/misc/nz-survey.c"
fi
if ! grep -q 'nz-survey\.o' "$P/drivers/misc/Makefile"; then
    printf '\nobj-$(CONFIG_NZ_R5_LAB) += nz-survey.o\n' >>"$P/drivers/misc/Makefile"
fi
if ! cmp -s "$X/nz-pmic.c" "$P/drivers/misc/nz-pmic.c";then
    cp "$X/nz-pmic.c" "$P/drivers/misc/nz-pmic.c"
fi
if ! grep -q 'nz-pmic\.o' "$P/drivers/misc/Makefile";then
    printf '\nobj-$(CONFIG_NZ_R5_LAB) += nz-pmic.o\n' >>"$P/drivers/misc/Makefile"
fi
if ! cmp -s "$X/nz-platform.c" "$P/drivers/misc/nz-platform.c";then
    cp "$X/nz-platform.c" "$P/drivers/misc/nz-platform.c"
fi
if ! grep -q 'nz-platform\.o' "$P/drivers/misc/Makefile";then
    printf '\nobj-$(CONFIG_NZ_R5_LAB) += nz-platform.o\n' >>"$P/drivers/misc/Makefile"
fi
if ! cmp -s "$X/sdhci-nz.c" "$P/drivers/mmc/host/sdhci-nz.c";then
    cp "$X/sdhci-nz.c" "$P/drivers/mmc/host/sdhci-nz.c"
fi
if ! grep -q 'sdhci-nz\.o' "$P/drivers/mmc/host/Makefile";then
    printf '\nobj-$(CONFIG_NZ_R5_LAB) += sdhci-nz.o\n' >>"$P/drivers/mmc/host/Makefile"
fi
# The Linux link order also determines initcall order. Use the same order
# for a freshly extracted kernel and an existing incremental build.
python3 -B - "$P/drivers/misc/Makefile" <<'PY'
import sys
from pathlib import Path
p=Path(sys.argv[1])
lines=p.read_text().splitlines()
order=['obj-$(CONFIG_NZ_R5_LAB) += nz-'+x+'.o' for x in ['platform','pmic','survey','bringup']]
assert all(lines.count(x)==1 for x in order)
text='\n'.join(x for x in lines if x not in order).rstrip()+'\n\n'+'\n'.join(order)+'\n'
if text!=p.read_text():p.write_text(text)
PY
