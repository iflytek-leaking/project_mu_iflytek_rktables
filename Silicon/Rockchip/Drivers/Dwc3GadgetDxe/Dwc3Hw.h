/** @file

  DWC3 device-mode (gadget) register definitions.

  Offsets and bit fields follow the Linux DWC3 driver
  (drivers/usb/dwc3/core.h, gadget.h) as the register-level reference.

  Copyright (c) 2025, mu-rk3588 project

  SPDX-License-Identifier: BSD-2-Clause-Patent

**/

#ifndef DWC3_HW_H_
#define DWC3_HW_H_

//
// MdePkg 只有 BIT0..BIT63 常量，没有 BIT(n) 函数宏；
// 本文件用到的 BIT(n)（如 DALEPENA.EP）在这里补上。
//
#ifndef BIT
#define BIT(n)  (1U << (n))
#endif

//
// Global registers (core)
//
#define DWC3_GCTL          0xC110
#define DWC3_GUCTL1        0xC11C
#define DWC3_GSNPSID       0xC120
#define DWC3_GHWPARAMS1    0xC144
#define DWC3_GHWPARAMS3    0xC14C
#define DWC3_GHWPARAMS7    0xC15C
#define DWC3_GFLADJ        0xC630
#define DWC3_GUSB2PHYCFG(n)  (0xC200 + ((n) * 0x04))
#define DWC3_GUSB3PIPECTL(n) (0xC2C0 + ((n) * 0x04))
#define DWC3_GTXFIFOSIZ(n)   (0xC300 + ((n) * 0x04))
#define DWC3_GRXFIFOSIZ(n)   (0xC380 + ((n) * 0x04))
#define DWC3_GEVNTADRLO(n)   (0xC400 + ((n) * 0x10))
#define DWC3_GEVNTADRHI(n)   (0xC404 + ((n) * 0x10))
#define DWC3_GEVNTSIZ(n)     (0xC408 + ((n) * 0x10))
#define DWC3_GEVNTCOUNT(n)   (0xC40C + ((n) * 0x10))

//
// Device-mode registers
//
#define DWC3_DCFG          0xC700
#define DWC3_DCTL          0xC704
#define DWC3_DEVTEN        0xC708
#define DWC3_DSTS          0xC70C
#define DWC3_DALEPENA      0xC720
#define DWC3_DEP_BASE(n)   (0xC800 + ((n) * 0x10))
#define DWC3_DEPCMDPAR2(n) (DWC3_DEP_BASE (n) + 0x00)
#define DWC3_DEPCMDPAR1(n) (DWC3_DEP_BASE (n) + 0x04)
#define DWC3_DEPCMDPAR0(n) (DWC3_DEP_BASE (n) + 0x08)
#define DWC3_DEPCMD(n)     (DWC3_DEP_BASE (n) + 0x0C)

//
// GCTL
//
#define DWC3_GCTL_PRTCAPDIR(n)    ((n) << 12)
#define DWC3_GCTL_PRTCAP_HOST     1
#define DWC3_GCTL_PRTCAP_DEVICE   2
#define DWC3_GCTL_PRTCAP_OTG      3
#define DWC3_GCTL_PRTCAP_MASK     (3 << 12)
#define DWC3_GCTL_CORESOFTRESET   BIT11
#define DWC3_GCTL_SCALEDOWN(n)    ((n) << 4)
#define DWC3_GCTL_SCALEDOWN_MASK  DWC3_GCTL_SCALEDOWN (3)
#define DWC3_GCTL_DISSCRAMBLE     BIT3
#define DWC3_GCTL_DSBLCLKGTNG     BIT0
#define DWC3_GCTL_U2RSTECN        BIT16

//
// GUSB2PHYCFG / GUSB3PIPECTL
//
#define DWC3_GUSB2PHYCFG_PHYSOFTRST        BIT31
#define DWC3_GUSB2PHYCFG_U2_FREECLK_EXISTS BIT30
#define DWC3_GUSB2PHYCFG_SUSPHY            BIT6
#define DWC3_GUSB2PHYCFG_ENBLSLPM          BIT0
#define DWC3_GUSB3PIPECTL_PHYSOFTRST       BIT31

