// SPDX-License-Identifier: GPL-2.0-only
/* Minimal ASR1803 SDH1 host for SDIO identification. No DMA, pin switching,
 * UHS, PMIC programming or Wi-Fi firmware download. Only enabled when a DT
 * explicitly supplies an already powered host and a measured clock rate. */
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/mmc/host.h>
#include <linux/of.h>
#include "sdhci-pltfm.h"

/* Reference fixture uses stock V3.0 host selection. Do not change the rail. */
static unsigned int nz_max_clock(struct sdhci_host *host)
{
	struct sdhci_pltfm_host *priv = sdhci_priv(host);
	return priv->clock;
}
/* LBF1A_N10. Only after the parent has checked the actual gated SDH1,
 * pins, idle state, version, capabilities and stock host selection. This
 * is the controller's power byte. The PMIC rail is managed separately. */
#define N10_PWR (SDHCI_POWER_ON | SDHCI_POWER_180)
static void nz_restore_selection(struct sdhci_host *host)
{
	void __iomem *base = host->ioaddr;
	u8 sel = readb(base + SDHCI_POWER_CONTROL);

	if (!sel && !(readw(base + SDHCI_CLOCK_CONTROL) & SDHCI_CLOCK_CARD_EN) &&
	    !(readb(base + SDHCI_SOFTWARE_RESET) & SDHCI_RESET_ALL)) {
		writeb(N10_PWR, base + SDHCI_POWER_CONTROL);
		sel = readb(base + SDHCI_POWER_CONTROL);
	}
	if (sel != N10_PWR)
		dev_err(mmc_dev(host->mmc), "SDH1 host power readback %02x\n", sel);
	host->pwr = sel;
}
static void nz_reset(struct sdhci_host *host, u8 mask)
{
	sdhci_reset(host, mask);
	if (mask & SDHCI_RESET_ALL)
		nz_restore_selection(host);
}
static void nz_keep_power(struct sdhci_host *host, unsigned char mode, unsigned short vdd)
{
	if (mode == MMC_POWER_OFF)
		host->pwr = 0;
	else
		nz_restore_selection(host);
}
static u32 nz_irq(struct sdhci_host *host, u32 status)
{
	static u32 errs;
	if ((status & SDHCI_INT_ERROR) && errs < 16) {
		u16 cmd = readw(host->ioaddr + SDHCI_COMMAND);
		errs++;
		dev_info(mmc_dev(host->mmc), "sdh1 cmd=%u irq=%08x sel=%02x clk=%04x\n",
		         (cmd >> 8) & 63, status, readb(host->ioaddr + SDHCI_POWER_CONTROL),
		         readw(host->ioaddr + SDHCI_CLOCK_CONTROL));
	}
	return status;
}

static const struct sdhci_ops nz_ops = {
	.get_max_clock = nz_max_clock,
	.set_clock = sdhci_set_clock,
	.set_power = nz_keep_power,
	.set_bus_width = sdhci_set_bus_width,
	.reset = nz_reset,
	.irq = nz_irq,
	.set_uhs_signaling = sdhci_set_uhs_signaling,
};
static const struct sdhci_pltfm_data nz_pdata = {
	.ops = &nz_ops,
	.quirks = SDHCI_QUIRK_CAP_CLOCK_BASE_BROKEN |
		SDHCI_QUIRK_BROKEN_DMA | SDHCI_QUIRK_BROKEN_ADMA |
		SDHCI_QUIRK_DATA_TIMEOUT_USES_SDCLK | SDHCI_QUIRK_BROKEN_TIMEOUT_VAL | SDHCI_QUIRK_BROKEN_CARD_DETECTION,
	.quirks2 = SDHCI_QUIRK2_PRESET_VALUE_BROKEN | SDHCI_QUIRK2_NO_1_8_V |
		SDHCI_QUIRK2_HOST_NO_CMD23,
};
static int nz_sdh_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct sdhci_host *host;
	struct sdhci_pltfm_host *priv;
	void __iomem *gates;
	u32 f, b, c;
	int ret;
	if ((!device_property_read_bool(dev, "lbf,already-powered") &&
	     !(device_property_read_bool(dev, "lbf,check-inherited-power") &&
	       dev->parent && of_device_is_compatible(dev->parent->of_node, "lbf,asr1803-bringup"))) ||
	    device_property_read_u32(dev, "clock-frequency", &f) ||
	    f != 208000000)
		return -EINVAL;
	gates = devm_platform_ioremap_resource(pdev, 1);
	if (IS_ERR(gates))
		return PTR_ERR(gates);
	b = readl(gates);
	c = readl(gates+4);
	if (b != 0x119 || c != 0x112)
		return dev_err_probe(dev, -ENODEV, "SDH1 gates are disabled\n");
	host = sdhci_pltfm_init(pdev, &nz_pdata, 0);
	if (IS_ERR(host))
		return PTR_ERR(host);
	priv = sdhci_priv(host);
	priv->clock = f;
	ret = mmc_of_parse(host->mmc);
	if (ret)
		goto out;
	if (readb(host->ioaddr + SDHCI_POWER_CONTROL) != N10_PWR ||
	    readl(host->ioaddr + SDHCI_CAPABILITIES) != 0x25fc0080 ||
	    readw(host->ioaddr + SDHCI_HOST_VERSION) != 2) {
		ret = -ENODEV;
		goto out;
	}
	host->mmc->caps2 |= MMC_CAP2_NO_SD | MMC_CAP2_NO_MMC;
	host->mmc->caps |= MMC_CAP_NONREMOVABLE;
	host->mmc->f_max = 400000;
	ret = sdhci_add_host(host);
	if (!ret)
		return 0;
out:
	sdhci_pltfm_free(pdev);
	return ret;
}
static const struct of_device_id nz_sdh_of[] = {
	{ .compatible = "lbf,asr1803-sdh1" }, {}
};
static struct platform_driver nz_sdh_driver = {
	.probe = nz_sdh_probe,
	.remove_new = sdhci_pltfm_remove,
	.driver = { .name = "nz-sdh1", .of_match_table = nz_sdh_of }
};
builtin_platform_driver(nz_sdh_driver);
