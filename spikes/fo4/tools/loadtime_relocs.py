"""List CommonLibF4 REL::Relocation objects that are constructed when a plugin DLL loads.

usage: python -I loadtime_relocs.py <commonlibf4 include or src dir> [<bin-ae> <exe>]

A Relocation declared at namespace or class scope (not inside a function body) resolves its id in
a static initializer, before F4SEPlugin_Load runs; an id the runtime's address library lacks fails
the plugin's load with a message box (Phase 0.7). With the AE bin, says which of those ids it lacks.
A rough C++ scan: comments and strings are stripped, braces are classified by the text before them.
"""
import os
import re
import struct
import sys

def strip(src):
    src = re.sub(r'//[^\n]*', lambda m: ' ' * len(m.group()), src)
    src = re.sub(r'/\*.*?\*/', lambda m: re.sub(r'[^\n]', ' ', m.group()), src, flags=re.S)
    src = re.sub(r'"(\.|[^"\\n])*"', lambda m: '"' + ' ' * (len(m.group()) - 2) + '"', src)
    return src

def scan(path):
    src = strip(open(path, encoding='utf-8', errors='replace').read())
    out, stack, last = [], [], 0
    for m in re.finditer(r'[{};]|REL::Relocation\s*<', src):
        t = m.group()
        if t == '{':
            head = src[last:m.start()]
            if re.search(r'\bnamespace\b', head):
                kind = 'ns'
            elif re.search(r'\b(class|struct|union|enum)\b', head) and not re.search(r'\)\s*(const|noexcept|override|->[^{]*)?\s*$', head):
                kind = 'class'
            elif re.search(r'=\s*$|\breturn\b|[,(]\s*$|\}\s*$', head) or re.search(r'REL::Relocation\s*<[^;]*$', head) and not re.search(r'\)\s*$', head):
                kind = 'init'
            else:
                kind = 'fn'
            stack.append(kind)
            last = m.end()
        elif t == '}':
            if stack:
                stack.pop()
            last = m.end()
        elif t == ';':
            last = m.end()
        else:
            if 'fn' not in stack and 'init' not in stack:
                line = src.count('\n', 0, m.start()) + 1
                stmt_end = src.find(';', m.start())
                text = ' '.join(src[m.start():stmt_end].split())
                if 'using' not in src[max(last, m.start() - 40):m.start()]:
                    out.append((line, text))
    return out

def load_bin(path):
    b = open(path, 'rb').read()
    n = struct.unpack_from('<Q', b, 0)[0]
    return {struct.unpack_from('<Q', b, 8 + i * 16)[0] for i in range(n)}

def main():
    inc = sys.argv[1]
    ids = load_bin(sys.argv[2]) if len(sys.argv) > 2 else None
    for root, _, files in os.walk(inc):
        for f in files:
            if not f.endswith(('.h', '.hpp', '.inl', '.cpp')):
                continue
            p = os.path.join(root, f)
            for line, text in scan(p):
                flag = ''
                if ids is not None:
                    found = [int(x) for x in re.findall(r'\b(\d{4,8})\b', text)]
                    # RelocationID(og, ng): the NG id is what an AE runtime asks for
                    if 'RelocationID' in text and len(found) >= 2:
                        found = [found[1]]
                    missing = [x for x in found if x not in ids]
                    flag = '  AE MISSING ' + ','.join(map(str, missing)) if missing else ('  ok' if found else '  (no literal id)')
                print(f'{os.path.relpath(p, inc)}:{line}: {text[:110]}{flag}')

if __name__ == '__main__':
    main()
