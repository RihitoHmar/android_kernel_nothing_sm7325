/* SPDX-License-Identifier: GPL-2.0-only */

#ifndef _LINUX_NOTHING_THERMAL_H
#define _LINUX_NOTHING_THERMAL_H

#include <linux/errno.h>
#include <linux/notifier.h>
#include <linux/types.h>

enum nothing_shell_id {
	NT_SHELL_FRONT = 0,
	NT_SHELL_FRAME,
	NT_SHELL_BACK,
	NT_SHELL_MAX,
	NT_SHELL_NR,
};

#define NOTHING_NTC_TEMP_UPDATE		1

struct nothing_ntc_event {
	unsigned int id;
	int temp;
	int max_temp;
};

#if IS_REACHABLE(CONFIG_NOTHING_VIRTUAL_NTC)
int nothing_virtual_ntc_get_temp(unsigned int id, int *temp);
int nothing_virtual_ntc_get_max_temp(int *temp);
int nothing_virtual_ntc_register_notifier(struct notifier_block *nb);
int nothing_virtual_ntc_unregister_notifier(struct notifier_block *nb);
#else
static inline int nothing_virtual_ntc_get_temp(unsigned int id, int *temp)
{
	return -ENODEV;
}

static inline int nothing_virtual_ntc_get_max_temp(int *temp)
{
	return -ENODEV;
}

static inline int nothing_virtual_ntc_register_notifier(struct notifier_block *nb)
{
	return -ENODEV;
}

static inline int nothing_virtual_ntc_unregister_notifier(struct notifier_block *nb)
{
	return -ENODEV;
}
#endif

#endif /* _LINUX_NOTHING_THERMAL_H */