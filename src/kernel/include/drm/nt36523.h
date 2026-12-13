/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef DRM_NT36523_H
#define DRM_NT36523_H

struct drm_panel;
struct mipi_dsi_device;
struct mipi_dsi_msg;

/* 两个显示端口共用同一个 TDDI。手势开启后面板保留电源，复位前归还 IRQ。 */
int nt36523_arm_wake(struct drm_panel *panel, int irq);
void nt36523_disarm_wake(struct drm_panel *panel);
int msm_dsi_dual_write(struct mipi_dsi_device *primary,
		       struct mipi_dsi_device *secondary,
		       const struct mipi_dsi_msg *commands, unsigned int count);
void msm_dsi_stop_video(struct mipi_dsi_device *dsi);

#endif
