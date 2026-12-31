// SPDX-License-Identifier: GPL-2.0-only
/* Fixed AIC8800DC/DW silicon revision request. Compare host timing using a
 * read-only chip identifier transaction on function 2, no radio starts. */
#include "nz-board.h"
#include <linux/mmc/sdio_func.h>
#include <linux/mmc/sdio.h>
#include <linux/mmc/card.h>
#include <linux/mmc/host.h>
static int result=-EAGAIN;
static unsigned int seen,step,initial,final,ready,clock_hz,width,rca,blen[2],maxlen[2];
static u8 credits[2],pending[2];
#include <asm/unaligned.h>
#include <linux/slab.h>
static u32 chip,quirks,actual,fast,restored,limit,requested,post_status;
static int use_clock(struct mmc_host *h,u32 hz)
{
	if(!h->ops || !h->ops->set_ios ||
	   (hz!=400000 && hz!=13000000) || h->ios.power_mode!=MMC_POWER_ON ||
	   (h->ios.bus_width!=MMC_BUS_WIDTH_4 && h->ios.bus_width!=MMC_BUS_WIDTH_1))
		return -EINVAL;
	h->ios.clock=hz;
	h->ops->set_ios(h,&h->ios);
	usleep_range(1100,1700);
	return h->actual_clock==hz?0:-EIO;
}
static unsigned has_blocks,from_pending;
static u16 rxlen,rxid,rxsize;
static u8 kind,available;
static int tx,rx,passes;
static u32 sub_id,rom_reads;
static const u32 profile[]={0x40500000,0x20,0x40500148,0x40505010,0x40500010,0x10164,0x1016c,0x10170,0x10174,0x120000};
static u32 params[ARRAY_SIZE(profile)];
static int chip_read(struct sdio_func *b,u32 addr)
{
	static const u8 cmd[20]={16,0,0x11,0,0,0,0,0,0,4,1,0,100,0,4,0,0,0,0x50,0x40};
	u8 *buf;
	int n,r=0;
	buf=kzalloc(512,GFP_KERNEL);
	if(!buf)return -ENOMEM;
	if(pending[1]){kfree(buf);return -EBUSY;}
	memcpy(buf,cmd,sizeof(cmd));
	put_unaligned_le32(addr,buf+16);
	available=0;
	step=8;
	r=sdio_writesb(b,7,buf,512);
	if(r)goto out;
	tx=1;
	step=9;
	for(n=0;n<140;n++){
		available=sdio_readb(b,0x12,&r);
		if(r)goto out;
		if(available)break;
		usleep_range(1200,1800);
	}
	if(!available){
		r=-ETIMEDOUT;
		goto out;
	}
	if(available!=1){
		r=-EMSGSIZE;
		goto out;
	}
	step=10;
	memset(buf,0,512);
	r=sdio_readsb(b,buf,8,512);
	if(r)goto out;
	rx=1;
	step=11;
	rxlen=get_unaligned_le16(buf)&0xfff;
	kind=buf[2];
	rxid=get_unaligned_le16(buf+4);
	rxsize=get_unaligned_le16(buf+10);
	if(rxlen<20 || rxlen>508 || (kind&127)!=0x11 || rxid!=0x401 || rxsize!=8 ||
	   get_unaligned_le32(buf+16)!=addr){
		r=-EBADMSG;
		goto out;
	}
	step=12;
	{
		u32 value=get_unaligned_le32(buf+20);
		unsigned idx=rom_reads%ARRAY_SIZE(profile);
		if(addr!=profile[idx])r=-EINVAL;
		else if(addr==0x40500000 && (chip=value)!=0x0bc78818)r=-ENODEV;
		else if(addr==0x20 && (sub_id=value)!=0x88180002)r=-ENODEV;
		else if(rom_reads>=ARRAY_SIZE(profile) && params[idx]!=value)r=-EILSEQ;
		else {params[idx]=value;rom_reads++;}
	}
out:
	kfree(buf);
	return r;
}
/* See vendor sdhci-asr.c asr_set_tx_timing_cfg. Only ever change bit
 * 30 while the card clock is stopped. No changes to rail, speed or pads. */
