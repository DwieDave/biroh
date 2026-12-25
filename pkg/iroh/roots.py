#!/usr/bin/env python3
"""Writes roots.blood from the source of the crate webpki-root-certs, which is Mozilla's list:

    python3 -I pkg/iroh/roots.py 1.0.12 .../webpki-root-certs-1.0.12/src/lib.rs
"""
import base64
import pathlib
import re
import sys

version, source = sys.argv[1:]
certs = []
for text in re.findall(r'from_slice\(b"((?:\\x[0-9A-F]{2}|\\\s+)*)"\)', pathlib.Path(source).read_text()):
    der = bytes.fromhex("".join(re.findall(r"\\x(..)", text)))
    # One whole DER sequence each.
    if der[:2] != b"\x30\x82" or int.from_bytes(der[2:4], "big") + 4 != len(der):
        sys.exit("that is no certificate")
    certs.append(der)
if len(certs) != pathlib.Path(source).read_text().count("from_slice"):
    sys.exit("not every certificate was read")

out = f'''/// Mozilla's list of the certificate authorities that web servers may have, as iroh has it built in.
namespace iroh

/// For `Config.roots`. A program that does not name this does not carry it. The list is as old as this package: only a
/// newer version takes back trust in an authority.
///
/// {len(certs)} of them, from webpki-root-certs {version}, see THIRD-PARTY.md. `roots.py` writes this file.
pub const MOZILLA_ROOTS: str = """
'''
for der in certs:
    text = base64.b64encode(der).decode()
    out += "-----BEGIN CERTIFICATE-----\n"
    out += "".join(text[i:i + 64] + "\n" for i in range(0, len(text), 64))
    out += "-----END CERTIFICATE-----\n"
pathlib.Path(__file__).with_name("roots.blood").write_text(out + '"""\n')
