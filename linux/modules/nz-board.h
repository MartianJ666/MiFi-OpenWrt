/* SPDX-License-Identifier: GPL-2.0-only */
/* Runtime modules for the single R5 board. No IO when inserting a module. */
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_platform.h>
#include <linux/io.h>
#include <linux/iopoll.h>
#include <linux/delay.h>
#include <linux/mutex.h>
static struct platform_device *n10_device;
static DEFINE_MUTEX(n10_lock);
static int n10_register(const struct attribute_group **groups)
{
	struct device_node *node;
	int ret;
	if (!of_property_read_bool(of_root, "lbf,n10-io2") ||
	    of_property_read_bool(of_root, "lbf,virtual-peripherals") ||
	    !of_machine_is_compatible("lab,nz-r5-timer-test"))
		return -ENODEV;
	node = of_find_compatible_node(NULL, NULL, "lbf,asr1803-bringup");
	if (!node)
		return -ENODEV;
	n10_device = of_find_device_by_node(node);
	of_node_put(node);
	if (!n10_device)
		return -ENODEV;
	ret = device_add_groups(&n10_device->dev, groups);
	if (ret)
		put_device(&n10_device->dev);
	return ret;
}
#define NZ_DRIVER(tag, description) \
ATTRIBUTE_GROUPS(tag); \
static int __init n10_init(void) { return n10_register(tag##_groups); } \
static void __exit n10_exit(void) { \
	device_remove_groups(&n10_device->dev, tag##_groups); \
	put_device(&n10_device->dev); \
} \
module_init(n10_init); \
module_exit(n10_exit); \
MODULE_LICENSE("GPL"); \
MODULE_DESCRIPTION(description)
