#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/fs.h>
#include <linux/cdev.h>
#include <linux/device.h>
#include <linux/mutex.h>
#include <linux/wait.h>
#include <linux/uaccess.h>
#include <linux/proc_fs.h>
#include <linux/seq_file.h>
#include <linux/version.h>
#include <linux/atomic.h>
#include "pc_common.h"

MODULE_LICENSE("GPL");
MODULE_AUTHOR("KGEC CSE Roll 09");
MODULE_DESCRIPTION("Kernel-Based Producer-Consumer Circular Buffer System");
MODULE_VERSION("1.0");

static int buf_size = 16;
module_param(buf_size, int, 0444);
MODULE_PARM_DESC(buf_size, "Circular buffer capacity (1 to 32)");

static dev_t dev_num;
static struct cdev pc_cdev;
static struct class *pc_class;
static struct device *pc_device;
static struct proc_dir_entry *proc_entry;

static DEFINE_MUTEX(pc_mutex);
static DECLARE_WAIT_QUEUE_HEAD(prod_queue);
static DECLARE_WAIT_QUEUE_HEAD(cons_queue);

static struct pc_stats kstats;
static int live_count = 0; /* Read safely with READ_ONCE/WRITE_ONCE for wait conditions */
static atomic_t prod_waiters = ATOMIC_INIT(0);
static atomic_t cons_waiters = ATOMIC_INIT(0);

static int pc_open(struct inode *inode, struct file *file)
{
    return 0;
}

static int pc_release(struct inode *inode, struct file *file)
{
    return 0;
}

static ssize_t pc_write(struct file *file, const char __user *ubuf, size_t len, loff_t *off)
{
    struct pc_item item;

    if (len != sizeof(struct pc_item))
        return -EINVAL;

    if (copy_from_user(&item, ubuf, sizeof(struct pc_item)))
        return -EFAULT;

    if (mutex_lock_interruptible(&pc_mutex))
        return -ERESTARTSYS;

    while (kstats.count == kstats.capacity) {
        kstats.prod_waits++;
        atomic_inc(&prod_waiters);
        mutex_unlock(&pc_mutex);

        if (wait_event_interruptible(prod_queue, READ_ONCE(live_count) < kstats.capacity)) {
            atomic_dec(&prod_waiters);
            return -ERESTARTSYS;
        }

        atomic_dec(&prod_waiters);
        if (mutex_lock_interruptible(&pc_mutex))
            return -ERESTARTSYS;
    }

    kstats.buffer[kstats.head] = item;
    kstats.head = (kstats.head + 1) % kstats.capacity;
    kstats.count++;
    WRITE_ONCE(live_count, kstats.count);
    kstats.total_produced++;

    mutex_unlock(&pc_mutex);
    wake_up_interruptible(&cons_queue);

    return sizeof(struct pc_item);
}

static ssize_t pc_read(struct file *file, char __user *ubuf, size_t len, loff_t *off)
{
    struct pc_item item;

    if (len != sizeof(struct pc_item))
        return -EINVAL;

    if (mutex_lock_interruptible(&pc_mutex))
        return -ERESTARTSYS;

    while (kstats.count == 0) {
        kstats.cons_waits++;
        atomic_inc(&cons_waiters);
        mutex_unlock(&pc_mutex);

        if (wait_event_interruptible(cons_queue, READ_ONCE(live_count) > 0)) {
            atomic_dec(&cons_waiters);
            return -ERESTARTSYS;
        }

        atomic_dec(&cons_waiters);
        if (mutex_lock_interruptible(&pc_mutex))
            return -ERESTARTSYS;
    }

    item = kstats.buffer[kstats.tail];
    memset(&kstats.buffer[kstats.tail], 0, sizeof(struct pc_item));
    kstats.tail = (kstats.tail + 1) % kstats.capacity;
    kstats.count--;
    WRITE_ONCE(live_count, kstats.count);
    kstats.total_consumed++;

    mutex_unlock(&pc_mutex);
    wake_up_interruptible(&prod_queue);

    if (copy_to_user(ubuf, &item, sizeof(struct pc_item)))
        return -EFAULT;

    return sizeof(struct pc_item);
}

