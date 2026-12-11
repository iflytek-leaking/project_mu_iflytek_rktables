# @file
# PlatformBuild.py — Rk3588Pkg (Project Mu)
#
# 说明：本文件是 stuart 的入口。当前为「静态骨架」版本：
#   - 已完成：包声明、架构、Workspace/Packages 路径、构建环境变量
#   - 未完成：TF-A/FIT 打包（见 PlatformPostBuild TODO）
#
# 注意：构建需要 x86_64 Linux 主机（见 docs/BUILD_HOST.md）。
# SPDX-License-Identifier: BSD-2-Clause-Patent
##
import os

from edk2toolext.environment import shell_environment
from edk2toolext.environment.uefi_build import UefiBuilder
from edk2toolext.invocables.edk2_platform_build import BuildSettingsManager
from edk2toolext.invocables.edk2_setup import SetupSettingsManager
from edk2toolext.invocables.edk2_update import UpdateSettingsManager
from edk2toolext.invocables.edk2_parse import ParseSettingsManager


class CommonPlatform:
    """本平台静态配置。"""

    PackagesSupported = ("Rk3588Pkg",)
    ArchSupported = ("AARCH64",)
    TargetsSupported = ("DEBUG", "RELEASE", "NOOPT")
    Scopes = ("rk3588", "edk2-build", "cibuild", "configdata")

    # PlatformBuild.py 位于 <repo>/Platforms/Rk3588Pkg/
    WorkspaceRoot = os.path.dirname(
        os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    )

    # edk2/MU 通过 PACKAGES_PATH 解析 .dec；仓库根必须在内，
    # 否则 Silicon/Rockchip/RockchipPkg.dec 之类路径无法解析。
    PackagesPath = (
        ".",
        "Platforms",
        "MU_BASECORE",
        "MU_PLUS",
        # SimpleInit（图形 UEFI 启动 UI，git submodule @ master）
        "SimpleInit",
    )

    @staticmethod
    def get_active_scopes():
        scopes = list(CommonPlatform.Scopes)
        tool_chain = shell_environment.GetBuildVars().GetValue("TOOL_CHAIN_TAG", "")
        if tool_chain.upper().startswith("GCC"):
            scopes.append("gcc")
        return tuple(scopes)


class SettingsManager(
    UpdateSettingsManager, SetupSettingsManager, ParseSettingsManager
):
    def GetPackagesSupported(self):
        return CommonPlatform.PackagesSupported

    def GetArchitecturesSupported(self):
        return CommonPlatform.ArchSupported

    def GetTargetsSupported(self):
        return CommonPlatform.TargetsSupported

    def GetWorkspaceRoot(self):
        return CommonPlatform.WorkspaceRoot

    def GetPackagesPath(self):
        return CommonPlatform.PackagesPath

    def GetActiveScopes(self):
        return CommonPlatform.get_active_scopes()

    def GetName(self):
        return "Rk3588Pkg"