static u32 rx_cfg,tx_cfg,tx_used,tx_end,regs,raw;
static u8 cccr_if,after_if,mode,host_mode,sleep_state,phase;
static int width_back,cleanup;
static unsigned trials;
static int set_hold(void __iomem *sd,u32 value)
{
	u16 c=readw(sd+0x2c);
	if ((readl(sd+0x24)&7) || (c&7)!=7 || readb(sd+0x29)!=11 ||
	    ((value^readl(sd+0x11c))&~BIT(30))) return -EBUSY;
	writew(c&~4,sd+0x2c);
	udelay(5);
	if (readw(sd+0x2c)&4) {
		writew(c,sd+0x2c);
		return -EIO;
	}
	writel(value,sd+0x11c);
	udelay(5);
	writew(c,sd+0x2c);
	usleep_range(1100,1600);
	return readl(sd+0x11c)==value && readw(sd+0x2c)==c?0:-EIO;
}
static int run_lanes(struct sdio_func *a,struct sdio_func *b)
{
	void __iomem *sd=ioremap(0xd4280800,0x200);
	int e=0,r=0,i;
	bool changed=false;
	if(!sd)return -ENOMEM;
	rx_cfg=readl(sd+0x118);tx_cfg=readl(sd+0x11c);
	regs=readl(sd+0x28);
	if ((readl(sd+0x24)&7) || readl(sd+0xfc)!=0x20000 ||
	    readl(sd+0x40)!=0x25fc0080 || (regs&0xff02)!=0x0b02 ||
	    readw(sd+0x2c)!=0x0807 || tx_cfg==0xffffffff) {e=-ENODEV;goto out;}
	cccr_if=sdio_f0_readb(a,SDIO_CCCR_IF,&e);
	if(e || (cccr_if&3)!=2){if(!e)e=-EINVAL;goto out;}
	phase=sdio_f0_readb(a,SDIO_CCCR_SPEED,&e);
	if(e)goto out;
	sleep_state=sdio_readb(a,5,&e);
	if(e)goto out;
	mode=sdio_f0_readb(a,SDIO_CCCR_IF,&e);
	host_mode=readb(sd+0x28);
	if(e || (mode&3)!=2 || (host_mode&2)!=(mode&2)) {
		if(!e)e=-EIO;
		goto undo;
	}
	if (!(tx_cfg&BIT(30))){
		changed=true;
		e=set_hold(sd,tx_cfg|BIT(30));
		if(e)goto undo;
	}
	tx_used=readl(sd+0x11c);
	a->card->quirks=quirks|MMC_QUIRK_BROKEN_BYTE_MODE_512;
	for(i=0;i<2*ARRAY_SIZE(profile);i++) {
		e=chip_read(b,profile[i%ARRAY_SIZE(profile)]);
		if(e)break;
		if(sdio_readb(b,0x12,&e) || e){if(!e)e=-EBUSY;break;}
	}
	a->card->quirks=quirks;
	raw=readl(sd+0x24);
undo:
	if(changed) r=set_hold(sd,tx_cfg);

	width_back=a->card->host->ios.bus_width;
	tx_end=readl(sd+0x11c);
	after_if=sdio_f0_readb(a,SDIO_CCCR_IF,&cleanup);
	if (!cleanup && (after_if!=cccr_if || width_back!=width ||
	     readl(sd+0x28)!=regs || tx_end!=tx_cfg || r))cleanup=-EIO;
	if(cleanup)e=cleanup;
out:
	iounmap(sd);
	return e;
}
static int measure_funcs(struct sdio_func *a,struct sdio_func *b)
{
	struct sdio_func *f[2]={a,b};
	int i,e=0,z;
	bool started[2]={false,false},intr[2]={false,false};
	sdio_claim_host(a);
	step=1;
	actual=a->card->host->actual_clock;
	has_blocks=a->card->cccr.multi_block;
	quirks=a->card->quirks;
	if(!has_blocks){e=-EOPNOTSUPP;goto out;}
	z=sdio_f0_readb(a,SDIO_CCCR_IF,&e);
	if(e || (z&3)!=(width==MMC_BUS_WIDTH_4?2:0)){
		e=e?e:-EIO;
		goto out;
	}
	initial=sdio_f0_readb(a,SDIO_CCCR_IOEx,&e);
	if(e)
		goto out;
	if(initial&6){
		e=-EBUSY;
		goto out;
	}
	for(i=0;i<2;i++){
		step=2+i;
		if(f[i]->cur_blksize!=512){
			e=sdio_set_block_size(f[i],512);
			if(e)goto undo;
		}
		blen[i]=f[i]->cur_blksize;
		started[i]=true;
		e=sdio_enable_func(f[i]);
		if(e)goto undo;
	}
	step=4;
	ready=sdio_f0_readb(a,SDIO_CCCR_IORx,&e);
	if(e || (ready&6)!=6){
		e=e?e:-EIO;
		goto undo;
	}
	step=5;
	limit=a->card->cis.max_dtr;
	if(limit<13000000 || actual!=400000 || a->card->host->ios.clock!=400000){
		e=-ERANGE;
		goto undo;
	}
	requested=13000000;
	e=use_clock(a->card->host,requested);
	fast=a->card->host->actual_clock;
	if(e)goto undo;
	for(i=0;i<2;i++){
		pending[i]=sdio_readb(f[i],0x12,&e);
		if(e)goto undo;
		if((i==0 && pending[i]) || pending[i]>1){e=-EBUSY;goto undo;}
	}
	step=6;
	for(i=1;i>=0;i--){
		sdio_writeb(f[i],1,0xb,&e);
		if(e)goto undo;
		sdio_writeb(f[i],1,0x11,&e);
		if(e)goto undo;
	}
	step=7;
	for(i=0;i<2;i++){
		intr[i]=true;
		sdio_writeb(f[i],7,4,&e);
		if(e)goto undo;
	}
	msleep(5);
	credits[0]=sdio_readb(a,10,&e);
	if(e)goto undo;
	e=run_lanes(a,b);
undo:
	if(requested){
		z=use_clock(a->card->host,400000);
		restored=a->card->host->actual_clock;
		if(z && !e)e=z;
		if(!z)post_status=sdio_readb(b,0x12,&z);
		if(z && !e)e=z;
	}
	for(i=1;i>=0;i--){
		if(intr[i]){
			sdio_writeb(f[i],0,4,&z);
			if(z&&!e)e=z;
		}
	}
	for(i=1;i>=0;i--){
		if(started[i]){
			z=sdio_disable_func(f[i]);
			if(z && !e)e=z;
		}
	}
	final=sdio_f0_readb(a,SDIO_CCCR_IOEx,&z);
	if(z && !e)e=z;
	if(final!=initial && !e)e=-EIO;
	if(!e){step=13;passes++;}
out:
	sdio_release_host(a);
	return e;
}
static int bind_func(struct sdio_func *f,const struct sdio_device_id *id)
{
	struct mmc_card *card=f->card;
	struct sdio_func *a=card->sdio_func[0],*b=card->sdio_func[1];
	if(!a || !b || card->sdio_funcs!=2 || a->card!=b->card || a->num!=1 ||
	   b->num!=2 || a->class!=7 || b->class!=7 || a->vendor!=0xc8a1 ||
	   b->vendor!=0xc8a1 || a->device!=0xc08d || b->device!=0xc18d ||
	   !mmc_dev(card->host) || strcmp(dev_name(mmc_dev(card->host)),"d4280800.mmc"))
		return -ENODEV;
	maxlen[0]=a->max_blksize;maxlen[1]=b->max_blksize;
	rca=card->rca;
	clock_hz=card->host->ios.clock;
	width=card->host->ios.bus_width;
	if(maxlen[0]<512 || maxlen[1]<512 || !clock_hz || clock_hz>400000 ||
	   (width!=MMC_BUS_WIDTH_1 && width!=MMC_BUS_WIDTH_4))
		return -EINVAL;
	if(f==a && seen==0){
		seen=1;
		return 0;
	}
	if(f!=b || seen!=1)
		return -ENODEV;
	seen=3;
	result=measure_funcs(a,b);
	return 0;
}
static void unbind_func(struct sdio_func *f){}
static const struct sdio_device_id n10_ids[]={
	{ SDIO_DEVICE(0xc8a1,0xc08d) },{ SDIO_DEVICE(0xc8a1,0xc18d) },{}
};
static struct sdio_driver observe_driver={
	.name="n10-profile",.id_table=n10_ids,.probe=bind_func,.remove=unbind_func,
};
static ssize_t n10_profile_store(struct device *dev,struct device_attribute *attr,const char *buf,size_t len)
{
	int r;
	if (len!=6 || memcmp(buf,"check\n",len))return -EINVAL;
	mutex_lock(&n10_lock);
	if(trials)r=-EALREADY;
	else{
		trials++;
		result=-ENODEV;
		r=sdio_register_driver(&observe_driver);
		if(!r){
			sdio_unregister_driver(&observe_driver);
			r=result;
		}else result=r;
	}
	mutex_unlock(&n10_lock);
	return r?r:len;
}
static ssize_t n10_profile_show(struct device *dev,struct device_attribute *attr,char *buf)
{
	int n;
	mutex_lock(&n10_lock);
	n=sysfs_emit(buf,"result=%d step=%u seen=%u rca=%04x clock=%u width=%u max=%u,%u block=%u,%u initial=%02x ready=%02x final=%02x credits=%02x pending=%02x,%02x\n",result,step,seen,rca,clock_hz,width,maxlen[0],maxlen[1],blen[0],blen[1],initial,ready,final,credits[0],pending[0],pending[1]);
	n+=sysfs_emit_at(buf,n,"limit=%u request=%u running=%u restored=%u pending_after=%02x\n",limit,requested,fast,restored,post_status);
	n+=sysfs_emit_at(buf,n,"actual=%u blocks=%u prev=%08x pending_reply=%u\n",actual,has_blocks,quirks,from_pending);
	n+=sysfs_emit_at(buf,n,"tx=%d rx=%d available=%02x length=%u type=%02x msg=%04x bytes=%u count=%d id=%08x rev=%u h=%u bt=%u\n",tx,rx,available,rxlen,kind,rxid,rxsize,passes,chip,(chip>>16)&63,((chip>>16)&192)==192,(chip>>26)&1);
	n+=sysfs_emit_at(buf,n,"reads=%u sub=%08x revision=%u speed=%02x sleep=%02x host=%08x,%02x rx_cfg=%08x tx_cfg=%08x,%08x,%08x back=%d cleanup=%d state=%08x\n",rom_reads,sub_id,sub_id&255,phase,sleep_state,regs,host_mode,rx_cfg,tx_cfg,tx_used,tx_end,width_back,cleanup,raw);
	{
		unsigned j;
		for(j=0;j<ARRAY_SIZE(profile);j++)
			n+=sysfs_emit_at(buf,n,"profile %08x %08x\n",profile[j],params[j]);
	}
	mutex_unlock(&n10_lock);
	return n;
}
static DEVICE_ATTR_RW(n10_profile);
static struct attribute *chip_attrs[]={&dev_attr_n10_profile.attr,NULL};
NZ_DRIVER(chip,"N10 AIC SDIO fixed ROM revision pair check");
