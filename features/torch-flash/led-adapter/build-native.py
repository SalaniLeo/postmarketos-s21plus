#!/usr/bin/env python3
"""Build only on the phone with its exact prepared kernel headers and ABI data."""
import json,subprocess
from pathlib import Path
root=Path(__file__).resolve().parent
kernel=Path('/home/user/build/t2s-torch/kernel')
build=kernel/'out'
clang='/usr/bin/clang-23'
def run(args):return subprocess.check_output(args,text=True)
resource=run([clang,'-print-resource-dir']).strip()
flags=json.loads((root/'native-cflags.json').read_text())
flags += ['-isystem',resource+'/include','-DKBUILD_BASENAME="t2s_torch"','-DKBUILD_MODNAME="t2s_torch"']
def compile(src,dst):
 subprocess.run([clang,*flags,'-c',str(src),'-o',str(dst)],cwd=build,check=True)
obj=root/'t2s_torch.o'
compile(root/'t2s_torch.c',obj)
names=[line.split()[-1] for line in run(['nm','-u',str(obj)]).splitlines()]
versions={}
for line in Path('/home/user/sh1/phone-crcs.txt').read_text().splitlines():
 value,name=line.split()[:2];versions[name]=value
versions['s2mpb02_led_en']='0xa69f10ab'  # absolute __crc from shipped leds-s2mpb02.ko
names=sorted(set(names+['module_layout']))
assert all(n in versions for n in names), names
entries='\n'.join('{ '+versions[n]+', "'+n+'" },' for n in names)
mod=root/'t2s_torch.mod.c'
mod.write_text('''#include <linux/module.h>
#include <linux/build-salt.h>
#include <linux/vermagic.h>
#include <linux/compiler.h>
BUILD_SALT;
MODULE_INFO(vermagic, VERMAGIC_STRING);
MODULE_INFO(name, KBUILD_MODNAME);
__visible struct module __this_module __section(.gnu.linkonce.this_module) = {
 .name=KBUILD_MODNAME,.init=init_module,
#ifdef CONFIG_MODULE_UNLOAD
 .exit=cleanup_module,
#endif
 .arch=MODULE_ARCH_INIT,
};
static const struct modversion_info versions[] __used __section(__versions) = {
'''+entries+'\n};\nMODULE_INFO(depends,"leds_s2mpb02");\n')
compile(mod,root/'t2s_torch.mod.o')
linker=next(p for p in ['/usr/bin/ld.lld-23','/usr/lib/llvm23/bin/ld.lld','/usr/bin/ld.lld'] if Path(p).exists())
subprocess.run([linker,'-r','--build-id','-T',str(root/'module-common.lds'),'-T',str(root/'module-arm64.lds'),'-o',str(root/'t2s_torch.ko'),str(obj),str(root/'t2s_torch.mod.o')],check=True)
print('Verified import CRCs:',{n:versions[n] for n in names})
print(run(['modinfo',str(root/'t2s_torch.ko')]))
