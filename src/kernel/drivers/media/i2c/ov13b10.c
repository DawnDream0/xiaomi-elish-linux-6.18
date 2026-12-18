// SPDX-License-Identifier: GPL-2.0
// Copyright (c) 2021 Intel Corporation.

#include <linux/acpi.h>
#include <linux/clk.h>
#include <linux/delay.h>
#include <linux/gpio/consumer.h>
#include <linux/i2c.h>
#include <linux/module.h>
#include <linux/pm_runtime.h>
#include <media/v4l2-ctrls.h>
#include <media/v4l2-device.h>
#include <media/v4l2-fwnode.h>

#define OV50C40_REG_VALUE_08BIT		1
#define OV50C40_REG_VALUE_16BIT		2
#define OV50C40_REG_VALUE_24BIT		3

#define OV50C40_REG_MODE_SELECT		0x0100
#define OV50C40_MODE_STANDBY		0x00
#define OV50C40_MODE_STREAMING		0x01

#define OV50C40_REG_SOFTWARE_RST	0x0103
#define OV50C40_SOFTWARE_RST		0x01

/* Chip ID */
#define OV50C40_REG_CHIP_ID		0x300a
#define OV50C40_CHIP_ID			0x565043

/* V_TIMING internal */
#define OV50C40_REG_VTS			0x380e
#define OV50C40_VTS_30FPS		0x0c66
#define OV50C40_VTS_60FPS		0x063e
#define OV50C40_VTS_120FPS		0x0320
#define OV50C40_VTS_MAX			0xffff

/* Exposure control */
#define OV50C40_REG_EXPOSURE		0x3500
#define OV50C40_EXPOSURE_MIN		4
#define OV50C40_EXPOSURE_STEP		1
#define OV50C40_EXPOSURE_DEFAULT	0x40

/* Analog gain control */
#define OV50C40_REG_ANALOG_GAIN		0x3508
#define OV50C40_ANA_GAIN_MIN		0x80
#define OV50C40_ANA_GAIN_MAX		0x7c00
#define OV50C40_ANA_GAIN_STEP		1
#define OV50C40_ANA_GAIN_DEFAULT	0x80

/* Digital gain control */
#define OV50C40_REG_DGTL_GAIN_H		0x350a
#define OV50C40_REG_DGTL_GAIN_M		0x350b
#define OV50C40_REG_DGTL_GAIN_L		0x350c

#define OV50C40_DGTL_GAIN_MIN		1024	     /* Min = 1 X */
#define OV50C40_DGTL_GAIN_MAX		(4096 - 1)   /* Max = 4 X */
#define OV50C40_DGTL_GAIN_DEFAULT	2560	     /* Default gain = 2.5 X */
#define OV50C40_DGTL_GAIN_STEP		1	     /* Each step = 1/1024 */

#define OV50C40_DGTL_GAIN_L_SHIFT	6
#define OV50C40_DGTL_GAIN_L_MASK	0x3
#define OV50C40_DGTL_GAIN_M_SHIFT	2
#define OV50C40_DGTL_GAIN_M_MASK	0xff
#define OV50C40_DGTL_GAIN_H_SHIFT	10
#define OV50C40_DGTL_GAIN_H_MASK	0x3

/* Test Pattern Control */
#define OV50C40_REG_TEST_PATTERN	0x5080
#define OV50C40_TEST_PATTERN_ENABLE	BIT(7)
#define OV50C40_TEST_PATTERN_MASK	0xf3
#define OV50C40_TEST_PATTERN_BAR_SHIFT	2

/* Flip Control */
#define OV50C40_REG_FORMAT1		0x3820
#define OV50C40_REG_FORMAT2		0x3821

/* Horizontal Window Offset */
#define OV50C40_REG_H_WIN_OFFSET	0x3811

/* Vertical Window Offset */
#define OV50C40_REG_V_WIN_OFFSET	0x3813

struct ov50c40_reg {
	u16 address;
	u8 val;
};

struct ov50c40_reg_list {
	u32 num_of_regs;
	const struct ov50c40_reg *regs;
};

/* Link frequency config */
struct ov50c40_link_freq_config {
	u64 link_freq;

	/* registers for this link frequency */
	struct ov50c40_reg_list reg_list;
};

/* Mode : resolution and related config&values */
struct ov50c40_mode {
	/* Frame width */
	u32 width;
	/* Frame height */
	u32 height;

	/* V-timing */
	u32 vts_def;
	u32 vts_min;

	/* Index of Link frequency config to be used */
	u32 link_freq_index;

	/* Pixels per line in current mode */
	u32 ppl;

	/* Default register values */
	struct ov50c40_reg_list reg_list;
};

