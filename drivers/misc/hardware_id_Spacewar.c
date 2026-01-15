#include <linux/module.h>
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/platform_device.h>
#include <linux/of.h>
#include <linux/of_gpio.h>
#include <linux/gpio.h>
#include <linux/proc_fs.h>
#include <linux/seq_file.h>

#define HWID_NUM_GPIOS	2

enum {
	IDX_T0,
	IDX_EVT,
	IDX_DVT,
	IDX_PVT,
	IDX_UNKNOWN,
};

static const char * const hwid_type_text[] = {
	[IDX_T0]	= "T0",
	[IDX_EVT]	= "EVT",
	[IDX_DVT]	= "DVT",
	[IDX_PVT]	= "PVT",
	[IDX_UNKNOWN]	= "Unknown",
};

static const char * const hwid_gpio_props[HWID_NUM_GPIOS] = {
	"gpio_id1",
	"gpio_id2",
};

static unsigned int platform_board_id;
static unsigned int board_id_version = IDX_UNKNOWN;
static struct proc_dir_entry *hwid_proc;

static int hwid_show(struct seq_file *m, void *v)
{
	seq_printf(m, "%s\n", hwid_type_text[board_id_version]);
	return 0;
}

static int hwid_open(struct inode *inode, struct file *file)
{
	return single_open(file, hwid_show, NULL);
}

static const struct proc_ops hwid_proc_ops = {
	.proc_open	= hwid_open,
	.proc_read	= seq_read,
	.proc_lseek	= seq_lseek,
	.proc_release	= single_release,
};

static int hwid_read_gpios(struct device *dev, unsigned int *value)
{
	int gpios[HWID_NUM_GPIOS];
	unsigned int val = 0;
	int i, ret;

	for (i = 0; i < HWID_NUM_GPIOS; i++) {
		gpios[i] = of_get_named_gpio(dev->of_node, hwid_gpio_props[i], 0);
		if (!gpio_is_valid(gpios[i])) {
			/* may be -EPROBE_DEFER if tlmm is not up yet */
			if (gpios[i] != -EPROBE_DEFER)
				dev_err(dev, "no valid '%s' in DT (%d)\n",
					hwid_gpio_props[i], gpios[i]);
			return gpios[i] < 0 ? gpios[i] : -EINVAL;
		}
	}

	for (i = 0; i < HWID_NUM_GPIOS; i++) {
		ret = gpio_request_one(gpios[i], GPIOF_IN, hwid_gpio_props[i]);
		if (ret) {
			dev_err(dev, "request gpio %d (%s) failed: %d\n",
				gpios[i], hwid_gpio_props[i], ret);
			while (--i >= 0)
				gpio_free(gpios[i]);
			return ret;
		}
	}

	for (i = 0; i < HWID_NUM_GPIOS; i++) {
		int level = !!gpio_get_value(gpios[i]);

		dev_info(dev, "%s (gpio %d) = %d\n",
			 hwid_gpio_props[i], gpios[i], level);
		val = (val << 1) | level;
	}

	for (i = 0; i < HWID_NUM_GPIOS; i++)
		gpio_free(gpios[i]);

	*value = val;
	return 0;
}

static int hwid_probe(struct platform_device *pdev)
{
	unsigned int id_value = 0;
	int ret;

	ret = hwid_read_gpios(&pdev->dev, &id_value);
	if (ret)
		return ret;

	platform_board_id = id_value;
	board_id_version = (id_value < IDX_UNKNOWN) ? id_value : IDX_UNKNOWN;

	hwid_proc = proc_create("hwid", 0440, NULL, &hwid_proc_ops);
	if (!hwid_proc) {
		dev_err(&pdev->dev, "unable to create /proc/hwid\n");
		return -ENODEV;
	}

	dev_info(&pdev->dev, "hwid = %s (board id %u)\n",
		 hwid_type_text[board_id_version], platform_board_id);
	return 0;
}

static int hwid_remove(struct platform_device *pdev)
{
	proc_remove(hwid_proc);
	hwid_proc = NULL;
	return 0;
}

static const struct of_device_id hwid_of_match[] = {
	{ .compatible = "nt,hwid", },
	{ },
};
MODULE_DEVICE_TABLE(of, hwid_of_match);

static struct platform_driver hwid_driver = {
	.probe	= hwid_probe,
	.remove	= hwid_remove,
	.driver	= {
		.name		= "nt-hwid",
		.of_match_table	= hwid_of_match,
	},
};
module_platform_driver(hwid_driver);

MODULE_DESCRIPTION("Nothing Spacewar hardware ID driver");
MODULE_LICENSE("GPL v2");
