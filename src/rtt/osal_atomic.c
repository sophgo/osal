#include "osal.h"

#include "osal_inner.h"

int osal_atomic_read(osal_atomic *atomic)
{
	if (atomic == NULL) {
		osal_log("parameter invalid!\n");
		return OSAL_FAILURE;
	}

	return __atomic_load_n(&atomic->counter, __ATOMIC_SEQ_CST);
}
// EXPORT_SYMBOL(osal_atomic_read);

void osal_atomic_set(osal_atomic *atomic, int i)
{
	if (atomic == NULL) {
		osal_log("parameter invalid!\n");
		return;
	}

	__atomic_store_n(&atomic->counter, i, __ATOMIC_SEQ_CST);
}
// EXPORT_SYMBOL(osal_atomic_set);

int osal_atomic_inc_return(osal_atomic *atomic)
{
	if (atomic == NULL) {
		osal_log("parameter invalid!\n");
		return OSAL_FAILURE;
	}

	return __atomic_add_fetch(&atomic->counter, 1, __ATOMIC_SEQ_CST);
}
// EXPORT_SYMBOL(osal_atomic_inc_return);

int osal_atomic_add_return(osal_atomic *atomic, unsigned int count)
{
	if (atomic == NULL) {
		osal_log("parameter invalid!\n");
		return OSAL_FAILURE;
	}

	return __atomic_add_fetch(&atomic->counter, (int)count,
				  __ATOMIC_SEQ_CST);
}
// EXPORT_SYMBOL(osal_atomic_add_return);

int osal_atomic_dec_return(osal_atomic *atomic)
{
	if (atomic == NULL) {
		osal_log("parameter invalid!\n");
		return OSAL_FAILURE;
	}

	return __atomic_sub_fetch(&atomic->counter, 1, __ATOMIC_SEQ_CST);
}
// EXPORT_SYMBOL(osal_atomic_dec_return);

void osal_atomic_inc(osal_atomic *atomic)
{
	if (atomic == NULL) {
		osal_log("parameter invalid!\n");
		osal_dump_stack();
		return;
	}

	__atomic_fetch_add(&atomic->counter, 1, __ATOMIC_SEQ_CST);
}
// EXPORT_SYMBOL(osal_atomic_inc);

void osal_atomic_sub(osal_atomic *atomic, unsigned int count)
{
	if (atomic == NULL) {
		osal_log("parameter invalid!\n");
		osal_dump_stack();
		return;
	}

	__atomic_fetch_sub(&atomic->counter, (int)count, __ATOMIC_SEQ_CST);
}
// EXPORT_SYMBOL(osal_atomic_sub);

void osal_atomic_dec(osal_atomic *atomic)
{
	if (atomic == NULL) {
		osal_log("parameter invalid!\n");
		osal_dump_stack();
		return;
	}

	__atomic_fetch_sub(&atomic->counter, 1, __ATOMIC_SEQ_CST);
}
// EXPORT_SYMBOL(osal_atomic_dec);

void osal_atomic_add(osal_atomic *atomic, unsigned int count)
{
	if (atomic == NULL) {
		osal_log("parameter invalid!\n");
		osal_dump_stack();
		return;
	}

	__atomic_fetch_add(&atomic->counter, (int)count, __ATOMIC_SEQ_CST);
}
// EXPORT_SYMBOL(osal_atomic_add);

int osal_atomic_fetch_or(unsigned int v, osal_atomic *atomic)
{
	if (atomic == NULL) {
		osal_log("parameter invalid!\n");
		osal_dump_stack();
		return OSAL_FAILURE;
	}

	return __atomic_fetch_or(&atomic->counter, (int)v, __ATOMIC_SEQ_CST);
}
// EXPORT_SYMBOL(osal_atomic_fetch_or);

int osal_atomic_fetch_and(unsigned int v, osal_atomic *atomic)
{
	if (atomic == NULL) {
		osal_log("parameter invalid!\n");
		osal_dump_stack();
		return OSAL_FAILURE;
	}

	return __atomic_fetch_and(&atomic->counter, (int)v, __ATOMIC_SEQ_CST);
}
// EXPORT_SYMBOL(osal_atomic_fetch_and);

int osal_atomic_cmpxchg(osal_atomic *atomic, unsigned int old, unsigned int new)
{
    if (atomic == NULL) {
        osal_log("parameter invalid!\n");
        osal_dump_stack();
        return OSAL_FAILURE;
    }

	int expected = (int)old;

	__atomic_compare_exchange_n(&atomic->counter, &expected, (int)new,
				    false, __ATOMIC_SEQ_CST,
				    __ATOMIC_SEQ_CST);
	return expected;
}
// EXPORT_SYMBOL(osal_atomic_cmpxchg);

int osal_atomic_dec_and_test(osal_atomic *atomic)
{
	if (atomic == NULL) {
		osal_log("parameter invalid!\n");
		osal_dump_stack();
		return OSAL_FAILURE;
	}

	if (__atomic_sub_fetch(&atomic->counter, 1, __ATOMIC_SEQ_CST) == 0) {
		return OSAL_SUCCESS;
	} else {
		return OSAL_FAILURE;
	}
}
// EXPORT_SYMBOL(osal_atomic_dec_and_test);

int osal_atomic_inc_and_test(osal_atomic *atomic)
{
	if (atomic == NULL) {
		osal_log("parameter invalid!\n");
		osal_dump_stack();
		return OSAL_FAILURE;
	}

	if (__atomic_add_fetch(&atomic->counter, 1, __ATOMIC_SEQ_CST) == 0) {
		return OSAL_SUCCESS;
	} else {
		return OSAL_FAILURE;
	}
}
// EXPORT_SYMBOL(osal_atomic_inc_and_test);

int osal_atomic_inc_not_zero(osal_atomic *atomic)
{
	if (atomic == NULL) {
		osal_log("parameter invalid!\n");
		osal_dump_stack();
		return OSAL_FAILURE;
	}

	int old;
	int updated;

	do {
		old = __atomic_load_n(&atomic->counter, __ATOMIC_SEQ_CST);
		if (old == 0) {
			return OSAL_FAILURE;
		}
		updated = old + 1;
	} while (!__atomic_compare_exchange_n(&atomic->counter, &old,
					       updated, false,
					       __ATOMIC_SEQ_CST,
					       __ATOMIC_SEQ_CST));

	return OSAL_SUCCESS;
}
// EXPORT_SYMBOL(osal_atomic_inc_not_zero);
