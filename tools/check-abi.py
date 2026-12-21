"""Reject plugins requiring newer glibc/libstdc++ than Xijing OS RK3506G."""
import os
import re
import subprocess
import sys

limits = {'GLIBC': (2, 38), 'GLIBCXX': (3, 4, 30),
          'CXXABI': (1, 3, 13), 'CXXABI_ARM': (1, 3, 3)}


def verify(text):
    for family, version in re.findall(r'\b(GLIBCXX|GLIBC|CXXABI_ARM|CXXABI)_([0-9.]+)', text):
        if tuple(map(int, version.split('.'))) > limits[family]:
            raise SystemExit(f'{family}_{version} unavailable on target. Use Ubuntu 22.04 armhf tools.')


if __name__ == '__main__':
    reader, path = sys.argv[1:]
    verify(subprocess.check_output([reader, '-V', path], text=True,
                                   env=dict(os.environ, LC_ALL='C')))
