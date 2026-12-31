"""Board-specific changes to the existing GPL AIC SDIO driver in the private build tree."""
import sys,re
from pathlib import Path
src,dst,x=map(Path,sys.argv[1:])
assert dst.resolve().is_relative_to('/work/v54/owrt/linux-6.6.144/drivers/net/wireless')
def replace(s,k,v):
    assert s.count(k)==1,(s.count(k),k)
    return s.replace(k,v)
def part(s,a,b,t):
    i=s.index(a)
    j=s.index(b,i+len(a))
    return s[:i]+t+s[j:]
def save(name,s):
    if (dst/name).read_text()!=s:(dst/name).write_text(s)
def read(name):return (src/name).read_text()
save('Makefile',read('Makefile').replace('nz_fdrv','nz-net'))
s=read('aicwf_sdio.c')
bus=(x/'macbus.inc').read_text()
timing=(x/'nz-wlan.c').read_text()
bus=replace(bus,'/* N10_TIMING */',timing[timing.index('static int use_clock'):timing.index('static unsigned has_blocks')]+timing[timing.index('static int set_hold'):timing.index('static int run_lanes')])
k='static int aicwf_sdio_probe(struct sdio_func *func,'
s=replace(s,k,'void aicwf_sdio_reg_init(struct aic_sdio_dev *sdiodev);\n'+bus+'\n'+k)
s=replace(s,'err = aicwf_sdio_chipmatch(sdiodev, func->vendor, func->device);',r'''err = aicwf_sdio_chipmatch(sdiodev, func->vendor, func->device);
	if(err || sdiodev->chipid!=PRODUCT_ID_AIC8800DC){
		kfree(sdiodev);kfree(bus_if);return -ENODEV;
	}''')
s=replace(s,'err = aicwf_sdio_func_init(sdiodev);','err = n10_attach(sdiodev);')
s=replace(s,'host->caps |= MMC_CAP_NONREMOVABLE;',r'''/* Fixed N10 SDH1, preserve the original Linux capabilities. */''')
s=replace(s,'host->caps &= ~MMC_CAP_NONREMOVABLE;','/* No caps to restore. */')
s=replace(s,'aicwf_rwnx_sdio_platform_init(sdiodev);',r'''err = aicwf_rwnx_sdio_platform_init(sdiodev);
	pr_info("N10MAC platform=%d\n",err);
	if(err){
		sdiodev->rwnx_hw = NULL;
		aicwf_sdio_release(sdiodev);
		kfree(g_rwnx_plat); g_rwnx_plat=NULL;
		goto fail;
	}''')
s=s.replace('aicwf_sdio_func_deinit(sdiodev);','n10_detach(sdiodev);')
s=part(s,'static const struct sdio_device_id aicwf_sdmmc_ids[] = {','};',
       'static const struct sdio_device_id aicwf_sdmmc_ids[] = {\n\t{SDIO_DEVICE(0xc8a1,0xc08d)},{}\n')
s=part(s,'while (ret || (intstatus & SDIO_OTHER_INTERRUPT)) {','sdiodev->rx_priv->data_len = intstatus * SDIOWIFI_FUNC_BLOCKSIZE;',
       r'''if (ret || (intstatus & SDIO_OTHER_INTERRUPT)) {
		rwnx_wakeup_unlock(sdiodev->rwnx_hw->ws_irqrx);
		return;
	}
	''')
i=s.index('static int aicwf_sdio_bus_start(struct device *dev)\n{')
s=s[:i]+replace(s[i:],'sdio_claim_irq(sdiodev->func, aicwf_sdio_hal_irqhandler);',r'''ret=sdio_claim_irq(sdiodev->func, aicwf_sdio_hal_irqhandler);
	if(ret){sdio_release_host(sdiodev->func);return ret;}''')