/* 4208x3120 needs 1120Mbps/lane, 4 lanes */
/* Official enuma OV50C40 4096x3072 30fps C-PHY table (19.2MHz XVCLK) */
static const struct ov50c40_reg mode_4096x3072_regs[] = {
	{ 0x0102, 0x01 },
	{ 0x0301, 0xc0 },
	{ 0x0304, 0x01 },
	{ 0x0305, 0xcc },
	{ 0x0306, 0x03 },
	{ 0x0324, 0x02 },
	{ 0x0325, 0xee },
	{ 0x0326, 0xcb },
	{ 0x0327, 0x05 },
	{ 0x0328, 0x07 },
	{ 0x032a, 0x0a },
	{ 0x0343, 0x02 },
	{ 0x0344, 0x01 },
	{ 0x0345, 0x13 },
	{ 0x0350, 0x00 },
	{ 0x0360, 0x01 },
	{ 0x3002, 0x00 },
	{ 0x3009, 0x04 },
	{ 0x3012, 0x31 },
	{ 0x3019, 0xc2 },
	{ 0x301c, 0x81 },
	{ 0x3025, 0x03 },
	{ 0x3026, 0x10 },
	{ 0x3027, 0x00 },
	{ 0x3107, 0x48 },
	{ 0x3400, 0x0c },
	{ 0x3409, 0x03 },
	{ 0x340c, 0x10 },
	{ 0x340d, 0x00 },
	{ 0x3420, 0x11 },
	{ 0x3421, 0x08 },
	{ 0x3423, 0x15 },
	{ 0x3424, 0x40 },
	{ 0x3425, 0x10 },
	{ 0x3426, 0x40 },
	{ 0x3500, 0x00 },
	{ 0x3501, 0x0c },
	{ 0x3502, 0x16 },
	{ 0x3504, 0x28 },
	{ 0x3507, 0x00 },
	{ 0x3508, 0x01 },
	{ 0x3509, 0x00 },
	{ 0x350a, 0x01 },
	{ 0x350b, 0x00 },
	{ 0x350c, 0x00 },
	{ 0x350e, 0x00 },
	{ 0x3540, 0x00 },
	{ 0x3541, 0x00 },
	{ 0x3542, 0x00 },
	{ 0x3548, 0x01 },
	{ 0x3549, 0x00 },
	{ 0x354a, 0x01 },
	{ 0x354b, 0x00 },
	{ 0x354c, 0x00 },
	{ 0x3607, 0x01 },
	{ 0x3608, 0xe4 },
	{ 0x360a, 0x73 },
	{ 0x360c, 0x03 },
	{ 0x360e, 0x1d },
	{ 0x3618, 0x80 },
	{ 0x361b, 0x80 },
	{ 0x3622, 0x88 },
	{ 0x3623, 0x33 },
	{ 0x3624, 0x95 },
	{ 0x3627, 0xcc },
	{ 0x3628, 0xaa },
	{ 0x362b, 0x08 },
	{ 0x362d, 0x08 },
	{ 0x363b, 0x80 },
	{ 0x363d, 0x0c },
	{ 0x3680, 0xc0 },
	{ 0x3684, 0x03 },
	{ 0x368d, 0x00 },
	{ 0x368e, 0x01 },
	{ 0x3690, 0x10 },
	{ 0x3697, 0x80 },
	{ 0x3699, 0x1f },
	{ 0x369b, 0x80 },
	{ 0x369c, 0x30 },
	{ 0x369d, 0x00 },
	{ 0x369e, 0x00 },
	{ 0x36a1, 0x00 },
	{ 0x3700, 0x28 },
	{ 0x3701, 0x05 },
	{ 0x3702, 0x4b },
	{ 0x3703, 0x27 },
	{ 0x3704, 0x07 },
	{ 0x3706, 0x2f },
	{ 0x3707, 0x08 },
	{ 0x3708, 0x32 },
	{ 0x3709, 0x69 },
	{ 0x370b, 0x5d },
	{ 0x370c, 0x0f },
	{ 0x3711, 0x00 },
	{ 0x3712, 0x50 },
	{ 0x3714, 0x67 },
	{ 0x3715, 0x00 },
	{ 0x3717, 0x03 },
	{ 0x371c, 0x04 },
	{ 0x371d, 0x1e },
	{ 0x371e, 0x13 },
	{ 0x371f, 0x0a },
	{ 0x3720, 0x08 },
	{ 0x3721, 0x15 },
	{ 0x3724, 0x0a },
	{ 0x3725, 0x32 },
	{ 0x3727, 0x22 },
	{ 0x3729, 0x01 },
	{ 0x3731, 0x05 },
	{ 0x3736, 0x02 },
	{ 0x3737, 0x05 },
	{ 0x3738, 0x02 },
	{ 0x3739, 0x05 },
	{ 0x373b, 0x2a },
	{ 0x373d, 0x2e },
	{ 0x3741, 0x41 },
	{ 0x3754, 0xee },
	{ 0x375f, 0x80 },
	{ 0x3760, 0x08 },
	{ 0x3761, 0x10 },
	{ 0x3762, 0x08 },
	{ 0x3763, 0x08 },
	{ 0x3764, 0x08 },
	{ 0x3765, 0x10 },
	{ 0x3766, 0x18 },
	{ 0x3767, 0x28 },
	{ 0x3768, 0x00 },
	{ 0x3769, 0x08 },
	{ 0x376c, 0x00 },
	{ 0x376f, 0x02 },
	{ 0x3770, 0x3b },
	{ 0x379e, 0x3b },
	{ 0x379f, 0x3b },
	{ 0x37b0, 0x37 },
	{ 0x37b1, 0x37 },
	{ 0x37b2, 0x37 },
	{ 0x37b3, 0x3b },
	{ 0x37b4, 0x3a },
	{ 0x37b5, 0x3a },
	{ 0x37ce, 0x02 },
	{ 0x37cf, 0x05 },
	{ 0x37d6, 0x00 },
	{ 0x37d9, 0x00 },
	{ 0x37dc, 0x43 },
	{ 0x37ed, 0x02 },
	{ 0x37ee, 0x05 },
	{ 0x37f0, 0x02 },
	{ 0x37f1, 0x05 },
	{ 0x37f2, 0x02 },
	{ 0x37f3, 0x05 },
	{ 0x37f4, 0x00 },
	{ 0x3800, 0x00 },
	{ 0x3801, 0x00 },
	{ 0x3802, 0x00 },
	{ 0x3803, 0x08 },
	{ 0x3804, 0x20 },
	{ 0x3805, 0x1f },
	{ 0x3806, 0x18 },
	{ 0x3807, 0x17 },
	{ 0x3808, 0x10 },
	{ 0x3809, 0x00 },
	{ 0x380a, 0x0c },
	{ 0x380b, 0x00 },
	{ 0x380c, 0x04 },
	{ 0x380d, 0x1a },
	{ 0x380e, 0x0c },
	{ 0x380f, 0x66 },
	{ 0x3810, 0x00 },
	{ 0x3811, 0x08 },
	{ 0x3812, 0x00 },
	{ 0x3813, 0x04 },
	{ 0x3814, 0x11 },
	{ 0x3815, 0x11 },
	{ 0x381a, 0x00 },
	{ 0x381b, 0x00 },
	{ 0x381e, 0x00 },
	{ 0x381f, 0x00 },
	{ 0x3820, 0x02 },
	{ 0x3821, 0x06 },
	{ 0x3822, 0x10 },
	{ 0x3824, 0x00 },
	{ 0x3825, 0x00 },
	{ 0x3826, 0x00 },
	{ 0x3827, 0x00 },
	{ 0x3828, 0x07 },
	{ 0x382a, 0x81 },
	{ 0x382c, 0x00 },
	{ 0x382d, 0x00 },
	{ 0x3835, 0x00 },
	{ 0x3836, 0x00 },
	{ 0x383c, 0x00 },
	{ 0x383d, 0x08 },
	{ 0x3845, 0x04 },
	{ 0x3846, 0x1a },
	{ 0x3847, 0x00 },
	{ 0x3848, 0x00 },
	{ 0x3849, 0x00 },
	{ 0x384b, 0x8e },
	{ 0x384f, 0x00 },
	{ 0x3856, 0x20 },
	{ 0x3857, 0x10 },
	{ 0x3858, 0x40 },
	{ 0x3859, 0x20 },
	{ 0x3865, 0x00 },
	{ 0x3869, 0x00 },
	{ 0x3902, 0x01 },
	{ 0x3903, 0x08 },
	{ 0x3905, 0x05 },
	{ 0x3906, 0x00 },
	{ 0x3909, 0x00 },
	{ 0x390c, 0x00 },
	{ 0x390f, 0x00 },
	{ 0x3912, 0x00 },
	{ 0x3915, 0x04 },
	{ 0x3918, 0x04 },
	{ 0x391b, 0x00 },
	{ 0x391d, 0x02 },
	{ 0x391e, 0x00 },
	{ 0x3924, 0x02 },
	{ 0x3927, 0x02 },
	{ 0x392a, 0x02 },
	{ 0x392d, 0x02 },
	{ 0x3930, 0x02 },
	{ 0x3933, 0x02 },
	{ 0x3936, 0x02 },
	{ 0x3939, 0x02 },
	{ 0x393c, 0x02 },
	{ 0x393f, 0x02 },
	{ 0x3942, 0x02 },
	{ 0x3945, 0x02 },
	{ 0x3980, 0x37 },
	{ 0x3981, 0x3a },
	{ 0x3982, 0x0c },
	{ 0x3983, 0x3b },
	{ 0x3990, 0x01 },
	{ 0x399b, 0x02 },
	{ 0x399c, 0x03 },
	{ 0x39aa, 0x05 },
	{ 0x39b1, 0x05 },
	{ 0x39b3, 0x78 },
	{ 0x39b6, 0x40 },
	{ 0x39b7, 0x10 },
	{ 0x39ba, 0x2f },
	{ 0x39bc, 0x2f },
	{ 0x39be, 0x2f },
	{ 0x39c0, 0x2f },
	{ 0x39c2, 0x5d },
	{ 0x39c4, 0x5d },
	{ 0x39c6, 0x5d },
	{ 0x39c8, 0x5d },
	{ 0x39c9, 0x01 },
	{ 0x39cf, 0x00 },
	{ 0x39d2, 0x00 },
	{ 0x3a01, 0x1e },
	{ 0x3a12, 0x00 },
	{ 0x3a13, 0x00 },
	{ 0x3a14, 0x00 },
	{ 0x3a18, 0x04 },
	{ 0x3a36, 0x20 },
	{ 0x3d85, 0x0b },
	{ 0x3d86, 0x00 },
	{ 0x3d87, 0x12 },
	{ 0x3d8c, 0x73 },
	{ 0x3d8d, 0xd8 },
	{ 0x3daa, 0x00 },
	{ 0x3dab, 0x00 },
	{ 0x3dac, 0x00 },
	{ 0x3dad, 0x00 },
	{ 0x3dae, 0x00 },
	{ 0x3daf, 0x00 },
	{ 0x3f01, 0x13 },
	{ 0x3f9e, 0x03 },
	{ 0x3f9f, 0x04 },
	{ 0x4009, 0x01 },
	{ 0x4010, 0x38 },
	{ 0x4011, 0x01 },
	{ 0x4012, 0x0d },
	{ 0x4015, 0x00 },
	{ 0x4016, 0x0f },
	{ 0x4017, 0x00 },
	{ 0x4018, 0x03 },
	{ 0x401a, 0x40 },
	{ 0x401b, 0x04 },
	{ 0x401e, 0x00 },
	{ 0x401f, 0xd0 },
	{ 0x4020, 0x04 },
	{ 0x4021, 0x00 },
	{ 0x4022, 0x04 },
	{ 0x4023, 0x00 },
	{ 0x4024, 0x04 },
	{ 0x4025, 0x00 },
	{ 0x4026, 0x04 },
	{ 0x4027, 0x00 },
	{ 0x4030, 0x00 },
	{ 0x4031, 0x00 },
	{ 0x4032, 0x00 },
	{ 0x4033, 0x04 },
	{ 0x4034, 0x00 },
	{ 0x4035, 0x04 },
	{ 0x4036, 0x00 },
	{ 0x4037, 0x04 },
	{ 0x4040, 0x00 },
	{ 0x4041, 0x00 },
	{ 0x4042, 0x00 },
	{ 0x4043, 0x00 },
	{ 0x4044, 0x00 },
	{ 0x4045, 0x00 },
	{ 0x4046, 0x00 },
	{ 0x4047, 0x00 },
	{ 0x4056, 0x25 },
	{ 0x4100, 0x00 },
	{ 0x4103, 0x00 },
	{ 0x4104, 0x00 },
	{ 0x4300, 0x00 },
	{ 0x4301, 0x00 },
	{ 0x4302, 0x00 },
	{ 0x4303, 0x00 },
	{ 0x4304, 0x00 },
	{ 0x4305, 0x00 },
	{ 0x4306, 0x00 },
	{ 0x4307, 0x00 },
	{ 0x4308, 0x00 },
	{ 0x430b, 0xff },
	{ 0x430c, 0xff },
	{ 0x430d, 0x00 },
	{ 0x430e, 0x00 },
	{ 0x4500, 0x04 },
	{ 0x4503, 0x0f },
	{ 0x4507, 0x00 },
	{ 0x4508, 0x00 },
	{ 0x4510, 0x07 },
	{ 0x4512, 0x00 },
	{ 0x4513, 0x00 },
	{ 0x4514, 0x00 },
	{ 0x4515, 0x00 },
	{ 0x4516, 0x55 },
	{ 0x4517, 0x55 },
	{ 0x4518, 0x55 },
	{ 0x4519, 0x55 },
	{ 0x451a, 0x11 },
	{ 0x451b, 0xbb },
	{ 0x451c, 0x11 },
	{ 0x451d, 0xbb },
	{ 0x451e, 0x11 },
	{ 0x451f, 0xbb },
	{ 0x4520, 0x11 },
	{ 0x4521, 0xbb },
	{ 0x460b, 0x01 },
	{ 0x4640, 0x00 },
	{ 0x4641, 0x7f },
	{ 0x4642, 0x42 },
	{ 0x4643, 0x0c },
	{ 0x4648, 0x0a },
	{ 0x4649, 0x05 },
	{ 0x4700, 0x0a },
	{ 0x4701, 0x0c },
	{ 0x4702, 0x0a },
	{ 0x4703, 0x0a },
	{ 0x4704, 0x12 },
	{ 0x4705, 0x0a },
	{ 0x4706, 0x0a },
	{ 0x4707, 0x0a },
	{ 0x4708, 0x0a },
	{ 0x4709, 0x12 },
	{ 0x470a, 0x0a },
	{ 0x470b, 0x0a },
	{ 0x470c, 0x0a },
	{ 0x470d, 0x0a },
	{ 0x470e, 0x12 },
	{ 0x4720, 0x00 },
	{ 0x4721, 0x00 },
	{ 0x4723, 0x00 },
	{ 0x4724, 0x00 },
	{ 0x4725, 0x01 },
	{ 0x4726, 0x01 },
	{ 0x4748, 0x00 },
	{ 0x4731, 0x0d },
	{ 0x4732, 0x0d },
	{ 0x4733, 0x0f },
	{ 0x4734, 0x0f },
	{ 0x4735, 0x0c },
	{ 0x4736, 0x04 },
	{ 0x4737, 0x00 },
	{ 0x4738, 0x0f },
	{ 0x4739, 0x0f },
	{ 0x473a, 0x0c },
	{ 0x473b, 0x04 },
	{ 0x473c, 0x00 },
	{ 0x473d, 0x0d },
	{ 0x473e, 0x0f },
	{ 0x473f, 0x0f },
	{ 0x4740, 0x0c },
	{ 0x4741, 0x04 },
	{ 0x4742, 0x00 },
	{ 0x4743, 0x0f },
	{ 0x4744, 0x55 },
	{ 0x4745, 0xff },
	{ 0x4747, 0x00 },
	{ 0x474e, 0x80 },
	{ 0x4750, 0x01 },
	{ 0x4753, 0x80 },
	{ 0x4755, 0x01 },
	{ 0x4757, 0x0b },
	{ 0x4759, 0x0b },
	{ 0x475b, 0x06 },
	{ 0x475d, 0x03 },
	{ 0x475f, 0x02 },
	{ 0x4761, 0x07 },
	{ 0x4763, 0x07 },
	{ 0x4765, 0x04 },
	{ 0x4767, 0x02 },
	{ 0x4769, 0x01 },
	{ 0x4800, 0x64 },
	{ 0x4802, 0x02 },
	{ 0x480b, 0x10 },
	{ 0x480c, 0x80 },
	{ 0x480e, 0x08 },
	{ 0x480f, 0x32 },
	{ 0x4815, 0x19 },
	{ 0x481b, 0x1c },
	{ 0x481f, 0x32 },
	{ 0x4826, 0x32 },
	{ 0x4837, 0x09 },
	{ 0x484b, 0x27 },
	{ 0x4850, 0x42 },
	{ 0x4851, 0xaa },
	{ 0x4853, 0x4a },
	{ 0x4854, 0x05 },
	{ 0x4860, 0x01 },
	{ 0x4861, 0xef },
	{ 0x4862, 0x20 },
	{ 0x4883, 0x24 },
	{ 0x4884, 0x11 },
	{ 0x4888, 0x00 },
	{ 0x4d00, 0x05 },
	{ 0x4d01, 0x0e },
	{ 0x4d02, 0xb7 },
	{ 0x4d03, 0x39 },
	{ 0x4d04, 0xcd },
	{ 0x4d05, 0x4e },
	{ 0x5000, 0x8b },
	{ 0x5001, 0x23 },
	{ 0x5002, 0x9d },
	{ 0x5003, 0xca },
	{ 0x5005, 0x00 },
	{ 0x5006, 0x00 },
	{ 0x5016, 0x00 },
	{ 0x5017, 0x00 },
	{ 0x5035, 0x18 },
	{ 0x5037, 0x14 },
	{ 0x5038, 0x0f },
	{ 0x5039, 0xe0 },
	{ 0x503a, 0x0b },
	{ 0x503b, 0xe0 },
	{ 0x504c, 0x12 },
	{ 0x504d, 0x12 },
	{ 0x504e, 0x12 },
	{ 0x504f, 0x12 },
	{ 0x5050, 0x12 },
	{ 0x5051, 0x14 },
	{ 0x5055, 0x12 },
	{ 0x5081, 0x00 },
	{ 0x5180, 0x70 },
	{ 0x5181, 0x10 },
	{ 0x5182, 0x00 },
	{ 0x5183, 0x7f },
	{ 0x5184, 0x40 },
	{ 0x5185, 0x2b },
	{ 0x5187, 0x88 },
	{ 0x518c, 0x01 },
	{ 0x518d, 0x01 },
	{ 0x518e, 0x01 },
	{ 0x518f, 0x01 },
	{ 0x5190, 0x00 },
	{ 0x5191, 0x00 },
	{ 0x5192, 0x10 },
	{ 0x5193, 0x0f },
	{ 0x5194, 0x00 },
	{ 0x5195, 0x04 },
	{ 0x5880, 0xc1 },
	{ 0x588a, 0x04 },
	{ 0x5c00, 0x63 },
	{ 0x5c01, 0x04 },
	{ 0x5c02, 0x00 },
	{ 0x5c03, 0x3f },
	{ 0x5c04, 0x00 },
	{ 0x5c05, 0x54 },
	{ 0x5c0e, 0x01 },
	{ 0x5c0f, 0x00 },
	{ 0x5c10, 0x01 },
	{ 0x5c11, 0x00 },
	{ 0x5c12, 0x01 },
	{ 0x5c13, 0x00 },
	{ 0x5c14, 0x01 },
	{ 0x5c15, 0x00 },
	{ 0x5c16, 0x00 },
	{ 0x5c17, 0x50 },
	{ 0x5c18, 0x00 },
	{ 0x5c19, 0x50 },
	{ 0x5c1a, 0x00 },
	{ 0x5c1b, 0x50 },
	{ 0x5c1c, 0x00 },
	{ 0x5c1d, 0x50 },
	{ 0x5c1e, 0x00 },
	{ 0x5c1f, 0x50 },
	{ 0x5c20, 0x00 },
	{ 0x5c21, 0x50 },
	{ 0x5c22, 0x00 },
	{ 0x5c23, 0x50 },
	{ 0x5c24, 0x00 },
	{ 0x5c25, 0x50 },
	{ 0x5c26, 0x00 },
	{ 0x5c27, 0x50 },
	{ 0x5c28, 0x00 },
	{ 0x5c29, 0x50 },
	{ 0x5c2a, 0x00 },
	{ 0x5c2b, 0x50 },
	{ 0x5c2c, 0x00 },
	{ 0x5c2d, 0x50 },
	{ 0x5c44, 0x02 },
	{ 0x5c45, 0x0a },
	{ 0x5c46, 0x00 },
	{ 0x5c47, 0x07 },
	{ 0x5c48, 0x0f },
	{ 0x5c49, 0x01 },
	{ 0x5c4a, 0x00 },
	{ 0x5c4b, 0x09 },
	{ 0x5c4c, 0x06 },
	{ 0x5c4d, 0x0e },
	{ 0x5c4e, 0x00 },
	{ 0x5c4f, 0x00 },
	{ 0x5c50, 0x00 },
	{ 0x5c51, 0x00 },
	{ 0x5c52, 0x00 },
	{ 0x5c53, 0x00 },
	{ 0x5c54, 0x10 },
	{ 0x5c55, 0x08 },
	{ 0x5c56, 0x04 },
	{ 0x5c57, 0x04 },
	{ 0x5c58, 0x0c },
	{ 0x5c59, 0x0c },
	{ 0x5c5a, 0x02 },
	{ 0x5c5b, 0x02 },
	{ 0x5c5c, 0x06 },
	{ 0x5c5d, 0x06 },
	{ 0x5c5e, 0x01 },
	{ 0x5c5f, 0x00 },
	{ 0x5c60, 0x00 },
	{ 0x5c61, 0x30 },
	{ 0x5c62, 0x00 },
	{ 0x5c63, 0x30 },
	{ 0x5c64, 0x1f },
	{ 0x5c65, 0xc0 },
	{ 0x5c66, 0x17 },
	{ 0x5c67, 0xc0 },
	{ 0x5c68, 0x02 },
	{ 0x5c69, 0x02 },
	{ 0x5c6a, 0x02 },
	{ 0x5c6b, 0x02 },
	{ 0x5c90, 0x01 },
	{ 0x5d00, 0xc2 },
	{ 0x5d01, 0x68 },
	{ 0x5d02, 0xff },
	{ 0x5d03, 0x1c },
	{ 0x5d05, 0x02 },
	{ 0x5d06, 0x04 },
	{ 0x5d07, 0x11 },
	{ 0x5d08, 0x08 },
	{ 0x5d09, 0x08 },
	{ 0x5d0a, 0x02 },
	{ 0x5d0b, 0x02 },
	{ 0x5d0c, 0x06 },
	{ 0x5d0d, 0x06 },
	{ 0x5d0e, 0x02 },
	{ 0x5d0f, 0x02 },
	{ 0x5d10, 0x06 },
	{ 0x5d11, 0x06 },
	{ 0x5d12, 0x00 },
	{ 0x5d13, 0x00 },
	{ 0x5d14, 0xff },
	{ 0x5d15, 0x10 },
	{ 0x5d16, 0x10 },
	{ 0x5d17, 0x10 },
	{ 0x5d18, 0x10 },
	{ 0x5d19, 0xff },
	{ 0x5d1a, 0x10 },
	{ 0x5d1b, 0x10 },
	{ 0x5d1c, 0x10 },
	{ 0x5d1d, 0x10 },
	{ 0x5d1e, 0x01 },
	{ 0x5d1f, 0x02 },
	{ 0x5d20, 0x04 },
	{ 0x5d21, 0xaa },
	{ 0x5d34, 0x00 },
	{ 0x5d35, 0x30 },
	{ 0x5d36, 0x00 },
	{ 0x5d37, 0x30 },
	{ 0x5d38, 0x1f },
	{ 0x5d39, 0xc0 },
	{ 0x5d3a, 0x17 },
	{ 0x5d3b, 0xc0 },
	{ 0x5d3d, 0x08 },
	{ 0x5d40, 0x00 },
	{ 0x5d41, 0x00 },
	{ 0x5d45, 0x05 },
};

