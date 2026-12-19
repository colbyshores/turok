#!/usr/bin/env python3
"""archive_verify.py -- check what the 3DS self-updater will see on archive.org after a release.

    archive_verify.py <item> <artifact name> <expected version> <local artifact>

One GET of https://archive.org/metadata/<item> (read only). Passes when the item's top-level
metadata.version is <expected version> and the item's <artifact name> entry has the local file's size and
SHA-1. That is exactly the pair third_party/3ds-updater decides on (updater_policy.h decide_archive: the item
version against the build's own version, then the hosted artifact's identity), so a pass means a console on
an older version will be offered these bytes, and a fail says which half has not landed yet (archive.org can
take 5-70 minutes to serve an upload).
"""
import hashlib
import json
import os
import sys
import urllib.request


def main(argv):
    if len(argv) != 4:
        sys.exit(__doc__.split('\n\n')[1])
    item, name, want_version, local = argv
    req = urllib.request.Request(f'https://archive.org/metadata/{item}',
                                 headers={'User-Agent': 'turok-release-verify'})
    with urllib.request.urlopen(req, timeout=60) as r:
        meta = json.load(r)
    bad = []
    version = (meta.get('metadata') or {}).get('version')
    if version != want_version:
        bad.append(f'item version is {version!r}, expected {want_version!r} (the updater offers by this)')
    entry = next((f for f in meta.get('files', []) if f.get('name') == name), None)
    size = os.path.getsize(local)
    with open(local, 'rb') as f:
        sha1 = hashlib.sha1(f.read()).hexdigest()
    if entry is None:
        bad.append(f'the item has no {name}')
    else:
        if int(entry.get('size', -1)) != size:
            bad.append(f'{name} is {entry.get("size")} bytes on archive.org, {size} here')
        if entry.get('sha1') != sha1:
            bad.append(f'{name} sha1 is {entry.get("sha1")} on archive.org, {sha1} here')
    for b in bad:
        print(f'[archive-verify] FAIL {b}')
    if not bad:
        print(f'[archive-verify] OK {item}: version {version}, {name} {size} bytes sha1 {sha1}')
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
