/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_ACPI_H
#define _IRONOS_ACPI_H

#include <kernel/types.h>

int acpi_init(void);
int acpi_available(void);
int acpi_poweroff(void);
int acpi_reboot(void);
int acpi_s3_sleep(void);
int acpi_poll_power_button(void);

#endif /* _IRONOS_ACPI_H */
