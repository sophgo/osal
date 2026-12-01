#include <rtthread.h>
#include "osal.h"
#include "osal_inner.h"

int osal_gpio_init(osal_gpio_t *gpio, unsigned int port_idx)
{
    (void)port_idx;

    if (gpio == NULL) {
        return OSAL_EINVAL;
    }
    return OSAL_ENOSYS;
}

int osal_gpio_dir(osal_gpio_t *gpio, unsigned int mask, int direction)
{
    (void)mask;
    (void)direction;

    if (gpio == NULL || *gpio == NULL) {
        return OSAL_EINVAL;
    }
    return OSAL_ENOSYS;
}

int osal_gpio_write(osal_gpio_t *gpio, unsigned int mask, int value)
{
    (void)mask;
    (void)value;

    if (gpio == NULL || *gpio == NULL) {
        return OSAL_EINVAL;
    }
    return OSAL_ENOSYS;
}

void osal_gpio_deinit(osal_gpio_t *gpio)
{
    if (gpio != NULL) {
        *gpio = NULL;
    }
}
