// SPDX-License-Identifier: GPL-2.0
/*
 * adxl_xlate - translate physical addresses to DRAM coordinates
 *
 * The BIOS of many Intel Xeon servers provides an ACPI method, ADXL, that
 * translates a system physical address to a channel, DIMM, rank, bank, row and
 * column. The kernel wraps it in adxl_decode() (drivers/acpi/acpi_adxl.c) for
 * the EDAC drivers. This module makes the same call available to root:
 *
 *   echo clear        > /proc/adxl_xlate    empty the result buffer
 *   echo 0x9bacc05c80 > /proc/adxl_xlate    decode one or more addresses
 *   cat /proc/adxl_xlate                    one result line per address
 *
 * Result lines are "addr=0x... NAME=0x... NAME=0x...", or "addr=0x... error=N"
 * if the firmware rejects the address. Field names come from the firmware. A
 * value of all ones means that the field is not used.
 *
 * The module never accesses the memory at the given address.
 */
#define pr_fmt(fmt) KBUILD_MODNAME ": " fmt

#include <linux/err.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/proc_fs.h>
#include <linux/slab.h>
#include <linux/string.h>
#include <linux/types.h>
#include <linux/uaccess.h>
#include <linux/vmalloc.h>

#include <linux/adxl.h>	/* uses u64 without including <linux/types.h> */

#define PROC_NAME	"adxl_xlate"
#define OUT_SIZE	(8UL << 20)	/* result buffer */
#define MAX_WRITE	(1UL << 20)	/* largest single write */
#define ADDR_LEN	32		/* room for "addr=0x<16 digits>" and newline */
#define FIELD_LEN	20		/* room for " =0x<16 digits>" */

static const char * const *names;	/* NULL-terminated, owned by the kernel */
static int num_fields;
static size_t max_line;			/* longest possible result line */

/* Protects vals, out and out_len. */
static DEFINE_MUTEX(xlate_lock);
static u64 *vals;
static char *out;
static size_t out_len;

/* Append the translation of @addr to the result buffer. */
static int decode_one(u64 addr)
{
	int i, rc;

	if (out_len + max_line > OUT_SIZE)
		return -ENOSPC;

	out_len += scnprintf(out + out_len, OUT_SIZE - out_len,
			     "addr=0x%llx", addr);

	rc = adxl_decode(addr, vals);
	if (rc) {
		out_len += scnprintf(out + out_len, OUT_SIZE - out_len,
				     " error=%d\n", rc);
		return 0;
	}

	for (i = 0; i < num_fields; i++)
		out_len += scnprintf(out + out_len, OUT_SIZE - out_len,
				     " %s=0x%llx", names[i], vals[i]);
	out_len += scnprintf(out + out_len, OUT_SIZE - out_len, "\n");
	return 0;
}

static ssize_t xlate_write(struct file *file, const char __user *ubuf,
			   size_t len, loff_t *ppos)
{
	char *buf, *cursor, *token;
	ssize_t ret = len;
	u64 addr;
	int rc;

	if (len > MAX_WRITE)
		return -E2BIG;

	buf = memdup_user_nul(ubuf, len);
	if (IS_ERR(buf))
		return PTR_ERR(buf);

	mutex_lock(&xlate_lock);
	cursor = buf;
	while ((token = strsep(&cursor, " \t\n,")) != NULL) {
		if (!*token)
			continue;
		if (!strcmp(token, "clear")) {
			out_len = 0;
			continue;
		}
		rc = kstrtou64(token, 0, &addr);
		if (!rc)
			rc = decode_one(addr);
		if (rc) {
			ret = rc;
			break;
		}
	}
	mutex_unlock(&xlate_lock);

	kfree(buf);
	return ret;
}

static ssize_t xlate_read(struct file *file, char __user *ubuf, size_t len,
			  loff_t *ppos)
{
	ssize_t ret;

	mutex_lock(&xlate_lock);
	ret = simple_read_from_buffer(ubuf, len, ppos, out, out_len);
	mutex_unlock(&xlate_lock);
	return ret;
}

static const struct proc_ops xlate_ops = {
	.proc_read	= xlate_read,
	.proc_write	= xlate_write,
	.proc_lseek	= default_llseek,
};

static int __init xlate_init(void)
{
	names = adxl_get_component_names();
	if (!names) {
		pr_err("this BIOS does not provide ADXL address translation\n");
		return -ENODEV;
	}

	max_line = ADDR_LEN;
	for (num_fields = 0; names[num_fields]; num_fields++)
		max_line += strlen(names[num_fields]) + FIELD_LEN;

	vals = kcalloc(num_fields, sizeof(*vals), GFP_KERNEL);
	out = vzalloc(OUT_SIZE);
	if (!vals || !out)
		goto err_free;

	if (!proc_create(PROC_NAME, 0600, NULL, &xlate_ops))
		goto err_free;

	pr_info("ready, %d fields per address\n", num_fields);
	return 0;

err_free:
	vfree(out);
	kfree(vals);
	return -ENOMEM;
}

static void __exit xlate_exit(void)
{
	remove_proc_entry(PROC_NAME, NULL);
	vfree(out);
	kfree(vals);
}

module_init(xlate_init);
module_exit(xlate_exit);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Translate physical addresses to DRAM coordinates through ACPI ADXL");