static long pc_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
    struct pc_stats snap;

    switch (cmd) {
    case PC_IOC_GET_STATS:
        if (mutex_lock_interruptible(&pc_mutex))
            return -ERESTARTSYS;
        snap = kstats;
        snap.active_prod_waiters = atomic_read(&prod_waiters);
        snap.active_cons_waiters = atomic_read(&cons_waiters);
        mutex_unlock(&pc_mutex);

        if (copy_to_user((void __user *)arg, &snap, sizeof(struct pc_stats)))
            return -EFAULT;
        break;

    case PC_IOC_RESET:
        if (mutex_lock_interruptible(&pc_mutex))
            return -ERESTARTSYS;
        memset(kstats.buffer, 0, sizeof(kstats.buffer));
        kstats.head = 0;
        kstats.tail = 0;
        kstats.count = 0;
        WRITE_ONCE(live_count, 0);
        kstats.total_produced = 0;
        kstats.total_consumed = 0;
        kstats.prod_waits = 0;
        kstats.cons_waits = 0;
        mutex_unlock(&pc_mutex);

        wake_up_interruptible_all(&prod_queue);
        wake_up_interruptible_all(&cons_queue);
        break;

    default:
        return -ENOTTY;
    }

    return 0;
}

static const struct file_operations pc_fops = {
    .owner          = THIS_MODULE,
    .open           = pc_open,
    .release        = pc_release,
    .read           = pc_read,
    .write          = pc_write,
    .unlocked_ioctl = pc_ioctl,
};

static int pc_proc_show(struct seq_file *m, void *v)
{
    mutex_lock(&pc_mutex);
    seq_printf(m, "=== Kernel Producer-Consumer Status ===\n");
    seq_printf(m, "Capacity        : %d\n", kstats.capacity);
    seq_printf(m, "Current Count   : %d\n", kstats.count);
    seq_printf(m, "Head / Tail     : %d / %d\n", kstats.head, kstats.tail);
    seq_printf(m, "Total Produced  : %lu\n", kstats.total_produced);
    seq_printf(m, "Total Consumed  : %lu\n", kstats.total_consumed);
    seq_printf(m, "Producer Waits  : %lu (sleeping now: %d)\n",
               kstats.prod_waits, atomic_read(&prod_waiters));
    seq_printf(m, "Consumer Waits  : %lu (sleeping now: %d)\n",
               kstats.cons_waits, atomic_read(&cons_waiters));
    mutex_unlock(&pc_mutex);
    return 0;
}

static int pc_proc_open(struct inode *inode, struct file *file)
{
    return single_open(file, pc_proc_show, NULL);
}

#if LINUX_VERSION_CODE >= KERNEL_VERSION(5,6,0)
static const struct proc_ops pc_proc_fops = {
    .proc_open    = pc_proc_open,
    .proc_read    = seq_read,
    .proc_lseek   = seq_lseek,
    .proc_release = single_release,
};
#else
static const struct file_operations pc_proc_fops = {
    .owner   = THIS_MODULE,
    .open    = pc_proc_open,
    .read    = seq_read,
    .llseek  = seq_lseek,
    .release = single_release,
};
#endif

static int __init pc_init(void)
{
    int ret;

    if (buf_size < 1) buf_size = 1;
    if (buf_size > MAX_BUF_SIZE) buf_size = MAX_BUF_SIZE;

    memset(&kstats, 0, sizeof(kstats));
    kstats.capacity = buf_size;

    ret = alloc_chrdev_region(&dev_num, 0, 1, DEVICE_NAME);
    if (ret < 0) return ret;

    cdev_init(&pc_cdev, &pc_fops);
    ret = cdev_add(&pc_cdev, dev_num, 1);
    if (ret < 0) goto err_unreg;

#if LINUX_VERSION_CODE >= KERNEL_VERSION(6,4,0)
    pc_class = class_create(CLASS_NAME);
#else
    pc_class = class_create(THIS_MODULE, CLASS_NAME);
#endif
    if (IS_ERR(pc_class)) {
        ret = PTR_ERR(pc_class);
        goto err_cdev;
    }

    pc_device = device_create(pc_class, NULL, dev_num, NULL, DEVICE_NAME);
    if (IS_ERR(pc_device)) {
        ret = PTR_ERR(pc_device);
        goto err_class;
    }

    proc_entry = proc_create(PROC_NAME, 0444, NULL, &pc_proc_fops);
    pr_info("pc_module: Loaded with buffer capacity %d (/dev/%s)\n", buf_size, DEVICE_NAME);
    return 0;

err_class:
    class_destroy(pc_class);
err_cdev:
    cdev_del(&pc_cdev);
err_unreg:
    unregister_chrdev_region(dev_num, 1);
    return ret;
}

static void __exit pc_exit(void)
{
    if (proc_entry) proc_remove(proc_entry);
    device_destroy(pc_class, dev_num);
    class_destroy(pc_class);
    cdev_del(&pc_cdev);
    unregister_chrdev_region(dev_num, 1);
    pr_info("pc_module: Unloaded cleanly\n");
}

module_init(pc_init);
module_exit(pc_exit);
