// SPDX-License-Identifier: GPL-2.0+
#include <asm/io.h>
#include <fdt_support.h>
#include <init.h>
#include <sysreset.h>
#include <asm/global_data.h>
#include <asm/system.h>
#include <linux/bitops.h>
#include <linux/bitfield.h>
#include <linux/errno.h>
#include <linux/io.h>
#include <linux/kernel.h>
#include <linux/sizes.h>
#include <mach/en751221.h>
#include <soc/airoha/pkgids.h>
#include <time.h>

DECLARE_GLOBAL_DATA_PTR;

#define NP_SCU_BASE		((void __iomem *)CKSEG1ADDR(0x1fb00000))
#define LOWMEM_MAX_MB	448U

#define EN7512_BOOTROM_RECOVERY_LATCH	BIT(0)

/*
 * The BootROM sets CHIP_SCU[0] when it enters the XMODEM recovery path, which
 * is how the chainloader gets us here. Leaving the latch set sends the SoC
 * straight back into recovery on the next warm reset.
 */
static void en751221_clear_bootrom_recovery_latch(void)
{
	void __iomem *reg = (void __iomem *)EN7512_CHIP_SCU_BASE;
	u32 val;

	val = __raw_readl(reg);
	if (!(val & EN7512_BOOTROM_RECOVERY_LATCH))
		return;

	__raw_writel(val & ~EN7512_BOOTROM_RECOVERY_LATCH, reg);

	/* Flush the MMIO write before a following reset. */
	(void)__raw_readl(reg);
}

#define EN751221_INTC_BASE	((void __iomem *)CKSEG1ADDR(0x1fb40000))
#define EN751221_INTC_IPSR(n)	(0x10 + 4 * (n))

/*
 * Interrupt priority table observed after BootROM XMODEM recovery on the
 * XR500v. One byte per priority slot, each naming an interrupt source.
 * Older Linux EN751221 interrupt-controller drivers rely on this table
 * being initialized before handoff: with it left at zero, the tested kernel
 * stops in calibrate_delay(), waiting for its first timer tick. Newer
 * kernels initialize the table themselves. Keep this fallback for kernels
 * that do not, without replacing an existing nonzero table.
 */
static const u32 en751221_intc_ipsr[] = {
	0x1f1e1d13, 0x16150111, 0x0008090a, 0x0b0c0d0f,
	0x10060e07, 0x12030217, 0x18191a1b, 0x1c050414,
};

static void en751221_intc_init_priorities(void)
{
	int i;

	for (i = 0; i < ARRAY_SIZE(en751221_intc_ipsr); i++)
		if (__raw_readl(EN751221_INTC_BASE + EN751221_INTC_IPSR(i)))
			return;

	for (i = 0; i < ARRAY_SIZE(en751221_intc_ipsr); i++)
		__raw_writel(en751221_intc_ipsr[i],
			     EN751221_INTC_BASE + EN751221_INTC_IPSR(i));
}

int mach_cpu_init(void)
{
	en751221_clear_bootrom_recovery_latch();
	en751221_intc_init_priorities();

	return 0;
}

int dram_init(void)
{
	u32 value, size_mb;

	value = __raw_readl((void __iomem *)EN7512_REG_SAVE_INFO);
	size_mb = ((value >> 20) & GENMASK(11, 0)) << 4;
	if (!size_mb)
		size_mb = 128;

	gd->ram_size = (phys_size_t)size_mb * SZ_1M;;
	if (size_mb > LOWMEM_MAX_MB)
		gd->ram_size = LOWMEM_MAX_MB * SZ_1M;

	return 0;
}

int dram_init_banksize(void)
{
	u32 value, size_mb;

	value = __raw_readl((void __iomem *)EN7512_REG_SAVE_INFO);
	size_mb = value & EN7512_SAVE_DRAM_MASK;
	if (!size_mb)
		size_mb = 128;

	gd->bd->bi_dram[0].start = gd->ram_base;
	gd->bd->bi_dram[0].size = size_mb * SZ_1M;

	gd->bd->bi_dram[1].start = 0;
	gd->bd->bi_dram[1].size = 0;

	if (size_mb > LOWMEM_MAX_MB) {
		gd->bd->bi_dram[0].start = gd->ram_base;
		gd->bd->bi_dram[0].size = LOWMEM_MAX_MB * SZ_1M;

		gd->bd->bi_dram[1].start = 0x40000000;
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

ulong notrace get_tbclk(void)
{
	u32 val = __raw_readl((void __iomem *)EN7512_REG_SAVE_INFO);
	u32 clk = (val & EN7512_SAVE_CLK_MASK) >> EN7512_SAVE_CLK_SHIFT;

	/*
	 * TCBoot stores the CPU clock in units of 4 MHz (0xe1 = 225 for the
	 * 900 MHz EN7526G) and CP0 Count advances at half the CPU clock on the
	 * MIPS 34K, so the timebase is clk * 2 MHz.  With the old * 500000 a
	 * "sleep 5" lasted 1.4 s and every udelay/mdelay was four times too
	 * short.  The BootROM leaves the field at zero on the XMODEM recovery
	 * path, hence the fallback.
	 */
	if (clk)
		return (ulong)clk * 2000000;

	return CONFIG_SYS_MIPS_TIMER_FREQ;
}

void _machine_restart(void)
{
	en751221_clear_bootrom_recovery_latch();

	__raw_writel(0x80000000, (void __iomem *)EN7512_RESET_CONTROL);

	for (;;)
		;
}
