"""Adapt public Linux SDIO source to parked BSP + reference driver modules."""
from pathlib import Path
import sys,re
r,driver=map(Path,sys.argv[1:])
assert str(driver)=='/work/v54/owrt/linux-6.6.144/drivers/net/wireless/nz-aic-lab'
def write(p,data):
    if not p.exists() or p.read_bytes()!=data:p.write_bytes(data)
driver.mkdir(exist_ok=True)
write(driver/'Makefile',b'obj-y += aic8800_bsp/ aic8800_fdrv/\n')
b='aic8800dc_compat aic8800d80_compat aic8800d80n_compat aic8800d80x2_compat aic_bsp_main aic_bsp_driver aicsdio aicsdio_txrxif md5'
d='rwnx_msg_tx rwnx_msg_rx rwnx_utils rwnx_cmds rwnx_irqs rwnx_cfgfile rwnx_strs rwnx_rx rwnx_tx rwnx_txq rwnx_main rwnx_mod_params rwnx_mesh rwnx_platform rwnx_pci rwnx_dini rwnx_v7 ipc_host rwnx_tdls aic_vendor md5 aicwf_compat_8800dc aicwf_compat_8800d80 rwnx_wakelock regdb aic_priv_cmd aicwf_rx_prealloc sdio_host aicwf_txrxif aicwf_sdio'
d=d.replace(' aic_priv_cmd ', ' rwnx_radar ')
base=r'AICWF_SDIO_SUPPORT CONFIG_AIC_FW_PATH=\"/lib/firmware/aic\" CONFIG_USE_FW_REQUEST'
ef=r'NX_VIRT_DEV_MAX=4 NX_REMOTE_STA_MAX_FOR_OLD_IC=10 NX_REMOTE_STA_MAX=32 NX_MU_GROUP_MAX=62 NX_TXDESC_CNT=64 NX_TX_MAX_RATES=4 NX_CHAN_CTXT_CNT=3 CONFIG_RWNX_FULLMAC DEFAULT_COUNTRY_CODE=\"00\" CONFIG_USER_MAX=1 NX_TXQ_CNT=5 AICWF_RX_REORDER CONFIG_RX_NETIF_RECV_SKB CONFIG_ONE_TXQ CONFIG_START_FROM_BOOTROM CONFIG_ROM_PATCH_EN CONFIG_RWNX_BCMC'
for side,objs,features in [('bsp',b,base),('fdrv',d,base+' '+ef+' CONFIG_RWNX_RADAR')]:
    folder='aic8800_'+side
    dest=driver/folder
    dest.mkdir(exist_ok=True)
    kbuild='obj-m += nz_'+side+'.o\nnz_'+side+'-y := '+' '.join(n+'.o' for n in objs.split())
    kbuild+='\nccflags-y += -I$(srctree)/$(src) -I$(srctree)/$(src)/../aic8800_bsp -Wno-implicit-fallthrough '
    kbuild+=' '.join('-D'+macro for macro in features.split())+'\n'
    if side=='bsp':
        write(dest/'nz-private.h',(r/'src/private.h').read_bytes())
        kbuild+='ccflags-y += -include $(srctree)/$(src)/nz-private.h\n'
    write(dest/'Makefile',kbuild.encode())
    for p in (r/'vendor'/folder).iterdir():
        assert p.suffix in ('.h','.c') and p.is_file()
        text=p.read_bytes()
        if p.name=='rwnx_main.c':
            for src,dst in [(b'rwnx_init_cmd_array();',b'/* no private RF control */'),
                            (b'rwnx_free_cmd_array();',b'/* no private RF control */'),
                            (b'android_priv_cmd(net, req, cmd)',b'-EOPNOTSUPP')]:
                assert text.count(src)==1
                text=text.replace(src,dst)
        for mod in ('aicbsp_init','rwnx_mod_init'):
            key=('static int __init '+mod+'(void)\n{').encode()
            if key in text:
                # Never select a real board. Require a sentinel not present in ANY tested DT.
                guard=b'\n\tif (!of_property_read_bool(of_root, "lbf,private-virtual-aic-only")) {\n\t\tpr_info("nz-aic: parked '+mod.encode()+b'\\n");\n\t\treturn 0;\n\t}\n'
                text=b'#include <linux/of.h>\n'+text.replace(key,key+guard)
        if p.name in ('aic_bsp_main.c','rwnx_main.c'):assert b'nz-aic: parked ' in text
        write(dest/p.name,text)
