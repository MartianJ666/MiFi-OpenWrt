// SPDX-License-Identifier: GPL-2.0-only
/* LBF1A TWSI2, polling. Only allow a one-byte register-index phase followed
 * by a one-byte read from a known PMIC register. No writes to PMIC data.
 * PMIC power-on and voltage configuration remain with the bootloader. */
#include <linux/i2c.h>
#include <linux/input.h>
#include <linux/iopoll.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/power_supply.h>

#define DBR 8
#define CTRL 0x10
#define STATUS 0x18
#define TX_DONE BIT(6)
#define RX_DONE BIT(7)
#define LOST BIT(5)
#define BUS_ERR BIT(10)
#define START BIT(0)
#define STOP BIT(1)
#define NAK BIT(2)
#define XFER BIT(3)
#define ABORT_M BIT(4)
#define TWSI_ENABLE (BIT(5) | BIT(6))
#define PM_BASE 0x30
#define PM_POWER 0x31
struct nz_pmic {
	void __iomem *regs;
	struct i2c_adapter bus;
	u8 chip;
};
static int nz_byte(struct nz_pmic *p, u32 ctrl, u32 done, int out)
{
	u32 v;
	int ret;
	writel(TX_DONE | RX_DONE | LOST | BUS_ERR, p->regs + STATUS);
	if (out >= 0)
		writel(out, p->regs + DBR);
	writel(ctrl | XFER, p->regs + CTRL);
	ret = readl_poll_timeout(p->regs + STATUS, v,
				 v & (done | BUS_ERR | LOST), 10, 10000);
	if (ret)
		return ret;
	if (v & LOST)
		return -EAGAIN;
	if (v & BUS_ERR)
		return -ENXIO;
	return 0;
}
static int nz_read_pair(struct i2c_adapter *bus, struct i2c_msg *m, int n)
{
	struct nz_pmic *p = i2c_get_adapdata(bus);
	u32 old, c, v;
	int err;
	u8 reg;
	if (n != 2 || m[0].addr != m[1].addr || m[0].len != 1 ||
	    m[1].len != 1 || m[0].flags || m[1].flags != I2C_M_RD)
		return -EOPNOTSUPP;
	reg = m[0].buf[0];
	if (!(m[0].addr == PM_BASE && (reg == 0 || reg == 1 || reg == 0x10)) &&
	    !(m[0].addr == PM_POWER && reg == 0x12))
		return -EACCES;
	old = readl(p->regs + CTRL);
	v = readl(p->regs + STATUS);
	if ((old & TWSI_ENABLE) != TWSI_ENABLE || (old & 0x401f) ||
	    (v & (BIT(11) | BIT(3) | BIT(2) | TX_DONE | RX_DONE | LOST | BUS_ERR)))
		return -EBUSY;
	/* Mask unit interrupt enables during this bounded polled transfer. */
	c = old & ~GENMASK(13, 8);
	err = nz_byte(p, c | START, TX_DONE, m[0].addr << 1);
	if (!err)
		err = nz_byte(p, c | STOP, TX_DONE, reg);
	if (!err)
		err = nz_byte(p, c | START, TX_DONE, (m[0].addr << 1) | 1);
	if (!err)
		err = nz_byte(p, c | NAK | STOP, RX_DONE, -1);
	if (!err)
		m[1].buf[0] = readl(p->regs + DBR) & 0xff;
	if (err && err != -EAGAIN) {
		writel(c | ABORT_M, p->regs + CTRL);
		readl_poll_timeout(p->regs + STATUS, v, !(v & (BIT(2) | BIT(3))), 10, 2000);
	}
	writel(TX_DONE | RX_DONE | LOST | BUS_ERR, p->regs + STATUS);
	writel(old, p->regs + CTRL);
	return err ? err : 2;
}
static u32 nz_functions(struct i2c_adapter *adap)
{
	return I2C_FUNC_SMBUS_READ_BYTE_DATA;
}
static const struct i2c_algorithm nz_algo = {
	.master_xfer = nz_read_pair,
	.functionality = nz_functions,
};
static int nz_reg(struct nz_pmic *p, u8 addr, u8 idx)
{
	u8 v;
	struct i2c_msg m[2] = {
		{ .addr = addr, .len = 1, .buf = &idx },
		{ .addr = addr, .len = 1, .flags = I2C_M_RD, .buf = &v }
	};
	int err = i2c_transfer(&p->bus, m, 2);
	return err == 2 ? v : err < 0 ? err : -EIO;
}
static ssize_t pmic_id_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	struct nz_pmic *p = dev_get_drvdata(dev);
	return sysfs_emit(buf, "0x%02x\n", p->chip);
}
static DEVICE_ATTR_RO(pmic_id);
static ssize_t rail12_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	int r = nz_reg(dev_get_drvdata(dev), PM_POWER, 0x12);
	if (r < 0)
		return r;
	return sysfs_emit(buf, "0x%02x\n", r);
}
static DEVICE_ATTR_RO(rail12);
static struct attribute *nz_pm_attrs[] = { &dev_attr_pmic_id.attr, &dev_attr_rail12.attr, NULL };
ATTRIBUTE_GROUPS(nz_pm);
static enum power_supply_property nz_props[] = { POWER_SUPPLY_PROP_ONLINE };
static int nz_supply(struct power_supply *psy, enum power_supply_property prop,
		     union power_supply_propval *val)
{
	struct nz_pmic *p = power_supply_get_drvdata(psy);
	int r;
	if (prop != POWER_SUPPLY_PROP_ONLINE)
		return -EINVAL;
	r = nz_reg(p, PM_BASE, 1);
	if (r < 0)
		return r;
	val->intval = !!(r & 6);
	return 0;
}
static const struct power_supply_desc nz_supply_desc = {
	.name = "asr1803-usb", .type = POWER_SUPPLY_TYPE_USB,
	.get_property = nz_supply, .properties = nz_props,
	.num_properties = ARRAY_SIZE(nz_props),
};
static void nz_onkey(struct input_dev *input)
{
	int v = nz_reg(input_get_drvdata(input), PM_BASE, 1);
	if (v >= 0) {
		input_report_key(input, KEY_POWER, v & 1);
		input_sync(input);
	}
}
static int nz_pmic_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct power_supply_config cfg = {};
	void __iomem *gate;
	struct nz_pmic *p;
	struct input_dev *input;
	struct power_supply *psy;
	int ret, id;
	gate = devm_platform_ioremap_resource(pdev, 1);
	if (IS_ERR(gate))
		return PTR_ERR(gate);
	if ((readl(gate) & 7) != 3)
		return -ENODEV;
	p = devm_kzalloc(dev, sizeof(*p), GFP_KERNEL);
	if (!p)
		return -ENOMEM;
	p->regs = devm_platform_ioremap_resource(pdev, 0);
	if (IS_ERR(p->regs))
		return PTR_ERR(p->regs);
	p->bus.owner = THIS_MODULE;
	p->bus.dev.parent = dev;
	p->bus.algo = &nz_algo;
	strscpy(p->bus.name, "ASR1803 PMIC read only", sizeof(p->bus.name));
	i2c_set_adapdata(&p->bus, p);
	platform_set_drvdata(pdev, p);
	ret = devm_i2c_add_adapter(dev, &p->bus);
	if (ret)
		return ret;
	id = nz_reg(p, PM_BASE, 0);
	if (id < 0)
		return id;
	if (!id || id == 0xff || id != nz_reg(p, PM_BASE, 0))
		return -ENODEV;
	p->chip = id;
	ret = devm_device_add_groups(dev, nz_pm_groups);
	if (ret)
		return ret;
	dev_info(dev, "PMIC read ID 0x%02x\n", id);
	/* Limit ONKEY and EXTON interpretation to the ID families with evidence. */
	if ((id >> 3) != 1 && (id >> 3) != 2)
		return 0;
	cfg.drv_data = p;
	psy = devm_power_supply_register(dev, &nz_supply_desc, &cfg);
	if (IS_ERR(psy))
		return PTR_ERR(psy);
	input = devm_input_allocate_device(dev);
	if (!input)
		return -ENOMEM;
	input->name = "ASR1803 PMIC ONKEY";
	input->id.bustype = BUS_I2C;
	input_set_drvdata(input, p);
	input_set_capability(input, EV_KEY, KEY_POWER);
	ret = input_setup_polling(input, nz_onkey);
	if (ret)
		return ret;
	input_set_poll_interval(input, 100);
	return input_register_device(input);
}
static const struct of_device_id nz_pm_of[] = {
	{ .compatible = "lbf,asr1803-twsi2-ro" }, {}
};
static struct platform_driver nz_pm_driver = {
	.probe = nz_pmic_probe,
	.driver = { .name = "nz-pmic", .of_match_table = nz_pm_of }
};
builtin_platform_driver(nz_pm_driver);
