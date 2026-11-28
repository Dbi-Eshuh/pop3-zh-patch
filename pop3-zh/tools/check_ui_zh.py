import json, sys
from pathlib import Path
sys.stdout.reconfigure(encoding="utf-8")

ROOT = Path(__file__).resolve().parents[1]
inv = json.load(open(ROOT / "data/ui/mgb_strings.json", encoding="utf-8"))
zh = json.load(open(ROOT / "data/ui/zh.json", encoding="utf-8"))

all_strings = {}
for f, v in inv.items():
    for s in v["strings"]:
        all_strings.setdefault(s["text"], []).append(f)

keys = [k for k in zh if not k.startswith("_")]
print("translation entries:", len(keys))

missing = [k for k in keys if k not in all_strings]
print("not found verbatim in .mgb:", len(missing))
for m in missing:
    print("  -", repr(m))

covered = len(keys) - len(missing)
print(f"coverage: {covered}/{len(keys)}")

# how many user-visible strings remain untranslated (heuristic: has letters, len>3, not a debug token)
import re
todo = []
for s in all_strings:
    if s in zh:
        continue
    if len(s) < 4:
        continue
    if not re.search(r"[A-Za-z]{3}", s):
        continue
    if re.fullmatch(r"[A-Z0-9x]{1,16}", s):
        continue
    if "MEMORY CARD" in s or "PS2" in s or "DUALSHOCK" in s or s.startswith('Progressive Scan Mode'):
        continue        # PS2-only dialogs, irrelevant on PC
    todo.append(s)
print("remaining candidates:", len(todo))
for t in sorted(todo)[:25]:
    print("  ·", t)
templates = {'Dummy', 'Generic Title', 'MenuItem', 'New text', 'Text',
             'Text display when item is select', 'Work in Progress', 'XMen',
             'SaveNameXXXXXXXX\r\nSavePointNameXXXXXXXXXXXXXXXXX',
             'Tutorial Line One\r\nTutorial Line Two\r\nTutorial Line Three\r\nTutorial Line Four\r\nThis is unicode: ┤┬'}
if missing or set(todo) - templates:
    raise SystemExit(1)
