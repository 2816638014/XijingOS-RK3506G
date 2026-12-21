"""Generate ARM link-only DSOs from Xijing OS ABI manifests. Never deploy them."""
from pathlib import Path
import collections
import re
import subprocess
import sys
import tempfile


def link(manifest, output, gcc, scratch):
    soname = manifest.stem
    name = soname.split('.so')[0] + '.so'
    if not re.fullmatch(r'lib\w+\.so(?:\.\d+)?', soname):
        raise ValueError(soname)
    versions = collections.defaultdict(list)
    assembly = ['.syntax unified', '.arm']
    for line in manifest.read_text().splitlines():
        export, size = line.split()
        symbol, _, version = export.partition('@@')
        if not re.fullmatch(r'\w+', symbol):
            raise ValueError(export)
        if version:
            if not re.fullmatch(r'[\w.]+', version):
                raise ValueError(version)
            versions[version].append(symbol)
        assembly.append('.global ' + symbol)
        if size == 'F':
            assembly.extend(['.text', '.balign 4', f'.type {symbol},%function', symbol + ':', 'udf #0'])
        else:
            assembly.extend(['.bss', '.balign 8', f'.type {symbol},%object', symbol + ':', f'.space {int(size)}'])
        assembly.append(f'.size {symbol},.-{symbol}')
    cmd = [gcc, '-mcpu=cortex-a7', '-mfpu=neon-vfpv4', '-mfloat-abi=hard',
           '-shared', '-nostdlib', '-Wl,-z,noexecstack,-soname,' + soname]
    if versions:
        script = scratch / 'versions.map'
        script.write_text(''.join(v + ' { global: ' + '; '.join(names) + '; };\n'
                                  for v, names in sorted(versions.items())))
        cmd.append('-Wl,--version-script=' + str(script))
    subprocess.run(cmd + ['-x', 'assembler', '-', '-o', str(output/name)],
                   input='\n'.join(assembly) + '\n', text=True, check=True)


if __name__ == '__main__':
    gcc, dest = sys.argv[1:]
    with tempfile.TemporaryDirectory() as temp:
        for file in sorted((Path(__file__).resolve().parents[1]/'sdk/abi').glob('*.exports')):
            link(file, Path(dest), gcc, Path(temp))
