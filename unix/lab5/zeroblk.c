#define pr_fmt(fmt) KBUILD_MODNAME ": " fmt

#include <linux/module.h>
#include <linux/init.h>
#include <linux/bio.h>
#include <linux/blkdev.h>
#include <linux/version.h>

#if LINUX_VERSION_CODE < KERNEL_VERSION(6, 0, 0)
#error "zeroblk requires Linux 6.0 or newer"
#endif

#define ZEROBLK_NAME "zeroblk"

static unsigned long size_mb = 1024;
module_param(size_mb, ulong, 0444);
MODULE_PARM_DESC(size_mb, "Device size in MiB (default: 1024)");

static int zeroblk_major;
static struct gendisk *zeroblk_disk;

static void zeroblk_submit_bio(struct bio *bio)
{
	if (bio_op(bio) != REQ_OP_READ) {
		bio_io_error(bio);
		return;
	}


	zero_fill_bio(bio);
	bio_endio(bio);
}

static const struct block_device_operations zeroblk_fops = {
	.owner      = THIS_MODULE,
	.submit_bio = zeroblk_submit_bio,
};

static struct gendisk *zeroblk_alloc(void)
{
#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 9, 0)
	struct queue_limits lim = {
		.logical_block_size  = SECTOR_SIZE,
		.physical_block_size = PAGE_SIZE,
	};

	return blk_alloc_disk(&lim, NUMA_NO_NODE);
#else
	struct gendisk *disk = blk_alloc_disk(NUMA_NO_NODE);

	if (!disk)
		return ERR_PTR(-ENOMEM);

	blk_queue_logical_block_size(disk->queue, SECTOR_SIZE);
	blk_queue_physical_block_size(disk->queue, PAGE_SIZE);
	return disk;
#endif
}

static int __init zeroblk_init(void)
{
	int ret;


	if (!size_mb || size_mb > (1UL << 30)) {
		pr_err("invalid size_mb=%lu\n", size_mb);
		return -EINVAL;
	}

	zeroblk_major = register_blkdev(0, ZEROBLK_NAME);
	if (zeroblk_major < 0)
		return zeroblk_major;

	zeroblk_disk = zeroblk_alloc();
	if (IS_ERR(zeroblk_disk)) {
		ret = PTR_ERR(zeroblk_disk);
		goto err_unregister;
	}

	zeroblk_disk->major = zeroblk_major;
	zeroblk_disk->first_minor = 0;
	zeroblk_disk->minors = 1;
	zeroblk_disk->flags |= GENHD_FL_NO_PART;
	zeroblk_disk->fops = &zeroblk_fops;
	strscpy(zeroblk_disk->disk_name, ZEROBLK_NAME, DISK_NAME_LEN);
	set_capacity(zeroblk_disk, (sector_t)size_mb << (20 - SECTOR_SHIFT));
	set_disk_ro(zeroblk_disk, true);


	ret = add_disk(zeroblk_disk);
	if (ret)
		goto err_put_disk;

	pr_info("/dev/%s created, %lu MiB\n", ZEROBLK_NAME, size_mb);
	return 0;

err_put_disk:
	put_disk(zeroblk_disk);
err_unregister:
	unregister_blkdev(zeroblk_major, ZEROBLK_NAME);
	return ret;
}

static void __exit zeroblk_exit(void)
{
	del_gendisk(zeroblk_disk);
	put_disk(zeroblk_disk);
	unregister_blkdev(zeroblk_major, ZEROBLK_NAME);
	pr_info("removed\n");
}

module_init(zeroblk_init);
module_exit(zeroblk_exit);

MODULE_LICENSE("GPL");