//
// GUCTL1 (quirks from rk3588s.dtsi usbdrd_dwc3_0 node)
//
#define DWC3_GUCTL1_TX_IPGAP_LINECHECK_DIS BIT28
#define DWC3_GUCTL1_PARKMODE_DISABLE_HS    BIT16
#define DWC3_GUCTL1_PARKMODE_DISABLE_SS    BIT17

//
// GFLADJ
//
#define DWC3_GFLADJ_30MHZ_REG_SEL  BIT7
#define DWC3_GFLADJ_30MHZ(n)       ((n) & 0x3F)
#define DWC3_GFLADJ_30MHZ_DEFAULT  0x20

//
// DCFG
//
#define DWC3_DCFG_DEVADDR(addr)   ((addr) << 3)
#define DWC3_DCFG_DEVADDR_MASK    DWC3_DCFG_DEVADDR (0x7F)
#define DWC3_DCFG_IGNSTRMPP       BIT23
#define DWC3_DCFG_SPEED_MASK      (7 << 0)
#define DWC3_DCFG_SUPERSPEED      (4 << 0)

//
// DCTL
//
#define DWC3_DCTL_RUN_STOP        BIT31
#define DWC3_DCTL_CSFTRST         BIT30

//
// DEVTEN
//
#define DWC3_DEVTEN_EVNTOVERFLOWEN  BIT11
#define DWC3_DEVTEN_CMDCMPLTEN       BIT10
#define DWC3_DEVTEN_ERRTICERREN      BIT9
#define DWC3_DEVTEN_WKUPEVTEN        BIT4
#define DWC3_DEVTEN_CONNECTDONEEN    BIT2
#define DWC3_DEVTEN_USBRSTEN         BIT1
#define DWC3_DEVTEN_DISCONNEVTEN     BIT0

//
// DSTS
//
#define DWC3_DSTS_CONNECTSPD       (7 << 0)
#define DWC3_DSTS_SUPERSPEED       (4 << 0)
#define DWC3_DSTS_HIGHSPEED        (0 << 0)

//
// DALEPENA
//
#define DWC3_DALEPENA_EP(n)        BIT (n)

//
// DEPCMD / DEPCFG
//
#define DWC3_DEPCMD_PARAM(x)       ((x) << 16)
#define DWC3_DEPCMD_STATUS(x)      (((x) >> 12) & 0xF)
#define DWC3_DEPCMD_CMDACT         BIT10
#define DWC3_DEPCMD_CMDIOC         BIT8
#define DWC3_DEPCMD_SETEPCONFIG    (0x01 << 0)
#define DWC3_DEPCMD_SETTRANSFRESOURCE (0x02 << 0)
#define DWC3_DEPCMD_STARTTRANSFER  (0x06 << 0)
#define DWC3_DEPCMD_ENDTRANSFER    (0x08 << 0)
#define DWC3_DEPCMD_SETSTALL       (0x04 << 0)
#define DWC3_DEPCMD_CLEARSTALL     (0x05 << 0)
#define DWC3_DEPCMD_DEPSTARTCFG    (0x09 << 0)

#define DWC3_DEPCFG_EP_TYPE(n)        (((n) & 0x3) << 1)
#define DWC3_DEPCFG_MAX_PACKET_SIZE(n) (((n) & 0x7FF) << 3)
#define DWC3_DEPCFG_FIFO_NUMBER(n)    (((n) & 0x1F) << 17)
#define DWC3_DEPCFG_BURST_SIZE(n)     (((n) & 0xF) << 22)
#define DWC3_DEPCFG_IGN_SEQ_NUM       BIT31
#define DWC3_DEPCFG_XFER_COMPLETE_EN  BIT8
#define DWC3_DEPCFG_XFER_IN_PROGRESS_EN BIT9
#define DWC3_DEPCFG_XFER_NOT_READY_EN BIT10
#define DWC3_DEPCFG_EP_NUMBER(n)      (((n) & 0x1F) << 25)
#define DWC3_DEPCFG_ACTION_INIT       (0 << 30)
#define DWC3_DEPCFG_ACTION_MODIFY     (2 << 30)

