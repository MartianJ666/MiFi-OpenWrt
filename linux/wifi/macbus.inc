/* SPDX-License-Identifier: GPL-2.0-only */
/* Board-specific SDIO preparation on a matched running Wi-Fi controller.
 * Linux owns both the bus clock and IRQ. Do not call the vendor RF loader. */
#include <linux/of.h>
#include <asm/unaligned.h>
/* N10_TIMING */
static u32 saved_tx, saved_quirks;
static unsigned int active_fns;
static bool host_tuned, changed_tx;
static void n10_detach(struct aic_sdio_dev *d)
{
	struct sdio_func *a=d->func, *b=d->func2;
	struct mmc_host *h=a->card->host;
	int e=0;
	sdio_claim_host(a);
	if(host_tuned){
		if(changed_tx){
			void __iomem *sd=ioremap(0xd4280800,0x200);
			if(!sd || set_hold(sd,saved_tx))e=-EIO;
			if(sd)iounmap(sd);
		}
		a->card->quirks=saved_quirks;
		if(use_clock(h,400000))e=-EIO;
	}
	if(active_fns>=2 && sdio_disable_func(b))e=-EIO;
	if(active_fns>=1 && sdio_disable_func(a))e=-EIO;
	host_tuned=false; changed_tx=false; active_fns=0;
	sdio_release_host(a);
	pr_info("N10MAC detach=%d\n",e);
}
static int n10_attach(struct aic_sdio_dev *d)
{
	struct sdio_func *a=d->func, *b=d->func2, *fn[]={a,b};
	struct mmc_host *h=a->card->host;
	void __iomem *sd;
	int i,e=0;
	u8 sts,credits=0;
	if(!b || a->num!=1 || b->num!=2 || a->card!=b->card || a->card->sdio_funcs!=2 ||
	   a->vendor!=0xc8a1 || a->device!=0xc08d || b->vendor!=0xc8a1 || b->device!=0xc18d ||
	   a->class!=7 || b->class!=7 || strcmp(dev_name(mmc_dev(h)),"d4280800.mmc") ||
	   active_fns || host_tuned || !(h->caps&MMC_CAP_SDIO_IRQ))return -ENODEV;
	aicwf_sdio_reg_init(d);
	sd=ioremap(0xd4280800,0x200);
	if(!sd)return -ENOMEM;
	sdio_claim_host(a);
	if(h->ios.bus_width!=MMC_BUS_WIDTH_4 || h->actual_clock!=400000 ||
	   h->ios.clock!=400000 || !a->card->cccr.multi_block ||
	   a->card->cis.max_dtr<13000000 || readl(sd+0x40)!=0x25fc0080 ||
	   readl(sd+0xfc)!=0x20000 || readb(sd+0x29)!=11){e=-ENODEV;goto out;}
	sts=sdio_f0_readb(a,SDIO_CCCR_IOEx,&e);
	if(e || sts){if(!e)e=-EBUSY;goto out;}
	sts=sdio_f0_readb(a,SDIO_CCCR_IENx,&e);
	if(e || sts){if(!e)e=-EBUSY;goto out;}
	for(i=0;i<2;i++){
		e=sdio_set_block_size(fn[i],512);if(e)goto out;
		active_fns++;
		e=sdio_enable_func(fn[i]);if(e)goto out;
	}
	saved_tx=readl(sd+0x11c);saved_quirks=a->card->quirks;
	host_tuned=true;
	e=use_clock(h,13000000);if(e)goto out;
	if(!(saved_tx&BIT(30))){
		changed_tx=true;
		e=set_hold(sd,saved_tx|BIT(30));if(e)goto out;
	}
	a->card->quirks|=MMC_QUIRK_BROKEN_BYTE_MODE_512;
	for(i=1;i>=0;i--){
		sdio_writeb(fn[i],1,11,&e);if(e)goto out;
		sdio_writeb(fn[i],1,17,&e);if(e)goto out;
	}
	msleep(10);
	for(i=0;i<2;i++){
		sts=sdio_readb(fn[i],18,&e);
		if(e || sts){if(!e)e=-EBUSY;goto out;}
	}
	credits=sdio_readb(a,10,&e);
	if(!e && !(credits&0x7f))e=-ENODATA;
out:
	sdio_release_host(a);
	iounmap(sd);
	pr_info("N10MAC attach=%d clock=%u slots=%u\n",e,h->actual_clock,credits);
	return e;
}
