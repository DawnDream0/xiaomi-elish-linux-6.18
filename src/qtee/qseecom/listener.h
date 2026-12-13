/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef ELISH_QSEECOM_LISTENER_H
#define ELISH_QSEECOM_LISTENER_H

struct listener;
struct listener *elish_listener_open(bool uid_lookup);
long elish_listener_ioctl(struct listener *l, unsigned int cmd, unsigned long arg);
int elish_listener_release(struct listener *l);

#endif