s=replace(s,'if(!get_fdrv_no_reg_sdio()) {\n\t\tif (sdio_register_driver(&aicwf_sdio_driver)) {',
       'if(!get_fdrv_no_reg_sdio()) {\n\t\tif (sdio_register_driver(&aicwf_sdio_driver)) {\n\t\t\taicwf_hostif_fail();')
save('aicwf_sdio.c',s)
s=read('rwnx_main.c')
s='extern int get_testmode(void);\nextern _Bool get_fdrv_no_reg_sdio(void);\n'+s
s=part(s,'\tif (!of_property_read_bool(of_root, "lbf,private-virtual-aic-only")) {','\tRWNX_DBG(RWNX_FN_ENTRY_STR);',r'''	if(!of_property_read_bool(of_root,"lbf,n10-io2") ||
	   of_property_read_bool(of_root,"lbf,virtual-peripherals") ||
	   !of_machine_is_compatible("lab,nz-r5-timer-test") || get_testmode() || get_fdrv_no_reg_sdio())
		return -ENODEV;
	rwnx_mod_params.custregd=false;
	rwnx_mod_params.custchan=false;
	rwnx_mod_params.ps_on=false;
''')
s=part(s,'if (aicbsp_set_subsys(AIC_WIFI, AIC_PWR_ON) < 0) {','init_completion(&hostif_register_done);',
       '/* N10H already booted the paired radio and checked MM_VERSION_CFM. */\n\t')
s=s.replace('aicbsp_set_subsys(AIC_WIFI, AIC_PWR_OFF);','/* Power belongs to N10H board services. */')
s=replace(s,'struct mm_get_fw_version_cfm fw_version;', 'struct mm_get_fw_version_cfm fw_version = {};')
s=replace(s,'u8_l mac_addr_efuse[ETH_ALEN];','u8_l mac_addr_efuse[ETH_ALEN]={0};')
s=replace(s,'chip_sub_id = (u8)(rd_mem_addr_cfm.memdata);',r'''chip_sub_id = (u8)(rd_mem_addr_cfm.memdata);
	if(chip_id!=0xc7 || rd_mem_addr_cfm.memdata!=0x88180002)return -ENODEV;''')
s=replace(s,'ret = rwnx_send_get_fw_version_req(rwnx_hw, &fw_version);',r'''if(set_start_cfm.is_5g_support){ret=-ENODEV;goto err_lmac_reqs;}
	ret = rwnx_send_get_fw_version_req(rwnx_hw, &fw_version);
	if(ret)goto err_lmac_reqs;
	fw_version.fw_version[sizeof(fw_version.fw_version)-1]=0;''')
s=replace(s,'if (mac_addr_efuse[0] | mac_addr_efuse[1] | mac_addr_efuse[2] | mac_addr_efuse[3]) {',
          'if (!is_valid_ether_addr(mac_addr_efuse))eth_random_addr(mac_addr_efuse);\n\tif (is_valid_ether_addr(mac_addr_efuse)) {')
s=replace(s,'rwnx_set_vers(rwnx_hw);',r'''if (rwnx_hw->version_cfm.version_lmac!=0x06040301 || rwnx_hw->version_cfm.version_machw_1!=0x2fdfb ||
	    rwnx_hw->version_cfm.version_machw_2!=0x14047){ret=-ENODEV;goto err_lmac_reqs;}
	rwnx_set_vers(rwnx_hw);''')
i=s.index('int rwnx_cfg80211_init(')
s=s[:i]+replace(s[i:],'rwnx_send_me_config_req(rwnx_hw);','ret=rwnx_send_me_config_req(rwnx_hw);\n\t\tif(ret)goto err_lmac_reqs;')
s=replace(s,'aicwf_vendor_init(wiphy);','/* No private control commands. */')
s=replace(s,'rwnx_custregd(rwnx_hw, wiphy);','/* Keep signed cfg80211 regulatory handling. */')
s=replace(s,'rwnx_send_me_chan_config_req(rwnx_hw, default_ccode);',
       'ret=rwnx_send_me_chan_config_req(rwnx_hw, default_ccode);\n\t\tif(ret)goto err_add_interface;')
