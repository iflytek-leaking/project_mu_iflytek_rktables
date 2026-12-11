/*
 *
 * Copyright (C) 2021 BigfootACA <bigfoot@classfun.cn>
 *
 * SPDX-License-Identifier: LGPL-3.0-or-later
 *
 */

// mu-rk3588 port: the Linux boot chain (SimpleInitBootLinux, src/linux-boot)
// is intentionally not built -- this firmware never boots Linux from the GUI.
// boot_main_func[] in bootdef.c still references run_boot_linux for the
// BOOT_LINUX slot, so keep a stub that simply reports failure instead of
// carrying the whole Linux loader into the FV.

#include"boot.h"
#include"logger.h"
#define TAG "linux"

int run_boot_linux(boot_config*boot){
	if(boot->mode!=BOOT_LINUX)return -1;
	tlog_error("linux boot is not supported in this build");
	return -1;
}
