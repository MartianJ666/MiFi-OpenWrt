/* SPDX-License-Identifier: GPL-2.0-only */
/* The owner must first unbind the read-only survey. All operations are
 * explicit, board-specific and serialized. No PMIC data writes, no RF. */
static int nz_clock_rtc(void)
{
	void __iomem *p = ioremap(NZ_APBC + 0x28, 4);
	int ret = 0;
	u32 old;
	if (!p)
		return -ENOMEM;
	old = readl(p);
	if (old == 0x83)
		goto out;
	if (old != 2) {
		ret = -EHOSTDOWN;
		goto out;
	}
	/* 32 kHz clock has a several-cycle gate propagation delay. */
	writel(0x83, p);
	usleep_range(200, 500);
	if (readl(p) != 0x83 || sample32(NZ_RTC) == U32_MAX) {
		writel(old, p);
		ret = -EIO;
	}
out:
	iounmap(p);
	return ret;
}

static int nz_clock_temp(void)
{
	void __iomem *p = ioremap(NZ_APBC + 0x6c, 4);
	void __iomem *t;
	u32 gate, ctrl, mask, tm, interval, em, u, target;
	bool reset_limit;
	int ret = 0;
	if (!p)
		return -ENOMEM;
	gate = readl(p);
	if (gate != 2 && gate != 1) {
		ret = -EHOSTDOWN;
		goto done;
	}
	t = ioremap(NZ_TEMPS, 0x3c);
	if (!t) {
		ret = -ENOMEM;
		goto done;
	}
	if (gate == 2) {
		writel(0, p);
		udelay(10);
		writel(1, p);
		usleep_range(30, 80);
	}
	if (readl(p) != 1) {
		ret = -EIO;
		goto unwind;
	}
	ctrl = readl(t);
	if (ctrl == 0x01800089 || ctrl == 0x81) {
		if (gate == 1)
			goto release;
		ret = -EBUSY;
		goto unwind;
	}
	/* Preserve configured sensors, pending events and emergency limits. */
	if ((ctrl && ctrl != 0x00200880 && ctrl != 0x80) || readl(t + 0x10)) {
		ret = -EBUSY;
		goto unwind;
	}
	mask = readl(t + 8);
	tm = readl(t + 0x18);
	interval = readl(t + 0x34);
	em = readl(t + 0x30);
	/* Stock 1.057.064 on this board leaves an inactive TSEN with all
	 * thresholds masked. Only accept the observed reset tuple. Preserve
	 * an existing, stricter temperature limit. Never clear pending events. */
	reset_limit = !em || (em == 0xffff && mask == 0x3ff &&
			    ctrl == 0x00200880 && tm == 0x00400044 && !interval);
	if (mask == U32_MAX || tm == U32_MAX || interval == U32_MAX ||
	    em == U32_MAX || (!reset_limit && ((em & 0xffff) < 350 || (em & 0xffff) > 396))) {
		ret = -EINVAL;
		goto unwind;
	}
	/* ASR18xx reference timing. No interrupt handler for high/low
	 * trip points here. Never mask the emergency watchdog. */
	target = reset_limit ? 396U : em;
	if (reset_limit) {
		writel(target, t + 0x30);
		if (readl(t + 0x30) != target) {
			writel(em, t + 0x30);
			ret = -EIO;
			goto unwind;
		}
	}
	writel((mask | 6) & ~BIT(9), t + 8);
	writel((interval & 0xffff0000) | 6400, t + 0x34);
	writel((tm & 0xff000000) | 0x00400044, t + 0x18);
	if (readl(t + 8) & BIT(9)) {
		ret = -EIO;
		goto restore;
	}
	writel(0x01800089, t);
	msleep(240);
	u = readl(t + 0x14) & 0xffff;
	/* Never interfere with an emergency indication. */
	if (readl(t + 0x10) & BIT(9)) {
		ret = -EOVERFLOW;
		goto release;
	}
	if (readl(t) == 0x01800089 && u >= 241 && u <= 401)
		goto release;
	ret = -ERANGE;
restore:
	writel(ctrl, t);
	writel(tm, t + 0x18);
	writel(interval, t + 0x34);
	writel(mask, t + 8);
	if (reset_limit)
		writel(em, t + 0x30);
unwind:
	if (gate == 2)
		writel(gate, p);
release:
	iounmap(t);
done:
	iounmap(p);
	return ret;
}

