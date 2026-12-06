"""Inventory of engine API uses in the host sources, by enclosing function (Phase 1.4, the game seam).

usage: python -I engine_uses.py <file.cpp|.h> ... [--markdown]

An engine use is RE::, REL::, REX:: or SKSE:: other than SKSE::log. Each is listed under the function or
class it sits in, found by a rough scan (a line that opens a definition at the file's usual indentation).
Run it after each seam step: what is left is what still reaches the engine directly.
"""
import re
import sys
from collections import OrderedDict

USE = re.compile(r'\b(RE::[A-Za-z_][\w:]*|REL::[A-Za-z_][\w:]*|REX::[A-Za-z_][\w:]*|SKSE::(?!log\b)[A-Za-z_][\w:]*)')
DEF = re.compile(r'^(?P<ind>\s{0,8})(?:template\s*<[^>]*>\s*)?(?:(?:static|inline|constexpr|virtual|\[\[nodiscard\]\])\s+)*'
                 r'(?:class|struct)\s+(?P<cls>\w+)|^(?P<ind2>\s{0,8})(?:(?:static|inline|constexpr|virtual|\[\[nodiscard\]\]|extern "C")\s+)*'
                 r'[\w:<>,\s\*&]+?[\s\*&](?P<fn>~?\w+)\s*\([^;]*$')
SKIP = {'if', 'for', 'while', 'switch', 'return', 'catch', 'sizeof', 'decltype'}

def scan(path):
    out = OrderedDict()
    cur, curline = '(file scope)', 0
    for n, line in enumerate(open(path, encoding='utf-8', errors='replace'), 1):
        code = line.split('//', 1)[0]
        m = DEF.match(code)
        if m:
            name = m.group('cls') or m.group('fn')
            if name and name not in SKIP:
                cur, curline = name, n
        uses = USE.findall(code)
        if uses:
            key = (cur, curline)
            out.setdefault(key, []).extend(uses)
    return out

def main():
    files = [a for a in sys.argv[1:] if not a.startswith('--')]
    md = '--markdown' in sys.argv
    total = 0
    for f in files:
        res = scan(f)
        n = sum(len(v) for v in res.values())
        total += n
        if md:
            print(f'\n### {f} ({n} uses in {len(res)} places)\n\n| Where | Line | Engine symbols |\n|---|---|---|')
        else:
            print(f'== {f}: {n} uses in {len(res)} places')
        for (fn, line), uses in res.items():
            syms = sorted(set(uses), key=uses.index)
            if md:
                print(f'| `{fn}` | {line} | ' + ', '.join(f'`{s}`' for s in syms) + ' |')
            else:
                print(f'  {line:6} {fn}: ' + ', '.join(syms))
    print(f'\ntotal {total}' if not md else f'\nTotal: {total} engine uses.')

if __name__ == '__main__':
    main()
