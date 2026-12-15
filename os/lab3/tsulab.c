#include <linux/init.h>
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/proc_fs.h>
#include <linux/seq_file.h>
#include <linux/jiffies.h>

#define PROC_NAME "tsulab"


static int tsulab_show(struct seq_file *m, void *v)
{
   
    unsigned long uptime_seconds = jiffies / HZ;
    seq_printf(m, "Uptime: %lu seconds\n", uptime_seconds);
    return 0;
}


static int tsulab_open(struct inode *inode, struct file *file)
{
    return single_open(file, tsulab_show, NULL);
}


static const struct proc_ops tsulab_proc_ops = {
    .proc_open    = tsulab_open,
    .proc_read    = seq_read,
    .proc_lseek   = seq_lseek,
    .proc_release = single_release,
};


static int __init tsulab_init(void)
{
    struct proc_dir_entry *entry;

   
    pr_info("Welcome to the Tomsk State University\n");

   
    entry = proc_create(PROC_NAME, 0444, NULL, &tsulab_proc_ops);
    if (!entry) {
        pr_err("Failed to create /proc/%s\n", PROC_NAME);
        return -ENOMEM;
    }

    return 0;
}


static void __exit tsulab_exit(void)
{
   
    remove_proc_entry(PROC_NAME, NULL);

   
    pr_info("Tomsk State University forever!\n");
}

module_init(tsulab_init);
module_exit(tsulab_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Your Name");
MODULE_DESCRIPTION("TSU lab module");