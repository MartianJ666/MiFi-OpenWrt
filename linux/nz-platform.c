// SPDX-License-Identifier: GPL-2.0-only
/* LBF1A_N10 ASR1803 R5. Use the owner's inherited clocks only.
 * Output is limited to the six LED lines identified in this board's code.
 * No PMIC, radio, clock or flash write is implemented in this file.
 */
#include <linux/gpio/driver.h>
#include <linux/hwmon.h>
#include <linux/io.h>
#include <linux/module.h>
#include <linux/mtd/mtd.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/rtc.h>
#include <linux/sizes.h>
#include <linux/slab.h>
#include <linux/sysfs.h>

#define NZ_LED_PINS 0xcf
struct nz_gpio {
	struct gpio_chip gc;
	void __iomem *base, *mfp;
	u32 outputs;
};
static const u16 nz_banks[] = { 0, 4, 8, 0x100 };
static inline void __iomem *nz_port(struct nz_gpio *ng, unsigned int n)
{
	return ng->base + nz_banks[n >> 5];
}
static bool nz_led(struct nz_gpio *ng, unsigned int n)
{
	return n < 8 && (ng->outputs & BIT(n));
}
static int nz_dir(struct gpio_chip *gc, unsigned int n)
{
	struct nz_gpio *ng = gpiochip_get_data(gc);
	return (readl(nz_port(ng, n) + 0xc) & BIT(n & 31)) ?
		GPIO_LINE_DIRECTION_OUT : GPIO_LINE_DIRECTION_IN;
}
static int nz_get(struct gpio_chip *gc, unsigned int n)
{
	struct nz_gpio *ng = gpiochip_get_data(gc);
	return !!(readl(nz_port(ng, n)) & BIT(n & 31));
}
static void nz_set(struct gpio_chip *gc, unsigned int n, int high)
{
	struct nz_gpio *ng = gpiochip_get_data(gc);
	if (nz_led(ng, n))
		writel(BIT(n), ng->base + (high ? 0x18 : 0x24));
}
static int nz_input(struct gpio_chip *gc, unsigned int n)
{
	struct nz_gpio *ng = gpiochip_get_data(gc);
	if (nz_dir(gc, n) == GPIO_LINE_DIRECTION_IN)
		return 0;
	if (!nz_led(ng, n))
		return -EPERM;
	writel(BIT(n), ng->base + 0x60);
	return 0;
}
static int nz_output(struct gpio_chip *gc, unsigned int n, int high)
{
	struct nz_gpio *ng = gpiochip_get_data(gc);
	if (!nz_led(ng, n))
		return -EPERM;
	nz_set(gc, n, high);
	writel(0x1000, ng->mfp + 0xdc + 4 * n);
	writel(BIT(n), ng->base + 0x54);
	return 0;
}
static ssize_t levels_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	struct nz_gpio *ng = dev_get_drvdata(dev);
	int i, len = 0;
	for (i = 0; i < ARRAY_SIZE(nz_banks); i++) {
		void __iomem *p = ng->base + nz_banks[i];
		len += sysfs_emit_at(buf, len, "%d %08x %08x\n", i * 32, readl(p), readl(p + 0xc));
	}
	return len;
}
static DEVICE_ATTR_RO(levels);
static ssize_t sdio_pins_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	struct nz_gpio *ng = dev_get_drvdata(dev);
	int i, len = 0;
	for (i = 0; i < 6; i++)
		len += sysfs_emit_at(buf, len, "%03x %08x\n", 0x2ec + i*4,
				     readl(ng->mfp + 0x2ec + i*4));
	return len;
}
static DEVICE_ATTR_RO(sdio_pins);
static struct attribute *nz_gpio_attrs[] = { &dev_attr_levels.attr, &dev_attr_sdio_pins.attr, NULL };
ATTRIBUTE_GROUPS(nz_gpio);
static int nz_gated(struct platform_device *pdev, u32 mask, u32 ready)
{
	void __iomem *clk = devm_platform_ioremap_resource_byname(pdev, "gate");
	u32 v;
	if (IS_ERR(clk))
		return PTR_ERR(clk);
	v = readl(clk);
	if (v == U32_MAX || (v & mask) != ready)
		return dev_err_probe(&pdev->dev, -ENODEV, "clock not inherited (%08x)\n", v);
	return 0;
}
static int nz_gpio_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct nz_gpio *ng;
	int err = nz_gated(pdev, 7, 3);
	if (err)
		return err;
	ng = devm_kzalloc(dev, sizeof(*ng), GFP_KERNEL);
	if (!ng)
		return -ENOMEM;
	ng->base = devm_platform_ioremap_resource(pdev, 0);
	if (IS_ERR(ng->base))
		return PTR_ERR(ng->base);
	ng->mfp = devm_platform_ioremap_resource(pdev, 1);
	if (IS_ERR(ng->mfp))
		return PTR_ERR(ng->mfp);
	device_property_read_u32(dev, "lbf,led-mask", &ng->outputs);
	if (ng->outputs & ~NZ_LED_PINS)
		return -EINVAL;
	platform_set_drvdata(pdev, ng);
	ng->gc = (struct gpio_chip) {
		.label = "asr1803-gpio", .parent = dev, .owner = THIS_MODULE,
		.base = -1, .ngpio = 128, .get_direction = nz_dir,
		.direction_input = nz_input, .direction_output = nz_output,
		.get = nz_get, .set = nz_set,
	};
	err = devm_gpiochip_add_data(dev, &ng->gc, ng);
	if (err)
		return err;
	return devm_device_add_groups(dev, nz_gpio_groups);
}
static int nz_time(struct device *dev, struct rtc_time *tm)
{
	void __iomem *base = dev_get_drvdata(dev);
	u32 secs = readl(base);
	if (secs == U32_MAX)
		return -EIO;
	rtc_time64_to_tm(secs, tm);
	return 0;
}
static const struct rtc_class_ops nz_rtc_ops = { .read_time = nz_time };
static int nz_rtc_probe(struct platform_device *pdev)
{
	struct rtc_device *rtc;
	void __iomem *base;
	int err = nz_gated(pdev, 0x87, 0x83);
	if (err)
		return err;
	base = devm_platform_ioremap_resource(pdev, 0);
	if (IS_ERR(base))
		return PTR_ERR(base);
	platform_set_drvdata(pdev, base);
	rtc = devm_rtc_allocate_device(&pdev->dev);
	if (IS_ERR(rtc))
		return PTR_ERR(rtc);
	rtc->ops = &nz_rtc_ops;
	rtc->range_max = U32_MAX;
	return devm_rtc_register_device(rtc);
}
static umode_t nz_visible(const void *data, enum hwmon_sensor_types type, u32 attr, int ch)
{
	return type == hwmon_temp && attr == hwmon_temp_input ? 0444 : 0;
}
static int nz_temp(struct device *dev, enum hwmon_sensor_types type, u32 attr,
		   int ch, long *value)
{
	void __iomem *base = dev_get_drvdata(dev);
	u32 ctrl = readl(base);
	int t;
	if (type != hwmon_temp || attr != hwmon_temp_input)
		return -EOPNOTSUPP;
	if ((ctrl & 0x81) != 0x81 || ctrl == U32_MAX)
		return -ENODATA;
	t = (int)(readl(base + 0x14) & 0xffff) - 281;
	if (t < -40 || t > 120)
		return -ERANGE;
	*value = t * 1000;
	return 0;
}
static const struct hwmon_ops nz_temp_ops = { .is_visible = nz_visible, .read = nz_temp };
static const struct hwmon_channel_info *nz_temp_ch[] = {
	HWMON_CHANNEL_INFO(temp, HWMON_T_INPUT), NULL
};
static const struct hwmon_chip_info nz_temp_chip = { .ops = &nz_temp_ops, .info = nz_temp_ch };
static int nz_tsen_probe(struct platform_device *pdev)
{
	void __iomem *base;
	int err = nz_gated(pdev, 3, 1);
	if (err)
		return err;
	base = devm_platform_ioremap_resource(pdev, 0);
	if (IS_ERR(base))
		return PTR_ERR(base);
	return PTR_ERR_OR_ZERO(devm_hwmon_device_register_with_info(&pdev->dev,
			"asr1803", base, &nz_temp_chip, NULL));
}
struct nz_rom {
	struct mtd_info mtd;
	void __iomem *window;
};
static int nz_rom_read(struct mtd_info *mtd, loff_t from, size_t len,
		       size_t *retlen, u_char *p)
{
	struct nz_rom *rom = container_of(mtd, struct nz_rom, mtd);
	*retlen = 0;
	if (from < 0 || from > mtd->size || len > mtd->size - from)
		return -EINVAL;
	while (len) {
		u32 v = readl(rom->window + (from & ~3ULL));
		size_t off = from & 3;
		size_t n = min(len, 4 - off);
		memcpy(p, ((u8 *)&v) + off, n);
		p += n;
		from += n;
		len -= n;
		*retlen += n;
	}
	return 0;
}
static void nz_unreg_mtd(void *ptr)
{
	mtd_device_unregister(ptr);
}
static int nz_rom_probe(struct platform_device *pdev)
{
	static const char * const parsers[] = { NULL };
	struct device *dev = &pdev->dev;
	struct nz_rom *rom;
	struct resource *r;
	int err = nz_gated(pdev, 9, 9);
	if (err)
		return err;
	rom = devm_kzalloc(dev, sizeof(*rom), GFP_KERNEL);
	if (!rom)
		return -ENOMEM;
	rom->window = devm_platform_get_and_ioremap_resource(pdev, 0, &r);
	if (IS_ERR(rom->window))
		return PTR_ERR(rom->window);
	if (r->start != 0x80000000 || resource_size(r) != SZ_8M)
		return -EINVAL;
	rom->mtd = (struct mtd_info) {
		.type = MTD_ROM, .flags = MTD_CAP_ROM | MTD_NO_ERASE, .size = SZ_8M,
		.erasesize = 4096, .writesize = 1, .owner = THIS_MODULE,
		.name = "asr1803-rom", .dev.parent = dev, ._read = nz_rom_read,
	};
	/* Explicitly avoid probing for writeable flash, CFI or partition formats. */
	err = mtd_device_parse_register(&rom->mtd, parsers, NULL, NULL, 0);
	if (err)
		return err;
	return devm_add_action_or_reset(dev, nz_unreg_mtd, &rom->mtd);
}
#define NZ_DRIVER(id, cf, func) \
static const struct of_device_id nz_##id##_of[] = { { .compatible = cf }, {} }; \
static struct platform_driver nz_##id##_driver = { \
	.probe = func, .driver = { .name = "nz-" #id, .of_match_table = nz_##id##_of } \
}
NZ_DRIVER(gpio, "lbf,asr1803-gpio", nz_gpio_probe);
NZ_DRIVER(rtc, "lbf,asr1803-rtc-ro", nz_rtc_probe);
NZ_DRIVER(tsen, "lbf,asr1803-tsen-ro", nz_tsen_probe);
NZ_DRIVER(rom, "lbf,asr1803-nor-ro", nz_rom_probe);
static struct platform_driver * const nz_drivers[] = {
	&nz_gpio_driver, &nz_rtc_driver, &nz_tsen_driver, &nz_rom_driver
};
static int __init nz_platform_init(void)
{
	return platform_register_drivers(nz_drivers, ARRAY_SIZE(nz_drivers));
}
device_initcall(nz_platform_init);
