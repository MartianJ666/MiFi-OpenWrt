// SPDX-License-Identifier: GPL-2.0-only
/* LBF1A_N10 radio-only power cycle, 0x0a PMIC. No voltage selectors, calibration
 * data or flash writes. SDIO commands remain the MMC driver's job. */
#include "nz-board.h"
#include <linux/i2c.h>
#define EN12 BIT(12)
#define EN123 BIT(27)
static const u32 base[]={0xd4019000,0xd401e000,0xd4282000,0xd4090000,0xd4050000,
			 0xd4280800,0xd4037000,0xd4015000,0xd403b000};
static void __iomem *maps[ARRAY_SIZE(base)];
#define G maps[0]
#define M maps[1]
#define A maps[2]
#define PAD (maps[3]+0x110)
#define CLK (maps[4]+0x18)
#define SD maps[5]
#define TW maps[6]
#define APB maps[7]
#define TWSIG (maps[8]+0x28)
#define SDSEL (A+0xd18)
static int step,rc=-EAGAIN,chip=-1,rail=-1,post=-1;
static u32 pins[2],host[2],clock_old,cycles;
static int read_reg(struct i2c_adapter *ad,u16 addr,u8 index)
{
	u8 v=0;
	struct i2c_msg m[2]={{.addr=addr,.len=1,.buf=&index},
			     {.addr=addr,.flags=I2C_M_RD,.len=1,.buf=&v}};
	int ret=ad->algo->master_xfer(ad,m,2);
	return ret==2 ? v : ret<0 ? ret : -EIO;
}
static int sendbyte(u32 ctrl,u8 v)
{
	u32 status;
	int ret;
	writel(0x4e0,TW+0x18);
	writel(v,TW+8);
	writel(ctrl|8,TW+0x10);
	ret=readl_poll_timeout(TW+0x18,status,status&0x460,10,10000);
	if (ret)
		return ret;
	if (status&0x420)
		return -EIO;
	return status&2 ? -ENXIO : 0;
}
/* Called with the adapter locked. The only two permitted messages are
 * the factory enable transition and its inverse for error rollback. */
static int switch_rail(struct i2c_adapter *ad,bool on)
{
	u32 old,ctrl,st;
	int ret,v;
	v=read_reg(ad,0x31,0x12);
	if (v!=(on ? 0x0a : 0x8a))
		return -EAGAIN;
	old=readl(TW+0x10);
	if (old!=0x80e0 || (readl(TW+0x18)&0xcec) || (readl(TW)&3)!=3)
		return -EBUSY;
	ctrl=old&~GENMASK(13,8);
	ret=sendbyte(ctrl|1,0x62);
	if (!ret)
		ret=sendbyte(ctrl,0x12);
	if (!ret)
		ret=sendbyte(ctrl|2,on?0x8a:0x0a);
	if (!ret)
		ret=readl_poll_timeout(TW+0x18,st,!(st&0xc),10,2000);
	if (ret) {
		writel(ctrl|16,TW+0x10);
		readl_poll_timeout(TW+0x18,st,!(st&0xc),10,2000);
	}
	writel(0x4e0,TW+0x18);
	writel(old,TW+0x10);
	usleep_range(800,1200);
	if (ret)
		return ret;
	post=read_reg(ad,0x31,0x12);
	if (post!=(on?0x8a:0x0a) || read_reg(ad,0x31,0x12)!=post)
		return -EIO;
	return 0;
}
/* Detach through Linux first. Only cycle the known N10 radio enable lines
 * and the original PMIC enable bit. Keep the same IO voltage and mux. */
