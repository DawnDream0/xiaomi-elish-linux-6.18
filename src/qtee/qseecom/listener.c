// SPDX-License-Identifier: GPL-2.0-only
/*
 * 小米 elish-r-oss 52a2f180 的 QSEECom 监听端 ABI。
 * 存储协议由 tee 域处理。QTEEConnector 仅接收原厂 UID 查询。
 */
#include <linux/dma-buf.h>
#include <linux/firmware/qcom/qcom_scm.h>
#include <linux/firmware/qcom/qcom_tzmem.h>
#include <linux/fs.h>
#include <linux/module.h>
#include <linux/slab.h>
#include <linux/uaccess.h>
#include "listener.h"

#define ELISH_UID_LOOKUP_LISTENER 0x2002

struct listener_req {
	u32 id;
	s32 fd;
	void __user *base;
	u32 size;
};

enum transfer_state { IDLE, REQUEST, PROCESSING, RESPONSE, CLOSED };
struct listener {
	struct qcom_elish_listener scm;
	struct qcom_tzmem_pool *pool;
	struct dma_buf *shared;
	struct mutex lock;
	wait_queue_head_t wait;
	enum transfer_state state;
	bool registered;
	bool uid_lookup;
};

/* SCM 等待原厂进程应答期间不能持有文件锁。接收线程不能再次发起 SCM 调用。 */
static int dispatch(struct qcom_elish_listener *scm)
{
	struct listener *l = container_of(scm, struct listener, scm);

	scoped_guard(mutex, &l->lock) {
		if (l->state != IDLE)
			return -ENOTCONN;
		l->state = REQUEST;
		wake_up_all(&l->wait);
	}
	wait_event_timeout(l->wait, READ_ONCE(l->state) == RESPONSE ||
			   READ_ONCE(l->state) == CLOSED, 10 * HZ);
	guard(mutex)(&l->lock);
	if (l->state != RESPONSE) {
		/* 超时后不再接收该会话的迟到回复，防止串到下一笔请求。 */
		l->state = CLOSED;
		wake_up_all(&l->wait);
		return -ENOTCONN;
	}
	l->state = IDLE;
	return 0;
}

static int register_service(struct listener *l, void __user *user)
{
	struct qcom_tzmem_pool_config config = { .policy = QCOM_TZMEM_POLICY_STATIC };
	struct listener_req req;
	struct dma_buf *buf;
	int ret;

	if (copy_from_user(&req, user, sizeof(req)))
		return -EFAULT;
	if (l->uid_lookup && req.id != ELISH_UID_LOOKUP_LISTENER)
		return -EACCES;
	guard(mutex)(&l->lock);
	if (l->shared)
		return -EBUSY;
	buf = dma_buf_get(req.fd);
	if (IS_ERR(buf))
		return PTR_ERR(buf);
	l->shared = buf;
	if (!req.size || req.size > buf->size || !access_ok(req.base, req.size))
		return -EINVAL;
	/* 小米 4.19 的 sb_length 取映射长度。RPMB 等监听器只申请了半页的
	 * 尾部空间，固件要求注册整页，不能把未对齐的有效字节数传给它。
	 */
	config.initial_size = PAGE_ALIGN((size_t)req.size);
	if (config.initial_size > buf->size || config.initial_size > U32_MAX)
		return -EINVAL;
	l->pool = qcom_tzmem_pool_new(&config);
	if (IS_ERR(l->pool))
		return PTR_ERR(l->pool);
	l->scm.id = req.id;
	l->scm.size = config.initial_size;
	l->scm.dispatch = dispatch;
	l->scm.buffer = qcom_tzmem_alloc(l->pool, l->scm.size, GFP_KERNEL);
	if (!l->scm.buffer)
		return -ENOMEM;
	ret = qcom_scm_elish_listener(&l->scm, true);
	if (!ret)
		l->registered = true;
	else
		pr_err("elish_qseecom: listener %u registration failed: %d\n", req.id, ret);
	return ret;
}

static int transfer(struct listener *l, bool receive)
{
	struct iosys_map map;
	int ret;

	if (receive) {
		ret = wait_event_interruptible(l->wait, READ_ONCE(l->state) == REQUEST ||
					       READ_ONCE(l->state) == CLOSED);
		if (ret)
			return ret;
	}
	guard(mutex)(&l->lock);
	if (l->state != (receive ? REQUEST : PROCESSING))
		return -ENOTCONN;
	ret = dma_buf_begin_cpu_access(l->shared, DMA_BIDIRECTIONAL);
	if (!ret) {
		ret = dma_buf_vmap_unlocked(l->shared, &map);
		if (!ret) {
			if (receive)
				iosys_map_memcpy_to(&map, 0, l->scm.buffer, l->scm.size);
			else
				iosys_map_memcpy_from(l->scm.buffer, &map, 0, l->scm.size);
			dma_buf_vunmap_unlocked(l->shared, &map);
		}
		dma_buf_end_cpu_access(l->shared, DMA_BIDIRECTIONAL);
	}
	l->state = ret ? CLOSED : (receive ? PROCESSING : RESPONSE);
	wake_up_all(&l->wait);
	return ret;
}

static int unregister_service(struct listener *l)
{
	scoped_guard(mutex, &l->lock) {
		l->state = CLOSED;
		wake_up_all(&l->wait);
		if (!l->registered)
			return 0;
		l->registered = false;
	}
	/* 撤销失败时固件仍可能引用这片 DMA 内存，禁止交还内核分配器。 */
	int ret = qcom_scm_elish_listener(&l->scm, false);
	if (ret) {
		pr_err("elish_qseecom: listener %u detach failed: %d\n", l->scm.id, ret);
		l->pool = NULL;
		l->scm.buffer = NULL;
	}
	return ret;
}

long elish_listener_ioctl(struct listener *l, unsigned int cmd, unsigned long arg)
{
	void __user *user = (void __user *)arg;

	switch (cmd) {
	case _IOWR(0x97, 1, struct listener_req):
		return register_service(l, user);
	case _IO(0x97, 2):
		return unregister_service(l);
	case _IO(0x97, 5):
		return transfer(l, true);
	case _IO(0x97, 6):
		return transfer(l, false);
	case _IOWR(0x97, 10, u32):
		return put_user(0x14U, (u32 __user *)user);
	default:
		return -ENOTTY;
	}
}

struct listener *elish_listener_open(bool uid_lookup)
{
	struct listener *l = kzalloc(sizeof(*l), GFP_KERNEL);

	if (!l)
		return NULL;
	mutex_init(&l->lock);
	init_waitqueue_head(&l->wait);
	l->uid_lookup = uid_lookup;
	return l;
}

int elish_listener_release(struct listener *l)
{
	int ret = unregister_service(l);

	if (l->scm.buffer) {
		memzero_explicit(l->scm.buffer, l->scm.size);
		qcom_tzmem_free(l->scm.buffer);
	}
	if (!IS_ERR_OR_NULL(l->pool))
		qcom_tzmem_pool_free(l->pool);
	if (l->shared)
		dma_buf_put(l->shared);
	kfree(l);
	return ret;
}
