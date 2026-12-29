#!/usr/bin/env python3
"""Make dm.pl's numeric owner IDs agree with root/wheel on non-root build hosts."""
import io
import os
import sys
import tarfile
from pathlib import Path
from check_deb import archive, check


def normalize(path):
    members = archive(path)
    output = bytearray(b'!<arch>\n')
    for name, blob in [('debian-binary', b'2.0\n'), *members.items()]:
        if name.endswith(('.gz', '.xz')):
            stream = io.BytesIO()
            with tarfile.open(fileobj=io.BytesIO(blob), mode='r:*') as src, \
                 tarfile.open(fileobj=stream, mode='w:'+name.split('.')[-1], format=tarfile.USTAR_FORMAT) as dst:
                for info in src:
                    check(info.isfile() or info.isdir(), f'unexpected input {info.name}')
                    check((info.uname == 'root' and info.gname in ('wheel','root')) or
                          (info.uid == 0 and info.gid == 0), f'unexpected owner of {info.name}')
                    info.uname, info.gname = 'root', 'wheel'
                    info.uid = info.gid = 0
                    dst.addfile(info, src.extractfile(info) if info.isfile() else None)
            blob = stream.getvalue()
        output.extend(f'{name + "/":<16}{0:<12}{0:<6}{0:<6}{"100644":<8}{len(blob):<10}\x60\n'.encode())
        output.extend(blob)
        if len(blob) & 1:
            output.extend(b'\n')
    temp = path.with_suffix('.deb.tmp')
    temp.write_bytes(output)
    os.replace(temp, path)


if __name__ == '__main__':
    normalize(Path(sys.argv[1]))
