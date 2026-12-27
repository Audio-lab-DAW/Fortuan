// SPDX-License-Identifier: GPL-2.0
/*
 * Only for trackpad_test.sh in a virtual machine: the other end of the line to a MacBook's keyboard, trackpad and
 * trackpad motor. It answers as the real one is known to (applespi.c), and says in /proc/pretend what it was told.
 *   motor=0      a trackpad without a motor
 *   deaf=1       says nothing to Fortuan's driver, but everything to the kernel's own
 *   resting=1    the motor refuses the first tap, as after a restart
 * Written to /proc/pretend: "key <code>", "up", "touch <fingers> <pressure> <clicked>"
 */
#include <linux/acpi.h>
#include <linux/crc16.h>
#include <linux/kprobes.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/proc_fs.h>
#include <linux/seq_file.h>
#include <linux/slab.h>
#include <linux/spi/spi.h>
#include <linux/unaligned.h>

static bool motor = true, deaf, resting;
module_param(motor, bool, 0644);
module_param(deaf, bool, 0644);
module_param(resting, bool, 0644);

#define WAITING 64
static struct { u8 b[256]; } line[WAITING];
static unsigned int from, to;
static DEFINE_SPINLOCK(lock);
static acpi_gpe_handler handler;	/* what the driver gave for "there is something to read" */
static void *context;
static int given;
static struct work_struct ring;
static struct spi_controller *master;
static char said[8192];
static size_t said_n;
static u8 mode;

static void say(const char *f, ...)
{
	unsigned long flags;
	va_list a;

	va_start(a, f);
	spin_lock_irqsave(&lock, flags);
	said_n += vscnprintf(said + said_n, sizeof(said) - said_n, f, a);
	spin_unlock_irqrestore(&lock, flags);
	va_end(a);
}

/* one message, cut into packets of at most 246 bytes, each announced on its own */
static void put(u8 flags, u8 device, u16 type, u8 zero, const u8 *data, u16 len)
{
	static u8 m[1024];
	unsigned int off = 0, all = 8 + len + 2;
	unsigned long f;

	spin_lock_irqsave(&lock, f);
	memset(m, 0, sizeof(m));
	put_unaligned_le16(type, m);
	m[2] = zero;
	put_unaligned_le16(type == 0x0252 ? 2 : 0, m + 4);
	put_unaligned_le16(len, m + 6);
	memcpy(m + 8, data, len);
	put_unaligned_le16(crc16(0, m, all - 2), m + all - 2);
	while (off < all) {
		u8 *p = line[to % WAITING].b;
		u16 n = min(all - off, 246u);

		memset(p, 0, 256);
		p[0] = flags;
		p[1] = device;
		put_unaligned_le16(off, p + 2);
		put_unaligned_le16(all - off - n, p + 4);
		put_unaligned_le16(n, p + 6);
		memcpy(p + 8, m + off, n);
		put_unaligned_le16(crc16(0, p, 254), p + 254);
		to++;
		off += n;
	}
	spin_unlock_irqrestore(&lock, f);
	schedule_work(&ring);
}

static void ring_now(struct work_struct *w)
{
	acpi_gpe_handler h = READ_ONCE(handler);

	/* like the real signal: quiet from the moment it was given until the driver says that it has read (acpi_finish_gpe) */
	if (h && from != to && !xchg(&given, 1))
		h(NULL, 0x0a, context);
}

static void told(struct spi_device *spi, const u8 *p)
{
	static const u8 describe[] = { 0x06, 0x00, 0xff, 0x09, 0x0d, 0xa1, 0x01, 0x85, 0x3f, 0x95, 0x10, 0x81, 0x02,
				       0x85, 0x53, 0x95, 0x3f, 0x09, 0x53, 0x91, 0x02, 0xc0 };
	const u8 *m = p + 8;
	u16 type = get_unaligned_le16(m), len = get_unaligned_le16(m + 6);
	bool ours = !strcmp(spi->dev.driver ? spi->dev.driver->name : "", "applespi-tap");
	u8 info[110] = {};

	if (crc16(0, p, 256) || crc16(0, m, get_unaligned_le16(p + 6)))
		say("BROKEN\n");
	if (deaf && ours)
		return;
	if (type == 0x1020 && m[2] == 2) {
		info[106] = 6;	/* MacBookPro14,3 */
		put(0x40, p[1], type, 2, info, sizeof(info));
	} else if (type == 0x1020 && m[2] == 3) {
		put(0x40, p[1], type, 3, describe, motor ? sizeof(describe) : 0);
	} else if (p[1] == 3 && type == 0x2152) {
		mode = m[9];
		say("mode %u\n", mode);
		put(0x40, 3, type, 0, NULL, 0);
	} else if (p[1] == 3 && type == 0x5351) {
		bool no = !mode || resting;

		resting = false;
		if (no)
			mode = 0;
		say("%s %s %u %u\n", no ? "refused" : "tap", len > 4 ? "click" : "tick", m[10], m[11]);
		put(0x40, 3, type, no ? 2 : 0, NULL, 0);
	} else {
		say("told %u %04x\n", p[1], type);
		put(0x40, p[1], type, 0, NULL, 0);
	}
}

