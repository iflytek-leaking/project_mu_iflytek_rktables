/** @file
  SU30 Pro DSI 面板驱动（NT36532E TDDI，3024x2016@120Hz，DSC 1.2 双通道）

  本文件只做三件事：
    1. 把面板参数填进 ROCKCHIP_DSI_PANEL_PROTOCOL
    2. 实现 Prepare()：上电 + 复位（对应原厂 9 步时序的第 3~5 步）
    3. 把协议装到句柄上，让 DwMipiDsi2Lib 能找到它

  数据来源：
    - docs/PANEL_SPEC.md                （参数与 9 步时序）
    - PanelInitSeq.h                    （429 条初始化命令，由 DTS 生成）
    - 原厂 drivers/gpu/drm/panel/panel-simple.c:795-823（复位序列原文）

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <Uefi.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/DebugLib.h>
#include <Library/IoLib.h>
#include <Library/TimerLib.h>
#include <Library/GpioLib.h>
#include <Protocol/RockchipDsiPanel.h>
#include <Library/RockchipDisplayLib.h>
#include <Library/drm_mipi_dsi.h>

#include "PanelInitSeq.h"

/* 面板电源使能（低有效复位见下） */
#define PANEL_VSP_EN_BANK   0
#define PANEL_VSP_EN_PIN    GPIO_PIN_PC3
#define PANEL_VSN_EN_BANK   3
#define PANEL_VSN_EN_PIN    GPIO_PIN_PC6

/* 面板 enable：该配置下 Linux 从不驱动它，必须由 UEFI 自己拉高并保持 */
#define PANEL_EN_BANK       3
#define PANEL_EN_PIN        GPIO_PIN_PC2

/* 面板复位：DTS 为 GPIO3_PB4 + GPIO_ACTIVE_LOW */
#define PANEL_RST_BANK      3
#define PANEL_RST_PIN       GPIO_PIN_PB4
#define PANEL_RST_ACTIVE_LOW  TRUE

/* 时序（微秒） */
#define PANEL_RAIL_DELAY_US   5000U
#define PANEL_REG_DELAY_US    15000U
#define PANEL_RST_DELAY_US    5000U
#define PANEL_RST_PULSE_US    1000U
#define PANEL_INIT_DELAY_US   10000U

STATIC
VOID
PanelResetWrite (
  IN BOOLEAN  Logical
  )
{
  GpioPinWrite (PANEL_RST_BANK, PANEL_RST_PIN,
                PANEL_RST_ACTIVE_LOW ? !Logical : Logical);
}