/* Configurations for supported link frequencies */
static const char * const ov50c40_test_pattern_menu[] = {
	"Disabled",
	"Vertical Color Bar Type 1",
	"Vertical Color Bar Type 2",
	"Vertical Color Bar Type 3",
	"Vertical Color Bar Type 4"
};

#define OV50C40_LINK_FREQ_1010MHZ	1010000000ULL
#define OV50C40_LINK_FREQ_INDEX_0	0

#define OV50C40_EXT_CLK			19200000
#define OV50C40_4_DATA_LANES		4
#define OV50C40_2_DATA_LANES		2
#define OV50C40_3_DATA_LANES		3

static u64 link_freq_to_pixel_rate(u64 f, u8 lanes)
{
	f *= 2 * lanes;
	do_div(f, 10);

	return f;
}

static const s64 link_freq_menu_items[] = {
	OV50C40_LINK_FREQ_1010MHZ
};

static const struct ov50c40_link_freq_config link_freq_configs[] = {
	{
		.link_freq = OV50C40_LINK_FREQ_1010MHZ,
		.reg_list = {
			.num_of_regs = 0,
			.regs = NULL,
		},
	}
};

/* Mode configs */
static const struct ov50c40_mode supported_4_lanes_modes[] = {
	{
		.width = 4096,
		.height = 3072,
		.vts_def = 0x0c66,
		.vts_min = 0x0c66,
		.ppl = 4200,
		.reg_list = {
			.num_of_regs = ARRAY_SIZE(mode_4096x3072_regs),
			.regs = mode_4096x3072_regs,
		},
		.link_freq_index = OV50C40_LINK_FREQ_INDEX_0,
	},
};