class PlatformBuilder(UefiBuilder, BuildSettingsManager):
    def GetWorkspaceRoot(self):
        return CommonPlatform.WorkspaceRoot

    def GetPackagesPath(self):
        return CommonPlatform.PackagesPath

    def GetActiveScopes(self):
        return CommonPlatform.get_active_scopes()

    def GetName(self):
        return "Rk3588Pkg"

    def GetArchitecturesSupported(self):
        return CommonPlatform.ArchSupported

    def GetTargetsSupported(self):
        return CommonPlatform.TargetsSupported

    def SetPlatformEnv(self):
        env = {
            "PLATFORM_NAME": "Rk3588Pkg",
            "TARGET_ARCH": "AARCH64",
            # BL33 由 boot_fit 放到 0x00400000，因此 FD/FV 基址必须一致
            "BL33_BASE": "0x00400000",
            "FV_SIZE": "0x00500000",
            "NV_BASE": "0x00900000",
            "BUILD_NV_AS_RAM": "TRUE",
        }
        self.env.SetValue("BL33_BASE", env["BL33_BASE"], "Rk3588Pkg")
        self.env.SetValue("FV_SIZE", env["FV_SIZE"], "Rk3588Pkg")
        self.env.SetValue("NV_BASE", env["NV_BASE"], "Rk3588Pkg")
        self.env.SetValue("BUILD_NV_AS_RAM", env["BUILD_NV_AS_RAM"], "Rk3588Pkg")
        #
        # TARGET_ARCH 必须显式 SetValue（默认 overrideable=False），
        # 否则 BaseTools 的 Conf/target.template 默认值 TARGET_ARCH=IA32
        # 会经 Build/Conf/target.txt 生效，build.py 报
        #   Invalid ARCH specified. [Valid ARCH: AARCH64]
        # PLATFORM_NAME 同理。
        #
        self.env.SetValue("TARGET_ARCH", env["TARGET_ARCH"], "Rk3588Pkg")
        self.env.SetValue("PLATFORM_NAME", env["PLATFORM_NAME"], "Rk3588Pkg")
        #
        # 多设备支持：RK_DEVICE 构建变量选择设备 DSC（Device/<名>/ 为其包目录）。
        #   Rk3588Pkg（默认）= SU30 Pro（iflytek-su30pro）
        #   T20Pro           = BestService CTG3.0（RK3588 非 S）
        # 用法：stuart_build ... RK_DEVICE=T20Pro
        #
        device = shell_environment.GetBuildVars().GetValue("RK_DEVICE", "Rk3588Pkg")
        self.env.SetValue("RK_DEVICE", device, "Rk3588Pkg")
        #
        # 必须显式设置：否则 BaseTools 的 Conf/target.template 默认值
        # （ACTIVE_PLATFORM = EmulatorPkg/EmulatorPkg.dsc）会经
        # Build/Conf/target.txt 灌进来，指向一个不存在的包导致构建失败。
        # （首次 CI 构建的真实失败原因，见 run 47855728876）
        # ACTIVE_PLATFORM 按 RK_DEVICE 切换设备 DSC。
        #
        self.env.SetValue(
            "ACTIVE_PLATFORM",
            "Rk3588Pkg/" + device + ".dsc",
            "Platform Hardcoded",
        )
        return 0

    def PlatformPreBuild(self):
        return self._build_simpleinit_rootfs()

    @staticmethod
    def _build_simpleinit_rootfs():
        #
        # SimpleInit 的内建 rootfs 必须在 EDK2 构建前生成：
        #   scripts/gen-rootfs-source.sh <SI> <SI>/build <裁剪后的 root>
        # 产物 SimpleInit/build/{rootfs.c,rootfs_data.o} 被
        # src/SimpleInitRootFS.inf 直接当源码吃进。
        #
        # 裁剪：把 SimpleInit/root 复制到 Build/SimpleInitRoot，
        # 去掉 CJK 字体（wqy-mono-microhei.ttf，4.3MB raw）与 gui-http
        # （web 资产，UEFI 启动 UI 用不到），再交给打包脚本。
        #
        import shutil
        import subprocess

        workspace = CommonPlatform.WorkspaceRoot
        si_dir = os.path.join(workspace, "SimpleInit")
        script = os.path.join(si_dir, "scripts", "gen-rootfs-source.sh")
        build_dir = os.path.join(si_dir, "build")
        stage_root = os.path.join(workspace, "Build", "SimpleInitRoot")

        if not os.path.isdir(si_dir):
            raise Exception("SimpleInit submodule missing: %s" % si_dir)

        host_cc = shutil.which("gcc")
        if host_cc is None:
            raise Exception("host gcc not found (needed by gen-rootfs-source.sh)")

        # 交叉编译器：rootfs_data.o 要以 AARCH64 ELF .o 进 INF 链接。
        # GCC_AARCH64_PREFIX 由构建命令 export（shell env，不是 stuart build var）。
        cross_prefix = os.environ.get("GCC_AARCH64_PREFIX", "")
        cross_gcc = None
        if cross_prefix and os.path.exists(cross_prefix + "gcc"):
            cross_gcc = cross_prefix + "gcc"
        else:
            cross_gcc = shutil.which("aarch64-linux-gnu-gcc")
        if cross_gcc is None:
            raise Exception(
                "aarch64 cross gcc not found (export GCC_AARCH64_PREFIX=...)"
            )

        # 1) 组装精简 root（幂等：每次预构建重建）
        if os.path.isdir(stage_root):
            shutil.rmtree(stage_root)
        shutil.copytree(
            os.path.join(si_dir, "root"),
            stage_root,
            symlinks=True,  # root/etc/mtab 等是 dangling symlink，打包脚本按链接原样编码
            ignore=shutil.ignore_patterns(
                "wqy-mono-microhei.ttf",  # CJK 字体，4.3MB raw / ~1.4MB LZMA
                "gui-http",               # web GUI 资产，UEFI 侧不用
            ),
        )

        # 2) 打包 root -> rootfs.c/rootfs.bin -> rootfs_data.o
        os.makedirs(build_dir, exist_ok=True)
        env = dict(os.environ)
        env["HOSTCC"] = host_cc
        env["CC"] = cross_gcc
        cmd = ["bash", script, si_dir, build_dir, stage_root]
        print(" - SimpleInit rootfs: " + " ".join(cmd))
        result = subprocess.run(cmd, env=env, cwd=si_dir)
        if result.returncode != 0:
            raise Exception("gen-rootfs-source.sh failed: rc=%d" % result.returncode)

        for artifact in ("rootfs.c", "rootfs.bin", "rootfs_data.o"):
            path = os.path.join(build_dir, artifact)
            if not os.path.isfile(path):
                raise Exception("SimpleInit rootfs artifact missing: %s" % path)
        return 0

    def PlatformPostBuild(self):
        # TODO(stuart: postbuild):
        #   1) 取 Build/Rk3588Pkg/*/FV/BL33_AP_UEFI.Fv
        #   2) 用 mkimage 打成 FIT（kernel 节点 load=entry=0x00400000）
        #   3) 产出 edk2.fit，供 `dd` 到 eMMC boot 分区
        # 参考：/root/gift/edk2-rk3588/misc/uefi_rk3588.its
        return 0
