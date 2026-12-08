#!/usr/bin/env python3
"""ohauth.h's primitives built for this PC (under ASan/UBSan) against references: SipHash-2-4's published vectors,
BLAKE2s (hashlib) keyed and not at every length around its block edges, X25519 (cryptography) and the key wrap, small-
order points refused. usage: python3 doorman/test/auth_host_test.py   (needs cc, pip install cryptography)"""
import hashlib, os, pathlib, random, subprocess, sys, tempfile
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
from auth_pentest import siphash24, wrap, SMALL_ORDER, raw
from cryptography.hazmat.primitives.asymmetric.x25519 import X25519PrivateKey, X25519PublicKey
from cryptography.hazmat.primitives import serialization
R = pathlib.Path(__file__).resolve().parents[2] / 'doorman'
fails = 0
def check(ok, what):
    global fails
    print(('  ok   ' if ok else '  FAIL ') + what); fails += not ok
exe = pathlib.Path(tempfile.mkdtemp()) / 'auth_host_test'
subprocess.run(['cc', '-O1', '-g', '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-Wall', '-Wextra',
                '-I', str(R / 'common'), '-I', str(R / 'third_party/monocypher'), str(R / 'test/auth_host_test.c'),
                str(R / 'third_party/monocypher/monocypher.c'), '-o', str(exe)], check=True)
jobs, want = [], []
h = lambda b: b.hex() if b else '-'
# SipHash-2-4 reference vectors (the paper's: key 00..0f, message 00..n-1)
vec = {0: '310e0edd47db6f72', 8: '6224939a79f5f593', 15: 'e545be4961ca29a1', 63: '724506eb4c328a95'}
key = bytes(range(16))
for n, v in vec.items():
    jobs.append(f'sip 0 {key.hex()} {h(bytes(range(n)))}'); want.append(('sip ref', n, v))
rnd = random.Random(7)
for n in list(range(0, 40)) + [63, 64, 65, 200]:
    k, m = os.urandom(16), os.urandom(n)
    jobs.append(f'sip 0 {k.hex()} {h(m)}'); want.append(('sip', n, siphash24(k, m).hex()))
for n in list(range(0, 3)) + [55, 63, 64, 65, 127, 128, 129, 300]:
    for kl in (0, 16, 32):
        for ol in (16, 32):
            k, m = os.urandom(kl), os.urandom(n)
            jobs.append(f'b2s {ol} {h(k)} {h(m)}'); want.append(('b2s', (n, kl, ol), hashlib.blake2s(m, key=k, digest_size=ol).hexdigest()))
jobs.append(f'b2s 32 - {b"abc".hex()}'); want.append(('b2s RFC 7693 "abc"', 3, '508c5e8c327c14e2e1a72ba34eeb452f37458b209ed63a294d999b4c86675982'))
for i in range(20):
    sk = os.urandom(32)
    pub = raw(X25519PrivateKey.from_private_bytes(sk).public_key())
    jobs.append(f'pub 0 {sk.hex()} -'); want.append(('x25519 pub', i, pub.hex()))
    d = X25519PrivateKey.generate(); e = X25519PrivateKey.generate(); idb = os.urandom(8)
    ep, dp = raw(e.public_key()), raw(d.public_key())
    dsk = d.private_bytes(serialization.Encoding.Raw, serialization.PrivateFormat.Raw, serialization.NoEncryption())
    jobs.append(f'wrap 0 {(dsk + ep + ep + dp + idb).hex()} -'); want.append(('wrap', i, wrap(d.exchange(e.public_key()), ep, dp, idb).hex()))
for i, pt in enumerate(SMALL_ORDER):
    jobs.append(f'wrap 0 {(os.urandom(32) + pt + pt + os.urandom(32) + os.urandom(8)).hex()} -'); want.append(('small order', i, 'refused'))
out = subprocess.run([str(exe)], input='\n'.join(jobs) + '\n', capture_output=True, text=True)
got = out.stdout.split()
check(out.returncode == 0 and not out.stderr, f'ran clean under ASan/UBSan {out.stderr[:300]}')
groups = {}
for (what, n, v), g in zip(want, got + [''] * (len(want) - len(got))):
    groups.setdefault(what, []).append(g == v)
for what, oks in groups.items():
    check(all(oks), f'{what}: {sum(oks)}/{len(oks)}')
print('auth host test: ' + ('all passed' if not fails else f'{fails} FAILED')); sys.exit(1 if fails else 0)