static int sequence(struct i2c_adapter *ad)
{
	int i,err=-EIO;
	step=1;
	if (readl(APB+8)!=3 || readl(TWSIG)!=3 || readl(A+0x854)!=0x119 ||
	    readl(A+0x858)!=0x112 || readl(SDSEL)!=0x33261133 ||
	    readl(PAD)!=0x1018702f || readl(CLK)!=1 ||
	    readl(M+0xcc)!=0x1041 || readl(M+0x10c)!=0x1040 ||
	    readl(M+0xd4)!=0xd040 || readl(M+0x1b0)!=0xb0c0) return -ENODEV;
	for(i=0;i<6;i++)
		if(readl(M+0x2ec+4*i)!=0x18c0)return -ENODEV;
	step=2;
	pins[0]=readl(G);pins[1]=readl(G+0x100);
	host[0]=readl(SD+0x24);host[1]=readl(SD+0x28);
	clock_old=readw(SD+0x2c);
	if(readl(SD+0xfc)!=0x20000 || readl(SD+0x40)!=0x25fc0080 ||
	   (host[1]!=0xb00 && host[1]!=0) || (host[0]&7) || clock_old ||
	   !(pins[0]&EN12) || !(pins[1]&EN123) ||
	   !(readl(G+0xc)&EN12) || !(readl(G+0x10c)&EN123)) return -EBUSY;
	step=3;
	chip=read_reg(ad,0x30,0);
	rail=read_reg(ad,0x31,0x12);
	if (chip!=0x0a || rail!=0x8a || read_reg(ad,0x30,0)!=chip ||
	    read_reg(ad,0x31,0x12)!=rail) return -ENODEV;
	step=4;
	writel(EN123,G+0x124);
	writel(EN12,G+0x24);
	msleep(5);
	if((readl(G)&EN12)||(readl(G+0x100)&EN123))goto restore;
	step=5;
	err=switch_rail(ad,false);
	msleep(100);
	if(read_reg(ad,0x31,0x12)==0x0a) {
		step=6;
		err=switch_rail(ad,true);
	}
restore:
	msleep(20);
	post=read_reg(ad,0x31,0x12);
	if(post!=0x8a)return -EREMOTEIO;
	writel(EN12,G+0x18);
	writel(EN123,G+0x118);
	msleep(150);
	if(err)return err;
	step=7;
	if(!(readl(G)&EN12)||!(readl(G+0x100)&EN123) || (readl(SD+0x24)&7) ||
	   readw(SD+0x2c) || read_reg(ad,0x31,0x12)!=0x8a)return -EIO;
	if(!readl(SD+0x28))writeb(11,SD+0x29);
	if(readl(SD+0x28)!=0xb00)return -EIO;
	step=8;cycles++;
	return 0;
}
static int prepare_card(void)
{
	struct i2c_adapter *ad;
	int ret=-ENOMEM,i;
	for (i=0;i<ARRAY_SIZE(base);i++) {
		maps[i]=ioremap(base[i],i==5?0x100:0x1000);
		if (!maps[i])
			goto out;
	}
	ret=-ENODEV;
	ad=i2c_get_adapter(0);
	if (!ad)
		goto out;
	if (ad->dev.parent && !strcmp(dev_name(ad->dev.parent),"d4037000.twsi") &&
	    !strcmp(ad->name,"ASR1803 PMIC read only") && ad->algo && ad->algo->master_xfer) {
		i2c_lock_bus(ad,I2C_LOCK_SEGMENT);
		ret=sequence(ad);
		i2c_unlock_bus(ad,I2C_LOCK_SEGMENT);
	}
	i2c_put_adapter(ad);
out:
	while (i>0)
		iounmap(maps[--i]);
	return ret;
}
static ssize_t n10_cycle_store(struct device *dev,struct device_attribute *a,const char *buf,size_t n)
{
	int e=-ENODEV;
	struct device *d;
	if(n!=6 || memcmp(buf,"cycle\n",6))return -EINVAL;
	mutex_lock(&n10_lock);
	d=bus_find_device_by_name(&platform_bus_type,NULL,"d4280800.mmc");
	if(d){
		device_lock(d);
		if(d->driver || d->parent!=dev)e=-EBUSY;
		else e=prepare_card();
		device_unlock(d);
		put_device(d);
	}
	rc=e;
	mutex_unlock(&n10_lock);
	return e?e:n;
}
static ssize_t n10_cycle_show(struct device *dev,struct device_attribute *a,char *buf)
{
	int n;
	mutex_lock(&n10_lock);
	n=sysfs_emit(buf,"result=%d step=%d cycles=%u id=%d rail=%d post=%d levels=%08x,%08x host=%08x,%08x clk=%04x\n",
		rc,step,cycles,chip,rail,post,pins[0],pins[1],host[0],host[1],clock_old);
	mutex_unlock(&n10_lock);
	return n;
}
static DEVICE_ATTR_RW(n10_cycle);
static struct attribute *cycle_attrs[]={&dev_attr_n10_cycle.attr,NULL};
NZ_DRIVER(cycle,"N10 radio cycle only while SDH1 detached");
