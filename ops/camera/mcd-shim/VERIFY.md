# t2s_mcd_shim.ko verification

Target kernel: r22, 5.4.302-ProtonPlus-v6.1.0 (Proton a0d73239d600d9ec89e7ac4775d2139d4d61290e).
Not load-tested: no phone access in this task.

`t2s_mcd_shim.ko` sha256: `abf758462ebac7c85ff3efd924ff4a62336786476caaf06d88333198353bb07e`
(stripped with `--strip-debug`, same as r22 `INSTALL_MOD_STRIP=1`; rebuild is byte-identical).

## Build commands

Scratch: `~/.cache/s21plus-kbuild/mcd-shim`. Host: clang/lld 23.1.5. Cross binutils
wrappers from `~/.cache/s21plus-kbuild/camera-r22/bin` (unset `LD_PRELOAD`, see
`ops/camera/BUILD.md`).

```sh
set -eu
D=ops/camera/mcd-shim
W=~/.cache/s21plus-kbuild/mcd-shim
R=~/.cache/s21plus-kbuild/camera-r22/reference/lib/modules/5.4.302-ProtonPlus-v6.1.0/kernel

# 1. Tree: extract proton.tar.gz, 15 patches in APKBUILD source order, prepare() seds,
#    devicepkg-dev compiler-gcc.h, strip -Werror, out/.config = kernels/r22/config-samsung-p3s.aarch64
sh $D/prepare.sh

# 2. Same make variables as kernels/r22/APKBUILD (no LLVM=1: the recipe does not pass it;
#    the Makefile switches AR/NM to llvm-* itself under LTO_CLANG)
sh $D/kmake.sh olddefconfig
sh $D/kmake.sh -j"$(nproc)" modules_prepare

# 3. Module.symvers fragment from the __versions of all 263 r22 package modules
python3 -I $D/kover.py versions $(find $R -name '*.ko') | awk -F'\t' '{print $1"\t"$2}' | sort -u > $W/r22-versions.tsv
awk -F'\t' '{print $1"\t"$2"\tvmlinux\tEXPORT_SYMBOL\t"}' $W/r22-versions.tsv > $W/r22-imports.symvers

# 4. Module (Makefile passes KBUILD_EXTRA_SYMBOLS=$W/r22-imports.symvers)
cd $D && make modules
~/.cache/s21plus-kbuild/camera-r22/bin/aarch64-alpine-linux-musl-strip --strip-debug t2s_mcd_shim.ko
```

olddefconfig result: CONFIG_CC_IS_CLANG, LTO_CLANG, THINLTO, SHADOW_CALL_STACK, MODVERSIONS,
TRIM_UNUSED_KSYMS all =y (same lines the r22 log prints after its olddefconfig).
Compile flags include `-flto=thin -fsanitize=shadow-call-stack -ffixed-x18`; the .o is bitcode
and the .ko is linked through `.lto.o` exactly as in-tree r22 modules.

## Exports (shim `__kcrctab_gpl` vs `__versions` of ops/camera/modules-r16/*.ko)

| Symbol | Shim CRC | Expected (r16 camera modules) | Importers | Match |
|---|---|---|---|---|
| sec_has_mcd_type_rsu | 0xf2321372 | 0xf2321372 | 4 | yes |
| sec_has_mcd_type_usu | 0x8f41152a | 0x8f41152a | 3 | yes |
| sec_has_mcd_type_usuv3 | 0xef375aa4 | 0xef375aa4 | 4 | yes |
| sec_has_mcd_type_usuv1 | 0xb75be365 | 0xb75be365 | 1 | yes |
| sec_has_mcd_type_usuv2 | 0x2eb98564 | 0x2eb98564 | 1 | yes |

Each r16 importer records a single CRC value per symbol (no disagreement between modules).
CRCs checked in the linked .ko: `.rela__kcrctab_gpl` R_AARCH64_ABS32 entries point at ABS
`__crc_*` symbols with the values above, in the same order as `__ksymtab_gpl`.
Return values: usu=true, all others false (drivers/misc/sec_detect.c setup_camera_params(), SEC_T2S).

## Imports (shim `__versions` vs r22 package modules)

| Symbol | Shim CRC | r22 CRC | Match |
|---|---|---|---|
| module_layout | 0xb4294e4b | 0xb4294e4b (all 263 r22 modules) | yes |

No other imports (function bodies are constant returns; no calls, no .rela.text).

## Vermagic

| | Value |
|---|---|
| shim | `5.4.302-ProtonPlus-v6.1.0 SMP preempt mod_unload modversions aarch64` |
| r22 (all 263 package modules, identical) | `5.4.302-ProtonPlus-v6.1.0 SMP preempt mod_unload modversions aarch64` |
| match | yes |

include/linux/vermagic.h in this tree encodes only release, SMP, preempt, mod_unload,
modversions, arch; LTO and SCS are not part of vermagic.

## Structural comparison with r22 snd-soc-s3c-dma.ko (also exports GPL symbols)

- Section list identical (__ksymtab_gpl, __kcrctab_gpl, their .rela, __ksymtab_strings, .text,
  .plt/.init.plt/.text.ftrace_trampoline, .modinfo, .gnu.linkonce.this_module, __versions, notes)
  except the shim has no `.rela.text` (no calls).
- `.gnu.linkonce.this_module` size 0x380 in shim and in every r22 module checked.
- .modinfo: same field set except `intree=Y` (absent: out-of-tree build; kernel sets taint O
  on load, harmless).
- .comment: shim `clang version 23.1.5` (host Arch build), r22 `Alpine clang version 23.1.5`.

## Duplicate-export check

The loader's duplicate check (verify_exported_symbols -> find_symbol) only scans exported
ksymtabs. In r22 `boot/vmlinuz` (from the package), NUL-delimited name strings are present for
symbols r22 modules import from sec_detect (sec_get_current_device, sec_feat_uses_s2mpb02:
1 hit each, i.e. in __ksymtab_strings) and absent (0 hits) for all five sec_has_mcd_type_*
and for other unimported sec_detect exports (sec_feat_uses_rbin, sec_is_detection_complete).
So r22 does not export the five symbols and the shim cannot hit "exports duplicate symbol".

## Not verified

- Actual insmod on the phone.
- Loading of the r16 camera modules on r22 (separate problem; this shim only covers these 5 symbols).
- Config used here is the recipe config after clang olddefconfig, same as the r22 APKBUILD;
  the module_layout CRC of this tree was not recomputed (taken from r22 modules).
