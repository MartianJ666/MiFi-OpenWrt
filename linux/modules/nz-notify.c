// SPDX-License-Identifier: GPL-2.0-only
/* Matched DW firmware version via a standard SDIO interrupt after rebind. */
#include "nz-board.h"
#include <asm/unaligned.h>
#include <linux/slab.h>
#include <linux/completion.h>
#include <linux/mmc/sdio.h>
#include <linux/mmc/sdio_func.h>
#include <linux/mmc/card.h>
#include <linux/mmc/host.h>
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

static DECLARE_COMPLETION(done);
static int result=-EAGAIN,rc,cleanup;
static u8 *wire;
static u8 credits,flags,ioex,ien,final,avail,native,pend,post,received;
static u32 version,hw1,hw2;
static unsigned seen,step,irqs,matched,tx,late,tried,polled;
static int parse(struct sdio_func *a)
{
	int err;
	avail=sdio_readb(a,0x12,&err);
	if(err)return err;
	if(!avail)return -EAGAIN;
	if(avail!=1)return -EMSGSIZE;
	err=sdio_readsb(a,wire,8,512);
	if(err)return err;
	received++;
	if((wire[2]&127)!=0x11 || (get_unaligned_le16(wire)&4095)!=40 ||
	   get_unaligned_le16(wire+4)!=5 || get_unaligned_le16(wire+10)!=28)return -EBADMSG;
	version=get_unaligned_le32(wire+16);
	hw1=get_unaligned_le32(wire+20);
	hw2=get_unaligned_le32(wire+24);
	if(version!=0x06040301 || hw1!=0x2fdfb || hw2!=0x14047)return -ENODEV;
	matched++;
	return 0;
}
static void ready_irq(struct sdio_func *a)
{
	int x;
	irqs++;
	if(irqs>8){
		sdio_writeb(a,0,4,&x);
		rc=-ELOOP;
	}else{
		rc=parse(a);
		if(rc==-EAGAIN)return;
		if(rc)sdio_writeb(a,0,4,&x);
	}
	complete(&done);
}
static int request(struct sdio_func *a)
{
	int err;
	if(sdio_readb(a,0x12,&err) || err)return err?err:-EBUSY;
	memset(wire,0,512);
	wire[0]=12;wire[2]=0x11;wire[8]=4;wire[12]=100;
	reinit_completion(&done);
	rc=-EINPROGRESS;
	err=sdio_writesb(a,7,wire,512);
	if(err)return err;
	tx++;
	sdio_release_host(a);
	if(!wait_for_completion_timeout(&done,msecs_to_jiffies(650)))late++;
	sdio_claim_host(a);
	if(late){
		pend=sdio_f0_readb(a,SDIO_CCCR_INTx,&err);
		if(!err && rc==-EINPROGRESS){
			polled++;
			rc=parse(a);
		}
		return -ETIMEDOUT;
	}
	return rc;
}
static void remember(int x){if(!cleanup && x)cleanup=x;}
static int test_irq(struct sdio_func *a,struct sdio_func *b)
{
	struct mmc_host *h=a->card->host;
	void __iomem *sd;
	u32 timing,quirks;
	int i,e=0,z=0,started=0;
	bool clock=false,hold=false,claimed=false;
	struct sdio_func *fn[]={a,b};
	wire=kzalloc(512,GFP_KERNEL);
	if(!wire)return -ENOMEM;
	sd=ioremap(0xd4280800,0x200);
	if(!sd){kfree(wire);return -ENOMEM;}
	sdio_claim_host(a);
	quirks=a->card->quirks;
	timing=readl(sd+0x11c);
	step=1;
	native=!!(h->caps&MMC_CAP_SDIO_IRQ);
	if(h->ios.bus_width!=MMC_BUS_WIDTH_4 || h->actual_clock!=400000 ||
	   h->ios.clock!=400000 || !a->card->cccr.multi_block ||
	   a->card->cis.max_dtr<13000000 || readl(sd+0x40)!=0x25fc0080 ||
	   readl(sd+0xfc)!=0x20000 || readb(sd+0x29)!=11){e=-ENODEV;goto out;}
	ioex=sdio_f0_readb(a,SDIO_CCCR_IOEx,&e);
	if(e || ioex){if(!e)e=-EBUSY;goto out;}
	ien=sdio_f0_readb(a,SDIO_CCCR_IENx,&e);
	if(e || ien){if(!e)e=-EBUSY;goto out;}
	step=2;
	for(i=0;i<2;i++){
		e=sdio_set_block_size(fn[i],512);
		if(e)goto undo;
		started++;
		e=sdio_enable_func(fn[i]);
		if(e)goto undo;
	}
	step=3;clock=true;
	e=use_clock(h,13000000);
	if(e)goto undo;
	if(!(timing&BIT(30))){
		hold=true;
		e=set_hold(sd,timing|BIT(30));
		if(e)goto undo;
	}
	a->card->quirks|=MMC_QUIRK_BROKEN_BYTE_MODE_512;
	step=4;
	for(i=1;i>=0;i--){
		sdio_writeb(fn[i],1,11,&e);if(e)goto undo;
		sdio_writeb(fn[i],1,17,&e);if(e)goto undo;
	}
	msleep(10);
	credits=sdio_readb(a,10,&e);if(e)goto undo;
	flags=sdio_readb(a,5,&e);if(e)goto undo;
	avail=sdio_readb(a,18,&e);if(e)goto undo;
	if(!!avail || !(credits&0x7f)){e=-ENODATA;goto undo;}
	step=5;
	e=sdio_claim_irq(a,ready_irq);
	if(e)goto undo;
	claimed=true;
	post=sdio_f0_readb(a,SDIO_CCCR_IENx,&e);
	if(e || post!=3){if(!e)e=-EINVAL;goto undo;}
	sdio_writeb(a,7,4,&e);
	if(e)goto undo;
	for(i=0;i<3;i++){
		step=6+i;
		e=request(a);
		if(e)goto undo;
		if(i!=2)msleep(90);
	}
	step=9;
undo:
	if(claimed){
		sdio_writeb(a,0,4,&z);remember(z);
		remember(sdio_release_irq(a));
	}
	a->card->quirks=quirks;
	if(hold)remember(set_hold(sd,timing));
	if(clock)remember(use_clock(h,400000));
	while(started)remember(sdio_disable_func(fn[--started]));
	final=sdio_f0_readb(a,SDIO_CCCR_IOEx,&z);remember(z);
	if(final!=ioex)remember(-EIO);
	if(sdio_f0_readb(a,SDIO_CCCR_IENx,&z)!=ien || z)remember(-EIO);
	if(cleanup)e=cleanup;
out:
	sdio_release_host(a);
	iounmap(sd);kfree(wire);wire=NULL;
	return e;
}
static int bind(struct sdio_func *f,const struct sdio_device_id *id)
{
	struct mmc_card *c=f->card;
	struct sdio_func *a=c->sdio_func[0],*b=c->sdio_func[1];
	if(c->sdio_funcs!=2 || !a || !b || a->num!=1 || b->num!=2 ||
	   a->vendor!=0xc8a1 || b->vendor!=0xc8a1 || a->device!=0xc08d ||
	   b->device!=0xc18d || a->class!=7 || b->class!=7 ||
	   strcmp(dev_name(mmc_dev(c->host)),"d4280800.mmc"))return -ENODEV;
	if(f==a && !seen){seen=1;return 0;}
	if(f!=b || seen!=1)return -ENODEV;
	seen=3;
	result=test_irq(a,b);
	return 0;
}
static void unbind(struct sdio_func *f){}
static const struct sdio_device_id ids[]={
	{SDIO_DEVICE(0xc8a1,0xc08d)},{SDIO_DEVICE(0xc8a1,0xc18d)},{}
};
static struct sdio_driver test_driver={
	.name="n10-notify",.id_table=ids,.probe=bind,.remove=unbind,
};
static ssize_t n10_notify_store(struct device *dev,struct device_attribute *attr,const char *buf,size_t n)
{
	int e=-EALREADY;
	if(!sysfs_streq(buf,"check"))return -EINVAL;
	mutex_lock(&n10_lock);
	if(!tried++){
		result=-ENODEV;
		e=sdio_register_driver(&test_driver);
		if(!e){sdio_unregister_driver(&test_driver);e=result;}
	}
	mutex_unlock(&n10_lock);
	return e?e:n;
}
static ssize_t n10_notify_show(struct device *dev,struct device_attribute *attr,char *buf)
{
	int n;
	mutex_lock(&n10_lock);
	n=sysfs_emit(buf,"result=%d step=%u seen=%u cleanup=%d native=%u io=%02x,%02x ien=%02x,%02x flags=%02x credits=%02x pend=%02x avail=%02x\n",result,step,seen,cleanup,native,ioex,final,ien,post,flags,credits,pend,avail);
	n+=sysfs_emit_at(buf,n,"tx=%u rx=%u matched=%u irqs=%u timeout=%u polling=%u rc=%d version=%08x hw=%08x,%08x\n",tx,received,matched,irqs,late,polled,rc,version,hw1,hw2);
	mutex_unlock(&n10_lock);
	return n;
}
static DEVICE_ATTR_RW(n10_notify);
static struct attribute *irq_attrs[]={&dev_attr_n10_notify.attr,NULL};
NZ_DRIVER(irq,"N10 FMAC interrupt confirmation");
