// SPDX-License-Identifier: GPL-2.0
/*
 * Author: Matheus Sampaio Queiroga <srherobrine20@gmail.com>
 * Author: Mikhail Kshevetskiy <mikhail.kshevetskiy@iopsys.eu>
 */
#include <fdt_support.h>
#include <init.h>
#include <sysreset.h>
#include <asm/global_data.h>
#include <asm/system.h>
#include <linux/bitops.h>
#include <linux/bitfield.h>
#include <linux/errno.h>
#include <linux/io.h>
#include <linux/sizes.h>
#include <soc/airoha/pkgids.h>
#include <time.h>

DECLARE_GLOBAL_DATA_PTR;

#define EN7528_RESET_CONTROL		0xbfb00040UL
#define EN7528_SYS_GLOBAL_PARM		0xbfb00284UL
#define NP_SCU_BASE					((void __iomem *)CKSEG1ADDR(0x1fb00000))
#define LOWMEM_MAX_MB				448U

int dram_init(void)
{
	u32 value, size_units, size_mb;

	/*
	 * SYS_GLOBAL_PARM stores DRAM size in units of 16 MiB.
	 *
	 * Keep the existing endian-specific field placement here. This matches
	 * the vendor GET_DRAM_SIZE() contract, which returns dram_size << 4.
	 */
	value = __raw_readl((void __iomem *)EN7528_SYS_GLOBAL_PARM);
	size_units = (value >> 20) & GENMASK(11, 0);
	size_mb = size_units << 4;

	debug("EN751627/EN7528 DRAM: global-param=%08x units=%u size=%u MiB\n",
	      value, size_units, size_mb);

	if (size_mb < 32 || size_mb > 1024) {
		printf("Invalid EN751627/EN7528 calibrated DRAM size: %u MiB\n",
		       size_mb);
		return -EINVAL;
	}

	gd->ram_size = (phys_size_t)size_mb * SZ_1M;
	if (size_mb > LOWMEM_MAX_MB)
		gd->ram_size = LOWMEM_MAX_MB * SZ_1M;

	return 0;
}

int dram_init_banksize(void)
{
	u32 value, size_mb;

	value = __raw_readl((void __iomem *)EN7528_SYS_GLOBAL_PARM);
	size_mb = ((value >> 20) & GENMASK(11, 0)) << 4;

	gd->bd->bi_dram[0].start = gd->ram_base;
	gd->bd->bi_dram[0].size = size_mb * SZ_1M;

	gd->bd->bi_dram[1].start = 0;
	gd->bd->bi_dram[1].size = 0;

	if (size_mb > LOWMEM_MAX_MB) {
		gd->bd->bi_dram[0].start = gd->ram_base;
		gd->bd->bi_dram[0].size = LOWMEM_MAX_MB * SZ_1M;

		gd->bd->bi_dram[1].start = 0x9c000000;
		gd->bd->bi_dram[1].size = (size_mb - LOWMEM_MAX_MB) * SZ_1M;
	}

	return 0;
}

#ifdef CONFIG_OF_SYSTEM_SETUP
int ft_system_setup(void *blob, struct bd_info *bd)
{
	u64 start[1] = { bd->bi_dram[0].start };
	u64 size[1] = { bd->bi_dram[0].size };

	return fdt_fixup_memory_banks(blob, start, size, 1);
}
#endif

#ifdef CONFIG_TARGET_EN751627
ulong notrace get_tbclk(void)
{
	u32 value = __raw_readl((void __iomem *)EN7528_SYS_GLOBAL_PARM);
	u32 units = FIELD_GET(GENMASK(19, 12), value);

	/* DRAMC stores CPU frequency in units of 4 MHz; Count runs at /2. */
	return units ? (ulong)units * 2000000 : CONFIG_SYS_MIPS_TIMER_FREQ;
}
#endif

void _machine_restart(void)
{
	__raw_writel(0x80000000, (void __iomem *)EN7528_RESET_CONTROL);
	while (1) {
		/* loop forever */
	}
}