/**
  Prepare：上电 + 复位。

  严格复刻原厂 panel-simple.c:795-823 的顺序（CONFIG_LCM_NT36532E_SU30PRO 分支）：

      panel_simple_regulator_enable(p);   // VSP/VSN
      msleep(15);
      reset = 1;  msleep(delay.reset = 5ms);
      reset = 0;
      msleep(1);
      reset = 1;  msleep(1);
      reset = 0;
      msleep(delay.init = 10ms);

  注意：序列**以 logical 0 结尾**（低有效 = 复位处于断言态）。这与
  “初始化前应释放复位”的直觉相反，但原厂驱动就是这样，量产机正常。
  若点亮失败，第一个要试的就是把最后一步改成 1。

  另外，原厂在该配置下从不驱动 enable-gpios(GPIO3_PC2)，所以这里补上，
  并且在复位之前拉高——顺序没有原厂代码可对照，属**未验证项**。
**/
STATIC
EFI_STATUS
EFIAPI
Su30ProPanelPrepare (
  IN ROCKCHIP_DSI_PANEL_PROTOCOL  *This
  )
{
  //
  // 时序严格对照 vendor rockchip_panel.c:307-390（CONFIG_LCM_NT36532E_SU30PRO
  // 分支，真机充电动画验证过的形状）：EN 最先 → 电源轨 → prepare-delay →
  // 复位断言 10ms → 释放 → reset-delay → init-delay。单脉冲（无双脉冲）。
  //
  /* 1. 面板 enable（vendor：EN 最先，硬编码 5ms） */
  GpioPinSetDirection (PANEL_EN_BANK, PANEL_EN_PIN, GPIO_PIN_OUTPUT);
  GpioPinWrite (PANEL_EN_BANK, PANEL_EN_PIN, TRUE);
  MicroSecondDelay (5000);

  /* 2. VSP / VSN 轨（本板 GPIO 控制的轨；vendor 该板无 regulator 步骤） */
  GpioPinSetDirection (PANEL_VSP_EN_BANK, PANEL_VSP_EN_PIN, GPIO_PIN_OUTPUT);
  GpioPinWrite (PANEL_VSP_EN_BANK, PANEL_VSP_EN_PIN, TRUE);
  MicroSecondDelay (PANEL_RAIL_DELAY_US);

  GpioPinSetDirection (PANEL_VSN_EN_BANK, PANEL_VSN_EN_PIN, GPIO_PIN_OUTPUT);
  GpioPinWrite (PANEL_VSN_EN_BANK, PANEL_VSN_EN_PIN, TRUE);
  MicroSecondDelay (PANEL_RAIL_DELAY_US);

  /* 3. prepare-delay 10ms（DTS prepare-delay-ms） */
  MicroSecondDelay (10000);

  /* 4. 复位：断言 10ms（vendor 硬编码）→ 释放；单脉冲 */
  GpioPinSetDirection (PANEL_RST_BANK, PANEL_RST_PIN, GPIO_PIN_OUTPUT);

  PanelResetWrite (TRUE);
  MicroSecondDelay (10000);

  PanelResetWrite (FALSE);
  MicroSecondDelay (PANEL_RST_DELAY_US);

  MicroSecondDelay (PANEL_INIT_DELAY_US);

  DEBUG ((
    DEBUG_INFO,
    "%a: NT36532E prepared (%ux%u, DSC %u.%u, slice %ux%u)\n",
    __FUNCTION__,
    This->NativeMode.HActive, This->NativeMode.VActive,
    This->VersionMajor, This->VersionMinor,
    This->SliceWidth, This->SliceHeight
    ));

  return EFI_SUCCESS;
}

STATIC ROCKCHIP_DSI_PANEL_PROTOCOL  mSu30ProPanel = {
  .DsiId       = 0,               /* dsi0 是 master，dsi1 由驱动自己链成 slave */
  .DsiLaneRate = 1200000,         /* 1.2 Gbps/lane */
  .DsiLanes    = 8,               /* 4 + 4，双通道 */
  .DsiFlags    = MIPI_DSI_MODE_VIDEO |
                 MIPI_DSI_MODE_VIDEO_BURST |
                 MIPI_DSI_MODE_LPM |
                 MIPI_DSI_MODE_EOT_PACKET,
  .DsiFormat    = MIPI_DSI_FMT_RGB101010,
  .DscEnable    = TRUE,
  // v11.dtsi 的 dsi0 节点带 auto-calculation-mode，原厂据此让控制器自算时序
  .AutoCalcMode = TRUE,
  .SliceWidth   = 756,
  .SliceHeight  = 24,
  .VersionMajor = 1,
  .VersionMinor = 2,

  .InitSequence       = (UINT8 *)mSu30ProPanelInitSeq,
  .InitSequenceLength = SU30PRO_PANEL_INIT_SEQ_LEN,

  .NativeMode = {
    .Vic         = 0,
    .OscFreq     = 1187744,       /* KHz；1187744000 / 1000，对应 120Hz */
    .HActive     = 3024,
    .HFrontPorch = 1392,
    .HSync       = 16,
    .HBackPorch  = 100,
    .HSyncActive = 0,
    .VActive     = 2016,
    .VFrontPorch = 26,
    .VSync       = 2,
    .VBackPorch  = 140,
    .VSyncActive = 0,
    .DenActive   = 0,
    .ClkActive   = 0,
  },

  .Prepare = Su30ProPanelPrepare,
};

EFI_STATUS
EFIAPI
Su30ProPanelDxeEntryPoint (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_HANDLE  Handle = NULL;
  EFI_STATUS  Status;

  Status = gBS->InstallMultipleProtocolInterfaces (
                  &Handle,
                  &gRockchipDsiPanelProtocolGuid,
                  &mSu30ProPanel,
                  NULL
                  );
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "%a: install failed: %r\n", __FUNCTION__, Status));
    return Status;
  }

  DEBUG ((DEBUG_INFO, "%a: SU30 Pro NT36532E panel registered\n", __FUNCTION__));
  return EFI_SUCCESS;
}

