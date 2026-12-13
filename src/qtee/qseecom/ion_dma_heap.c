// SPDX-License-Identifier: GPL-2.0-only
// 旧版指纹客户端通过 libion 申请文件描述符。仅在该客户端的进程中
// 使用 DMA heap，内核读取的是 DMA-BUF，不需要恢复全局 /dev/ion。
#include <errno.h>
#include <fcntl.h>
#include <linux/dma-heap.h>
#include <sys/ioctl.h>
#include <unistd.h>

int ion_open(void)
{
	return open("/dev/dma_heap/system", O_RDONLY | O_CLOEXEC);
}

int ion_close(int fd)
{
	return close(fd);
}

int ion_alloc_fd(int fd, size_t len, size_t align, unsigned int heap_mask,
		 unsigned int flags, int *buffer)
{
	struct dma_heap_allocation_data req = {
		.len = len,
		.fd_flags = O_RDWR | O_CLOEXEC,
	};

	(void)heap_mask;
	(void)flags;
	if (align > (size_t)getpagesize())
		return -EINVAL;
	if (ioctl(fd, DMA_HEAP_IOCTL_ALLOC, &req))
		return -errno;
	*buffer = req.fd;
	return 0;
}
