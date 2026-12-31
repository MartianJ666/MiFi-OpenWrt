// SPDX-License-Identifier: GPL-2.0-only
/* LBF1A_N10 optional diagnostics profile. No probing of child controllers
 * until a specific request is made. This is not a generic MMIO interface.
 * The child nodes live under a non-simple bus, not the root platform bus.
 * Only existing bootloader pin states and clocks are accepted.
 */
#include <linux/io.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of_platform.h>
#include <linux/slab.h>

enum nz_target { NZ_GPIO, NZ_LEDS, NZ_RTC, NZ_TEMP, NZ_FLASH, NZ_PMIC, NZ_SDIO, NZ_COUNT };
static const struct {
	const char *name;
	const char *node;
	const char *compatible;
} nz_child[NZ_COUNT] = {
	[NZ_GPIO]  = { "gpio", "gpio", "lbf,asr1803-gpio" },
	[NZ_LEDS]  = { "leds", "leds", "gpio-leds" },
	[NZ_RTC]   = { "rtc", "rtc", "lbf,asr1803-rtc-ro" },
	[NZ_TEMP]  = { "temp", "tsen", "lbf,asr1803-tsen-ro" },
	[NZ_FLASH] = { "nor", "flash", "lbf,asr1803-nor-ro" },
	[NZ_PMIC]  = { "pmic", "twsi", "lbf,asr1803-twsi2-ro" },
	[NZ_SDIO]  = { "sdio", "mmc", "lbf,asr1803-sdh1" },
};
struct nz_board {
	struct mutex lock;
	struct platform_device *created[NZ_COUNT];
	int result[NZ_COUNT];
};
static bool nz_gate32(phys_addr_t where, u32 mask, u32 value)
{
	void __iomem *reg = ioremap(where, 4);
	u32 v;
	if (!reg)
		return false;
	v = readl(reg);
	iounmap(reg);
	return v != U32_MAX && (v & mask) == value;
}
static bool nz_preflight(struct nz_board *b, int target)
{
	int i;
	switch (target) {
	case NZ_RTC:
		return nz_gate32(0xd4015028, 0x87, 0x83);
	case NZ_TEMP:
		return nz_gate32(0xd401506c, 3, 1) &&
			nz_gate32(0xd4013300, 0x81, 0x81);
	case NZ_FLASH:
		return nz_gate32(0xd4282860, 9, 9);
	case NZ_PMIC:
		return nz_gate32(0xd403b028, 7, 3) &&
			nz_gate32(0xd4037010, 0x407f, 0x60) &&
			nz_gate32(0xd4037018, 0x0cec, 0);
	case NZ_GPIO:
		return nz_gate32(0xd4015008, 7, 3);
	case NZ_LEDS:
		if (!b->created[NZ_GPIO] || !device_is_bound(&b->created[NZ_GPIO]->dev) ||
		    !nz_gate32(0xd4015008, 7, 3))
			return false;
		for (i = 0; i < 8; i++)
			if ((BIT(i) & 0xcf) && !nz_gate32(0xd401e0dc + 4*i, U32_MAX, 0x1000))
				return false;
		return true;
	case NZ_SDIO:
		if (!nz_gate32(0xd4015008, 7, 3) ||
		    !nz_gate32(0xd4282854, U32_MAX, 0x119) ||
		    !nz_gate32(0xd4282858, U32_MAX, 0x112))
			return false;
		for (i = 0; i < 6; i++)
			if (!nz_gate32(0xd401e2ec + 4*i, U32_MAX, 0x18c0))
				return false;
		/* Stock 0x0b selection inherited, card bus idle. Do not set VDD. */
		return nz_gate32(0xd42808fc, U32_MAX, 0x00020000) &&
			nz_gate32(0xd4280840, U32_MAX, 0x25fc0080) &&
			nz_gate32(0xd4280828, 0xff00, 0x0b00) &&
			nz_gate32(0xd4280824, 7, 0);
	default:
		return false;
	}
}
static ssize_t targets_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	struct nz_board *b = dev_get_drvdata(dev);
	int i, n = 0;
	mutex_lock(&b->lock);
	for (i = 0; i < NZ_COUNT; i++) {
		struct platform_device *p = b->created[i];
		const char *state = !p ? (b->result[i] ? "rejected" : "idle") :
			(device_is_bound(&p->dev) ? "bound" : "unbound");
		n += sysfs_emit_at(buf, n, "%s %s %d\n", nz_child[i].name, state, b->result[i]);
	}
	mutex_unlock(&b->lock);
	return n;
}
static DEVICE_ATTR_RO(targets);
static ssize_t enable_store(struct device *dev, struct device_attribute *attr,
			    const char *buf, size_t count)
{
	struct nz_board *b = dev_get_drvdata(dev);
	struct device_node *n;
	struct platform_device *p;
	int i, ret = 0;

	if (!count || count > 8 || memchr(buf, '\0', count))
		return -EINVAL;
	for (i = 0; i < NZ_COUNT; i++)
		if (sysfs_streq(buf, nz_child[i].name))
			break;
	if (i == NZ_COUNT)
		return -EINVAL;
	mutex_lock(&b->lock);
	if (b->created[i]) {
		mutex_unlock(&b->lock);
		return -EALREADY;
	}
	n = of_get_child_by_name(dev->of_node, nz_child[i].node);
	if (!n || !of_device_is_compatible(n, nz_child[i].compatible) ||
	    of_property_read_bool(n, "lbf,synthetic-loopback")) {
		ret = -EINVAL;
		goto out;
	}
	if (!nz_preflight(b, i)) {
		ret = -EHOSTDOWN;
		goto out;
	}
	p = of_platform_device_create(n, NULL, dev);
	if (!p) {
		ret = -ENODEV;
		goto out;
	}
	b->created[i] = p;
	if (!device_is_bound(&p->dev))
		ret = -ENXIO;
out:
	of_node_put(n);
	b->result[i] = ret;
	mutex_unlock(&b->lock);
	dev_info(dev, "requested %s rc=%d\n", nz_child[i].name, ret);
	return ret ? ret : count;
}
static DEVICE_ATTR_WO(enable);
static struct attribute *nz_control_attrs[] = { &dev_attr_targets.attr, &dev_attr_enable.attr, NULL };
ATTRIBUTE_GROUPS(nz_control);
static int nz_control_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct nz_board *b;
	if (of_property_read_bool(of_root, "lbf,virtual-peripherals"))
		return -EINVAL;
	b = devm_kzalloc(dev, sizeof(*b), GFP_KERNEL);
	if (!b)
		return -ENOMEM;
	mutex_init(&b->lock);
	platform_set_drvdata(pdev, b);
	return devm_device_add_groups(dev, nz_control_groups);
}
static const struct of_device_id nz_ctrl_of[] = {
	{ .compatible = "lbf,asr1803-bringup" }, {}
};
static struct platform_driver nz_ctrl_driver = {
	.probe = nz_control_probe,
	.driver = { .name = "nz-bringup", .of_match_table = nz_ctrl_of,
		    .suppress_bind_attrs = true }
};
builtin_platform_driver(nz_ctrl_driver);
