// SPDX-License-Identifier: GPL-2.0-only
/* Board-specific helpers for the LBF1A_N10 R5. No clock or pin changes on load. */
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_platform.h>
#include <linux/device.h>
#include <linux/io.h>
#include <linux/iopoll.h>
#include <linux/delay.h>
#include <linux/mutex.h>
#include <linux/hwmon.h>

static struct platform_device *nz_board;
static DEFINE_MUTEX(nz_lock);

#define NZ_APBC    0xd4015000
#define NZ_TWSIG   0xd403b028
#define NZ_TWSI    0xd4037000
#define NZ_GPIO    0xd4019000
#define NZ_MUX     0xd401e000
#define NZ_SOC     0xd4282854
#define NZ_SDH     0xd4280800
#define NZ_TEMPS   0xd4013300
#define NZ_RTC     0xd4010000

static u32 sample32(phys_addr_t a)
{
	void __iomem *p = ioremap(a, 4);
	u32 v;
	if (!p)
		return U32_MAX;
	v = readl(p);
	iounmap(p);
	return v;
}
static ssize_t io2_state_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	u32 rt, ts, tw, g, h0, h1;
	int n;
	mutex_lock(&nz_lock);
	rt = sample32(NZ_APBC + 0x28);
	ts = sample32(NZ_APBC + 0x6c);
	tw = sample32(NZ_TWSIG);
	g = sample32(NZ_APBC + 8);
	h0 = sample32(NZ_SOC);
	h1 = sample32(NZ_SOC + 4);
	n = sysfs_emit(buf, "io2=1\nrtc=%08x tsen=%08x twsi=%08x gpio=%08x sdh=%08x,%08x\n",
			rt, ts, tw, g, h0, h1);
	if (rt == 0x83)
		n += sysfs_emit_at(buf, n, "rtc_count=%u\n", sample32(NZ_RTC));
	if (ts == 1)
		n += sysfs_emit_at(buf, n, "tsen_ctrl=%08x status=%08x\n", sample32(NZ_TEMPS), sample32(NZ_TEMPS + 0x10));
	if (ts == 1)
		n += sysfs_emit_at(buf, n, "tsen_mask=%08x timing=%08x emergency=%08x interval=%08x raw=%08x\n",
			sample32(NZ_TEMPS + 8), sample32(NZ_TEMPS + 0x18), sample32(NZ_TEMPS + 0x30),
			sample32(NZ_TEMPS + 0x34), sample32(NZ_TEMPS + 0x14));
	if (tw == 3)
		n += sysfs_emit_at(buf, n, "twsi_bus=%08x ctrl=%08x status=%08x\n",
				sample32(NZ_TWSI), sample32(NZ_TWSI + 0x10), sample32(NZ_TWSI + 0x18));
	if (g == 3) {
		int i;
		n += sysfs_emit_at(buf, n, "pin12=%08x pin123=%08x\n", sample32(NZ_MUX + 0x10c), sample32(NZ_MUX + 0xcc));
		n += sysfs_emit_at(buf, n, "mf0d4=%08x mf1b0=%08x\n",
				sample32(NZ_MUX + 0xd4), sample32(NZ_MUX + 0x1b0));
		for (i = 0; i < 6; i++)
			n += sysfs_emit_at(buf, n, "sdmux%d=%08x\n", i, sample32(NZ_MUX + 0x2ec + i * 4));
	}
	if (h0 == 0x119 && h1 == 0x112)
		n += sysfs_emit_at(buf, n, "sdh1_state=%08x ctrl=%08x caps=%08x version=%08x\n",
			sample32(NZ_SDH + 0x24), sample32(NZ_SDH + 0x28),
			sample32(NZ_SDH + 0x40), sample32(NZ_SDH + 0xfc));
	n += sysfs_emit_at(buf, n, "io2_rev=2\n");
	mutex_unlock(&nz_lock);
	return n;
}
static DEVICE_ATTR_RO(io2_state);
#include "nz-actions.h"

/* System pad and 32 kHz selection as used by the factory on this board.
 * Separate explicit read so loading the module cannot touch these buses. */
static ssize_t io2_pads_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	int n;
	mutex_lock(&nz_lock);
	if (sample32(NZ_APBC + 8) != 3)
		n = -EHOSTDOWN;
	else
		n = sysfs_emit(buf, "sdh_sys=%08x pad_sys=%08x clk32=%08x\n",
			sample32(0xd4282d18), sample32(0xd4090110), sample32(0xd4050018));
	mutex_unlock(&nz_lock);
	return n;
}
static DEVICE_ATTR_RO(io2_pads);
static struct attribute *io2_attrs[] = {
	&dev_attr_io2_state.attr,
	&dev_attr_io2_pads.attr,
	&dev_attr_io2_prepare.attr,
	NULL,
};
ATTRIBUTE_GROUPS(io2);
static int __init lbf_io2_init(void)
{
	struct device_node *node;
	int ret;
	if (of_property_read_bool(of_root, "lbf,virtual-peripherals") ||
	    !of_property_read_bool(of_root, "lbf,n10-io2") ||
	    !of_machine_is_compatible("lab,nz-r5-timer-test"))
		return -ENODEV;
	node = of_find_compatible_node(NULL, NULL, "lbf,asr1803-bringup");
	if (!node)
		return -ENODEV;
	nz_board = of_find_device_by_node(node);
	of_node_put(node);
	if (!nz_board)
		return -ENODEV;
	ret = device_add_groups(&nz_board->dev, io2_groups);
	if (ret)
		put_device(&nz_board->dev);
	return ret;
}
static void __exit lbf_io2_exit(void)
{
	device_remove_groups(&nz_board->dev, io2_groups);
	put_device(&nz_board->dev);
}
module_init(lbf_io2_init);
module_exit(lbf_io2_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("LBF1A_N10 R5 board-specific peripheral checks");
