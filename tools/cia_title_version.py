#!/usr/bin/env python3
"""cia_title_version.py -- read back the title ID and title version a built CIA carries.

    cia_title_version.py <cia>                                  print them
    cia_title_version.py --expect-tid <hex> --expect-version <raw> <cia>
                                                                fail unless both match

AM compares the TITLE VERSION when it installs a CIA over an installed title and refuses one that is not
newer, which is what the 3DS self-updater's install does (third_party/3ds-updater). makerom v0.19.0 cannot
write the version's minor field (Makefile.3ds, "the CIA TITLE VERSION"), so `make release` reads the
number back out of the artifact instead of trusting the flags it passed. The ticket and the TMD each carry
the title ID and the version; both must agree.

Layout (3dbrew CIA / Ticket / Title metadata): the CIA header is 0x2020 bytes; certificate chain, ticket and
TMD follow, each aligned to 64. Ticket and TMD start with an RSA-2048 signature block (0x140 bytes). In the
ticket body the title ID is at 0x9C and the version at 0xA6; in the TMD body the title ID is at 0x4C and the
version at 0x9C. All big endian. The version is major<<10 | minor<<4 | micro.
"""
import struct
import sys

SIG_BLOCK = 0x140


def align64(x):
    return (x + 63) & ~63


def read_cia(path):
    with open(path, 'rb') as f:
        head = f.read(0x20)
        if len(head) < 0x20:
            sys.exit(f'{path}: too short to be a CIA')
        hdr_size, _typ, _ver, cert_size, tik_size, tmd_size = struct.unpack_from('<IHHIII', head, 0)
        if hdr_size != 0x2020:
            sys.exit(f'{path}: not a CIA (header size 0x{hdr_size:x}, expected 0x2020)')
        tik = align64(hdr_size) + align64(cert_size)
        tmd = tik + align64(tik_size)
        if tik_size < SIG_BLOCK + 0xA8 or tmd_size < SIG_BLOCK + 0x9E:
            sys.exit(f'{path}: ticket or TMD too small')

        def at(off, fmt):
            f.seek(off)
            n = struct.calcsize(fmt)
            b = f.read(n)
            if len(b) != n:
                sys.exit(f'{path}: truncated at 0x{off:x}')
            return struct.unpack('>' + fmt, b)[0]

        return {
            'ticket_tid': at(tik + SIG_BLOCK + 0x9C, 'Q'),
            'ticket_ver': at(tik + SIG_BLOCK + 0xA6, 'H'),
            'tmd_tid': at(tmd + SIG_BLOCK + 0x4C, 'Q'),
            'tmd_ver': at(tmd + SIG_BLOCK + 0x9C, 'H'),
        }


def fmt_ver(v):
    return f'{v >> 10}.{(v >> 4) & 63}.{v & 15} (raw {v})'


def main(argv):
    want_tid = want_ver = None
    args = list(argv)
    while args and args[0].startswith('--'):
        opt = args.pop(0)
        if not args:
            sys.exit(f'{opt} needs a value')
        if opt == '--expect-tid':
            want_tid = int(args.pop(0), 16)
        elif opt == '--expect-version':
            want_ver = int(args.pop(0), 0)
        else:
            sys.exit(f'unknown option {opt}')
    if len(args) != 1:
        sys.exit(__doc__.split('\n\n')[1])
    path = args[0]
    r = read_cia(path)
    print(f'{path}: title {r["ticket_tid"]:016X} version {fmt_ver(r["ticket_ver"])} '
          f'(TMD {r["tmd_tid"]:016X} {fmt_ver(r["tmd_ver"])})')
    bad = []
    if r['ticket_tid'] != r['tmd_tid'] or r['ticket_ver'] != r['tmd_ver']:
        bad.append('ticket and TMD disagree')
    if want_tid is not None and r['ticket_tid'] != want_tid:
        bad.append(f'title ID is {r["ticket_tid"]:016X}, expected {want_tid:016X}')
    if want_ver is not None and r['ticket_ver'] != want_ver:
        bad.append(f'title version is {fmt_ver(r["ticket_ver"])}, expected {fmt_ver(want_ver)}')
    if bad:
        for b in bad:
            print(f'{path}: FAIL {b}')
        return 1
    if want_tid is not None or want_ver is not None:
        print(f'{path}: OK')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