static int nz_twsi_idle(void)
{
	void __iomem *b;
	u32 ctrl, stat, stable;
	int ret = -EBUSY;
	if (sample32(NZ_TWSIG) != 3)
		return -EHOSTDOWN;
	b = ioremap(NZ_TWSI, 0x40);
	if (!b)
		return -ENOMEM;
	ctrl = readl(b + 0x10);
	stat = readl(b + 0x18);
	/* No data, reset, abort or transfer bit. The loader can leave the
	 * unit disabled after setting line timing, or retain STOP/NAK. */
	if ((stat & 0xc2c) || (readl(b) & 3) != 3 || readl(b) == U32_MAX)
		goto out;
	if (ctrl != 0 && (ctrl & ~6U) != 0x80e0 && (ctrl & ~6U) != 0x97e0)
		goto out;
	stable = ctrl ? (ctrl & ~6U) : 0x80e0;
	usleep_range(80, 200);
	if (ctrl != readl(b + 0x10) || stat != readl(b + 0x18) || (readl(b) & 3) != 3)
		goto out;
	if (stat & 0xc0)
		writel(stat & 0xc0, b + 0x18);
	if (ctrl != stable)
		writel(stable, b + 0x10);
	usleep_range(50, 130);
	if (readl(b + 0x10) != stable || (readl(b + 0x18) & 0xcec) || (readl(b) & 3) != 3) {
		if (ctrl != stable)
			writel(ctrl, b + 0x10);
		ret = -EIO;
		goto out;
	}
	ret = 0;
out:
	iounmap(b);
	return ret;
}

static int nz_sdh_clock(void)
{
	void __iomem *p = ioremap(NZ_SOC, 8);
	u32 a, b, v;
	int ret;
	if (!p)
		return -ENOMEM;
	a = readl(p);
	b = readl(p + 4);
	if (a == 0x119 && b == 0x112) {
		ret = 0;
		goto out;
	}
	if (a != 0x100 || b != 0x100) {
		ret = -EHOSTDOWN;
		goto out;
	}
	/* Two independent requests. Never touch the card, host or pins here.
	 * Don't start a second frequency change if the previous one is busy. */
	writel(0x919, p);
	ret = readl_poll_timeout(p, v, !(v & BIT(11)), 10, 4000);
	if (ret || v != 0x119) {
		ret = ret ? ret : -EIO;
		goto out;
	}
	writel(0x912, p + 4);
	ret = readl_poll_timeout(p + 4, v, !(v & BIT(11)), 10, 4000);
	if (!ret && (v != 0x112 || readl(p) != 0x119))
		ret = -EIO;
out:
	iounmap(p);
	return ret;
}
static ssize_t io2_prepare_store(struct device *dev, struct device_attribute *attr,
				const char *buf, size_t n)
{
	int ret;
	struct device *survey;
	if (!n || n > 10 || memchr(buf, '\0', n))
		return -EINVAL;
	mutex_lock(&nz_lock);
	survey = bus_find_device_by_name(&platform_bus_type, NULL, "d4015008.survey");
	if (survey)
		device_lock(survey);
	if (survey && survey->driver) {
		ret = -EBUSY;
		goto out;
	}
	if (sysfs_streq(buf, "rtc"))
		ret = nz_clock_rtc();
	else if (sysfs_streq(buf, "temp"))
		ret = nz_clock_temp();
	else if (sysfs_streq(buf, "twsi"))
		ret = nz_twsi_idle();
	else if (sysfs_streq(buf, "sdh"))
		ret = nz_sdh_clock();
	else
		ret = -EINVAL;
out:
	if (survey) {
		device_unlock(survey);
		put_device(survey);
	}
	mutex_unlock(&nz_lock);
	return ret ? ret : n;
}
static DEVICE_ATTR_WO(io2_prepare);