static const struct ov50c40_mode supported_2_lanes_modes[] = {
	{
		.width = 4096,
		.height = 3072,
		.vts_def = 0x0c66,
		.vts_min = 0x0c66,
		.ppl = 4200,
		.reg_list = {
			.num_of_regs = ARRAY_SIZE(mode_4096x3072_regs),
			.regs = mode_4096x3072_regs,
		},
		.link_freq_index = OV50C40_LINK_FREQ_INDEX_0,
	},
};

static const struct ov50c40_mode supported_3_lanes_modes[] = {
	{
		.width = 4096,
		.height = 3072,
		.vts_def = 0x0c66,
		.vts_min = 0x0c66,
		.ppl = 4200,
		.reg_list = {
			.num_of_regs = ARRAY_SIZE(mode_4096x3072_regs),
			.regs = mode_4096x3072_regs,
		},
		.link_freq_index = OV50C40_LINK_FREQ_INDEX_0,
	},
};

struct ov50c40 {
	struct device *dev;

	struct v4l2_subdev sd;
	struct media_pad pad;

	struct v4l2_ctrl_handler ctrl_handler;

	struct clk *img_clk;
	struct regulator *avdd;
	struct regulator *dovdd;
	struct regulator *dvdd;
	struct gpio_desc *reset;

	/* V4L2 Controls */
	struct v4l2_ctrl *link_freq;
	struct v4l2_ctrl *pixel_rate;
	struct v4l2_ctrl *vblank;
	struct v4l2_ctrl *hblank;
	struct v4l2_ctrl *exposure;

	/* Supported modes */
	const struct ov50c40_mode *supported_modes;

	/* Current mode */
	const struct ov50c40_mode *cur_mode;

	/* Mutex for serialized access */
	struct mutex mutex;

	u8 supported_modes_num;

	/* Data lanes used */
	u8 data_lanes;

	/* True if the device has been identified */
	bool identified;
};

#define to_ov50c40(_sd)	container_of(_sd, struct ov50c40, sd)

/* Read registers up to 4 at a time */
static int ov50c40_read_reg(struct ov50c40 *ov13b,
			    u16 reg, u32 len, u32 *val)
{
	struct i2c_client *client = v4l2_get_subdevdata(&ov13b->sd);
	struct i2c_msg msgs[2];
	u8 *data_be_p;
	int ret;
	__be32 data_be = 0;
	__be16 reg_addr_be = cpu_to_be16(reg);

	if (len > 4)
		return -EINVAL;

	data_be_p = (u8 *)&data_be;
	/* Write register address */
	msgs[0].addr = client->addr;
	msgs[0].flags = 0;
	msgs[0].len = 2;
	msgs[0].buf = (u8 *)&reg_addr_be;

	/* Read data from register */
	msgs[1].addr = client->addr;
	msgs[1].flags = I2C_M_RD;
	msgs[1].len = len;
	msgs[1].buf = &data_be_p[4 - len];

	ret = i2c_transfer(client->adapter, msgs, ARRAY_SIZE(msgs));
	if (ret != ARRAY_SIZE(msgs))
		return -EIO;

	*val = be32_to_cpu(data_be);

	return 0;
}

