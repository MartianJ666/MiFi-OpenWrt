// SPDX-License-Identifier: GPL-2.0-only
/* ASR18xx TSEN. Observe only the two N10 idle states, both with the
 * reset emergency limit. Do not change any existing programmed limit. */
#include "nz-board.h"
#define TSEN 0xd4013300
#define GATE 0xd401506c
#define CTRL 0x01800089
#define TRIP (281+115)
static u32 previous,raw[3],active,flags,em,mask;
static int result=-EAGAIN;
static int activate(void)
{
	void __iomem *g,*t;
	int ret=-ENOMEM,i;
	g=ioremap(GATE,4);
	if (!g)
		return ret;
	t=ioremap(TSEN,0x38);
	if (!t)
		goto close;
	ret=-EHOSTDOWN;
	if (readl(g)!=2)
		goto out;
	writel(0,g);
	udelay(10);
	writel(1,g);
	usleep_range(80,160);
	if (readl(g)!=1)
		goto release;
	ret=-EBUSY;
	previous=readl(t+8);
	if (readl(t)!=0x00200880 || (previous && previous!=0x3ff) ||
	    readl(t+0x10) || readl(t+0x18)!=0x00400044 ||
	    readl(t+0x30)!=0xffff || readl(t+0x34))
		goto release;
	ret=-EIO;
	writel(TRIP,t+0x30);
	if (readl(t+0x30)!=TRIP)
		goto restore;
	/* Mask the two unused trend interrupts, leave emergency active. */
	writel((previous|6U)&~BIT(9),t+8);
	writel(6400,t+0x34);
	if (readl(t+8)!=((previous|6U)&~BIT(9)) || readl(t+0x34)!=6400)
		goto restore;
	writel(CTRL,t);
	for (i=0;i<3;i++) {
		msleep(260);
		active=readl(t);
		raw[i]=readl(t+0x14)&0xffff;
		flags=readl(t+0x10);
		mask=readl(t+8);
		em=readl(t+0x30);
		if (flags&BIT(9) || (raw[i]>=TRIP && raw[i]<=430)) {
			ret=-EOVERFLOW;
			goto out;
		}
	}
	if (active==CTRL && !(mask&BIT(9)) && em==TRIP &&
	    raw[0]>=241 && raw[0]<TRIP && raw[1]>=241 &&
	    raw[1]<TRIP && raw[2]>=241 && raw[2]<TRIP) {
		ret=0;
		goto out;
	}
	ret=-ERANGE;
restore:
	if (readl(t+0x10)&BIT(9)) {
		ret=-EOVERFLOW;
		goto out;
	}
	writel(0x00200880,t);
	writel(0,t+0x34);
	writel(previous,t+8);
	writel(0xffff,t+0x30);
release:
	writel(2,g);
out:
	iounmap(t);
close:
	iounmap(g);
	return ret;
}
static ssize_t n10_thermal_store(struct device *dev, struct device_attribute *attr,
				const char *buf,size_t n)
{
	int r;
	if (n!=6 || memcmp(buf,"start\n",6))
		return -EINVAL;
	mutex_lock(&n10_lock);
	if (result!=-EAGAIN)
		r=-EALREADY;
	else
		r=result=activate();
	mutex_unlock(&n10_lock);
	return r ? r : n;
}
static ssize_t n10_thermal_show(struct device *dev, struct device_attribute *attr,char *buf)
{
	int n;
	mutex_lock(&n10_lock);
	n=sysfs_emit(buf,"result=%d previous=%08x ctrl=%08x raw=%u,%u,%u flags=%08x mask=%08x emergency=%08x\n",
		result,previous,active,raw[0],raw[1],raw[2],flags,mask,em);
	mutex_unlock(&n10_lock);
	return n;
}
static DEVICE_ATTR_RW(n10_thermal);
static struct attribute *therm_attrs[]={&dev_attr_n10_thermal.attr,NULL};
NZ_DRIVER(therm,"ASR1803 N10 bounded TSEN auto-mode initialization");
