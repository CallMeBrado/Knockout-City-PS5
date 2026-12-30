"""Writes koc_roots.h: the certificate authorities the start screen trusts, taken from the app's own copy of Mozilla's list.
   Those that Cloudflare, which stands before kocity.cc, gets its certificates from, and their usual replacements.
   python make-roots.py ca-certificates.crt OUT.h"""
import re, sys
text = open(sys.argv[1], encoding="utf-8").read()
WANTED = ("GTS Root R1", "GTS Root R3", "GTS Root R4", "GlobalSign ECC Root CA - R4", "GlobalSign ECC Root CA - R5",
          "GlobalSign Root R46", "GlobalSign Root E46", "ISRG Root X1", "ISRG Root X2", "SSL.com TLS RSA Root CA 2022", "SSL.com TLS ECC Root CA 2022",
          "SSL.com Root Certification Authority RSA", "SSL.com Root Certification Authority ECC", "DigiCert Global Root G2", "DigiCert Global Root G3",
          "USERTrust RSA Certification Authority", "USERTrust ECC Certification Authority", "Sectigo Public Server Authentication Root R46", "Sectigo Public Server Authentication Root E46")
found = []
for m in re.finditer(r"-----BEGIN CERTIFICATE-----.*?-----END CERTIFICATE-----", text, re.S):
    before = [l.strip("# ").strip() for l in text[max(0, m.start() - 1200):m.start()].splitlines() if l.strip()]
    names = {re.sub(r'^(Label|Subject|Issuer):\s*', "", l).strip('"') for l in before[-9:]}
    hit = next((w for w in WANTED if w in names), None)
    if hit: found.append((hit, m.group(0)))
print("trusted:", len(found), "of", len(WANTED), "- not in the list:", sorted(set(WANTED) - {n for n, _ in found}))
assert {"GTS Root R4", "GTS Root R1", "ISRG Root X1", "ISRG Root X2"} <= {n for n, _ in found}
with open(sys.argv[2], "w", newline="\n") as f:
    f.write("/* Made by make-roots.py from the app's ca-certificates.crt (Mozilla's list, MPL-2.0). */\nstatic const char koc_roots[] =\n")
    for name, pem in found: f.write(f"    /* {name} */\n" + "".join(f'    "{l}\\n"\n' for l in pem.splitlines()))
    f.write("    ;\n")
