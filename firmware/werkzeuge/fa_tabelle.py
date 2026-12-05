"""Erzeugt aus Font-Awesome-Metadaten (icons.json) eine sortierte C-Tabelle Name -> Codepoint (nur Free/Solid)."""
import json, sys
quelle, ziel = sys.argv[1], sys.argv[2]
daten = json.load(open(quelle, encoding="utf-8"))
eintraege = {}
for name, info in daten.items():
    if "solid" not in (info.get("free") or []):
        continue
    cp = int(info["unicode"], 16)
    eintraege.setdefault(name, cp)
    for alias in ((info.get("aliases") or {}).get("names") or []):
        eintraege.setdefault(alias, cp)
with open(ziel, "w", encoding="utf-8", newline="\n") as f:
    f.write("/* Automatisch erzeugt aus Font Awesome 6 Free (metadata/icons.json) – nicht von Hand bearbeiten */\n")
    f.write("#pragma once\n#include <stdint.h>\n\n")
    f.write("typedef struct { const char *name; uint16_t cp; } fa_symbol_t;\n\n")
    f.write("static const fa_symbol_t FA_SYMBOLE[] = {\n")
    for n in sorted(eintraege):
        f.write(f'    {{"{n}", 0x{eintraege[n]:04x}}},\n')
    f.write("};\n")
print(len(eintraege), "Eintraege")
