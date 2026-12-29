#!/usr/bin/env python3
"""Check both Debian metadata and the binaries an iPhone will actually load."""
import argparse
import io
import plistlib
import struct
import tarfile
from pathlib import Path, PurePosixPath


def check(ok, why):
    if not ok:
        raise ValueError(why)


def archive(path):
    data = path.read_bytes()
    check(data.startswith(b'!<arch>\n'), f'{path}: not an ar archive')
    start = 8
    members = {}
    while start < len(data):
        head = data[start:start+60]
        check(len(head) == 60 and head[58:] == b'\x60\n', 'bad ar member header')
        name = head[:16].decode().strip().rstrip('/')
        n = int(head[48:58])
        start += 60
        check(0 <= n <= len(data)-start and name not in members, 'invalid or duplicate ar member')
        members[name] = data[start:start+n]
        start += n + (n % 2)
    check(members.pop('debian-binary') == b'2.0\n', 'invalid Debian version')
    check(len(members) == 2, 'unexpected ar members')
    return members


def payload(members, kind):
    stream, = (b for k, b in members.items() if k.startswith(kind+'.tar'))
    with tarfile.open(fileobj=io.BytesIO(stream), mode='r:*') as tar:
        result = {}
        for item in tar:
            path = PurePosixPath(item.name)
            check('..' not in path.parts and not path.is_absolute(), 'unsafe package path')
            check(item.uid == 0 and item.gid == 0, f'{item.name}: unexpected owner')
            if item.isdir():
                check(item.mode & 0o555 == 0o555, f'{item.name}: inaccessible directory')
                continue
            key = str(path)
            check(key not in result and item.isfile(), f'{key}: duplicate or non-file')
            check(item.mode & 0o444 == 0o444 and not item.mode & 0o022, f'{key}: unsafe permissions')
            result[key] = (item.mode, tar.extractfile(item).read())
        return result


def macho(file, data, rootless):
    magic, count = struct.unpack_from('>II', data)
    check(magic == 0xcafebabe and count == 2, f'{file}: expected a binary with two slices')
    subtypes = set()
    for i in range(count):
        cpu, sub, off, size, align = struct.unpack_from('>IIIII', data, 8+20*i)
        check(cpu == 0x100000c and off % (1 << align) == 0 and off+size <= len(data), 'bad CPU or slice bounds')
        binary = data[off:off+size]
        magic, arch, subtype, kind, commands, length, _, _ = struct.unpack_from('<8I', binary)
        check(magic == 0xfeedfacf and arch == cpu and kind in (6, 8), 'expected Mach-O dylib/bundle')
        check((subtype & 0xffffff) == (sub & 0xffffff), 'mismatched Mach-O slice')
        subtypes.add(subtype)
        pos = 32
        signed = ios16 = False
        libs, paths = [], []
        for _ in range(commands):
            cmd, n = struct.unpack_from('<II', binary, pos)
            check(n >= 8 and pos+n <= 32+length, 'invalid Mach-O load command')
            if cmd == 0x1d:  # LC_CODE_SIGNATURE
                sig, siglen = struct.unpack_from('<II', binary, pos+8)
                signed = (siglen > 16 and sig+siglen <= len(binary) and
                          struct.unpack_from('>I',binary,sig)[0] == 0xfade0cc0)
            if cmd == 0x32:  # LC_BUILD_VERSION
                platform, minimum = struct.unpack_from('<II', binary, pos+8)
                ios16 = platform == 2 and minimum == 0x100000
            if cmd == 0x25:  # LC_VERSION_MIN_IPHONEOS
                ios16 = struct.unpack_from('<I', binary, pos+8)[0] == 0x100000
            if cmd in (0xc, 0x8000001c, 0x80000018):  # dependency or run path
                at, = struct.unpack_from('<I', binary, pos+8)
                string = binary[pos+at:pos+n].split(b'\0',1)[0].decode()
                (paths if cmd == 0x8000001c else libs).append(string)
            pos += n
        check(pos == 32 + length and signed and ios16, f'{file}: signature or iOS deployment target invalid')
        if file == 'Aquaman.dylib':
            required = ('@rpath/' if rootless else '/Library/Frameworks/') + 'CydiaSubstrate.framework/CydiaSubstrate'
            check(required in libs, f'wrong Substrate linkage {libs}')
            check(not any('/UIKit.framework/' in lib for lib in libs), 'unexpected UIKit link inside backboardd')
            check(b'processEvent:sender:dispatcher:' in binary, 'missing BKHIDSystem hook selector')
        if rootless and file.endswith('.dylib'):
            check('/var/jb/Library/Frameworks' in paths, 'rootless rpath missing')
        if not rootless:
            check(not any('/var/jb' in path for path in paths+libs), 'rootless reference in rootful package')
    check(subtypes == {0, 0x80000002}, f'{file}: expected arm64 + modern arm64e ABI, got {sorted(map(hex, subtypes))}')


def verify(path, scheme):
    rootless = scheme == 'rootless'
    arch = 'iphoneos-arm64' if rootless else 'iphoneos-arm'
    members = archive(path)
    control = payload(members, 'control')['control'][1].decode()
    meta = dict(line.split(': ',1) for line in control.splitlines() if ': ' in line)
    check(meta['Architecture'] == arch, f'wrong Debian architecture for {scheme}')
    check(meta['Package'] == 'com.johnjailbreak.aquaman', 'incorrect package identifier')
    check(meta['Depends'] == 'mobilesubstrate, preferenceloader, firmware (>= 16.0)', 'incorrect dependencies')
    check(path.name == f"{meta['Package']}_{meta['Version']}_{arch}.deb", 'incorrect package name')
    files = payload(members, 'data')
    prefix = ('var/jb/' if rootless else '') + 'Library/'
    check(all(f.startswith(prefix) for f in files), 'unexpected install prefix')
    def plist(name):
        return plistlib.loads(files[prefix+name][1])
    dynamic = 'MobileSubstrate/DynamicLibraries/'
    for tweak, executable in (('Aquaman','backboardd'), ('AquamanFeedback','SpringBoard')):
        check(plist(dynamic+tweak+'.plist') == {'Filter':{'Executables':[executable]}}, 'injection scope changed')
    prefs = 'PreferenceBundles/AquamanPrefs.bundle/'
    info = plist(prefs+'Info.plist')
    entry = plist('PreferenceLoader/Preferences/Aquaman.plist')['entry']
    check(entry['bundle'] == info['CFBundleExecutable'] == 'AquamanPrefs', 'preference bundle mismatch')
    check(entry['detail'] == info['NSPrincipalClass'] == 'AQRootListController', 'preference controller mismatch')
    for name in (dynamic+'Aquaman.dylib', dynamic+'AquamanFeedback.dylib', prefs+'AquamanPrefs'):
        mode, data = files[prefix+name]
        check(mode & 0o111 == 0o111, f'{name}: executable bit missing')
        macho(name.split('/')[-1], data, rootless)
    print(f'{path}: {scheme}, {arch}, iOS 16.0, arm64 + arm64e, signatures, dependencies and payload checked')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('scheme', choices=('rootful','rootless'))
    parser.add_argument('package', type=Path)
    args = parser.parse_args()
    verify(args.package, args.scheme)
