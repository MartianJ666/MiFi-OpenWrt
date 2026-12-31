// SPDX-License-Identifier: GPL-2.0-only
/* Off by default. Fixed, read-only, on-demand register snapshots on LBF1A_N10.
 * The probe maps resources but performs no bus access. Avoid all target-bus
 * accesses unless the inherited gate and mux state match our expectations.
 * This driver never reads the PMIC, an SDIO card, or the contents of flash.
 */
#include <linux/device.h>
#include <linux/platform_device.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/slab.h>
#include <linux/io.h>
#include <linux/sysfs.h>
enum nz_res { GI, RT, TS, TW, SD, FL, GPIO, MUX, RTC, TEMP, HOST, END };
static const struct {
	const char *name;
	u32 address;
	u32 size;
} nz_window[END] = {
	[GI] = { "gpio", 0xd4015008, 4 },
	[RT] = { "rtc", 0xd4015028, 4 },
	[TS] = { "tsen", 0xd401506c, 4 },
	[TW] = { "twsi2", 0xd403b028, 4 },
	[SD] = { "sdh", 0xd4282854, 8 },
	[FL] = { "nor", 0xd4282860, 4 },
	[GPIO] = { "gpio-data", 0xd4019000, 0x110 },
	[MUX] = { "mfp", 0xd401e000, 0x330 },
	[RTC] = { "rtc-data", 0xd4010000, 4 },
	[TEMP] = { "tsen-data", 0xd4013300, 0x18 },
	[HOST] = { "sdh1", 0xd4280800, 0x100 }
};
struct nz_observe {
	void __iomem *v[END];
};
static bool ready(u32 gate, u32 mask, u32 value)
{
	return gate != U32_MAX && (gate & mask) == value;
}
static ssize_t gates_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	struct nz_observe *o = dev_get_drvdata(dev);
	int i, n = 0;
	for (i = GI; i <= FL; i++)
		n += sysfs_emit_at(buf, n, "%s %08x\n", nz_window[i].name, readl(o->v[i]));
	return n + sysfs_emit_at(buf, n, "sdh1 %08x\n", readl(o->v[SD]+4));
}
static DEVICE_ATTR_RO(gates);
static bool nz_mux_state(struct nz_observe *o)
{
	unsigned int i;
	if (!ready(readl(o->v[GI]), 7, 3))
		return false;
	for (i = 0; i < 6; i++)
		if (readl(o->v[MUX] + 0x2ec + 4*i) != 0x18c0)
			return false;
	return true;
}
static ssize_t pins_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	struct nz_observe *o = dev_get_drvdata(dev);
	static const u16 bank[] = {0,4,8,0x100};
	unsigned int i;
	int n = 0;
	if (!ready(readl(o->v[GI]), 7, 3))
		return sysfs_emit(buf,"gpio gated\n");
	for (i = 0; i < ARRAY_SIZE(bank); i++) {
		void __iomem *b = o->v[GPIO]+bank[i];
		n += sysfs_emit_at(buf,n,"bank%u %08x %08x\n",i,readl(b),readl(b+12));
	}
	for (i = 0; i < 6; i++)
		n += sysfs_emit_at(buf,n,"mux%u %08x\n",i,readl(o->v[MUX]+0x2ec+4*i));
	return n;
}
static DEVICE_ATTR_RO(pins);
static ssize_t sensors_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	struct nz_observe *o = dev_get_drvdata(dev);
	int n = 0;
	if (ready(readl(o->v[RT]),0x87,0x83))
		n = sysfs_emit(buf,"rtc %u\n",readl(o->v[RTC]));
	else
		n = sysfs_emit(buf,"rtc gated\n");
	if (ready(readl(o->v[TS]),3,1) && ready(readl(o->v[TEMP]),0x81,0x81))
		n += sysfs_emit_at(buf,n,"tsen_raw %u\n",readl(o->v[TEMP]+0x14)&0xffff);
	else
		n += sysfs_emit_at(buf,n,"tsen_raw gated\n");
	return n;
}
static DEVICE_ATTR_RO(sensors);
static ssize_t controller_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	struct nz_observe *o = dev_get_drvdata(dev);
	void __iomem *h = o->v[HOST];
	if (readl(o->v[SD]) != 0x119 || readl(o->v[SD]+4) != 0x112)
		return sysfs_emit(buf,"sdh1 gated\n");
	if (!nz_mux_state(o))
		return sysfs_emit(buf,"sdh1 pinmux unknown\n");
	return sysfs_emit(buf,"host_ver %04x\npower %02x\npresent %08x\n",
			  readw(h+0xfe), readb(h+0x29), readl(h+0x24));
}
static DEVICE_ATTR_RO(controller);
static struct attribute *nz_survey_attrs[] = {
	&dev_attr_gates.attr, &dev_attr_pins.attr, &dev_attr_sensors.attr,
	&dev_attr_controller.attr, NULL
};
ATTRIBUTE_GROUPS(nz_survey);
static int nz_survey_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct nz_observe *o;
	int i;
	o = devm_kzalloc(dev,sizeof(*o),GFP_KERNEL);
	if (!o)
		return -ENOMEM;
	for (i = 0; i < END; i++) {
		struct resource *r = platform_get_resource(pdev,IORESOURCE_MEM,i);
		if (!r || r->start != nz_window[i].address || resource_size(r) != nz_window[i].size)
			return -EINVAL;
		o->v[i] = devm_ioremap_resource(dev,r);
		if (IS_ERR(o->v[i]))
			return PTR_ERR(o->v[i]);
	}
	platform_set_drvdata(pdev,o);
	return devm_device_add_groups(dev,nz_survey_groups);
}
static const struct of_device_id nz_survey_of[] = {
	{ .compatible = "lbf,asr1803-survey" }, {}
};
static struct platform_driver nz_survey_driver = {
	.probe = nz_survey_probe,
	.driver = { .name = "nz-survey", .of_match_table = nz_survey_of }
};
builtin_platform_driver(nz_survey_driver);