s=s[:i]+replace(s[i:],'err_lmac_reqs:\n','err_lmac_reqs:\n\tpr_info("N10MAC cfg failure=%d\\n",ret);\n\tif(!ret)ret=-EIO;\n')
s=s[:i]+replace(s[i:],'err_cache:\n','err_cache:\n\trwnx_plat->sdiodev->rwnx_hw=NULL;\n')
s+=r'''
/* The simulator uses values from the exact compiled header layout. */
#define N10_NUM(k) {#k,k}
#define N10_SZ(k) {#k,sizeof(struct k)}
static const struct n10_abi { char name[32]; u32 value; } n10_proto[]
__used __section(".nzproto")={
 N10_NUM(MM_RESET_REQ),N10_NUM(MM_VERSION_REQ),N10_NUM(MM_ADD_IF_REQ),N10_NUM(MM_REMOVE_IF_REQ),
 N10_NUM(MM_SET_STACK_START_REQ),N10_NUM(MM_GET_MAC_ADDR_REQ),N10_NUM(MM_GET_FW_VERSION_REQ),
 N10_NUM(MM_SET_TXPWR_IDX_LVL_REQ),N10_NUM(MM_SET_TXPWR_OFST_REQ),N10_NUM(MM_SET_RF_CONFIG_REQ),
 N10_NUM(MM_SET_RF_CALIB_REQ),N10_NUM(MM_START_REQ),N10_NUM(ME_CONFIG_REQ),N10_NUM(ME_CHAN_CONFIG_REQ),
 N10_NUM(SCANU_START_REQ),N10_NUM(SCANU_RESULT_IND),N10_NUM(SCANU_START_CFM),
 N10_SZ(mm_get_fw_version_cfm),N10_SZ(mm_set_stack_start_cfm),N10_SZ(mm_set_rf_calib_cfm),
 N10_SZ(mm_get_mac_addr_cfm),N10_SZ(mm_version_cfm),N10_SZ(mm_add_if_cfm),
 N10_SZ(me_config_req),N10_SZ(me_chan_config_req),N10_SZ(mm_start_req),N10_SZ(mm_add_if_req)
};
'''
save('rwnx_main.c',s)
s=read('rwnx_cmds.c')
s=replace(s,'put_u16(&buffer[index], msg->id);',r'''pr_info_ratelimited("N10MAC send id=%04x size=%u\n",msg->id,msg->param_len);
	put_u16(&buffer[index], msg->id);''')
s=replace(s,'if (cmd->e2a_msg && msg->param_len)\n\t\t\t\t\tmemcpy(cmd->e2a_msg, &msg->param, msg->param_len);',r'''if (cmd->e2a_msg && msg->param_len) {
					size_t size=msg->param_len;
					switch(msg->id){
					case MM_GET_MAC_ADDR_CFM: size=min_t(size_t,size,6);break;
					case MM_SET_STACK_START_CFM:size=min_t(size_t,size,sizeof(struct mm_set_stack_start_cfm));break;
					case MM_VERSION_CFM:size=min_t(size_t,size,sizeof(struct mm_version_cfm));break;
					case MM_GET_FW_VERSION_CFM:size=min_t(size_t,size,sizeof(struct mm_get_fw_version_cfm));break;
					case MM_SET_RF_CALIB_CFM:size=min_t(size_t,size,sizeof(struct mm_set_rf_calib_cfm));break;
					case MM_ADD_IF_CFM:size=min_t(size_t,size,sizeof(struct mm_add_if_cfm));break;
					case DBG_MEM_READ_CFM:size=min_t(size_t,size,8);break;
					}
					memcpy(cmd->e2a_msg,&msg->param,size);
				}''')
save('rwnx_cmds.c',s)
