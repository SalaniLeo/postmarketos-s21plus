// SPDX-License-Identifier: GPL-2.0-only
/*
 * Re-exports the sec_detect camera helpers that r22's vmlinux contains but
 * TRIM_UNUSED_KSYMS dropped from the export table. Values match
 * drivers/misc/sec_detect.c setup_camera_params() for SEC_T2S.
 */
#include <linux/module.h>
#include <linux/sec_detect.h>

bool sec_has_mcd_type_rsu(void) { return false; }
EXPORT_SYMBOL_GPL(sec_has_mcd_type_rsu);

bool sec_has_mcd_type_usu(void) { return true; }
EXPORT_SYMBOL_GPL(sec_has_mcd_type_usu);

bool sec_has_mcd_type_usuv3(void) { return false; }
EXPORT_SYMBOL_GPL(sec_has_mcd_type_usuv3);

bool sec_has_mcd_type_usuv1(void) { return false; }
EXPORT_SYMBOL_GPL(sec_has_mcd_type_usuv1);

bool sec_has_mcd_type_usuv2(void) { return false; }
EXPORT_SYMBOL_GPL(sec_has_mcd_type_usuv2);

MODULE_DESCRIPTION("sec_detect mcd_type exports for Galaxy S21+ (T2S)");
MODULE_LICENSE("GPL");
