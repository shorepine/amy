#!/usr/bin/env python3
"""Generate amy/constants.py: AMY's numeric #defines and `enum params`.

The values come from the C compiler, not from reading amy.h as text, so:

  * a name #defined in several #if branches (AMY_SAMPLE_RATE, AMY_CORES,
    BLOCK_SIZE_BITS, ...) gets the one value the selected branch gives it,
    not one line per branch;
  * derived defines (AMY_BLOCK_SIZE = 1 << BLOCK_SIZE_BITS, AMY_BLOCK_US, ...)
    are evaluated;
  * `enum params` values (computed, e.g. DUTY=AMP + NUM_COMBO_COEFS) come out
    as the compiler assigns them, prefixed PARAM_ (issue #1175) so names like
    FREQ, BUS or MODE don't shadow anything else in `amy.`.

Which branch is selected depends on the -D flags given, so pass the feature
flags the Python-visible build uses (the Makefile passes -DAMY_WAVETABLE).
Platform flags (MACOS, AMY_ALSA, __EMSCRIPTEN__, ...) are deliberately left
out: amy/constants.py is committed and shared by every host, so it has to come
out the same on every developer's machine.

Names are the object-like macros #defined in src/amy.h itself (not in the
headers it includes) that are compile-time arithmetic constants; types,
strings, function-like macros and runtime expressions are skipped.

Usage: gen_constants.py [--cc CC] [-DFLAG ...] > amy/constants.py
"""
import argparse
import math
import os
import re
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
AMY_H = ROOT / 'src' / 'amy.h'
PRELUDE = '#include <stdio.h>\n#include "amy.h"\n'


def declared_macros(text):
    """Object-like macro names #defined in amy.h, in first-appearance order."""
    names = re.findall(r'^[ \t]*#[ \t]*define[ \t]+([A-Za-z_]\w*)(?=[ \t]|$)', text, re.M)
    # true/false are C99-isms amy.h defines for itself, and _-prefixed names
    # are internal (Python's `import *` would skip them anyway).
    return [n for n in dict.fromkeys(names)
            if n not in ('true', 'false') and not n.startswith('_')]


def param_names(text):
    m = re.search(r'enum\s+params\s*\{(.*?)\};', text, re.S)
    if not m:
        raise RuntimeError('enum params not found in amy.h')
    body = re.sub(r'//[^\n]*', '', m.group(1))
    body = re.sub(r'/\*.*?\*/', '', body, flags=re.S)
    names = []
    for item in body.split(','):
        item = item.strip()
        if not item:
            continue
        name = item.split('=')[0].strip()
        if not re.fullmatch(r'[A-Z_][A-Z0-9_]*', name):
            raise RuntimeError('unexpected enum params entry: %r' % item)
        names.append(name)
    return names


class Compiler:
    def __init__(self, cc, defines, tmp):
        self.cc = cc
        self.args = ['-I', str(ROOT / 'src'), *defines]
        self.tmp = tmp

    def live_macros(self):
        """Names the preprocessor still has defined after resolving the #ifs."""
        out = subprocess.run([self.cc, *self.args, '-dM', '-E', '-x', 'c', '-'],
                             input=PRELUDE, capture_output=True, text=True, check=True).stdout
        return set(re.findall(r'^#define (\w+)[ (]', out, re.M))

    def compile(self, exprs, emit):
        """Build a program with one line per expr; return (exe path | None, bad indices).

        Each expr first gets a file-scope `static const long double` initializer:
        anything that isn't a compile-time arithmetic constant fails there, on
        its own line, so the failures can be mapped back to names.
        """
        c_path = os.path.join(self.tmp, 'consts.c')
        exe = os.path.join(self.tmp, 'consts')
        first = PRELUDE.count('\n') + 1
        lines = [f'static const long double check_{i} = ({e});' for i, e in enumerate(exprs)]
        src = PRELUDE + '\n'.join(lines) + '\nint main(void) {\n' + emit + '\n  return 0;\n}\n'
        Path(c_path).write_text(src)
        r = subprocess.run([self.cc, *self.args, '-w', c_path, '-o', exe],
                           capture_output=True, text=True)
        if r.returncode == 0:
            return exe, set()
        bad = {int(n) - first for n in re.findall(r'consts\.c:(\d+):\d+: (?:fatal )?error', r.stderr)}
        bad = {i for i in bad if 0 <= i < len(exprs)}
        if not bad:
            raise RuntimeError('constants program failed to build:\n' + r.stderr)
        return None, bad


def printer(name, expr):
    """C statement printing `name kind value` for expr; kind is i, f or d."""
    return (f'  {{ char b[64]; '
            f'_Generic(({expr}), '
            f'float: snprintf(b, sizeof b, "f %.17g", (double)({expr})), '
            f'double: snprintf(b, sizeof b, "d %.17g", (double)({expr})), '
            f'long double: snprintf(b, sizeof b, "d %.17g", (double)({expr})), '
            f'default: snprintf(b, sizeof b, "i %lld", (long long)({expr}))); '
            f'printf("{name} %s\\n", b); }}')


def evaluate(compiler, items):
    """items: [(output name, C expr)] -> [(name, kind, text)] for those that are constants."""
    while True:
        emit = '\n'.join(printer(n, e) for n, e in items)
        exe, bad = compiler.compile([e for _, e in items], emit)
        if exe:
            break
        items = [it for i, it in enumerate(items) if i not in bad]
    out = subprocess.run([exe], capture_output=True, text=True, check=True).stdout
    return [line.split(' ', 2) for line in out.splitlines()]


def format_value(kind, text):
    if kind == 'i':
        return text
    x = float(text)
    if not math.isfinite(x):
        # No Python literal for these (AMY_UNSET_FLOAT is NAN), and whether
        # NAN counts as a constant initializer varies by compiler (gcc yes,
        # clang no), so always leave them out.
        return None
    if kind == 'd':
        return repr(x)
    # float: the shortest decimal that is the same single-precision value,
    # so 0.85f prints as 0.85, not 0.850000024.
    target = struct.pack('<f', x)
    for digits in range(1, 10):
        s = '%.*g' % (digits, x)
        if struct.pack('<f', float(s)) == target:
            break
    return repr(float(s))  # Python spelling: 3000.0, not 3e+03


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--cc', default=os.environ.get('HOSTCC', 'cc'),
                    help='host C compiler (the program it builds is run here)')
    ap.add_argument('defines', nargs='*', metavar='-DFLAG', help='preprocessor flags')
    args, extra = ap.parse_known_args()
    defines = args.defines + extra
    for d in defines:
        if not d.startswith(('-D', '-U')):
            ap.error('only -D/-U flags are accepted, got %r' % d)

    text = AMY_H.read_text()
    with tempfile.TemporaryDirectory() as tmp:
        cc = Compiler(args.cc, defines, tmp)
        live = cc.live_macros()
        items = [(n, n) for n in declared_macros(text) if n in live]
        items += [('PARAM_' + n, n) for n in param_names(text)]
        results = evaluate(cc, items)

    flags = (' ' + ' '.join(defines)) if defines else ''
    sys.stdout.write('# Generated from src/amy.h by scripts/gen_constants.py%s -- do not edit.\n' % flags)
    for name, kind, value in results:
        value = format_value(kind, value)
        if value is not None:
            sys.stdout.write('%s=%s\n' % (name, value))


if __name__ == '__main__':
    main()