/* Write registers up to 4 at a time */
static int ov50c40_write_reg(struct ov50c40 *ov13b,
			     u16 reg, u32 len, u32 __val)
{
	struct i2c_client *client = v4l2_get_subdevdata(&ov13b->sd);
	int buf_i, val_i;
	u8 buf[6], *val_p;
	__be32 val;

	if (len > 4)
		return -EINVAL;

	buf[0] = reg >> 8;
	buf[1] = reg & 0xff;

	val = cpu_to_be32(__val);
	val_p = (u8 *)&val;
	buf_i = 2;
	val_i = 4 - len;

	while (val_i < 4)
		buf[buf_i++] = val_p[val_i++];

	if (i2c_master_send(client, buf, len + 2) != len + 2)
		return -EIO;

	return 0;
}

/* Write a list of registers */
static int ov50c40_write_regs(struct ov50c40 *ov13b,
			      const struct ov50c40_reg *regs, u32 len)
{
	int ret;
	u32 i;

	for (i = 0; i < len; i++) {
		ret = ov50c40_write_reg(ov13b, regs[i].address, 1,
					regs[i].val);
		if (ret) {
			dev_err_ratelimited(ov13b->dev,
					    "Failed to write reg 0x%4.4x. error = %d\n",
					    regs[i].address, ret);

			return ret;
		}
	}

	return 0;
}

static int ov50c40_write_reg_list(struct ov50c40 *ov13b,
				  const struct ov50c40_reg_list *r_list)
{
	return ov50c40_write_regs(ov13b, r_list->regs, r_list->num_of_regs);
}

/* Open sub-device */
static int ov50c40_open(struct v4l2_subdev *sd, struct v4l2_subdev_fh *fh)
{
	struct ov50c40 *ov13b = to_ov50c40(sd);
	const struct ov50c40_mode *default_mode = ov13b->supported_modes;
	struct v4l2_mbus_framefmt *try_fmt = v4l2_subdev_state_get_format(fh->state,
									  0);

	mutex_lock(&ov13b->mutex);

	/* Initialize try_fmt */
	try_fmt->width = default_mode->width;
	try_fmt->height = default_mode->height;
	try_fmt->code = MEDIA_BUS_FMT_SGRBG10_1X10;
	try_fmt->field = V4L2_FIELD_NONE;

	/* No crop or compose */
	mutex_unlock(&ov13b->mutex);

	return 0;
}

static int ov50c40_enable_test_pattern(struct ov50c40 *ov13b, u32 pattern)
{
	int ret;
	u32 val;

	ret = ov50c40_read_reg(ov13b, OV50C40_REG_TEST_PATTERN,
			       OV50C40_REG_VALUE_08BIT, &val);
	if (ret)
		return ret;

	if (pattern) {
		val &= OV50C40_TEST_PATTERN_MASK;
		val |= ((pattern - 1) << OV50C40_TEST_PATTERN_BAR_SHIFT) |
		     OV50C40_TEST_PATTERN_ENABLE;
	} else {
		val &= ~OV50C40_TEST_PATTERN_ENABLE;
	}

	return ov50c40_write_reg(ov13b, OV50C40_REG_TEST_PATTERN,
				 OV50C40_REG_VALUE_08BIT, val);
}

static int ov50c40_set_ctrl_hflip(struct ov50c40 *ov50c40, u32 ctrl_val)
{
	u32 val;
	int ret;

	ret = ov50c40_read_reg(ov50c40, 0x3821, 1, &val);
	if (ret)
		return ret;
	val = ctrl_val ? (val | BIT(2)) : (val & ~BIT(2));
	return ov50c40_write_reg(ov50c40, 0x3821, 1, val);
}

static int ov50c40_set_ctrl_vflip(struct ov50c40 *ov50c40, u32 ctrl_val)
{
	u32 val;
	int ret;

	ret = ov50c40_read_reg(ov50c40, 0x3820, 1, &val);
	if (ret)
		return ret;
	val = ctrl_val ? (val | BIT(1)) : (val & ~BIT(1));
	return ov50c40_write_reg(ov50c40, 0x3820, 1, val);
}

static int ov50c40_set_ctrl(struct v4l2_ctrl *ctrl)
{
	struct ov50c40 *ov13b = container_of(ctrl->handler,
					     struct ov50c40, ctrl_handler);
	s64 max;
	int ret;

	/* Propagate change of current control to all related controls */
	switch (ctrl->id) {
	case V4L2_CID_VBLANK:
		/* Update max exposure while meeting expected vblanking */
		max = ov13b->cur_mode->height + ctrl->val - 22;
		__v4l2_ctrl_modify_range(ov13b->exposure,
					 ov13b->exposure->minimum,
					 max, ov13b->exposure->step, max);
		break;
	}

	/*
	 * Applying V4L2 control value only happens
	 * when power is up for streaming
	 */
	if (!pm_runtime_get_if_in_use(ov13b->dev))
		return 0;

	ret = 0;
	switch (ctrl->id) {
	case V4L2_CID_ANALOGUE_GAIN: {
		u32 again, dgain;
		if (ctrl->val > 1984) {
			dgain = ctrl->val * 1024 / 1984;
			again = 1984;
		} else {
			dgain = 1024;
			again = ctrl->val;
		}
		ret = ov50c40_write_reg(ov13b, OV50C40_REG_ANALOG_GAIN,
					OV50C40_REG_VALUE_16BIT,
					(again << 1) & 0x7ffe);
		ret |= ov50c40_write_reg(ov13b, OV50C40_REG_DGTL_GAIN_L,
					 OV50C40_REG_VALUE_24BIT,
					 (dgain << 6) & 0xfffc0);
		break;
	}
	case V4L2_CID_DIGITAL_GAIN:
		break;
	case V4L2_CID_EXPOSURE:
		ret = ov50c40_write_reg(ov13b, OV50C40_REG_EXPOSURE,
					OV50C40_REG_VALUE_24BIT,
					ctrl->val);
		break;
	case V4L2_CID_VBLANK:
		ret = ov50c40_write_reg(ov13b, OV50C40_REG_VTS,
					OV50C40_REG_VALUE_16BIT,
					ov13b->cur_mode->height
					+ ctrl->val);
		break;
	case V4L2_CID_TEST_PATTERN:
		ret = ov50c40_enable_test_pattern(ov13b, ctrl->val);
		break;
	case V4L2_CID_HFLIP:
		ov50c40_set_ctrl_hflip(ov13b, ctrl->val);
		break;
	case V4L2_CID_VFLIP:
		ov50c40_set_ctrl_vflip(ov13b, ctrl->val);
		break;
	default:
		dev_info(ov13b->dev,
			 "ctrl(id:0x%x,val:0x%x) is not handled\n",
			 ctrl->id, ctrl->val);
		break;
	}

	pm_runtime_put(ov13b->dev);

	return ret;
}

static const struct v4l2_ctrl_ops ov50c40_ctrl_ops = {
	.s_ctrl = ov50c40_set_ctrl,
};

static int ov50c40_enum_mbus_code(struct v4l2_subdev *sd,
				  struct v4l2_subdev_state *sd_state,
				  struct v4l2_subdev_mbus_code_enum *code)
{
	/* Only one bayer order(GRBG) is supported */
	if (code->index > 0)
		return -EINVAL;

	code->code = MEDIA_BUS_FMT_SGRBG10_1X10;

	return 0;
}

static int ov50c40_enum_frame_size(struct v4l2_subdev *sd,
				   struct v4l2_subdev_state *sd_state,
				   struct v4l2_subdev_frame_size_enum *fse)
{
	struct ov50c40 *ov13b = to_ov50c40(sd);
	const struct ov50c40_mode *supported_modes = ov13b->supported_modes;

	if (fse->index >= ov13b->supported_modes_num)
		return -EINVAL;

	if (fse->code != MEDIA_BUS_FMT_SGRBG10_1X10)
		return -EINVAL;

	fse->min_width = supported_modes[fse->index].width;
	fse->max_width = fse->min_width;
	fse->min_height = supported_modes[fse->index].height;
	fse->max_height = fse->min_height;

	return 0;
}

static void ov50c40_update_pad_format(const struct ov50c40_mode *mode,
				      struct v4l2_subdev_format *fmt)
{
	fmt->format.width = mode->width;
	fmt->format.height = mode->height;
	fmt->format.code = MEDIA_BUS_FMT_SGRBG10_1X10;
	fmt->format.field = V4L2_FIELD_NONE;
}

static int ov50c40_do_get_pad_format(struct ov50c40 *ov13b,
				     struct v4l2_subdev_state *sd_state,
				     struct v4l2_subdev_format *fmt)
{
	struct v4l2_mbus_framefmt *framefmt;

	if (fmt->which == V4L2_SUBDEV_FORMAT_TRY) {
		framefmt = v4l2_subdev_state_get_format(sd_state, fmt->pad);
		fmt->format = *framefmt;
	} else {
		ov50c40_update_pad_format(ov13b->cur_mode, fmt);
	}

	return 0;
}

static int ov50c40_get_pad_format(struct v4l2_subdev *sd,
				  struct v4l2_subdev_state *sd_state,
				  struct v4l2_subdev_format *fmt)
{
	struct ov50c40 *ov13b = to_ov50c40(sd);
	int ret;

	mutex_lock(&ov13b->mutex);
	ret = ov50c40_do_get_pad_format(ov13b, sd_state, fmt);
	mutex_unlock(&ov13b->mutex);

	return ret;
}

static int
ov50c40_set_pad_format(struct v4l2_subdev *sd,
		       struct v4l2_subdev_state *sd_state,
		       struct v4l2_subdev_format *fmt)
{
	struct ov50c40 *ov13b = to_ov50c40(sd);
	const struct ov50c40_mode *mode;
	const struct ov50c40_mode *supported_modes = ov13b->supported_modes;
	struct v4l2_mbus_framefmt *framefmt;
	s32 vblank_def;
	s32 vblank_min;
	s64 h_blank;
	s64 pixel_rate;
	s64 link_freq;

	mutex_lock(&ov13b->mutex);

	/* Only one raw bayer(GRBG) order is supported */
	if (fmt->format.code != MEDIA_BUS_FMT_SGRBG10_1X10)
		fmt->format.code = MEDIA_BUS_FMT_SGRBG10_1X10;

	mode = v4l2_find_nearest_size(supported_modes,
				      ov13b->supported_modes_num,
				      width, height,
				      fmt->format.width, fmt->format.height);
	ov50c40_update_pad_format(mode, fmt);
	if (fmt->which == V4L2_SUBDEV_FORMAT_TRY) {
		framefmt = v4l2_subdev_state_get_format(sd_state, fmt->pad);
		*framefmt = fmt->format;
	} else {
		ov13b->cur_mode = mode;
		__v4l2_ctrl_s_ctrl(ov13b->link_freq, mode->link_freq_index);
		link_freq = link_freq_menu_items[mode->link_freq_index];
		pixel_rate = link_freq_to_pixel_rate(link_freq,
						     ov13b->data_lanes);
		__v4l2_ctrl_s_ctrl_int64(ov13b->pixel_rate, pixel_rate);

		/* Update limits and set FPS to default */
		vblank_def = mode->vts_def - mode->height;
		vblank_min = mode->vts_min - mode->height;
		__v4l2_ctrl_modify_range(ov13b->vblank, vblank_min,
					 OV50C40_VTS_MAX - mode->height,
					 1, vblank_def);
		__v4l2_ctrl_s_ctrl(ov13b->vblank, vblank_def);
		h_blank = mode->ppl - mode->width;
		__v4l2_ctrl_modify_range(ov13b->hblank, h_blank,
					 h_blank, 1, h_blank);
	}

	mutex_unlock(&ov13b->mutex);

	return 0;
}

/* Verify chip ID */
static int ov50c40_identify_module(struct ov50c40 *ov13b)
{
	int ret;
	u32 val;

	if (ov13b->identified)
		return 0;

	ret = ov50c40_read_reg(ov13b, OV50C40_REG_CHIP_ID,
			       OV50C40_REG_VALUE_24BIT, &val);
	if (ret)
		return ret;

	if (val != OV50C40_CHIP_ID) {
		dev_err(ov13b->dev, "chip id mismatch: %x!=%x\n",
			OV50C40_CHIP_ID, val);
		return -EIO;
	}

	ov13b->identified = true;

	return 0;
}

static int ov50c40_power_off(struct device *dev)
{
	struct v4l2_subdev *sd = dev_get_drvdata(dev);
	struct ov50c40 *ov50c40 = to_ov50c40(sd);

	gpiod_set_value_cansleep(ov50c40->reset, 1);
	if (ov50c40->dvdd)
		regulator_disable(ov50c40->dvdd);
	if (ov50c40->avdd)
		regulator_disable(ov50c40->avdd);
	if (ov50c40->dovdd)
		regulator_disable(ov50c40->dovdd);
	clk_disable_unprepare(ov50c40->img_clk);
	return 0;
}

static int ov50c40_power_on(struct device *dev)
{
	struct v4l2_subdev *sd = dev_get_drvdata(dev);
	struct ov50c40 *ov50c40 = to_ov50c40(sd);
	int ret;

	ret = clk_prepare_enable(ov50c40->img_clk);
	if (ret < 0) {
		dev_err(dev, "failed to enable imaging clock: %d\n", ret);
		return ret;
	}
	gpiod_set_value_cansleep(ov50c40->reset, 1);
	usleep_range(1000, 2000);
	if (ov50c40->dovdd) {
		ret = regulator_enable(ov50c40->dovdd);
		if (ret < 0)
			goto err_clk;
	}
	if (ov50c40->avdd) {
		ret = regulator_enable(ov50c40->avdd);
		if (ret < 0)
			goto err_dovdd;
	}
	if (ov50c40->dvdd) {
		ret = regulator_enable(ov50c40->dvdd);
		if (ret < 0)
			goto err_avdd;
	}
	usleep_range(1000, 2000);
	gpiod_set_value_cansleep(ov50c40->reset, 0);
	usleep_range(12000, 14000);
	return 0;

err_avdd:
	if (ov50c40->avdd)
		regulator_disable(ov50c40->avdd);
err_dovdd:
	if (ov50c40->dovdd)
		regulator_disable(ov50c40->dovdd);
err_clk:
	clk_disable_unprepare(ov50c40->img_clk);
	return ret;
}

static int ov50c40_start_streaming(struct ov50c40 *ov13b)
{
	const struct ov50c40_reg_list *reg_list;
	int ret, link_freq_index, i;
	static const u16 dbg_regs[] = {
		0x0100, 0x0102, 0x4800, 0x480e, 0x4860, 0x4861, 0x4862,
		0x3808, 0x380e, 0x380f,
	};

	ret = ov50c40_identify_module(ov13b);
	if (ret)
		return ret;

	/* Get out of from software reset */
	ret = ov50c40_write_reg(ov13b, OV50C40_REG_SOFTWARE_RST,
				OV50C40_REG_VALUE_08BIT, OV50C40_SOFTWARE_RST);
	if (ret) {
		dev_err(ov13b->dev, "%s failed to set powerup registers\n",
			__func__);
		return ret;
	}
	usleep_range(5000, 6000);

	link_freq_index = ov13b->cur_mode->link_freq_index;
	reg_list = &link_freq_configs[link_freq_index].reg_list;
	ret = ov50c40_write_reg_list(ov13b, reg_list);
	if (ret) {
		dev_err(ov13b->dev, "%s failed to set plls\n", __func__);
		return ret;
	}

	/* Apply default values of current mode */
	reg_list = &ov13b->cur_mode->reg_list;
	ret = ov50c40_write_reg_list(ov13b, reg_list);
	if (ret) {
		dev_err(ov13b->dev, "%s failed to set mode\n", __func__);
		return ret;
	}

	/* Apply customized values from user */
	ret =  __v4l2_ctrl_handler_setup(ov13b->sd.ctrl_handler);
	if (ret)
		return ret;

	ret = ov50c40_write_reg(ov13b, OV50C40_REG_MODE_SELECT,
				 OV50C40_REG_VALUE_08BIT,
				 OV50C40_MODE_STREAMING);
	if (!ret) {
		for (i = 0; i < ARRAY_SIZE(dbg_regs); i++) {
			u32 v = 0;

			if (!ov50c40_read_reg(ov13b, dbg_regs[i], 1, &v))
				dev_info(ov13b->dev, "ov50c40 readback %#06x=%#x\n",
					 dbg_regs[i], v);
		}
	}
	return ret;
}

/* Stop streaming */
static int ov50c40_stop_streaming(struct ov50c40 *ov13b)
{
	return ov50c40_write_reg(ov13b, OV50C40_REG_MODE_SELECT,
				 OV50C40_REG_VALUE_08BIT, OV50C40_MODE_STANDBY);
}

static int ov50c40_set_stream(struct v4l2_subdev *sd, int enable)
{
	struct ov50c40 *ov13b = to_ov50c40(sd);
	int ret = 0;

	mutex_lock(&ov13b->mutex);

	if (enable) {
		ret = pm_runtime_resume_and_get(ov13b->dev);
		if (ret < 0)
			goto err_unlock;

		/*
		 * Apply default & customized values
		 * and then start streaming.
		 */
		ret = ov50c40_start_streaming(ov13b);
		if (ret)
			goto err_rpm_put;
	} else {
		ov50c40_stop_streaming(ov13b);
		pm_runtime_put(ov13b->dev);
	}

	mutex_unlock(&ov13b->mutex);

	return ret;

err_rpm_put:
	pm_runtime_put(ov13b->dev);
err_unlock:
	mutex_unlock(&ov13b->mutex);

	return ret;
}

static int ov50c40_suspend(struct device *dev)
{
	ov50c40_power_off(dev);

	return 0;
}

static int ov50c40_resume(struct device *dev)
{
	return ov50c40_power_on(dev);
}

static const struct v4l2_subdev_video_ops ov50c40_video_ops = {
	.s_stream = ov50c40_set_stream,
};

static const struct v4l2_subdev_pad_ops ov50c40_pad_ops = {
	.enum_mbus_code = ov50c40_enum_mbus_code,
	.get_fmt = ov50c40_get_pad_format,
	.set_fmt = ov50c40_set_pad_format,
	.enum_frame_size = ov50c40_enum_frame_size,
};

static const struct v4l2_subdev_ops ov50c40_subdev_ops = {
	.video = &ov50c40_video_ops,
	.pad = &ov50c40_pad_ops,
};

static const struct media_entity_operations ov50c40_subdev_entity_ops = {
	.link_validate = v4l2_subdev_link_validate,
};

static const struct v4l2_subdev_internal_ops ov50c40_internal_ops = {
	.open = ov50c40_open,
};

/* Initialize control handlers */
static int ov50c40_init_controls(struct ov50c40 *ov13b)
{
	struct v4l2_fwnode_device_properties props;
	struct v4l2_ctrl_handler *ctrl_hdlr;
	s64 exposure_max;
	s64 vblank_def;
	s64 vblank_min;
	s64 hblank;
	s64 pixel_rate_min;
	s64 pixel_rate_max;
	const struct ov50c40_mode *mode;
	u32 max;
	int ret;

	ctrl_hdlr = &ov13b->ctrl_handler;
	ret = v4l2_ctrl_handler_init(ctrl_hdlr, 10);
	if (ret)
		return ret;

	mutex_init(&ov13b->mutex);
	ctrl_hdlr->lock = &ov13b->mutex;
	max = ARRAY_SIZE(link_freq_menu_items) - 1;
	ov13b->link_freq = v4l2_ctrl_new_int_menu(ctrl_hdlr,
						  &ov50c40_ctrl_ops,
						  V4L2_CID_LINK_FREQ,
						  max,
						  0,
						  link_freq_menu_items);
	if (ov13b->link_freq)
		ov13b->link_freq->flags |= V4L2_CTRL_FLAG_READ_ONLY;

	pixel_rate_max = link_freq_to_pixel_rate(link_freq_menu_items[0],
						 ov13b->data_lanes);
	pixel_rate_min = 0;
	/* By default, PIXEL_RATE is read only */
	ov13b->pixel_rate = v4l2_ctrl_new_std(ctrl_hdlr, &ov50c40_ctrl_ops,
					      V4L2_CID_PIXEL_RATE,
					      pixel_rate_min, pixel_rate_max,
					      1, pixel_rate_max);

	mode = ov13b->cur_mode;
	vblank_def = mode->vts_def - mode->height;
	vblank_min = mode->vts_min - mode->height;
	ov13b->vblank = v4l2_ctrl_new_std(ctrl_hdlr, &ov50c40_ctrl_ops,
					  V4L2_CID_VBLANK,
					  vblank_min,
					  OV50C40_VTS_MAX - mode->height, 1,
					  vblank_def);

	hblank = mode->ppl - mode->width;
	ov13b->hblank = v4l2_ctrl_new_std(ctrl_hdlr, &ov50c40_ctrl_ops,
					  V4L2_CID_HBLANK,
					  hblank, hblank, 1, hblank);
	if (ov13b->hblank)
		ov13b->hblank->flags |= V4L2_CTRL_FLAG_READ_ONLY;

	exposure_max = mode->vts_def - 22;
	ov13b->exposure = v4l2_ctrl_new_std(ctrl_hdlr, &ov50c40_ctrl_ops,
					    V4L2_CID_EXPOSURE,
					    OV50C40_EXPOSURE_MIN,
					    exposure_max, OV50C40_EXPOSURE_STEP,
					    exposure_max);

	v4l2_ctrl_new_std(ctrl_hdlr, &ov50c40_ctrl_ops, V4L2_CID_ANALOGUE_GAIN,
			  OV50C40_ANA_GAIN_MIN, OV50C40_ANA_GAIN_MAX,
			  OV50C40_ANA_GAIN_STEP, OV50C40_ANA_GAIN_DEFAULT);

	/* Digital gain */
	v4l2_ctrl_new_std(ctrl_hdlr, &ov50c40_ctrl_ops, V4L2_CID_DIGITAL_GAIN,
			  OV50C40_DGTL_GAIN_MIN, OV50C40_DGTL_GAIN_MAX,
			  OV50C40_DGTL_GAIN_STEP, OV50C40_DGTL_GAIN_DEFAULT);

	v4l2_ctrl_new_std_menu_items(ctrl_hdlr, &ov50c40_ctrl_ops,
				     V4L2_CID_TEST_PATTERN,
				     ARRAY_SIZE(ov50c40_test_pattern_menu) - 1,
				     0, 0, ov50c40_test_pattern_menu);

	v4l2_ctrl_new_std(ctrl_hdlr, &ov50c40_ctrl_ops,
			  V4L2_CID_HFLIP, 0, 1, 1, 0);
	v4l2_ctrl_new_std(ctrl_hdlr, &ov50c40_ctrl_ops,
			  V4L2_CID_VFLIP, 0, 1, 1, 0);

	if (ctrl_hdlr->error) {
		ret = ctrl_hdlr->error;
		dev_err(ov13b->dev, "%s control init failed (%d)\n",
			__func__, ret);
		goto error;
	}

	ret = v4l2_fwnode_device_parse(ov13b->dev, &props);
	if (ret)
		goto error;

	ret = v4l2_ctrl_new_fwnode_properties(ctrl_hdlr, &ov50c40_ctrl_ops,
					      &props);
	if (ret)
		goto error;

	ov13b->sd.ctrl_handler = ctrl_hdlr;

	return 0;

error:
	v4l2_ctrl_handler_free(ctrl_hdlr);
	mutex_destroy(&ov13b->mutex);

	return ret;
}

static void ov50c40_free_controls(struct ov50c40 *ov13b)
{
	v4l2_ctrl_handler_free(ov13b->sd.ctrl_handler);
	mutex_destroy(&ov13b->mutex);
}

static int ov50c40_get_pm_resources(struct ov50c40 *ov13b)
{
	unsigned long freq;
	int ret;

	ov13b->reset = devm_gpiod_get_optional(ov13b->dev, "reset", GPIOD_OUT_LOW);
	if (IS_ERR(ov13b->reset))
		return dev_err_probe(ov13b->dev, PTR_ERR(ov13b->reset),
				     "failed to get reset gpio\n");

	ov13b->img_clk = devm_v4l2_sensor_clk_get(ov13b->dev, NULL);
	if (IS_ERR(ov13b->img_clk))
		return dev_err_probe(ov13b->dev, PTR_ERR(ov13b->img_clk),
				     "failed to get imaging clock\n");

	freq = clk_get_rate(ov13b->img_clk);
	if (freq != OV50C40_EXT_CLK)
		return dev_err_probe(ov13b->dev, -EINVAL,
				     "external clock %lu is not supported\n",
				     freq);

	ov13b->avdd = devm_regulator_get_optional(ov13b->dev, "avdd");
	if (IS_ERR(ov13b->avdd)) {
		ret = PTR_ERR(ov13b->avdd);
		ov13b->avdd = NULL;
		if (ret != -ENODEV)
			return dev_err_probe(ov13b->dev, ret,
					     "failed to get avdd regulator\n");
	}

	ov13b->dovdd = devm_regulator_get_optional(ov13b->dev, "dovdd");
	if (IS_ERR(ov13b->dovdd)) {
		ret = PTR_ERR(ov13b->dovdd);
		ov13b->dovdd = NULL;
		if (ret != -ENODEV)
			return dev_err_probe(ov13b->dev, ret,
					     "failed to get dovdd regulator\n");
	}
	ov13b->dvdd = devm_regulator_get_optional(ov13b->dev, "dvdd");
	if (IS_ERR(ov13b->dvdd)) {
		ret = PTR_ERR(ov13b->dvdd);
		ov13b->dvdd = NULL;
		if (ret != -ENODEV)
			return dev_err_probe(ov13b->dev, ret,
					     "failed to get dvdd regulator\n");
	}

	return 0;
}

static int ov50c40_check_hwcfg(struct ov50c40 *ov13b)
{
	struct v4l2_fwnode_endpoint bus_cfg = {
		.bus_type = V4L2_MBUS_CSI2_DPHY
	};
	struct device *dev = ov13b->dev;
	struct fwnode_handle *ep;
	struct fwnode_handle *fwnode = dev_fwnode(dev);
	unsigned int i, j;
	int ret;
	u8 dlane;

	if (!fwnode)
		return -ENXIO;

	ep = fwnode_graph_get_next_endpoint(fwnode, NULL);
	if (!ep)
		return -EPROBE_DEFER;

	ret = v4l2_fwnode_endpoint_alloc_parse(ep, &bus_cfg);
	fwnode_handle_put(ep);
	if (ret)
		return ret;

	dlane = bus_cfg.bus.mipi_csi2.num_data_lanes;
	switch (dlane) {
	case OV50C40_4_DATA_LANES:
		ov13b->supported_modes = supported_4_lanes_modes;
		ov13b->supported_modes_num =
			ARRAY_SIZE(supported_4_lanes_modes);
		break;

	case OV50C40_2_DATA_LANES:
		ov13b->supported_modes = supported_2_lanes_modes;
		ov13b->supported_modes_num =
			ARRAY_SIZE(supported_2_lanes_modes);
		break;

	case OV50C40_3_DATA_LANES:
		ov13b->supported_modes = supported_3_lanes_modes;
		ov13b->supported_modes_num =
			ARRAY_SIZE(supported_3_lanes_modes);
		break;

	default:
		dev_err(dev, "number of CSI2 data lanes %d is not supported",
			dlane);
		ret = -EINVAL;
		goto out_err;
	}

	ov13b->data_lanes = dlane;
	ov13b->cur_mode = ov13b->supported_modes;
	dev_dbg(dev, "%u lanes with %u modes selected\n",
		ov13b->data_lanes, ov13b->supported_modes_num);

	if (!bus_cfg.nr_of_link_frequencies) {
		dev_err(dev, "no link frequencies defined");
		ret = -EINVAL;
		goto out_err;
	}

	for (i = 0; i < ARRAY_SIZE(link_freq_menu_items); i++) {
		for (j = 0; j < bus_cfg.nr_of_link_frequencies; j++) {
			if (link_freq_menu_items[i] ==
				bus_cfg.link_frequencies[j])
				break;
		}

		if (j == bus_cfg.nr_of_link_frequencies) {
			dev_err(dev, "no link frequency %lld supported",
				link_freq_menu_items[i]);
			ret = -EINVAL;
			goto out_err;
		}
	}

out_err:
	v4l2_fwnode_endpoint_free(&bus_cfg);

	return ret;
}

static int ov50c40_probe(struct i2c_client *client)
{
	struct ov50c40 *ov13b;
	bool full_power;
	int ret;

	ov13b = devm_kzalloc(&client->dev, sizeof(*ov13b), GFP_KERNEL);
	if (!ov13b)
		return -ENOMEM;

	ov13b->dev = &client->dev;

	/* Check HW config */
	ret = ov50c40_check_hwcfg(ov13b);
	if (ret) {
		dev_err(ov13b->dev, "failed to check hwcfg: %d", ret);
		return ret;
	}

	/* Initialize subdev */
	v4l2_i2c_subdev_init(&ov13b->sd, client, &ov50c40_subdev_ops);

	ret = ov50c40_get_pm_resources(ov13b);
	if (ret)
		return ret;

	full_power = acpi_dev_state_d0(ov13b->dev);
	if (full_power) {
		ret = ov50c40_power_on(ov13b->dev);
		if (ret) {
			dev_err(ov13b->dev, "failed to power on\n");
			return ret;
		}

		/* Check module identity */
		ret = ov50c40_identify_module(ov13b);
		if (ret) {
			dev_err(ov13b->dev, "failed to find sensor: %d\n", ret);
			goto error_power_off;
		}
	}

	ret = ov50c40_init_controls(ov13b);
	if (ret)
		goto error_power_off;

	/* Initialize subdev */
	ov13b->sd.internal_ops = &ov50c40_internal_ops;
	ov13b->sd.flags |= V4L2_SUBDEV_FL_HAS_DEVNODE;
	ov13b->sd.entity.ops = &ov50c40_subdev_entity_ops;
	ov13b->sd.entity.function = MEDIA_ENT_F_CAM_SENSOR;

	/* Initialize source pad */
	ov13b->pad.flags = MEDIA_PAD_FL_SOURCE;
	ret = media_entity_pads_init(&ov13b->sd.entity, 1, &ov13b->pad);
	if (ret) {
		dev_err(ov13b->dev, "%s failed:%d\n", __func__, ret);
		goto error_handler_free;
	}


	/*
	 * Device is already turned on by i2c-core with ACPI domain PM.
	 * Enable runtime PM and turn off the device.
	 */
	/* Set the device's state to active if it's in D0 state. */
	if (full_power)
		pm_runtime_set_active(ov13b->dev);
	pm_runtime_enable(ov13b->dev);
	pm_runtime_idle(ov13b->dev);

	ret = v4l2_async_register_subdev_sensor(&ov13b->sd);
	if (ret < 0)
		goto error_media_entity_runtime_pm;

	return 0;

error_media_entity_runtime_pm:
	pm_runtime_disable(ov13b->dev);
	if (full_power)
		pm_runtime_set_suspended(ov13b->dev);
	media_entity_cleanup(&ov13b->sd.entity);

error_handler_free:
	ov50c40_free_controls(ov13b);
	dev_err(ov13b->dev, "%s failed:%d\n", __func__, ret);

error_power_off:
	ov50c40_power_off(ov13b->dev);

	return ret;
}

static void ov50c40_remove(struct i2c_client *client)
{
	struct v4l2_subdev *sd = i2c_get_clientdata(client);
	struct ov50c40 *ov13b = to_ov50c40(sd);

	v4l2_async_unregister_subdev(sd);
	media_entity_cleanup(&sd->entity);
	ov50c40_free_controls(ov13b);

	pm_runtime_disable(ov13b->dev);
	pm_runtime_set_suspended(ov13b->dev);
}

static DEFINE_RUNTIME_DEV_PM_OPS(ov50c40_pm_ops, ov50c40_suspend,
				 ov50c40_resume, NULL);

#ifdef CONFIG_ACPI
static const struct acpi_device_id ov50c40_acpi_ids[] = {
	{"OVTIDB10"},
	{"OVTI13B1"},
	{ /* sentinel */ }
};

MODULE_DEVICE_TABLE(acpi, ov50c40_acpi_ids);
#endif

static const struct of_device_id ov50c40_of_match[] = {
	{ .compatible = "ovti,ov13b10" },
	{ .compatible = "ovti,ov50c40" },
	{ /* sentinel */ }
};
MODULE_DEVICE_TABLE(of, ov50c40_of_match);

static struct i2c_driver ov50c40_i2c_driver = {
	.driver = {
		.name = "ov13b10",
		.pm = pm_ptr(&ov50c40_pm_ops),
		.acpi_match_table = ACPI_PTR(ov50c40_acpi_ids),
		.of_match_table = ov50c40_of_match,
	},
	.probe = ov50c40_probe,
	.remove = ov50c40_remove,
	.flags = I2C_DRV_ACPI_WAIVE_D0_PROBE,
};

module_i2c_driver(ov50c40_i2c_driver);

MODULE_AUTHOR("Kao, Arec <arec.kao@intel.com>");
MODULE_DESCRIPTION("Omnivision ov50c40 sensor driver");
MODULE_LICENSE("GPL v2");