static int talk(struct spi_controller *c, struct spi_message *m)
{
	static const u8 ok[] = { 0xac, 0x27, 0x68, 0xd5 };
	struct spi_transfer *t;
	const u8 *tx = NULL;
	unsigned long flags;

	list_for_each_entry(t, &m->transfers, transfer_list) {
		if (t->tx_buf && t->len == 256) {
			tx = t->tx_buf;
		} else if (t->rx_buf && t->len == 4) {
			memcpy(t->rx_buf, ok, 4);
		} else if (t->rx_buf && t->len == 256) {
			spin_lock_irqsave(&lock, flags);
			if (from != to)
				memcpy(t->rx_buf, line[from++ % WAITING].b, 256);
			spin_unlock_irqrestore(&lock, flags);
		}
		m->actual_length += t->len;
	}
	m->status = 0;
	if (tx) {
		static u8 keep[256];

		memcpy(keep, tx, 256);
		spi_finalize_current_message(c);
		told(m->spi, keep);
	} else {
		spi_finalize_current_message(c);
	}
	return 0;
}

static void fingers(unsigned int n, unsigned int pressure, unsigned int clicked)
{
	u8 b[48 + 11 * 30] = {};
	unsigned int i, len = 48 + n * 30;

	b[1] = clicked;
	b[30] = n;
	b[31] = clicked;
	for (i = 0; i < n; i++) {
		u8 *f = b + 48 + i * 30;

		put_unaligned_le16(-7456 + 15432 * i / 10, f + 2);	/* one after the other from the left */
		put_unaligned_le16(9283, f + 4);			/* the upper edge */
		put_unaligned_le16(600, f + 10);
		put_unaligned_le16(600, f + 12);
		put_unaligned_le16(500, f + 16);
		put_unaligned_le16(500, f + 18);
		put_unaligned_le16(pressure + i, f + 24);
	}
	/* the message's own crc is the last finger's last field */
	put(0x20, 2, 0x0210, 0, b, len - 2);
}

static ssize_t say_write(struct file *file, const char __user *u, size_t n, loff_t *off)
{
	unsigned int a, b, c;
	char s[64] = {};

	if (n >= sizeof(s) || copy_from_user(s, u, n))
		return -EINVAL;
	if (sscanf(s, "key %u", &a) == 1) {
		u8 k[16] = {};

		k[3] = a;
		put(0x20, 1, 0x0110, 0, k, 8 + 2);
	} else if (!strncmp(s, "up", 2)) {
		u8 k[16] = {};

		put(0x20, 1, 0x0110, 0, k, 8 + 2);
	} else if (sscanf(s, "touch %u %u %u", &a, &b, &c) == 3 && a <= 11) {
		fingers(a, b, c);
	}
	return n;
}

static int said_show(struct seq_file *s, void *v)
{
	unsigned long flags;

	spin_lock_irqsave(&lock, flags);
	seq_write(s, said, said_n);
	said_n = 0;
	spin_unlock_irqrestore(&lock, flags);
	return 0;
}
static int said_open(struct inode *i, struct file *f) { return single_open_size(f, said_show, NULL, sizeof(said) + 4096); }
static const struct proc_ops said_ops = {
	.proc_open = said_open, .proc_read = seq_read, .proc_write = say_write, .proc_release = single_release,
};

/* a virtual machine has no such signal: take the driver's own function where it hands it over, and call that */
static int took(struct kprobe *p, struct pt_regs *r)
{
	if (r->si == 0x0a) {
		context = (void *)r->r8;
		xchg(&given, 0);
		WRITE_ONCE(handler, (acpi_gpe_handler)r->cx);
	}
	return 0;
}
static int gave(struct kprobe *p, struct pt_regs *r)
{
	if (r->si == 0x0a)
		WRITE_ONCE(handler, NULL);
	return 0;
}
static int read_it(struct kprobe *p, struct pt_regs *r)
{
	if (r->si == 0x0a) {
		xchg(&given, 0);
		schedule_work(&ring);
	}
	return 0;
}
static struct kprobe k3 = { .symbol_name = "acpi_finish_gpe", .pre_handler = read_it };
static struct kprobe k1 = { .symbol_name = "acpi_install_gpe_handler", .pre_handler = took };
static struct kprobe k2 = { .symbol_name = "acpi_remove_gpe_handler", .pre_handler = gave };

static int pretend_probe(struct platform_device *dev)
{
	master = devm_spi_alloc_host(&dev->dev, 0);
	if (!master)
		return -ENOMEM;
	master->num_chipselect = 1;
	master->bus_num = -1;
	master->mode_bits = SPI_CPOL | SPI_CPHA | SPI_CS_HIGH;
	master->transfer_one_message = talk;
	ACPI_COMPANION_SET(&master->dev, ACPI_COMPANION(&dev->dev));
	return devm_spi_register_controller(&dev->dev, master);
}
static const struct acpi_device_id ids[] = { { "FTNP0001" }, { } };
static struct platform_driver drv = { .probe = pretend_probe, .driver = { .name = "pretend", .acpi_match_table = ids } };

static int __init pretend_init(void)
{
	int e;

	INIT_WORK(&ring, ring_now);
	e = register_kprobe(&k1);
	if (!e)
		e = register_kprobe(&k2);
	if (!e)
		e = register_kprobe(&k3);
	if (e)
		return e;
	proc_create("pretend", 0600, NULL, &said_ops);
	return platform_driver_register(&drv);
}
module_init(pretend_init);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("A pretended MacBook trackpad");