#define DWC3_EP_TYPE_CONTROL  0
#define DWC3_EP_TYPE_ISOCH    1
#define DWC3_EP_TYPE_BULK     2
#define DWC3_EP_TYPE_INTR     3

//
// Event buffer entry (union dwc3_event in Linux)
//
#define DWC3_EVENT_IS_DEV_EVT   BIT0
#define DWC3_DEPEVT_EPNUM(x)    (((x) >> 1) & 0x1F)
#define DWC3_DEPEVT_TYPE(x)     (((x) >> 6) & 0xF)
#define DWC3_DEPEVT_STATUS(x)   (((x) >> 12) & 0xF)
#define DWC3_DEPEVT_PARAMS(x)   (((x) >> 16) & 0xFFFF)
#define DWC3_DEVT_TYPE(x)       (((x) >> 8) & 0xF)

#define DWC3_DEPEVT_XFERCOMPLETE  0x1
#define DWC3_DEPEVT_XFERINPROGRESS 0x2
#define DWC3_DEPEVT_XFERNOTREADY  0x3
#define DWC3_DEPEVT_EPCMDCMPLT    0x7

#define DWC3_DEVICE_EVENT_DISCONNECT      0
#define DWC3_DEVICE_EVENT_RESET           1
#define DWC3_DEVICE_EVENT_CONNECT_DONE    2
#define DWC3_DEVICE_EVENT_LINK_STATUS_CHANGE 3
#define DWC3_DEVICE_EVENT_SOF             7
#define DWC3_DEVICE_EVENT_OVERFLOW        11

#define DEPEVT_STATUS_CONTROL_DATA     1
#define DEPEVT_STATUS_CONTROL_STATUS   2
#define DEPEVT_TRANSFER_NO_RESOURCE    1

//
// TRB (struct dwc3_trb in Linux)
//
typedef struct {
  UINT32    Bpl;
  UINT32    Bph;
  UINT32    Size;
  UINT32    Ctrl;
} DWC3_TRB;

#define DWC3_TRB_SIZE_LENGTH(n)   ((n) & 0xFFFFFF)
#define DWC3_TRB_SIZE_TRBSTS(n)   (((n) >> 28) & 0xF)
#define DWC3_TRBSTS_SETUP_PENDING  4

#define DWC3_TRB_CTRL_HWO         BIT0
#define DWC3_TRB_CTRL_LST         BIT1
#define DWC3_TRB_CTRL_CHN         BIT2
#define DWC3_TRB_CTRL_CSP         BIT3
#define DWC3_TRB_CTRL_TRBCTL(n)   (((n) & 0x3F) << 4)
#define DWC3_TRB_CTRL_ISP_IMI     BIT10
#define DWC3_TRB_CTRL_IOC         BIT11

#define DWC3_TRBCTL_NORMAL            DWC3_TRB_CTRL_TRBCTL (1)
#define DWC3_TRBCTL_CONTROL_SETUP     DWC3_TRB_CTRL_TRBCTL (2)
#define DWC3_TRBCTL_CONTROL_STATUS2   DWC3_TRB_CTRL_TRBCTL (3)
#define DWC3_TRBCTL_CONTROL_STATUS3   DWC3_TRB_CTRL_TRBCTL (4)
#define DWC3_TRBCTL_CONTROL_DATA      DWC3_TRB_CTRL_TRBCTL (5)
#define DWC3_TRBCTL_LINK_TRB          DWC3_TRB_CTRL_TRBCTL (8)

//
// GHWPARAMS
//
#define DWC3_GHWPARAMS1_EN_PWROPT(n)  (((n) & (3 << 24)) >> 24)
#define DWC3_GHWPARAMS1_EN_PWROPT_CLK 1
#define DWC3_GHWPARAMS7_RAM1_DEPTH(n) ((n) & 0xFFFF)
#define DWC3_GTXFIFOSIZ_TXFDEP(n)     ((n) & 0xFFFF)
#define DWC3_GTXFIFOSIZ_TXFSTADDR(n)  ((n) & 0xFFFF0000)

#endif // DWC3_HW_H_
