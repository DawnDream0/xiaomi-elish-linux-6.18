// SPDX-License-Identifier: GPL-2.0-only
#include <linux/init.h>
#include <linux/of.h>

extern const u8 __dtbo_elish_refgen_legacy_begin[];
extern const u8 __dtbo_elish_refgen_legacy_end[];

/*
 * fastboot boot 仅更换内核和 ramdisk，仍会加载 v2 的 vendor_boot。
 * 只对旧 elish 树补齐 REFGEN，在平台设备枚举前建立供电依赖。
 * 新包的两款面板均已在 DTB 内声明该节点，无需重复套用。
 */
static int __init elish_refgen_init(void)
{
	const u8 *start = __dtbo_elish_refgen_legacy_begin;
	struct device_node *np;
	int id, ret;

	if (!of_machine_is_compatible("xiaomi,elish"))
		return 0;

	np = of_find_compatible_node(NULL, NULL, "qcom,sm8250-refgen-regulator");
	if (np) {
		of_node_put(np);
		return 0;
	}

	ret = of_overlay_fdt_apply(start, __dtbo_elish_refgen_legacy_end - start,
				   &id, NULL);
	if (ret)
		pr_err("elish: legacy DSI REFGEN overlay failed: %d\n", ret);
	return ret;
}
arch_initcall(elish_refgen_init);
