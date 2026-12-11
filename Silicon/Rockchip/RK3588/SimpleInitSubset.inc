# @file
# SimpleInitSubset.inc — SimpleInit（BigfootACA/simple-init）MU 接线（裁剪版）
#
# 基于上游 SimpleInit/SimpleInit.inc 裁剪，由 Rk3588Pkg.dsc 在
# RK3588SPlatform.dsc.inc（内部含 Rockchip.dsc.inc）之后 !include。
# INF 相对路径依赖 PACKAGES_PATH 中的 "SimpleInit"（git submodule）。
#
# 相对上游的裁剪（理由见 docs 与 SimpleInit 子模块内补丁提交）：
#   - KernelFdtDxe        —— 本平台不用 GUI 内启 Linux（Linux 部分 FDT 驱动）
#   - SimpleInitBootLinux —— GUI 内启 Linux 整链（连带裁 UfdtLib；
#                            GUI INF/boot INF 已用子模块内补丁移除对应源）
#   - UfdtLib             —— 仅被 SimpleInitBootLinux 引用，连带裁剪
#   - FdtLib 不在此映射   —— Rockchip.dsc.inc 已映射 MdePkg BaseFdtLib
#                            （上游映射 EmbeddedPkg/Library/FdtLib，MU 已裁）
#
# 保留：全部第三方库 + gui/lib/lua/boot/compress/filesystem/locate/
#        assets/loggerd/confd/RootFS + SimpleInitMain 应用。
#
# SPDX-License-Identifier: BSD-2-Clause-Patent
##

[LibraryClasses]
  #
  # 第三方库（上游全保留）
  #
  STBLib|libs/stb/STBLib.inf
  Zlib|libs/zlib/Zlib.inf
  JSONC|libs/json-c/JSONC.inf
  LuaLib|libs/lua/LuaLib.inf
  TSMLib|libs/libtsm/TSMLib.inf
  ZipLib|libs/libzip/ZipLib.inf
  MiniXML|libs/mxml/MiniXML.inf
  NanoSVG|libs/nanosvg/NanoSVG.inf
  LodePNG|libs/lodepng/LodePNG.inf
  FreeType|libs/FreeType.inf
  LittleVgl|libs/LittleVgl.inf
  RegexLib|libs/regex/RegexLib.inf
  HivexLib|libs/hivex/HivexLib.inf
  SimpleInitCompatible|libs/compatible/SimpleInitCompatible.inf

  #
  # SimpleInit 应用库
  #
  SimpleInitGUI|src/gui/SimpleInitGUI.inf
  SimpleInitLib|src/lib/SimpleInitLib.inf
  SimpleInitLua|src/lua/SimpleInitLua.inf
  SimpleInitBoot|src/boot/SimpleInitBoot.inf
  SimpleInitCompress|src/compress/SimpleInitCompress.inf
  SimpleInitFileSystem|src/filesystem/SimpleInitFileSystem.inf
  SimpleInitLocate|src/locate/SimpleInitLocate.inf
  SimpleInitAssets|src/assets/SimpleInitAssets.inf
  SimpleInitLoggerd|src/loggerd/SimpleInitLoggerd.inf
  SimpleInitConfd|src/confd/SimpleInitConfd.inf
  SimpleInitRootFS|src/SimpleInitRootFS.inf

[Components]
  #
  # 库组件（上游 SimpleInit.inc 同款，按上述裁剪清单去掉四项）
  #
  libs/stb/STBLib.inf
  libs/zlib/Zlib.inf
  libs/json-c/JSONC.inf
  libs/lua/LuaLib.inf
  libs/libtsm/TSMLib.inf
  libs/libzip/ZipLib.inf
  libs/mxml/MiniXML.inf
  libs/nanosvg/NanoSVG.inf
  libs/lodepng/LodePNG.inf
  libs/FreeType.inf
  libs/LittleVgl.inf
  libs/regex/RegexLib.inf
  libs/hivex/HivexLib.inf
  libs/compatible/SimpleInitCompatible.inf
  src/gui/SimpleInitGUI.inf
  src/lib/SimpleInitLib.inf
  src/lua/SimpleInitLua.inf
  src/boot/SimpleInitBoot.inf
  src/compress/SimpleInitCompress.inf
  src/filesystem/SimpleInitFileSystem.inf
  src/locate/SimpleInitLocate.inf
  src/assets/SimpleInitAssets.inf
  src/loggerd/SimpleInitLoggerd.inf
  src/confd/SimpleInitConfd.inf
  src/SimpleInitRootFS.inf
  src/main/SimpleInitMain.inf

[BuildOptions]
  #
  # 主机 GCC >= 10 默认启用 outline atomics，freestanding 链接下会产生
  # 未定义的 __aarch64_* 原子操作符号（上游 SimpleInit.dsc 同款处理）。
  #
  GCC:*_*_AARCH64_CC_FLAGS = -mno-outline-atomics
