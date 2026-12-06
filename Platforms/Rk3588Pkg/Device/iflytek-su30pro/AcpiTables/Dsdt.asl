/** @file
 *
 *  DSDT for iFlytek SU30 Pro (RK3588S, board v11)
 *
 *  设备集合来自原厂 DTS：rk3588s-tablet-su30pro-v11.dtsi
 *  公共 ASL 由 Silicon/Rockchip/RK3588/AcpiTables/ 提供，
 *  这里只做「包含哪几份 + 板级参数」的选择。
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#include "AcpiTables.h"

DefinitionBlock ("Dsdt.aml", "DSDT", 2, "RKCP  ", "RK3588  ", 2)
{
  Scope (\_SB_)
  {
    include ("DsdtCommon.asl")     // SCMI

    include ("Cpu.asl")

    //
    // PCIe：5 个 root complex 全量声明。
    //   seg3 = pcie2x1l1（SSD，PERST=GPIO1_A7，rail=GPIO3_C3）
    //   seg4 = pcie2x1l2（WiFi，PERST=GPIO3_D1，poweren=GPIO0_C7）
    //
    include ("Pcie.asl")

    //
    // 存储：只有 eMMC（sdhci@fe2e0000，HS200）。
    // 本板无 SD 卡槽，故不 include Sdhc.asl（见 DECISIONS D10）。
    //
    include ("Emmc.asl")
    // include ("Sdhc.asl")

    // 本板无 SATA / 无以太网
    // include ("Sata.asl")
    // include ("Gmac.asl")

    include ("Dma.asl")
    include ("Gpio.asl")
    include ("I2c.asl")
    include ("Uart.asl")

    //
    // USB：Type-C（husb311 PD，UEFI 不驱动）+ USB3 host0/1/2 + USB2 host
    //
    include ("Usb2Host.asl")
    include ("Usb3Host0.asl")
    include ("Usb3Host1.asl")
    include ("Usb3Host2.asl")

    //
    // TODO(M4+)：
    //   - 音频：es8326 在 I2C7，需要 I2s.asl + 板级 codec ASL
    //   - 触摸：Novatek NT36532E（SPI0），Windows 侧需 SPI-HID 或厂商驱动
    //   - 音量按键：adc-keys（SARADC ch1），需自写 ASL，公共库里没有
    //
  }
}

