/* SPDX-License-Identifier: GPL-2.0-only */
/* 绑定与移除同一份设备树，保留 A 槽原有设备树。 */
.section .rodata
.balign 8
.global elish_fpc_begin
.global elish_fpc_end
elish_fpc_begin:
.incbin "elish-fpc.dtbo"
elish_fpc_end:
