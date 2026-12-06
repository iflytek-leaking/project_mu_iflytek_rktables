/** @file
 *
 *  Copyright (c) 2025, Mario Bălănică <mariobalanica02@gmail.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#ifndef __ROCKCHIP_DISPLAY_H__
#define __ROCKCHIP_DISPLAY_H__

#define VOP_OUTPUT_IF_RGB     0x00000001
#define VOP_OUTPUT_IF_BT1120  0x00000002
#define VOP_OUTPUT_IF_BT656   0x00000004
#define VOP_OUTPUT_IF_LVDS0   0x00000008
#define VOP_OUTPUT_IF_LVDS1   0x00000010
#define VOP_OUTPUT_IF_MIPI0   0x00000020
#define VOP_OUTPUT_IF_MIPI1   0x00000040
#define VOP_OUTPUT_IF_EDP0    0x00000080
#define VOP_OUTPUT_IF_EDP1    0x00000100
#define VOP_OUTPUT_IF_DP0     0x00000200
#define VOP_OUTPUT_IF_DP1     0x00000400
#define VOP_OUTPUT_IF_HDMI0   0x00000800
#define VOP_OUTPUT_IF_HDMI1   0x00001000
#define VOP_OUTPUT_IF_NUMS    13

#define VOP_PIXEL_CLOCK_MIN  25175
//
// 注意：这里比较的是 DISPLAY_MODE.OscFreq，也就是**像素时钟**（KHz），
// 不是 VOP 的输出 dclk_out。两者的关系（原厂 rockchip_drm_vop2.c:7060-7062）：
//
//     DSC 使能时： dclk_out = v_pixclk >> 2 / K     （K = 双通道时为 2）
//     否则：       dclk_out = dclk_core / K
//
// RK3588 每个 VP 的 MaxDclk 只有 600 MHz（Vop2Dxe.c:187 等），但 VP **内部**
// 像素率可以远高于它 —— 例如本板 3024x2016@120Hz + DSC + 双通道：
//     v_pixclk = 1,187,744 KHz
//     dclk_out = 1,187,744 / 4 / 2 = 148,468 KHz  （远低于 600 MHz）
//
// 原厂 VOP2 并不拿 mode->clock 去比 max_dclk；真正权威的校验在
// Vop2CalcDclk()（对照 VpData->MaxDclk）。所以这里把上限放宽到能容纳
// 高像素率 + DSC 的场景，避免把合法模式误判为 "Custom mode unsupported"。
//
#define VOP_PIXEL_CLOCK_MAX  1300000

#define VOP_HORIZONTAL_RES_MIN  640
#define VOP_HORIZONTAL_RES_MAX  4096
#define VOP_VERTICAL_RES_MIN    480
#define VOP_VERTICAL_RES_MAX    4320

#pragma pack (1)

typedef struct {
  UINT32    Vic;
  UINT32    OscFreq;
  UINT32    HActive;
  UINT32    HFrontPorch;
  UINT32    HSync;
  UINT32    HBackPorch;
  UINT32    HSyncActive;
  UINT32    VActive;
  UINT32    VFrontPorch;
  UINT32    VSync;
  UINT32    VBackPorch;
  UINT32    VSyncActive;
  UINT32    DenActive;
  UINT32    ClkActive;
} DISPLAY_MODE;

#pragma pack ()

#endif
