#!/usr/bin/env python3
"""Compare ipsw class-dump addresses with their actual Objective-C encoding records.

This is an optional, offline maintainer tool. It never downloads firmware or
distributes extracted files. See docs/DESIGN.md for the input layout.
"""
import argparse
import re
import struct
import subprocess
import uuid
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SYSTEM = 'BackBoardHIDEventFoundation'
TOUCH = 'BackBoardHIDTouchEventProcessor'
DIRECT = 'BKHIDDirectTouchEventProcessor'
PROCESS = 'processEvent:sender:dispatcher:'


def targets():
    expected = {}
    for raw in (ROOT / 'Runtime/AQTargets.def').read_text().splitlines():
        if not raw or raw.startswith('//'):
            continue
        cls, sel, signature = re.fullmatch(r'AQ_TARGET\((\w+), "([^"]+)", "([^"]+)"\)', raw).groups()
        if (cls, sel) in expected:
            raise ValueError(f'duplicate target {cls}.{sel}')
        expected[cls, sel] = signature
    if next(iter(expected)) != ('BKHIDSystem', PROCESS):
        raise ValueError('unexpected primary hook')
    return expected


def sections(data):
    if data[:4] != b'\xcf\xfa\xed\xfe':
        raise ValueError('expected a thin 64-bit Mach-O')
    pos = 32
    for _ in range(struct.unpack_from('<I', data, 16)[0]):
        cmd, size = struct.unpack_from('<II', data, pos)
        if cmd == 0x19:  # LC_SEGMENT_64
            if data[pos+8:pos+24].rstrip(b'\0') == b'__EXTRA_OBJC':
                # ipsw can pack relocated Objective-C strings in a segment without sections.
                addr, _, offset, length = struct.unpack_from('<QQQQ', data, pos+24)
                yield '__objc_extra', addr, length, offset
            for idx in range(struct.unpack_from('<I', data, pos+64)[0]):
                section = pos + 72 + 80*idx
                name = data[section:section+16].rstrip(b'\0').decode()
                addr, length, offset = struct.unpack_from('<QQI', data, section+32)
                yield name, addr, length, offset
        if cmd == 0x1b:  # LC_UUID
            yield 'UUID', 0, 16, pos+8
        pos += size


def check_image(image, header, expected):
    text = header.read_text()
    data = image.read_bytes()
    layout = list(sections(data))
    wanted = {}
    for cls, sel in expected:
        body = text.split('@interface ' + cls + ' :', 1)[-1].split('@end', 1)[0]
        if '@interface ' + cls + ' :' not in text:
            raise ValueError(f'{header} missing {cls}')
        kind = r'\+' if sel.startswith('+') else '-'
        name = sel.removeprefix('+')
        methods = re.findall(r'// (0x[a-f0-9A-F]+)\n' + kind + r' (.+);', body)
        found = [int(addr, 16) for addr, decl in methods
                 if ''.join(re.findall(r'(\w+:)', decl)) == name or decl.endswith(')' + name)]
        if len(found) != 1:
            raise ValueError(f'{header} expected one {cls}.{sel}, got {found}')
        wanted[cls, sel] = found[0]

    # The 12-byte relative method records used by these images contain three
    # offsets, each relative to its own field. Match the IMP, then read its
    # adjacent type reference. A global strings search cannot establish a match.
    evidence = {addr: set() for addr in wanted.values()}
    for name, addr, length, offset in layout:
        if name != '__objc_methlist':
            continue
        for i in range(8, length-3, 4):
            type_delta, imp_delta = struct.unpack_from('<ii', data, offset+i-4)
            imp = addr + i + imp_delta
            if imp not in evidence:
                continue
            ref = addr + i - 4 + type_delta
            for s, base, size, start in layout:
                if s in ('__objc_methtype', '__objc_extra') and base <= ref < base+size:
                    at = start + ref - base
                    evidence[imp].add(data[at:data.index(b'\0', at, start+size)].decode())
    for key, addr in wanted.items():
        if evidence[addr] != {expected[key]}:
            raise ValueError(f'{image} {key} at {addr:#x} expected {expected[key]}, saw {evidence[addr]}')
    image_id, = [uuid.UUID(bytes=data[p:p+n]) for s, _, n, p in layout if s == 'UUID']
    return wanted, str(image_id).upper()


def audit(directory, expected, ipsw):
    moved = (directory / 'touch.h').is_file()
    processor = TOUCH if moved else 'backboardd'
    direct, _ = check_image(directory / processor, directory / ('touch.h' if moved else 'daemon.h'),
                            {key: sig for key, sig in expected.items() if key[0] == DIRECT})
    row = [directory.name, processor, hex(direct[DIRECT, PROCESS]),
           hex(direct[DIRECT, '_handleDirectTouchEvent:service:'])]
    if (directory / 'classes.h').is_file():
        methods, uid = check_image(directory / SYSTEM, directory / 'classes.h',
                                   {key: sig for key, sig in expected.items() if key[0] != DIRECT})
        address = hex(methods['BKHIDSystem', PROCESS])
        body = subprocess.check_output([ipsw, '--no-color', 'macho', 'disass', directory / SYSTEM,
                                        '--vaddr', address, '--count', '10', '--quiet'], text=True)
        if not re.search(r'\bbl\s.+\n[^\n]*\bmov\s+w0, #(?:0x)?1\n(?:[^\n]*\n){0,3}[^\n]*\bret', body):
            raise ValueError(f'{directory} inspect the BKHIDSystem return convention')
        row += [uid, address]
    else:
        row += ['','']
    return row


def audit_ui(directory):
    module, lock = 'CCUIToggleModule', 'SBLockScreenManager'
    _, cc_uuid = check_image(directory / 'ControlCenterUIKit', directory / (module+'.h'), {
        (module, 'isSelected'): 'B16@0:8',
        (module, 'setSelected:'): 'v20@0:8B16',
        (module, 'refreshState'): 'v16@0:8',
        (module, 'iconGlyph'): '@16@0:8',
        (module, 'selectedIconGlyph'): '@16@0:8',
        (module, 'selectedColor'): '@16@0:8',
    })
    _, springboard_uuid = check_image(directory / 'SpringBoard', directory / (lock+'.h'), {
        (lock, '+sharedInstanceIfExists'): '@16@0:8',
        (lock, 'isUILocked'): 'B16@0:8',
    })
    return [directory.name, cc_uuid, springboard_uuid]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--ipsw', default='ipsw', help='path to ipsw for the return check')
    parser.add_argument('--ui', action='store_true', help='check the optional module and lock methods')
    parser.add_argument('directories', type=Path, nargs='+', help='one directory per build')
    args = parser.parse_args()
    if args.ui:
        print('build,controlcenteruikit_uuid,springboard_uuid')
        for directory in args.directories:
            print(','.join(audit_ui(directory)))
        return
    expected = targets()
    print('build,processor_image,processor_imp,handler_imp,foundation_uuid,system_imp')
    for directory in args.directories:
        print(','.join(audit(directory, expected, args.ipsw)))


if __name__ == '__main__':
    main()
