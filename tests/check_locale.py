"""Audit the Russian UI catalog and visible labels without opening any local game files."""
import json
from pathlib import Path
import re
import sys

root = Path(__file__).resolve().parents[1]
src = root / 'src'
entries = {}
errors = []
q = r'"(?:\\.|[^"\\])*"'
tables = sorted((src/'app').glob('locale_*.inc'))
linked = set(re.findall(r'#include "app/(locale_[^"]+\.inc)"', (src/'game'/'ui'/'language.cpp').read_text(encoding='utf-8')))
if linked != {p.name for p in tables}:
    errors.append('Catalogs used at runtime differ from the catalogs under test')
for table in tables:
    for line, text in enumerate(table.read_text(encoding='utf-8').splitlines(), 1):
        if not text.strip() or text.lstrip().startswith('//'):
            continue
        row = re.fullmatch(r'\s*VE_TEXT\(\s*('+q+r')\s*,\s*('+q+r')\s*\)\s*', text)
        if not row:
            errors.append(f'{table.name}:{line}: malformed entry')
            continue
        en, ru = map(json.loads, row.groups())
        formats = r'%(?:%|(?:\d+)?(?:\.\d+)?[dfgs])'
        if re.findall(formats, en) != re.findall(formats, ru):
            errors.append(f'{table.name}:{line}: inconsistent format arguments for {en!r}')
        if not en or not ru.strip() or '\ufffd' in ru or '???' in ru:
            errors.append(f'{table.name}:{line}: blank or damaged translation for {en!r}')
        if en in entries:
            errors.append(f'{table.name}:{line}: repeated translation key {en!r}')
        entries[en] = ru
used = {'GETTING THE GAME READY', 'Language', 'System', 'Reading the scenery', 'Packages open'}
for p in src.rglob('*.cpp'):
    source = p.read_text(encoding='utf-8')
    for lit in re.findall(r'\b(?:loc::)?tr(?:Later|Count|Plural)?\(\s*('+q+r')', source):
        used.add(json.loads(lit))
    # These methods take visible captions, unlike e.g. beginArea/confirm, whose first argument is an internal ID.
    for match in re.finditer(r'\bkit\.(?:onOff|section|sideText|slider|button|note|bottom|side)\(\s*('+q+r')', source):
        label = json.loads(match[1])
        if re.search(r'[A-Za-z]{2}', label.split('##', 1)[0]):
            errors.append(f"{p.relative_to(root)}:{source.count(chr(10), 0, match.start())+1}: untranslated widget label {label!r}")
    for first, second in re.findall(r'\bloc::tr\([^;?\n]*?\?\s*('+q+r')\s*:\s*('+q+r')\s*\)', source):
        used.update(label for label in (json.loads(first), json.loads(second)) if label)
for missing in sorted(used-entries.keys()):
    errors.append('Missing translation: '+missing)
if errors:
    sys.exit('\n'.join(errors))
print(f'{len(entries)} RU/EN entries; all literal lookup keys present')
