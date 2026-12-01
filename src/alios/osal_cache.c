#include "asm/cache.h"
#include "osal.h"

void osal_dcache_region_wb(void *kvirt, unsigned long phys_addr,
			   unsigned long size)
{
	(void)kvirt;
	flush_dcache_range(phys_addr, size);
}

void osal_dcache_region_inv(void *addr, unsigned long size)
{
	inv_dcache_range((unsigned long)addr, size);
}
