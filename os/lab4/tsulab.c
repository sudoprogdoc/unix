#define pr_fmt(fmt) KBUILD_MODNAME ": " fmt

#include <linux/delay.h>
#include <linux/init.h>
#include <linux/module.h>
#include <linux/proc_fs.h>
#include <linux/random.h>
#include <linux/seq_file.h>
#include <linux/time.h>
#include <linux/timekeeping.h>
#include <linux/workqueue.h>

#define PROC_NAME "tsulab"
#define TOMSK_UTC_OFFSET (7 * 3600)
#define JOB_COUNT 5
#define MAX_ACTIVE 2

struct lab_work {
	struct work_struct work;
	unsigned int id;
	unsigned int stages;
	unsigned int delay_ms;
};

static struct proc_dir_entry *tsulab_entry;
static struct workqueue_struct *queue;
static struct lab_work jobs[JOB_COUNT];


static unsigned int rand_range(unsigned int lo, unsigned int hi)
{
	return lo + get_random_u32_below(hi - lo + 1);
}


static int tsulab_show(struct seq_file *m, void *v)
{
	time64_t session_start = mktime64(2027, 1, 11, 0, 0, 0) - TOMSK_UTC_OFFSET;
	time64_t remaining = session_start - ktime_get_real_seconds();

	seq_printf(m, "%lld\n", (long long)(remaining > 0 ? remaining : 0));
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


static void lab_work_handler(struct work_struct *work)
{
	struct lab_work *job = container_of(work, struct lab_work, work);
	unsigned int stage;

	for (stage = 1; stage <= job->stages; ++stage) {
		pr_info("job %u: stage %u/%u (%u ms)\n",
			job->id, stage, job->stages, job->delay_ms);
		msleep(job->delay_ms);
	}
	pr_info("job %u: completed\n", job->id);
}

static int __init tsulab_init(void)
{
	unsigned int i;

	pr_info("Welcome to the Tomsk State University\n");


	queue = alloc_workqueue("tsulab_queue", WQ_UNBOUND, MAX_ACTIVE);
	if (!queue) {
		pr_err("Failed to allocate workqueue\n");
		return -ENOMEM;
	}


	tsulab_entry = proc_create(PROC_NAME, 0444, NULL, &tsulab_proc_ops);
	if (!tsulab_entry) {
		pr_err("Failed to create /proc/%s\n", PROC_NAME);
		destroy_workqueue(queue);
		return -ENOMEM;
	}


	for (i = 0; i < JOB_COUNT; ++i) {
		struct lab_work *job = &jobs[i];

		job->id = i + 1;
		job->stages = rand_range(2, 4);       
		job->delay_ms = rand_range(1100, 1500);
		INIT_WORK(&job->work, lab_work_handler);
		queue_work(queue, &job->work);
	}

	pr_info("queued %u jobs, max_active=%u\n", JOB_COUNT, MAX_ACTIVE);
	return 0;
}

static void __exit tsulab_exit(void)
{
	proc_remove(tsulab_entry);


	pr_info("waiting for all jobs\n");
	flush_workqueue(queue);


	destroy_workqueue(queue);

	pr_info("all %u jobs completed, queue destroyed\n", JOB_COUNT);
	pr_info("Tomsk State University forever!\n");
}

module_init(tsulab_init);
module_exit(tsulab_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("true_linuxoid");
MODULE_DESCRIPTION("UNIX lab4");